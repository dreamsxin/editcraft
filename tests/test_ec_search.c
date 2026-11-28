/* test_ec_search: what Find looks for, and where it is found. The regular
 * expression engine is not part of the core, so a stand-in stands in for it
 * here: the pattern %1 matches "G1" and reports the digit as its tagged
 * expression, and a pattern that begins with ! is not valid. The real engine
 * is registered by the app and tried by the self-test. */
#include "test_util.h"

#include "core/ec_search.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ec_doc g_doc;
static ec_view g_v;
static char g_clip[1024];

static char *dupstr(const char *s) {
    char *p = (char *)malloc(strlen(s) + 1);
    if (p) strcpy(p, s);
    return p;
}
static char *clip_get(void *user) { (void)user; return g_clip[0] ? dupstr(g_clip) : NULL; }
static void clip_set(void *user, const char *text, size_t len) {
    (void)user;
    if (len > sizeof g_clip - 1) len = sizeof g_clip - 1;
    memcpy(g_clip, text, len);
    g_clip[len] = 0;
}

static void open_doc(const char *text) {
    ec_doc_free(&g_doc);
    ec_doc_init(&g_doc);
    ec_doc_set_text(&g_doc, text, strlen(text));
    g_doc.eol = EC_EOL_LF;
    ec_view_init(&g_v, &g_doc);
    g_v.clip.user = NULL;
    g_v.clip.get = clip_get;
    g_v.clip.set = clip_set;
}

static bool is_text(const char *want) {
    char *t = ec_doc_slice(&g_doc, 0, g_doc.len);
    bool ok = t && strcmp(t, want) == 0;
    if (!ok) fprintf(stderr, "  text differs: got \"%s\", want \"%s\"\n", t ? t : "(null)", want);
    free(t);
    return ok;
}

static void at(size_t pos) { ec_view_select(&g_v, pos, pos); }

static bool sel_is(size_t a, size_t b) {
    size_t x, y;
    ec_view_sel(&g_v, &x, &y);
    if (!(x == a && y == b && g_v.caret == b)) fprintf(stderr, "  selection is %lu..%lu (caret %lu), want %lu..%lu\n", (unsigned long)x, (unsigned long)y, (unsigned long)g_v.caret, (unsigned long)a, (unsigned long)b);
    return x == a && y == b && g_v.caret == b;
}

/* where `sub` is in `text` */
static size_t where(const char *text, const char *sub) {
    const char *p = strstr(text, sub);
    return p ? (size_t)(p - text) : (size_t)-1;
}

static bool stub_regex(const char *pattern, size_t plen, bool case_sensitive, const char *text, size_t len, size_t from,
                       size_t *pos, size_t *n, size_t *gs, size_t *ge, size_t groups, const char **error) {
    char want[2];
    (void)case_sensitive;
    if (error) *error = NULL;
    if (plen == 0 || pattern[0] == '!') {
        if (error) *error = "not a pattern";
        return false;
    }
    if (plen != 2 || pattern[0] != '%' || pattern[1] < '0' || pattern[1] > '9') {
        if (error) *error = "not a pattern the stand-in knows";
        return false;
    }
    want[0] = 'G';
    want[1] = pattern[1];
    for (size_t g = 0; g < groups; g++) {
        if (gs) gs[g] = 0;
        if (ge) ge[g] = (size_t)-1;
    }
    for (size_t i = from; i + 2 <= len; i++) {
        if (text[i] == want[0] && text[i + 1] == want[1]) {
            *pos = i;
            *n = 2;
            if (gs && groups > 0) {
                gs[0] = i + 1;
                ge[0] = i + 2;
            }
            return true;
        }
    }
    return false;
}

static void test_plain(void) {
    static const char t[] = "cat bat cat";
    static const char w[] = "the cat, catalog catch";
    static const char z[] = "ab\0cd";
    ec_matcher m;
    size_t pos = 99, n = 99;
    CHECK(ec_matcher_init(&m, "cat", 3, true, false, false) && m.ok && !m.regex);
    CHECK(ec_search_text(&m, t, 11, 0, &pos, &n, NULL, NULL, 0) && pos == 0 && n == 3);
    CHECK(ec_search_text(&m, t, 11, 1, &pos, &n, NULL, NULL, 0) && pos == where(t, " cat") + 1);
    CHECK(!ec_search_text(&m, t, 11, 9, &pos, &n, NULL, NULL, 0));
    CHECK(!ec_search_text(&m, t, 11, 12, &pos, &n, NULL, NULL, 0));                 /* from past the end */
    /* the case */
    CHECK(ec_matcher_init(&m, "CAT", 3, false, false, false) && ec_search_text(&m, t, 11, 0, &pos, &n, NULL, NULL, 0) && pos == 0);
    CHECK(ec_matcher_init(&m, "CAT", 3, true, false, false) && !ec_search_text(&m, t, 11, 0, &pos, &n, NULL, NULL, 0));
    /* a whole word: the one in catalog and the one in catch are parts of words */
    CHECK(ec_matcher_init(&m, "cat", 3, true, true, false) && ec_search_text(&m, w, 22, 0, &pos, &n, NULL, NULL, 0) && pos == where(w, "cat,"));
    CHECK(!ec_search_text(&m, w, 22, pos + 1, &pos, &n, NULL, NULL, 0));
    /* what ends before a place */
    CHECK(ec_matcher_init(&m, "cat", 3, true, false, false));
    CHECK(ec_search_text_back(&m, t, 11, 11, &pos, &n) && pos == where(t, " cat") + 1);
    CHECK(ec_search_text_back(&m, t, 11, 8, &pos, &n) && pos == 0);                 /* the second one ends at 11: past the limit */
    CHECK(!ec_search_text_back(&m, t, 11, 2, &pos, &n));
    /* nothing to look for; a NUL in the text is a character */
    CHECK(!ec_matcher_init(&m, "", 0, true, false, false) && !m.ok && m.error[0]);
    CHECK(ec_matcher_init(&m, "cd", 2, true, false, false) && ec_search_text(&m, z, 5, 0, &pos, &n, NULL, NULL, 0) && pos == 3);
}

static void test_document(void) {
    static const char text[] = "one cat\ntwo dog\nthree cat\ncat four\n";
    ec_matcher m;
    size_t pos = 99, n = 99;
    open_doc(text);
    CHECK(ec_matcher_init(&m, "cat", 3, false, false, false));
    /* forward: each one after the other, to the end */
    CHECK(ec_doc_find(&g_doc, &m, 0, true, &pos, &n) && pos == where(text, "cat\n") && n == 3);
    CHECK(ec_doc_find(&g_doc, &m, pos + n, true, &pos, &n) && pos == where(text, "three cat") + 6);
    CHECK(ec_doc_find(&g_doc, &m, pos + n, true, &pos, &n) && pos == where(text, "\ncat four") + 1);
    CHECK(!ec_doc_find(&g_doc, &m, pos + n, true, &pos, &n));
    CHECK(!ec_doc_find(&g_doc, &m, 1000, true, &pos, &n));
    /* from the middle of a line: only what comes after the caret on that line, then the other lines */
    CHECK(ec_doc_find(&g_doc, &m, where(text, "one cat") + 5, true, &pos, &n) && pos == where(text, "three cat") + 6);
    /* backward: what ends before the caret */
    CHECK(ec_doc_find(&g_doc, &m, g_doc.len, false, &pos, &n) && pos == where(text, "\ncat four") + 1);
    CHECK(ec_doc_find(&g_doc, &m, pos, false, &pos, &n) && pos == where(text, "three cat") + 6);
    CHECK(ec_doc_find(&g_doc, &m, where(text, "three cat") + 9, false, &pos, &n) && pos == where(text, "three cat") + 6);   /* the one the caret is at the end of */
    CHECK(ec_doc_find(&g_doc, &m, where(text, "three cat") + 8, false, &pos, &n) && pos == where(text, "cat\n"));
    CHECK(!ec_doc_find(&g_doc, &m, 2, false, &pos, &n));
    /* counted, and marked: a marker on every line with one */
    CHECK(ec_doc_count_matches(&g_doc, &m) == 3);
    CHECK(ec_doc_mark_lines(&g_doc, &m) == 3);
    CHECK(ec_doc_marker_has(&g_doc, 0) && !ec_doc_marker_has(&g_doc, 1) && ec_doc_marker_has(&g_doc, 2) && ec_doc_marker_has(&g_doc, 3));
    /* nothing is found across a line break */
    CHECK(ec_matcher_init(&m, "dog\nthree", 9, false, false, false) && !ec_doc_find(&g_doc, &m, 0, true, &pos, &n));
}

static void test_regex(void) {
    static const char text[] = "x G1 y G2 z\nG1\n";
    ec_matcher m;
    size_t pos = 99, n = 99, gs[EC_SEARCH_GROUPS], ge[EC_SEARCH_GROUPS], rn;
    char *r;
    const char *line = text;
    size_t len = where(text, "\nG1\n");
    CHECK(ec_search_has_regex());
    open_doc(text);
    /* what the engine refuses */
    CHECK(!ec_matcher_init(&m, "!bad", 4, true, false, true) && !m.ok && m.regex && strstr(m.error, "not a pattern") != NULL);
    /* found like anything else */
    CHECK(ec_matcher_init(&m, "%1", 2, true, false, true) && m.ok && m.regex);
    CHECK(ec_doc_find(&g_doc, &m, 0, true, &pos, &n) && pos == where(text, "G1") && n == 2);
    CHECK(ec_doc_find(&g_doc, &m, pos + n, true, &pos, &n) && pos == where(text, "\nG1\n") + 1);
    CHECK(!ec_doc_find(&g_doc, &m, pos + n, true, &pos, &n));
    CHECK(ec_doc_count_matches(&g_doc, &m) == 2);
    /* the tagged expression comes back with the match */
    CHECK(ec_search_text(&m, line, len, 0, &pos, &n, gs, ge, EC_SEARCH_GROUPS) && gs[0] == where(text, "G1") + 1 && ge[0] == where(text, "G1") + 2);
    CHECK(ge[1] == (size_t)-1);
    /* and goes into the replacement: \0 the whole match, \1 and $1 the tagged expression */
    r = ec_search_replacement(&m, line, len, pos, n, "<\\0|\\1|$1>", strlen("<\\0|\\1|$1>"), &rn);
    CHECK(r != NULL && strcmp(r, "<G1|1|1>") == 0 && rn == strlen("<G1|1|1>"));
    free(r);
    /* in a plain search the escapes are \t \n and \\, and a digit is a digit */
    CHECK(ec_matcher_init(&m, "G1", 2, true, false, false));
    r = ec_search_replacement(&m, line, len, pos, n, "a\\tb\\nc\\\\d\\1$2\\", strlen("a\\tb\\nc\\\\d\\1$2\\"), &rn);
    CHECK(r != NULL && strcmp(r, "a\tb\nc\\d\\1$2\\") == 0 && rn == strlen("a\tb\nc\\d\\1$2\\"));
    free(r);
    /* without an engine a regular expression is looked for as plain text */
    ec_search_set_regex(NULL);
    CHECK(!ec_search_has_regex());
    CHECK(ec_matcher_init(&m, "%1", 2, true, false, true) && m.ok && !m.regex);
    CHECK(!ec_search_text(&m, line, len, 0, &pos, &n, NULL, NULL, 0));
    r = ec_search_replacement(&m, line, len, 0, 1, "\\1", 2, &rn);
    CHECK(r != NULL && strcmp(r, "\\1") == 0);                                     /* no tagged expressions in a plain search */
    free(r);
    ec_search_set_regex(stub_regex);
}

static void test_replace_all(void) {
    static const char text[] = "cat cat\ndog cat\n catalog\n";
    static const char once[] = "CAT CAT\ndog CAT\n catalog\n";
    static const char longer[] = "[\tcat]\nby [\tcat]\nby\ndog [\tcat]\nby\n catalog\n";   /* what was typed goes in; the dog line is lines 3 and 4 */
    static const char four[] = "cat cat cat cat";
    static const char two[] = "cat XX XX cat";
    static const char rest[] = "X XX XX X";
    size_t pos = 0, n = 0;
    ec_matcher m;
    open_doc(text);
    CHECK(ec_matcher_init(&m, "cat", 3, false, true, false));                        /* a whole word: the one in catalog is left alone */
    CHECK(ec_doc_marker_toggle(&g_doc, 2));                                          /* the catalog line */
    at(where(text, "dog"));
    CHECK(ec_view_replace_all(&g_v, &m, "CAT", 3, false) == 3 && is_text(once));
    CHECK(g_v.caret == where(once, "dog") && !ec_view_has_sel(&g_v));                /* the caret kept its place */
    CHECK(ec_doc_can_undo(&g_doc));
    CHECK(ec_view_undo(&g_v) && is_text(text) && g_v.caret == where(text, "dog"));   /* one step */
    CHECK(!ec_doc_can_undo(&g_doc));
    CHECK(ec_view_redo(&g_v) && is_text(once));
    /* longer, with a tab and a line break in the replacement: the caret and the marker move with the text */
    CHECK(ec_view_replace_all(&g_v, &m, "[\\tcat]\\nby", strlen("[\\tcat]\\nby"), false) == 3);
    CHECK(is_text(longer) && g_v.caret == where(longer, "dog"));
    CHECK(ec_doc_marker_has(&g_doc, 5) && !ec_doc_marker_has(&g_doc, 2));             /* the catalog line is the sixth now */
    CHECK(ec_view_undo(&g_v) && is_text(once) && ec_doc_marker_has(&g_doc, 2));
    /* within the selection only */
    open_doc(four);
    ec_view_select(&g_v, where(four, " cat cat ") + 1, where(four, " cat cat ") + 9);
    CHECK(ec_view_replace_all(&g_v, &m, "XX", 2, true) == 2 && is_text(two));
    CHECK(sel_is(where(two, "XX"), where(two, "XX cat") + 5));                        /* the selection covers what it covered */
    /* without the flag for the selection, the whole document: the first and the last */
    CHECK(ec_view_replace_all(&g_v, &m, "X", 1, false) == 2 && is_text(rest));
    /* nothing to find, a read only document */
    CHECK(ec_matcher_init(&m, "zebra", 5, true, false, false) && ec_view_replace_all(&g_v, &m, "X", 1, false) == 0);
    g_doc.read_only = true;
    CHECK(ec_view_replace_all(&g_v, &m, "cat", 3, false) == 0 && is_text(rest));
    g_doc.read_only = false;
    /* a line longer than the buffer the search keeps on the stack, with a match at each end of it: the text is whole, wherever it was kept */
    {
        static char big[6000];
        ec_matcher part;
        char *got;
        memset(big, 'x', sizeof big - 1);
        memcpy(big, "cat", 3);
        memcpy(big + 5990, "cat", 3);
        big[5999] = '\0';
        open_doc(big);
        CHECK(ec_matcher_init(&part, "cat", 3, false, false, false));
        CHECK(ec_view_replace_all(&g_v, &part, "CAT", 3, false) == 2);
        got = ec_doc_slice(&g_doc, 0, g_doc.len);
        CHECK(got != NULL && strlen(got) == 5999 && strncmp(got, "CATxxx", 6) == 0 && strcmp(got + 5990, "CATxxxxxx") == 0);
        free(got);
    }
    /* line breaks of two bytes: the text of a line is what is before them */
    ec_doc_set_text(&g_doc, "ab\r\nab\r\n", 8);
    ec_view_init(&g_v, &g_doc);
    CHECK(ec_matcher_init(&m, "ab", 2, true, true, false));
    CHECK(ec_doc_find(&g_doc, &m, 0, true, &pos, &n) && pos == 0);
    CHECK(ec_doc_find(&g_doc, &m, 2, true, &pos, &n) && pos == 4 && !ec_doc_find(&g_doc, &m, 6, true, &pos, &n));
    at(0);
    CHECK(ec_view_replace_all(&g_v, &m, "X", 1, false) == 2 && is_text("X\r\nX\r\n"));
}

static void test_replace(void) {
    static const char text[] = "ab ab ab\n";
    ec_matcher m;
    open_doc(text);
    CHECK(ec_matcher_init(&m, "ab", 2, true, false, false));
    at(0);
    CHECK(ec_view_replace(&g_v, &m, "X", 1, true) == 0 && sel_is(0, 2) && is_text(text));       /* nothing selected yet: the first one is, and nothing is replaced */
    CHECK(ec_view_replace(&g_v, &m, "X", 1, true) == 1 && is_text("X ab ab\n") && sel_is(where("X ab ab", "ab"), where("X ab ab", "ab") + 2));
    CHECK(ec_view_replace(&g_v, &m, "X", 1, true) == 1 && is_text("X X ab\n") && sel_is(where("X X ab", "ab"), where("X X ab", "ab") + 2));
    CHECK(ec_view_replace(&g_v, &m, "X", 1, true) == 1 && is_text("X X X\n") && !ec_view_has_sel(&g_v));   /* the last one: nothing is left to select */
    CHECK(ec_view_replace(&g_v, &m, "X", 1, true) == -1);                            /* nothing left to find */
    /* from the end, the top is searched again when wrapping is allowed */
    CHECK(ec_matcher_init(&m, "X", 1, true, false, false));
    at(g_doc.len);
    CHECK(ec_view_replace(&g_v, &m, "y", 1, false) == -1);                           /* no wrap: nothing after the caret */
    CHECK(ec_view_replace(&g_v, &m, "y", 1, true) == 0 && sel_is(0, 1));             /* wrapped: the first one is selected */
    /* a replacement that is longer, and holds a line break: the next match is looked for after it */
    CHECK(ec_view_replace(&g_v, &m, "y\\nz", 4, true) == 1 && is_text("y\nz X X\n") && sel_is(where("y\nz X X", "X X"), where("y\nz X X", "X X") + 1));
    /* each Replace is one step */
    CHECK(ec_view_undo(&g_v) && is_text("X X X\n") && ec_view_undo(&g_v) && is_text("X X ab\n"));
    CHECK(ec_matcher_init(&m, "ab", 2, true, false, false));
    /* what is selected is not a match: it is left alone, and the next match is selected */
    open_doc("ab cd ab\n");
    ec_view_select(&g_v, where("ab cd ab", "cd"), where("ab cd ab", "cd") + 2);
    CHECK(ec_view_replace(&g_v, &m, "X", 1, true) == 0 && is_text("ab cd ab\n") && sel_is(where("ab cd ab\n", " ab\n") + 1, where("ab cd ab\n", " ab\n") + 3));
    g_doc.read_only = true;
    CHECK(ec_view_replace(&g_v, &m, "X", 1, true) == -1);
}

int main(void) {
    ec_test_start();
    ec_search_set_regex(stub_regex);
    test_plain();
    test_document();
    test_regex();
    test_replace_all();
    test_replace();
    ec_doc_free(&g_doc);
    return TEST_RESULT("ec_search");
}
