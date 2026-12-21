#include "test_util.h"
#include "app/large_diff.h"

#include <stdlib.h>
#include <time.h>

static int run(ec_large_diff *job, const ec_doc *a, const ec_doc *b, bool ignore_eol) {
    uint64_t seq_a = a->edit_seq, seq_b = b->edit_seq;
    ec_large_start(job, a, b, ignore_eol);
    int steps = 0;
    while (!job->done && steps < 4096) {
        float prev = job->progress;
        CHECK(prev >= 0 && prev < 1);
        ec_large_step(job, a, b);
        CHECK(job->error || job->progress >= prev);
        steps++;
    }
    CHECK(job->done && !job->error && job->progress == 1);
    CHECK(a->edit_seq == seq_a && b->edit_seq == seq_b);
    const ec_diff_data *d = &job->data;
    CHECK(d->stats.hunks == d->count && (!d->count || (d->hunks && d->stats.approximate)));
    CHECK(d->lines[0] == d->stats.old_lines && d->lines[1] == d->stats.new_lines);
    CHECK(d->lines[0] - d->stats.removed == d->lines[1] - d->stats.added);
    for (int i = 0; i < 2; i++) CHECK(!d->text[i] && !d->map[i] && !d->source[i]);
    return steps;
}

static void expect(const ec_large_diff *job, int i, int p, int removed, int q, int added) {
    CHECK(job->data.count > i);
    if (job->data.count <= i) return;
    const cui_diff_hunk *h = &job->data.hunks[i];
    CHECK(h->old_start == p && h->old_count == removed);
    CHECK(h->new_start == q && h->new_count == added);
}

static void texts(ec_large_diff *job, const char *left, const char *right, bool ignore_eol) {
    ec_doc a, b;
    ec_doc_init(&a);
    ec_doc_init(&b);
    CHECK(ec_doc_set_text(&a, left, strlen(left)));
    CHECK(ec_doc_set_text(&b, right, strlen(right)));
    run(job, &a, &b, ignore_eol);
    ec_doc_free(&a);
    ec_doc_free(&b);
}

static void check_examples(void) {
    ec_large_diff job = {0};
    texts(&job, "", "", false);
    CHECK(!job.data.count && !job.data.lines[0] && !job.data.lines[1]);
    ec_large_free(&job);
    texts(&job, "", "\n\nend", true);
    expect(&job, 0, 0, 0, 0, 3);
    ec_large_free(&job);
    texts(&job, "\r\n\r\n", "", false);
    expect(&job, 0, 0, 2, 0, 0);
    ec_large_free(&job);

    const char *left = "甲\rB\r\n末", *right = "甲\nB\n末\n";
    texts(&job, left, right, false);
    CHECK(job.data.bare_cr && job.data.count == 1 && job.data.lines[0] == 3);
    expect(&job, 0, 1, 2, 1, 2);
    ec_large_free(&job);
    texts(&job, left, right, true);
    CHECK(job.data.bare_cr && !job.data.count && job.data.lines[1] == 3);
    ec_large_free(&job);
    texts(&job, "x", "x\n", false);
    expect(&job, 0, 0, 1, 0, 1);
    ec_large_free(&job);

    texts(&job, "top\na\nb\nc\nd\ne\nf\nz\n", "top\nx\ny\na\nb\nf\nz\n", false);
    CHECK(job.data.count == 2 && job.data.stats.added == 2 && job.data.stats.removed == 3);
    expect(&job, 0, 1, 0, 1, 2);
    expect(&job, 1, 3, 3, 5, 0);
    ec_large_free(&job);

    /* FNV-1a 32 gives 0x1ccc33bd for both equal-length payloads. */
    texts(&job, "05f6d4ca133d\nkeep", "beb51cf0c2f3\nkeep", false);
    expect(&job, 0, 0, 1, 0, 1);
    ec_large_free(&job);
}

/* Reconstruct all unchanged spans independently. Repeated lines make
 * several alignments valid, but every omitted pair must compare equal. */
static void check_coverage(void) {
    for (int trial = 0; trial < 100; trial++) {
        char a[201], b[201];
        int m = (int)ec_test_range(101), n = (int)ec_test_range(101);
        for (int i = 0; i < m; i++) { a[i * 2] = (char)('a' + ec_test_range(5)); a[i * 2 + 1] = '\n'; }
        for (int i = 0; i < n; i++) { b[i * 2] = (char)('a' + ec_test_range(5)); b[i * 2 + 1] = '\n'; }
        a[m * 2] = b[n * 2] = 0;
        ec_large_diff job = {0};
        texts(&job, a, b, false);
        const ec_diff_data *d = &job.data;
        CHECK(d->lines[0] == m && d->lines[1] == n);
        int p = 0, q = 0, added = 0, removed = 0;
        for (int i = 0; i <= d->count; i++) {
            cui_diff_hunk h = i < d->count ? d->hunks[i] : (cui_diff_hunk){m, 0, n, 0};
            int gap = h.old_start - p;
            bool valid = gap >= 0 && gap == h.new_start - q && h.old_count >= 0 && h.new_count >= 0 &&
                         h.old_start + h.old_count <= m && h.new_start + h.new_count <= n;
            CHECK(valid);
            if (!valid) break;
            if (i < d->count) CHECK((!i || gap) && (h.old_count || h.new_count));
            CHECK(!memcmp(a + p * 2, b + q * 2, (size_t)gap * 2));
            p = h.old_start + h.old_count;
            q = h.new_start + h.new_count;
            added += h.new_count;
            removed += h.old_count;
        }
        CHECK(d->stats.added == added && d->stats.removed == removed);
        ec_large_free(&job);
    }
}

static void check_long(void) {
    ec_doc a, b;
    ec_doc_init(&a);
    ec_doc_init(&b);
    ec_large_diff job = {0};
    size_t n = EC_LARGE_BYTES;
    char *s = malloc(n + 1);
    CHECK(s);
    if (!s) goto cleanup;
    memset(s, 'x', n + 1);
    CHECK(ec_doc_set_text(&a, s, n));
    CHECK(ec_doc_set_text(&b, s, n));
    /* Identical contents, different gap positions in the same long line. */
    CHECK(ec_doc_replace(&a, n / 3, 1, "x", 1));
    CHECK(ec_doc_replace(&b, n / 5, 1, "x", 1));
    ec_large_start(&job, &a, &b, false);
    ec_large_step(&job, &a, &b);
    CHECK(!job.done && job.progress > 0 && job.progress < 0.1f);
    ec_large_free(&job);
    CHECK(!job.done && !job.error && !job.data.hunks && !job.state && !job.progress);
    ec_large_free(&job);
    CHECK(run(&job, &a, &b, false) >= EC_LARGE_BYTES / (256 * 1024));
    CHECK(!job.data.count && job.data.lines[0] == 1);
    ec_large_free(&job);
    s[n - 1] = 'y';
    CHECK(ec_doc_set_text(&b, s, n));
    CHECK(run(&job, &a, &b, true) >= EC_LARGE_BYTES / (256 * 1024));
    expect(&job, 0, 0, 1, 0, 1);
    ec_large_free(&job);
    CHECK(ec_doc_set_text(&b, s, n + 1));
    ec_large_start(&job, &a, &b, true);
    CHECK(job.done && job.error && !job.data.hunks);
cleanup:
    ec_large_free(&job);
    free(s);
    ec_doc_free(&a);
    ec_doc_free(&b);
}

static void check_many(void) {
    ec_doc a, b;
    ec_doc_init(&a);
    ec_doc_init(&b);
    ec_large_diff job = {0};
    size_t n = EC_LARGE_LINES;
    char *s = malloc(n + 1);
    CHECK(s);
    if (!s) goto cleanup;
    memset(s, '\n', n + 1);
    CHECK(ec_doc_set_text(&a, s, n));
    CHECK(run(&job, &a, &b, false) > 1);
    CHECK(job.data.count == 1 && job.data.stats.removed == EC_LARGE_LINES);
    expect(&job, 0, 0, EC_LARGE_LINES, 0, 0);
    ec_large_free(&job);
    CHECK(ec_doc_set_text(&a, s, n + 1));
    ec_large_start(&job, &a, &b, false);
    CHECK(job.done && job.error && !job.data.count);
    ec_large_free(&job);

    /* Late NUL invalidates even a previously emitted one-sided hunk. */
    ec_doc_clear(&a);
    s[n - 1] = 0;
    CHECK(ec_doc_set_text(&b, s, n));
    ec_large_start(&job, &a, &b, true);
    ec_large_step(&job, &a, &b);
    CHECK(!job.done && job.data.count == 1);
    for (int i = 0; i < 1024 && !job.done; i++) ec_large_step(&job, &a, &b);
    CHECK(job.done && job.error && strstr(job.error, "NUL") && !job.data.count && !job.data.hunks);
cleanup:
    ec_large_free(&job);
    free(s);
    ec_doc_free(&a);
    ec_doc_free(&b);
}

/* Fixed-width numbered rows. Only the first byte of selected rows differs.
 * Generate one input buffer at a time, outside the timed comparison. */
static bool make_pair(ec_doc *a, ec_doc *b, int rows, int width, int stride) {
    size_t n = (size_t)rows * (size_t)width;
    char *s = malloc(n);
    if (!s) return false;
    memset(s, 'x', n);
    if (rows > 1) {
        for (int i = 0; i < rows; i++) {
            char *p = s + i * width;
            int value = i;
            for (int j = 6; j > 0; j--) {
                p[j] = (char)('0' + value % 10);
                value /= 10;
            }
            p[width - 1] = '\n';
        }
    }
    bool ok = ec_doc_set_text(a, s, n);
    if (rows == 1) s[n - 1] = 'y';
    else for (int i = 0; i < rows; i += stride) s[i * width] = 'y';
    ok = ok && ec_doc_set_text(b, s, n);
    free(s);
    return ok;
}

static void workload(const char *name, int rows, int width, int stride, bool report) {
    ec_doc a, b;
    ec_doc_init(&a);
    ec_doc_init(&b);
    ec_large_diff job = {0};
    bool ok = make_pair(&a, &b, rows, width, stride);
    CHECK(ok);
    if (ok) {
        clock_t start = clock();
        int steps = run(&job, &a, &b, false);
        clock_t end = clock();
        const cui_diff_stats *stats = &job.data.stats;
        int count = (rows + stride - 1) / stride;
        CHECK(stats->old_lines == rows && stats->new_lines == rows);
        CHECK(stats->hunks == count && stats->removed == count && stats->added == count);
        CHECK(steps > 1);
        for (int i = 0; i < job.data.count; i++) expect(&job, i, i * stride, 1, i * stride, 1);
        if (report) {
            CHECK(start != (clock_t)-1 && end != (clock_t)-1 && end >= start);
            printf("case=%s old_bytes=%zu new_bytes=%zu old_lines=%d new_lines=%d ms=%.3f steps=%d "
                   "hunks=%d added=%d removed=%d approximate=%d\n", name, a.len, b.len, stats->old_lines,
                   stats->new_lines, 1000.0 * ((double)end - (double)start) / CLOCKS_PER_SEC, steps,
                   stats->hunks, stats->added, stats->removed, (int)stats->approximate);
        }
    }
    ec_large_free(&job);
    ec_doc_free(&a);
    ec_doc_free(&b);
}

int main(int argc, char **argv) {
    ec_test_start();
    if (argc == 1) {
        check_examples();
        check_coverage();
        check_long();
        check_many();
        workload("dense", EC_LARGE_LINES, 8, 2, false);
    } else if (argc == 3 && !strcmp(argv[1], "--bench")) {
        if (!strcmp(argv[2], "large")) workload("large", 200000, 80, 10000, true);
        else if (!strcmp(argv[2], "long")) workload("long", 1, EC_LARGE_BYTES, 1, true);
        else if (!strcmp(argv[2], "dense")) workload("dense", EC_LARGE_LINES, 8, 2, true);
        else return 2;
    } else {
        fprintf(stderr, "Usage: test_large_diff [--bench large|long|dense]\n");
        return 2;
    }
    return TEST_RESULT("large_diff");
}
