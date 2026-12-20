/* test_ec_print: the pages a document is printed on (docs/附录 B §11): rows
 * and pages, page breaks, word wrap, and the macros of a header and a footer. */
#include "test_util.h"

#include "core/ec_print.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ec_doc g_doc;

/* the document, with the system's line breaks out of the way of the tests */
static void open_doc(const char *text) {
    ec_doc_free(&g_doc);
    ec_doc_init(&g_doc);
    ec_doc_set_text(&g_doc, text, strlen(text));
    g_doc.eol = EC_EOL_LF;
}

/* the bytes of the row are `want` */
static bool row_text(const ec_print_pages *p, size_t i, const char *want) {
    char *got = ec_doc_slice(&g_doc, p->row[i].start, p->row[i].end);
    bool ok = got && strcmp(got, want) == 0;
    if (!ok) fprintf(stderr, "  row %lu is \"%s\", want \"%s\"\n", (unsigned long)i, got ? got : "(null)", want);
    free(got);
    return ok;
}

/* the row is where the tests say: on `page`, the row `y` on it, of the line `line` */
static bool row_at(const ec_print_pages *p, size_t i, int page, int y, size_t line, int col) {
    const ec_print_row *r = &p->row[i];
    if (r->page == page && r->y == y && r->line == line && r->col == col) return true;
    fprintf(stderr, "  row %lu: page %d row %d line %lu col %d, want page %d row %d line %lu col %d\n", (unsigned long)i,
            r->page, r->y, (unsigned long)r->line, r->col, page, y, (unsigned long)line, col);
    return false;
}

static void test_pages(void) {
    static const char text[] = "one\ntwo\nthree\nfour\n";
    ec_print_opts opts = { 80, 2, 4, 0, false };
    ec_print_pages p;
    CHECK(ec_print_layout(&g_doc, &opts, &p));        /* an empty document: one page, one empty row */
    CHECK(p.n == 1 && p.count == 1 && row_at(&p, 0, 0, 0, 0, 0) && p.row[0].start == 0 && p.row[0].end == 0);
    ec_print_free(&p);
    CHECK(p.row == NULL && p.n == 0 && p.count == 0);

    open_doc(text);
    CHECK(ec_print_layout(&g_doc, &opts, &p));        /* two rows on a page: the empty line after the last break is not printed */
    CHECK(p.n == 4 && p.count == 2);
    CHECK(row_at(&p, 0, 0, 0, 0, 0) && row_text(&p, 0, "one"));
    CHECK(row_at(&p, 1, 0, 1, 1, 0) && row_text(&p, 1, "two"));
    CHECK(row_at(&p, 2, 1, 0, 2, 0) && row_text(&p, 2, "three"));
    CHECK(row_at(&p, 3, 1, 1, 3, 0) && row_text(&p, 3, "four"));
    CHECK(p.opts.cols == 80 && p.opts.rows == 2 && p.opts.tab == 4 && p.opts.number == 0 && !p.opts.wrap);
    ec_print_free(&p);

    opts = (ec_print_opts){ 0, -3, 1000, 6, false };  /* within the limits: a column, a row, tabs of 64, and room for the numbers */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.opts.cols == 1 && p.opts.rows == 1 && p.opts.tab == 64 && p.opts.number == 6 && p.count == 4);
    for (size_t i = 0; i < p.n; i++) CHECK(row_at(&p, i, (int)i, 0, i, 6));   /* a row on each page: cut at the edge, not wrapped */
    CHECK(row_text(&p, 1, "two"));
    ec_print_free(&p);

    open_doc("a\n\nb");                                /* an empty line is a row */
    opts = (ec_print_opts){ 80, 10, 4, 0, false };
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 3 && p.count == 1 && row_at(&p, 1, 0, 1, 1, 0) && p.row[1].start == p.row[1].end);
    ec_print_free(&p);

    open_doc("a");                                     /* without a line break at the end */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 1 && p.count == 1 && row_text(&p, 0, "a"));
    ec_print_free(&p);
    open_doc("a\r\nb\r\n");                            /* PC line breaks */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 2 && p.count == 1 && row_text(&p, 0, "a") && row_text(&p, 1, "b"));
    ec_print_free(&p);
}

static void test_breaks(void) {
    ec_print_opts opts = { 80, 10, 4, 0, false };
    ec_print_pages p;
    open_doc("one\n\ftwo\nthree");                     /* a page break that begins a line: the next page begins there, and takes no row */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 3 && p.count == 2);
    CHECK(row_at(&p, 0, 0, 0, 0, 0) && row_text(&p, 0, "one"));
    CHECK(row_at(&p, 1, 1, 0, 1, 0) && row_text(&p, 1, "two"));
    CHECK(row_at(&p, 2, 1, 1, 2, 0) && row_text(&p, 2, "three"));
    ec_print_free(&p);

    open_doc("one\ftwo\nthree");                       /* in the middle of a line: what is before it stays, the rest begins a page */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 3 && p.count == 2);
    CHECK(row_at(&p, 0, 0, 0, 0, 0) && row_text(&p, 0, "one"));
    CHECK(row_at(&p, 1, 1, 0, 0, 0) && row_text(&p, 1, "two"));
    CHECK(row_at(&p, 2, 1, 1, 1, 0) && row_text(&p, 2, "three"));
    ec_print_free(&p);

    open_doc("one\n\f\nthree");                        /* a line of its own */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 2 && p.count == 2 && row_text(&p, 0, "one") && row_at(&p, 1, 1, 0, 2, 0) && row_text(&p, 1, "three"));
    ec_print_free(&p);

    open_doc("one\n\f\n\f\nfour");                     /* two in a row: an empty page between */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 2 && p.count == 3 && row_text(&p, 0, "one") && row_at(&p, 1, 2, 0, 3, 0) && row_text(&p, 1, "four"));
    ec_print_free(&p);

    open_doc("one\n\f");                               /* the last thing in the document */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 1 && p.count == 2 && row_text(&p, 0, "one"));
    ec_print_free(&p);

    opts.rows = 2;                                     /* a page break where the page is full anyway: one new page, not two */
    open_doc("a\nb\n\f\nc\nd\ne");
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 5 && p.count == 3);
    CHECK(row_at(&p, 1, 0, 1, 1, 0) && row_at(&p, 2, 1, 0, 3, 0) && row_at(&p, 3, 1, 1, 4, 0) && row_at(&p, 4, 2, 0, 5, 0));
    ec_print_free(&p);
}

static void test_wrap(void) {
    static const char text[] = "ab cd ef gh";
    static const char both[] = "one\f" "ab cd ef gh";
    const char *wide = "\xe4\xb8\xad\xe6\x96\x87\xe4\xb8\xad\xe6\x96\x87\xe4\xb8\xad";   /* 中文中文中: two cells each */
    ec_print_opts opts = { 6, 1, 4, 3, true };
    ec_print_pages p;
    size_t cd = strstr(text, "cd") - text, ef = strstr(text, "ef") - text, gh = strstr(text, "gh") - text;
    open_doc(text);
    CHECK(ec_print_layout(&g_doc, &opts, &p));         /* "ab cd " fills a row of 6 cells: the blank before the break stays on the row before it; a row to a page */
    CHECK(p.n == 2 && p.count == 2);
    CHECK(p.row[0].start == 0 && p.row[0].end == ef && row_at(&p, 0, 0, 0, 0, 3) && row_text(&p, 0, "ab cd "));
    CHECK(p.row[1].start == ef && p.row[1].end == strlen(text) && row_at(&p, 1, 1, 0, 0, 3) && row_text(&p, 1, "ef gh"));
    ec_print_free(&p);

    opts.cols = 4;                                     /* "ef gh" is 6 cells: "ef " does not take g's word along, and goes back to its last blank */
    opts.rows = 2;
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 4 && p.count == 2);
    CHECK(p.row[0].start == 0 && p.row[0].end == cd && row_text(&p, 0, "ab ") && row_text(&p, 1, "cd ") && row_text(&p, 2, "ef ") && row_text(&p, 3, "gh"));
    CHECK(p.row[1].start == cd && p.row[1].end == ef && p.row[2].start == ef && p.row[2].end == gh && p.row[3].start == gh && p.row[3].end == strlen(text));
    CHECK(row_at(&p, 0, 0, 0, 0, 3) && row_at(&p, 2, 1, 0, 0, 3) && row_at(&p, 3, 1, 1, 0, 3));
    ec_print_free(&p);

    opts.cols = 2;                                     /* a word to a row, the blanks between them dropped */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 4 && p.count == 2);
    CHECK(row_text(&p, 0, "ab") && row_text(&p, 1, "cd") && row_text(&p, 2, "ef") && row_text(&p, 3, "gh"));
    CHECK(p.row[0].end == cd - strlen(" ") && p.row[1].start == cd && p.row[2].start == ef && p.row[3].start == gh);
    CHECK(row_at(&p, 2, 1, 0, 0, 3) && row_at(&p, 3, 1, 1, 0, 3));
    ec_print_free(&p);

    opts.cols = 5;
    open_doc("ab cdefghijkl mn");                      /* a word longer than a row is cut where the row ends; the blank after it is not carried over */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 4);
    CHECK(row_text(&p, 0, "ab ") && row_text(&p, 1, "cdefg") && row_text(&p, 2, "hijkl") && row_text(&p, 3, "mn"));
    ec_print_free(&p);

    opts.cols = 8;
    open_doc("ab\tcd\tef");                            /* tabs stop at every 4 cells: "ab  cd  " fills the row, then "ef" */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 2 && row_text(&p, 0, "ab\tcd\t") && row_text(&p, 1, "ef"));
    ec_print_free(&p);

    opts.cols = 4;
    open_doc(wide);
    CHECK(ec_print_layout(&g_doc, &opts, &p));         /* a wide character never is cut in two */
    CHECK(p.n == 3 && row_text(&p, 0, "\xe4\xb8\xad\xe6\x96\x87") && row_text(&p, 1, "\xe4\xb8\xad\xe6\x96\x87") && row_text(&p, 2, "\xe4\xb8\xad"));
    CHECK(p.row[0].start == 0 && p.row[0].end == (size_t)(strstr(wide, "\xe6\x96\x87\xe4\xb8\xad") - wide + strlen("\xe6\x96\x87")));   /* after the second character */
    CHECK(p.row[1].start == p.row[0].end && p.row[1].end == p.row[1].start + (size_t)(strstr(wide, "\xe6\x96\x87\xe4\xb8\xad") - wide + strlen("\xe6\x96\x87")));
    CHECK(p.row[2].end == strlen(wide));
    ec_print_free(&p);

    open_doc(both);                                    /* a page break, then a line that wraps: the rows of the line are the first of the new page */
    opts = (ec_print_opts){ 4, 10, 4, 0, true };
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 5 && p.count == 2 && row_text(&p, 0, "one"));
    CHECK(row_at(&p, 1, 1, 0, 0, 0) && row_at(&p, 2, 1, 1, 0, 0) && row_at(&p, 3, 1, 2, 0, 0) && row_at(&p, 4, 1, 3, 0, 0));
    CHECK(p.row[1].start == (size_t)(strstr(both, "ab") - both) && p.row[4].start == (size_t)(strstr(both, "gh") - both) && p.row[4].end == strlen(both));
    ec_print_free(&p);

    open_doc("");                                      /* nothing: one empty row */
    CHECK(ec_print_layout(&g_doc, &opts, &p));
    CHECK(p.n == 1 && p.count == 1 && p.row[0].start == 0 && p.row[0].end == 0);
    ec_print_free(&p);
}

static void ec__head(const char *text, const ec_print_head *head, const char *left, const char *middle, const char *right) {
    ec_print_text out;
    ec_print_header(text, head, &out);
    if (strcmp(out.part[0], left) != 0 || strcmp(out.part[1], middle) != 0 || strcmp(out.part[2], right) != 0) {
        ec_test_failures++;
        fprintf(stderr, "%s:%d: \"%s\" gives \"%s\" | \"%s\" | \"%s\", want \"%s\" | \"%s\" | \"%s\"\n", __FILE__, __LINE__, text,
                out.part[0], out.part[1], out.part[2], left, middle, right);
    }
}

static void test_header(void) {
    ec_print_head head = { "file.txt", "C:\\docs\\file.txt", "2026-12-14", "9:30", "2026-12-13 18:02", 2, 5 };
    ec_print_head bare = { NULL, NULL, NULL, NULL, NULL, 1, 1 };
    ec__head("", &head, "", "", "");
    ec__head("Page &p of &P", &head, "", "Page 2 of 5", "");                 /* in the middle unless said */
    ec__head("&L&f&R&p/&P", &head, "file.txt", "", "2/5");
    ec__head("&L&F", &head, "C:\\docs\\file.txt", "", "");
    ec__head("&d &t, written &s", &head, "", "2026-12-14 9:30, written 2026-12-13 18:02", "");
    ec__head("&Lleft&Cmiddle&Rright", &head, "left", "middle", "right");
    ec__head("&Lone&Rtwo&L&Cthree&Rfour", &head, "one", "three", "twofour");   /* each says where what follows goes */
    ec__head("a&&b & &x &", &head, "", "a&b & &x &", "");                    /* not macros: as written */
    ec__head("&f &p", &bare, "", " 1", "");                                   /* nothing to put in for a file: nothing is */
    ec__head("caf\xc3\xa9 &f", &head, "", "caf\xc3\xa9 file.txt", "");
    ec__head("&q&p&P", &head, "", "&q25", "");

    {
        static const char *const chars[] = { "a", "\xc3\xa9", "\xe4\xb8\xad" };   /* of 1, 2 and 3 bytes */
        char long_text[EC_PRINT_PART_MAX * 2], *out;
        ec_print_text parts;
        for (size_t c = 0; c < sizeof chars / sizeof chars[0]; c++) {
            size_t len = strlen(chars[c]), want = (size_t)(EC_PRINT_PART_MAX - 1) / len * len;   /* as many whole characters as fit */
            for (size_t i = 0; i < sizeof long_text - 1; i++) long_text[i] = chars[c][i % len];
            long_text[sizeof long_text - 1] = 0;
            ec_print_header(long_text, &head, &parts);
            out = parts.part[1];
            if (strlen(out) != want || !ec_utf8_valid(out, strlen(out)) || memcmp(out, long_text, want) != 0) {
                ec_test_failures++;
                fprintf(stderr, "%s:%d: a part of %lu characters of %lu bytes: %lu bytes, want %lu\n", __FILE__, __LINE__, (unsigned long)c + 1,
                        (unsigned long)len, (unsigned long)strlen(out), (unsigned long)want);
            }
        }
    }
}

int main(void) {
    ec_test_start();
    ec_doc_init(&g_doc);
    test_pages();
    test_breaks();
    test_wrap();
    test_header();
    ec_doc_free(&g_doc);
    return TEST_RESULT("test_ec_print");
}
