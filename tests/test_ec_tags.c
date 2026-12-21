/* test_ec_tags: writable tags records and byte offsets in a gap buffer. */
#include "test_util.h"
#include "core/ec_tags.h"

static void test_records(void) {
    char classic[] = "值\t目录/源文件.c\t002\r\n";
    char ext[] = "\xef\xbb\xbf函数\tsrc\\test.c\t/^\tint 函数(void) {$/;\"\tf\tline:12\tfile:\n";
    char reverse[] = "x\tC:\\new\\x64\\src.c\t?^x\\?y/z?;\"\tscope:class:A\tkind:function\tline:7";
    char escaped[] = "a\\x20b\tsrc\\\\file.c\t/\\^a\\tb\\/c\\\\d\\$$/";
    char quoted[] = "x\tf\t/^x;\"\\$/;\"\tkind:v\taccess:public";
    char limit[128];
    ec_tag t;
    CHECK(ec_tag_parse(classic, &t));
    CHECK(t.name == classic);
    CHECK_STR(t.name, "值");
    CHECK_STR(t.file, "目录/源文件.c");
    CHECK(t.line == 2 && !t.pattern && !t.kind && !t.bol && !t.eol && !t.backward);

    CHECK(ec_tag_parse(ext, &t));
    CHECK_STR(t.name, "函数");
    CHECK_STR(t.file, "src\\test.c");
    CHECK_STR(t.pattern, "\tint 函数(void) {");
    CHECK_STR(t.kind, "f");
    CHECK(t.line == 12 && t.bol && t.eol && !t.backward);

    CHECK(ec_tag_parse(reverse, &t));
    CHECK_STR(t.file, "C:\\new\\x64\\src.c");
    CHECK_STR(t.pattern, "x?y/z");
    CHECK_STR(t.kind, "function");
    CHECK(t.line == 7 && t.bol && !t.eol && t.backward);

    CHECK(ec_tag_parse(escaped, &t));
    CHECK_STR(t.name, "a b");
    CHECK_STR(t.file, "src\\file.c");
    CHECK_STR(t.pattern, "^a\tb/c\\d$");
    CHECK(!t.line && !t.bol && t.eol);
    CHECK(ec_tag_parse(quoted, &t));
    CHECK_STR(t.pattern, "x;\"$");
    CHECK(t.bol && !t.eol);
    CHECK_STR(t.kind, "v");

    snprintf(limit, sizeof limit, "x\tf\t%zu", SIZE_MAX);
    CHECK(ec_tag_parse(limit, &t) && t.line == SIZE_MAX);
    snprintf(limit, sizeof limit, "x\tf\t%zu0", SIZE_MAX);
    CHECK(!ec_tag_parse(limit, &t));
    snprintf(limit, sizeof limit, "x\tf\t/x/;\"\tline:%zu0", SIZE_MAX);
    CHECK(!ec_tag_parse(limit, &t));
}

static void test_invalid(void) {
    static const char *const bad[] = {
        "", "\n", "!_TAG_FILE_FORMAT\t2\t/extended/", "\xef\xbb\xbf!_TAG_PROGRAM_NAME\tctags\t1",
        "x", "x\tf", "\tf\t1", "x\t\t1", "x\tf\t", "x\tf\t-1", "x\tf\t+1", "x\tf\t0",
        "x\tf\t 1", "x\tf\t1a", "x\tf\t1;", "x\tf\t1;\"more", "x\tf\t1|quit",
        "x\tf\t:call foo()", "x\tf\t!cmd;\"\tline:1", "x\tf\t/x/+1", "x\tf\t/x/|q;\"\tline:2",
        "x\tf\t//", "x\tf\t??", "x\tf\t/x?", "x\tf\t?x\\?", "x\tf\t/^x$", "x\tf\t/x\\",
        "x\tf\t/x/;\"\tline:", "x\tf\t/x/;\"\tline:0", "x\tf\t1;\"\tline:2",
        "x\tf\t/x/;\"\tline:2x", "x\tf\t1;\"\tkind:", "x\tf\t1;\"\tf\tkind:v",
        "x\tf\t1\ny\tf\t2", "x\tf\t/a\rb/", "x\tf\t/a\\x00b/", "x\tf\t/a\\x1/",
        "\xff\tf\t1", "x\tf\t/\\xff/"
    };
    ec_tag t;
    char record[128];
    CHECK(!ec_tag_parse(NULL, &t));
    CHECK(!ec_tag_parse(record, NULL));
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        bool ok;
        snprintf(record, sizeof record, "%s", bad[i]);
        ok = ec_tag_parse(record, &t);
        if (ok) fprintf(stderr, "  unexpectedly accepted: %s\n", bad[i]);
        CHECK(!ok);
    }
}

/* SIZE_MAX as the expectation means no match. */
static void locate(const ec_doc *d, const char *input, size_t want) {
    char record[256];
    ec_tag t;
    size_t pos = SIZE_MAX;
    bool parsed, found;
    snprintf(record, sizeof record, "%s", input);
    parsed = ec_tag_parse(record, &t);
    CHECK(parsed);
    if (!parsed) return;
    found = ec_tag_locate(d, &t, &pos);
    if (pos != want || found != (want != SIZE_MAX))
        fprintf(stderr, "  %s: got %zu, want %zu\n", input, pos, want);
    CHECK(found == (want != SIZE_MAX));
    CHECK(pos == want);
}

static void test_locate(void) {
    static const char text[] = "前言\r\n  定义 定义\n中间\r  定义 定义\r\n末尾";
    const char *first = strstr(text, "定义");
    const char *last = strstr(strstr(text, "中间"), "定义");
    size_t a = (size_t)(first - text), b = (size_t)(last - text);
    size_t middle = (size_t)(strstr(text, "中间") - text);
    ec_doc d;
    ec_doc_init(&d);
    CHECK(ec_doc_set_text(&d, text, strlen(text)));
    /* Move the gap into the first name without changing the final text. */
    size_t split = (size_t)(strstr(text, "义") - text);
    CHECK(ec_doc_insert(&d, split, "!", 1));
    CHECK(ec_doc_delete(&d, split, 1));
    locate(&d, "定义\tf\t2", a);
    locate(&d, "定义\tf\t/^  定义 定义$/", a);
    locate(&d, "定义\tf\t?^  定义 定义$?", b);
    locate(&d, "定义\tf\t/定义/;\"\tf\tline:4", b);
    locate(&d, "定义\tf\t?定义?;\"\tline:2", a);
    locate(&d, "定义\tf\t?定义?;\"\tline:99", b);
    locate(&d, "定义\tf\t3", middle);
    locate(&d, "缺失\tf\t/间$/", middle);
    locate(&d, "缺失\tf\t/^末/", (size_t)(strstr(text, "末尾") - text));
    locate(&d, "定义\tf\t/^定义/", SIZE_MAX);
    locate(&d, "定义\tf\t/定$/", SIZE_MAX);
    locate(&d, "定义\tf\t/^  定义$/", SIZE_MAX);
    locate(&d, "定义\tf\t99", SIZE_MAX);
    locate(&d, "定义\tf\t/不存在/;\"\tline:99", SIZE_MAX);
    ec_doc_free(&d);
}

static void test_literals(void) {
    static const char text[] = "abc\n\n\ta.*[b]/c\\d$\r\n";
    size_t name = (size_t)(strstr(text, "a.*") - text);
    ec_doc d;
    ec_doc_init(&d);
    CHECK(ec_doc_set_text(&d, text, strlen(text)));
    locate(&d, "a\tf\t/^\\ta.*[b]\\/c\\\\d\\$$/", name);
    locate(&d, "a\tf\t/a.*/", name);
    locate(&d, "a\tf\t/^a.*c$/", SIZE_MAX);
    locate(&d, "z\tf\t/^$/", (size_t)(strstr(text, "\n\t") - text));
    locate(&d, "z\tf\t?^$?", strlen(text));
    ec_doc_free(&d);
}

int main(void) {
    ec_test_start();
    test_records();
    test_invalid();
    test_locate();
    test_literals();
    return TEST_RESULT("ec_tags");
}
