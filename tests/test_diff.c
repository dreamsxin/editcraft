#include "test_util.h"
#include "app/diff.h"

#include <stdlib.h>

/* Independently ask CUI for the changes the viewer will enumerate. */
static bool build(ec_diff_data *data, const char *left, const char *right, const ec_diff_rules *rules) {
    char error[160] = "stale";
    bool ok = ec_diff_build(data, left, right, rules, error, sizeof error);
    CHECK(ok);
    CHECK_STR(error, "");
    if (!ok) return false;
    cui_diff_stats stats;
    cui_diff_hunk *expected = data->count ? malloc((size_t)data->count * sizeof *expected) : NULL;
    CHECK(!data->count || expected);
    unsigned flags = rules && rules->ignore_eol ? CUI_DIFF_IGNORE_EOL : 0;
    int count = cui_diff_compute(data->text[0], strlen(data->text[0]), data->text[1], strlen(data->text[1]),
                                 flags, expected, data->count, &stats);
    CHECK(count == data->count && count == data->stats.hunks);
    CHECK(stats.old_lines == data->lines[0] - data->ignored[0]);
    CHECK(stats.new_lines == data->lines[1] - data->ignored[1]);
    CHECK(stats.added == data->stats.added && stats.removed == data->stats.removed);
    CHECK(stats.approximate == data->stats.approximate);
    for (int i = 0; expected && i < count && i < data->count; i++) {
        const cui_diff_hunk *h = &data->hunks[i];
        CHECK(h->old_start == expected[i].old_start && h->old_count == expected[i].old_count);
        CHECK(h->new_start == expected[i].new_start && h->new_count == expected[i].new_count);
    }
    free(expected);
    return true;
}

static void reject(const char *left, const char *right, const ec_diff_rules *rules) {
    ec_diff_data data;
    char error[160] = {0};
    CHECK(!ec_diff_build(&data, left, right, rules, error, sizeof error));
    CHECK(*error && !data.text[0] && !data.text[1] && !data.hunks && !data.count);
    CHECK(!data.map[0] && !data.map[1] && !data.source[0] && !data.source[1]);
    ec_diff_free(&data);
}

static void expect_range(const ec_diff_data *data, int side, int start, int count, size_t first, size_t limit) {
    size_t begin, end;
    ec_diff_range(data, side, start, count, &begin, &end);
    CHECK(begin == first && end == limit);
}

static void check_rules(void) {
    ec_diff_data data;
    ec_diff_rules eol = {.ignore_eol = true};
    CHECK(!ec_diff_filtered(NULL) && !ec_diff_filtered(&eol));
    const char *left = "甲\rB\r\n末";
    const char *right = "甲\nB\n末\n";
    if (build(&data, left, right, NULL)) {
        CHECK(data.bare_cr && data.count == 1);
        CHECK_STR(data.text[0], "甲\nB\r\n末");
        CHECK_STR(data.text[1], right);
        expect_range(&data, 0, 1, 2, (size_t)(strstr(left, "B") - left), strlen(left));
        ec_diff_free(&data);
        ec_diff_free(&data);
    }
    if (build(&data, left, right, &eol)) {
        CHECK(!data.count && data.stats.old_lines == 3);
        CHECK_STR(data.text[0], "甲\nB\r\n末");
        ec_diff_free(&data);
    }
    const ec_diff_rules space = {.ignore_space = true}, fold = {.ignore_case = true};
    CHECK(ec_diff_filtered(&space) && ec_diff_filtered(&fold));
    if (build(&data, " A\t B\v\f　\n \t", "AB\v\f　\n", &space)) {
        CHECK_STR(data.text[0], "AB\v\f　\n");
        CHECK(!data.count && data.ignored[0] == 1 && data.map[0][1].row == -1);
        ec_diff_free(&data);
    }
    if (build(&data, "ÄA Z\t中", "äa z\t中", &fold)) {
        CHECK_STR(data.text[0], "Äa z\t中");
        CHECK(data.count == 1);
        ec_diff_free(&data);
    }
    if (build(&data, "", "", NULL)) {
        CHECK(!data.count && !data.stats.old_lines && !data.stats.new_lines);
        expect_range(&data, 0, 0, 0, 0, 0);
        ec_diff_free(&data);
    }
}

static void check_mapping(void) {
    const char *left = "首\r\n\t\r\nEND\n\n";
    const char *right = "首\n\n前\r\n \t\n后\r\n\nend\n";
    const ec_diff_rules rules = {.ignore_blank = true, .ignore_case = true, .ignore_eol = true};
    ec_diff_data data;
    if (!build(&data, left, right, &rules)) return;
    CHECK_STR(data.text[0], "首\r\nend\n");
    CHECK_STR(data.text[1], "首\n前\r\n后\r\nend\n");
    CHECK(data.ignored[0] == 2 && data.ignored[1] == 3);
    CHECK(data.count == 1 && data.stats.added == 2 && !data.stats.removed);
    if (data.count == 1) {
        cui_diff_hunk h = data.hunks[0];
        size_t at = (size_t)(strstr(left, "END") - left);
        expect_range(&data, 0, h.old_start, h.old_count, at, at);
        expect_range(&data, 1, h.new_start, h.new_count,
                     (size_t)(strstr(right, "前") - right), (size_t)(strstr(right, "\nend") - right));
        CHECK(data.map[1][3].row == -1);
        CHECK(data.map[1][3].begin == (size_t)(strstr(right, " \t") - right));
        CHECK(data.map[1][3].end == (size_t)(strstr(right, "后") - right));
    }
    expect_range(&data, 0, data.stats.old_lines, 0, strlen(left), strlen(left));
    ec_diff_free(&data);

    const ec_diff_rules blank = {.ignore_blank = true};
    CHECK(ec_diff_filtered(&blank));
    const char *empty = " \r\t\n\r\n";
    if (build(&data, "a b", empty, &blank)) {
        CHECK(data.count == 1 && data.stats.removed == 1 && data.ignored[1] == 3);
        CHECK_STR(data.text[0], "a b");
        expect_range(&data, 1, 0, 0, strlen(empty), strlen(empty));
        ec_diff_free(&data);
    }
}

static void check_patterns(void) {
    ec_diff_data data;
    ec_diff_rules rules = {.pattern = "[0-9]+"};
    CHECK(ec_diff_filtered(&rules));
    if (build(&data, "甲12B3\r\n4", "甲B\r\n", &rules)) {
        CHECK(!data.count && data.ignored[0] == 1);
        CHECK_STR(data.text[0], "甲B\r\n");
        ec_diff_free(&data);
    }
    rules = (ec_diff_rules){.ignore_case = true, .ignore_blank = true, .ignore_space = true,
                            .ignore_eol = true, .pattern = "^tag [0-9]+"};
    if (build(&data, "TAG 42\r\nTag 3TAG 9\t中\r", "tag9中", &rules)) {
        CHECK(!data.count && data.ignored[0] == 1 && data.bare_cr);
        CHECK_STR(data.text[0], "tag9中\n");
        ec_diff_free(&data);
    }
    const char *invalid[] = {"(", "a*", "^", "\\b", "z|", "[z-a]", "(a+)+", "a\nb"};
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        snprintf(rules.pattern, sizeof rules.pattern, "%s", invalid[i]);
        reject("", "", &rules);
    }
    rules = (ec_diff_rules){.pattern = "\\xE4"};
    reject("safe", "中", &rules);
    rules = (ec_diff_rules){.pattern = "[^:]+:"};
    reject("id:", "甲:", &rules);
    rules = (ec_diff_rules){.pattern = "."};
    if (build(&data, "甲乙\r\n", "x\r\n", &rules)) {
        CHECK(!data.count && !data.ignored[0]);
        CHECK_STR(data.text[0], "\r\n");
        ec_diff_free(&data);
    }
    /* Each side is below the search cap, together they exceed it. */
    enum { STRIDE = 1025, ROWS = 33 };
    char *many = malloc(ROWS * STRIDE + 1);
    CHECK(many != NULL);
    if (many) {
        memset(many, 'x', ROWS * STRIDE);
        for (int i = 1; i <= ROWS; i++) many[i * STRIDE - 1] = '\n';
        many[ROWS * STRIDE] = 0;
        reject(many, many, &rules);
        free(many);
    }
    memset(rules.pattern, 'x', sizeof rules.pattern);
    reject("a", "b", &rules);
}

static void check_limits(void) {
    enum { MIB = 1024 * 1024, LINES = 10000, WIDTH = 1024 };
    char *s = malloc(MIB + 2);
    CHECK(s != NULL);
    if (!s) return;
    ec_diff_data data;
    ec_diff_rules rules = {.ignore_space = true, .ignore_blank = true};
    memset(s, ' ', WIDTH + 1);
    s[WIDTH + 1] = 0;
    reject("", s, &rules);
    memcpy(s + WIDTH, "\r\n", sizeof "\r\n");
    if (build(&data, s, s, NULL)) ec_diff_free(&data);
    memset(s, '\n', LINES + 1);
    s[LINES + 1] = 0;
    reject(s, "", &rules);
    s[LINES] = 0;
    if (build(&data, s, "", &rules)) {
        CHECK(!data.count && data.ignored[0] == LINES);
        ec_diff_free(&data);
    }
    memset(s, 'x', MIB + 1);
    for (size_t i = WIDTH - 1; i < MIB; i += WIDTH) s[i] = '\n';
    s[MIB + 1] = 0;
    reject("", s, &rules);
    s[MIB] = 0;
    if (build(&data, s, s, NULL)) {
        CHECK(!data.count && data.stats.old_lines == MIB / WIDTH);
        ec_diff_free(&data);
    }
    free(s);
    reject("\xff", "", NULL);
}

static void check_random_rows(void) {
    const char *terms[] = {"\n", "\r", "\r\n"};
    const ec_diff_rules rules = {.ignore_blank = true};
    for (int run = 0; run < 40; run++) {
        char raw[512] = {0};
        size_t starts[40], ends[40], len = 0;
        int kept = 0;
        for (int i = 0; i < 40; i++) {
            bool skip = ec_test_range(3) == 0;
            starts[kept] = len;
            len += (size_t)snprintf(raw + len, sizeof raw - len, "%s%s", skip ? " \t" : "字", terms[ec_test_range(3)]);
            if (!skip) ends[kept++] = len;
        }
        ec_diff_data data;
        if (!build(&data, raw, "", &rules)) return;
        CHECK(data.stats.old_lines == kept);
        for (int i = 0; i < kept; i++) {
            expect_range(&data, 0, i, 1, starts[i], ends[i]);
            expect_range(&data, 0, i, kept - i, starts[i], ends[kept - 1]);
        }
        expect_range(&data, 0, kept, 0, len, len);
        ec_diff_free(&data);
    }
}

static void check_alignment(void) {
    const char *left = "\n甲\r\n乙", *right = "丙\n\n丁\n";
    ec_diff_alignment pairs = {.pairs = {{1, 2}}, .count = 1};
    ec_diff_rules rules = {.ignore_blank = true};
    ec_diff_data data;
    char error[160];
    bool ok = ec_diff_build_aligned(&data, left, right, &rules, &pairs, error, sizeof error);
    CHECK(ok && !error[0]);
    if (ok) {
        /* Two retained rows per side, but three adjacent changes. */
        CHECK(data.count == 3 && data.viewer.count == 1);
        CHECK(data.viewer.pairs[0].old_line == 0 && data.viewer.pairs[0].new_line == 1);
        if (data.count == 3) {
            CHECK(!data.hunks[0].old_count && !data.hunks[2].new_count);
            cui_diff_hunk h = data.hunks[1];
            expect_range(&data, 0, h.old_start, h.old_count, (size_t)(strstr(left, "甲") - left), (size_t)(strstr(left, "乙") - left));
            expect_range(&data, 1, h.new_start, h.new_count, (size_t)(strstr(right, "丁") - right), strlen(right));
        }
        ec_diff_free(&data);
    }
    const ec_diff_alignment invalid[] = {
        {.count = -1}, {.count = EC_DIFF_ANCHORS + 1}, {.pairs = {{0, 0}}, .count = 1},
        {.pairs = {{1, 3}}, .count = 1}, {.pairs = {{1, 2}, {2, 0}}, .count = 2},
        {.pairs = {{1, 0}, {1, 2}}, .count = 2}
    };
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        CHECK(!ec_diff_build_aligned(&data, left, right, &rules, &invalid[i], error, sizeof error));
        CHECK(error[0] && !data.text[0] && !data.text[1] && !data.viewer.count);
        ec_diff_free(&data);
    }
}

int main(void) {
    ec_test_start();
    check_alignment();
    check_rules();
    check_mapping();
    check_patterns();
    check_limits();
    check_random_rows();
    return TEST_RESULT("diff");
}
