/* Tests for the document model: the gap buffer, the line index, UTF-8
 * movement, undo and files. The heart is a randomised comparison against a
 * plain string: whatever is done to the document is done to the model, and
 * the two must agree after every single operation. */
#include "test_util.h"
#include "core/ec_doc.h"

#include <stdlib.h>
#include <string.h>

static char *text_of(const ec_doc *d) { return ec_doc_slice(d, 0, d->len); }

/* every line starts after a line break, the starts are in order, and no
 * line break inside a line was missed */
static bool index_ok(const ec_doc *d) {
    size_t n = ec_doc_line_count(d), i, p;
    if (n == 0 || ec_doc_line_start(d, 0) != 0) return false;
    for (i = 1; i < n; i++) {
        size_t s = ec_doc_line_start(d, i);
        char c;
        if (s <= ec_doc_line_start(d, i - 1) || s > d->len) return false;
        c = ec_doc_char(d, s - 1);
        if (c != '\n' && c != '\r') return false;
    }
    for (i = 0; i + 1 < n; i++) {
        size_t a = ec_doc_line_start(d, i), b = ec_doc_line_start(d, i + 1);
        for (p = a; p + 1 < b; p++) {
            char c = ec_doc_char(d, p);
            if (c == '\n' || (c == '\r' && ec_doc_char(d, p + 1) != '\n')) return false;
        }
    }
    for (p = ec_doc_line_start(d, n - 1); p < d->len; p++) {
        char c = ec_doc_char(d, p);
        if (c == '\n' || c == '\r') return false;
    }
    return true;
}

static bool same_as(const ec_doc *d, const char *model, size_t mlen) {
    char *t = text_of(d);
    bool ok = t && d->len == mlen && (mlen == 0 || memcmp(t, model, mlen) == 0);
    if (!ok) fprintf(stderr, "  text differs: got \"%.60s\", want \"%.60s\"\n", t ? t : "(null)", model);
    free(t);
    return ok && index_ok(d);
}

/* the same, one character at a time: the text is read through the gap */
static bool same_chars(const ec_doc *d, const char *model, size_t mlen) {
    for (size_t i = 0; i < mlen; i++) if (ec_doc_char(d, i) != model[i]) return false;
    return true;
}

static void test_lines_and_eol(void) {
    ec_doc d;
    ec_doc_init(&d);
    CHECK(ec_doc_line_count(&d) == 1);
    CHECK(ec_doc_line_start(&d, 0) == 0 && d.len == 0);
    CHECK(same_as(&d, "", 0));

    CHECK(ec_doc_set_text(&d, "a\r\nb\nc\rd", 8));
    CHECK(ec_doc_line_count(&d) == 4);
    CHECK(ec_doc_line_start(&d, 1) == 3 && ec_doc_line_start(&d, 2) == 5 && ec_doc_line_start(&d, 3) == 7);
    CHECK(ec_doc_line_term(&d, 0) == 2 && ec_doc_line_term(&d, 1) == 1 && ec_doc_line_term(&d, 2) == 1 && ec_doc_line_term(&d, 3) == 0);
    CHECK(ec_doc_detect_eol(&d) == EC_EOL_CRLF);
    CHECK(ec_doc_line_of(&d, 0) == 0 && ec_doc_line_of(&d, 2) == 0 && ec_doc_line_of(&d, 3) == 1 && ec_doc_line_of(&d, 8) == 3);

    CHECK(ec_doc_set_text(&d, "\n\n", 2));
    CHECK(ec_doc_line_count(&d) == 3);
    CHECK(ec_doc_detect_eol(&d) == EC_EOL_LF);
    CHECK(ec_doc_set_text(&d, "abc", 3) && ec_doc_detect_eol(&d) == (ec_eol)-1);
    ec_doc_free(&d);
}

static void test_index_after_edits(void) {
    ec_doc d;
    ec_doc_init(&d);
    /* every single edit that changed the index while the code was written */
    CHECK(ec_doc_set_text(&d, "ab\ncd\nef", 8));
    CHECK(ec_doc_delete(&d, 2, 1) && same_as(&d, "abcd\nef", 7) && ec_doc_line_count(&d) == 2 && ec_doc_line_start(&d, 1) == 5);
    CHECK(ec_doc_set_text(&d, "ab\ncd", 5));
    CHECK(ec_doc_insert(&d, 3, "X", 1) && same_as(&d, "ab\nXcd", 6) && ec_doc_line_count(&d) == 2 && ec_doc_line_start(&d, 1) == 3);
    CHECK(ec_doc_set_text(&d, "ab\ncd", 5));
    CHECK(ec_doc_insert(&d, 3, "x\ny", 3) && same_as(&d, "ab\nx\nycd", 8) && ec_doc_line_count(&d) == 3);
    CHECK(ec_doc_line_start(&d, 1) == 3 && ec_doc_line_start(&d, 2) == 5);
    CHECK(ec_doc_set_text(&d, "ab\ncd", 5));
    CHECK(ec_doc_insert(&d, 3, "x\n", 2) && same_as(&d, "ab\nx\ncd", 7) && ec_doc_line_count(&d) == 3);
    CHECK(ec_doc_line_start(&d, 1) == 3 && ec_doc_line_start(&d, 2) == 5);
    CHECK(ec_doc_set_text(&d, "ab\ncd", 5));
    CHECK(ec_doc_insert(&d, 0, "\n", 1) && same_as(&d, "\nab\ncd", 6) && ec_doc_line_count(&d) == 3);
    CHECK(ec_doc_set_text(&d, "ab\ncd", 5));
    CHECK(ec_doc_replace(&d, 1, 4, "x\ny\nz", 5) && same_as(&d, "ax\ny\nz", 6) && ec_doc_line_count(&d) == 3);
    CHECK(ec_doc_line_start(&d, 1) == 3 && ec_doc_line_start(&d, 2) == 5);
    CHECK(ec_doc_set_text(&d, "ab\ncd", 5));
    CHECK(ec_doc_insert(&d, 4, "x\ny", 3) && same_as(&d, "ab\ncx\nyd", 8) && ec_doc_line_count(&d) == 3 && ec_doc_line_start(&d, 2) == 6);
    CHECK(ec_doc_set_text(&d, "a\n", 2));
    CHECK(ec_doc_delete(&d, 0, 1) && same_as(&d, "\n", 1) && ec_doc_line_count(&d) == 2);
    CHECK(ec_doc_set_text(&d, "ab\ncd\nef", 8));
    CHECK(ec_doc_delete(&d, 2, 4) && same_as(&d, "abef", 4) && ec_doc_line_count(&d) == 1);
    CHECK(ec_doc_delete(&d, 4, 3) && same_as(&d, "abef", 4));      /* past the end: clamped */
    CHECK(!ec_doc_insert(&d, 99, "z", 1) && same_as(&d, "abef", 4));   /* past the end: refused, nothing changes */

    /* edits that touch a CR LF pair: the random test below found these */
    CHECK(ec_doc_set_text(&d, "a\r\nb", 4) && ec_doc_line_count(&d) == 2);
    CHECK(ec_doc_insert(&d, 2, "x", 1) && same_as(&d, "a\rx\nb", 5) && ec_doc_line_count(&d) == 3);
    CHECK(ec_doc_line_start(&d, 1) == 2 && ec_doc_line_start(&d, 2) == 4);   /* a: a, x, b */
    CHECK(ec_doc_delete(&d, 2, 1) && same_as(&d, "a\r\nb", 4) && ec_doc_line_count(&d) == 2 && ec_doc_line_start(&d, 1) == 3);
    CHECK(ec_doc_insert(&d, 2, "x\ny", 3) && same_as(&d, "a\rx\ny\nb", 7) && ec_doc_line_count(&d) == 4);
    CHECK(ec_doc_line_start(&d, 1) == 2 && ec_doc_line_start(&d, 2) == 4 && ec_doc_line_start(&d, 3) == 6);
    CHECK(ec_doc_set_text(&d, "a\r\nb", 4));
    CHECK(ec_doc_delete(&d, 2, 1) && same_as(&d, "a\rb", 3) && ec_doc_line_count(&d) == 2 && ec_doc_line_start(&d, 1) == 2);
    CHECK(ec_doc_insert(&d, 2, "\n", 1) && same_as(&d, "a\r\nb", 4) && ec_doc_line_count(&d) == 2 && ec_doc_line_start(&d, 1) == 3);
    CHECK(ec_doc_set_text(&d, "a\r\nb", 4));
    CHECK(ec_doc_insert(&d, 2, "\n", 1) && same_as(&d, "a\r\n\nb", 5) && ec_doc_line_count(&d) == 3);
    CHECK(ec_doc_line_start(&d, 1) == 3 && ec_doc_line_start(&d, 2) == 4);
    CHECK(ec_doc_delete(&d, 1, 3) && same_as(&d, "ab", 2) && ec_doc_line_count(&d) == 1);
    CHECK(ec_doc_set_text(&d, "a\r\nb", 4));
    CHECK(ec_doc_delete(&d, 1, 1) && same_as(&d, "a\nb", 3) && ec_doc_line_count(&d) == 2 && ec_doc_line_start(&d, 1) == 2);
    ec_doc_free(&d);
}

static void test_random(void) {
    static const char *pieces[] = { "a", "bc", "\n", "\r\n", "\r", "x\ny", "hello\r\nworld", "\n\n", "\xc3\xa9", "\xe6\x97\xa5", "\t", " ", "\r\n\r\n" };
    static char model[70000];
    size_t mlen = 0;
    ec_doc d;
    ec_doc_init(&d);
    int before = ec_test_failures;
    ec_test_seed = 20261124u;
    for (int iter = 0; iter < 40000; iter++) {
        if (ec_test_failures != before) break;
        if (ec_test_range(5) != 0 || mlen == 0) {        /* four inserts for every delete, so the text keeps growing */
            const char *p = pieces[ec_test_range((unsigned int)(sizeof pieces / sizeof *pieces))];
            size_t pl = strlen(p), pos = ec_test_range((unsigned int)mlen + 1);
            if (mlen + pl >= sizeof model) continue;
            CHECK(ec_doc_insert(&d, pos, p, pl));
            memmove(model + pos + pl, model + pos, mlen - pos);
            memcpy(model + pos, p, pl);
            mlen += pl;
        } else {
            size_t pos = ec_test_range((unsigned int)mlen), n = ec_test_range(17);   /* at most 16 bytes */
            if (n > mlen - pos) n = mlen - pos;
            CHECK(ec_doc_delete(&d, pos, n));
            memmove(model + pos, model + pos + n, mlen - pos - n);
            mlen -= n;
        }
        CHECK(same_as(&d, model, mlen));
        if (iter % 100 == 0) CHECK(same_chars(&d, model, mlen));   /* read one character at a time, across the gap */
    }
    CHECK(ec_test_failures == before);   /* every one of the 40000 operations agreed with the model */
    CHECK(mlen > 20000);      /* far past the first 4 KB: the gap moved and the buffer was reallocated again and again */
    ec_doc_free(&d);
}

static void test_utf8(void) {
    ec_doc d;
    ec_doc_init(&d);
    const char *s = "a\xc3\xa9\xe6\x97\xa5\n";   /* a é 日 newline: 1, 2, 3 and 1 bytes */
    CHECK(ec_doc_set_text(&d, s, 7));
    CHECK(ec_doc_next(&d, 0) == 1 && ec_doc_next(&d, 1) == 3 && ec_doc_next(&d, 3) == 6 && ec_doc_next(&d, 6) == 7 && ec_doc_next(&d, 7) == 7);
    CHECK(ec_doc_prev(&d, 7) == 6 && ec_doc_prev(&d, 6) == 3 && ec_doc_prev(&d, 3) == 1 && ec_doc_prev(&d, 1) == 0 && ec_doc_prev(&d, 0) == 0);
    uint32_t cp = 0;
    CHECK(ec_doc_decode(&d, 3, &cp) == 3 && cp == 0x65E5);
    CHECK(ec_doc_decode(&d, 1, &cp) == 2 && cp == 0xE9);
    /* a CR LF pair is one step */
    CHECK(ec_doc_set_text(&d, "a\r\nb", 4) && ec_doc_next(&d, 0) == 1 && ec_doc_next(&d, 1) == 3 && ec_doc_prev(&d, 4) == 3 && ec_doc_prev(&d, 3) == 1);
    CHECK(ec_doc_set_text(&d, "a\rb", 3) && ec_doc_next(&d, 1) == 2 && ec_doc_prev(&d, 3) == 2);
    CHECK(ec_utf8_valid("abc \xc3\xa9 \xe6\x97\xa5 \xf0\x9f\x98\x80", 15));
    CHECK(!ec_utf8_valid("\xc3", 1));            /* cut short */
    CHECK(!ec_utf8_valid("\xc0\x80", 2));        /* overlong */
    CHECK(!ec_utf8_valid("\xed\xa0\x80", 3));    /* surrogate */
    CHECK(!ec_utf8_valid("\x80", 1));            /* a stray continuation byte */
    char u[4];
    CHECK(ec_utf8_encode(u, 0x1F600) == 4 && memcmp(u, "\xf0\x9f\x98\x80", 4) == 0);
    CHECK(ec_utf8_encode(u, 0xD800) == 3 && memcmp(u, "\xef\xbf\xbd", 3) == 0);   /* a surrogate is not a character */
    unsigned char encoded[8];
    CHECK(ec_io_encode_character(EC_ENC_UTF8_BOM, 0x1F600, encoded, sizeof encoded) == sizeof "\xF0\x9F\x98\x80" - 1);
    CHECK(memcmp(encoded, "\xF0\x9F\x98\x80", sizeof "\xF0\x9F\x98\x80" - 1) == 0);
    CHECK(ec_io_encode_character(EC_ENC_UTF16LE, 0x1F600, encoded, sizeof encoded) == sizeof "\x3D\xD8\x00\xDE" - 1);
    CHECK(memcmp(encoded, "\x3D\xD8\x00\xDE", sizeof "\x3D\xD8\x00\xDE" - 1) == 0);
    CHECK(ec_io_encode_character(EC_ENC_UTF16BE, 0x65E5, encoded, sizeof encoded) == sizeof "\x65\xE5" - 1);
    CHECK(memcmp(encoded, "\x65\xE5", sizeof "\x65\xE5" - 1) == 0);
    CHECK(ec_io_encode_character(EC_ENC_UTF16BE, 0x65E5, encoded, 1) == 0);
    ec_doc_free(&d);
}

static void test_gap_access(void) {
    ec_doc d;
    const char *p;
    char buf[16];
    ec_doc_init(&d);
    CHECK(ec_doc_set_text(&d, "hello world", 11));
    CHECK(ec_doc_insert(&d, 5, "X", 1) && same_as(&d, "helloX world", 12));
    CHECK(d.gap_pos == 6);
    CHECK(!ec_doc_view(&d, 3, 8, &p));                 /* the gap is inside */
    CHECK(ec_doc_view(&d, 0, 6, &p) && memcmp(p, "helloX", 6) == 0);
    CHECK(ec_doc_view(&d, 6, 12, &p) && memcmp(p, " world", 6) == 0);
    CHECK(ec_doc_view(&d, 6, 6, &p));
    CHECK(ec_doc_copy(&d, 3, 8, buf, sizeof buf) == 5 && strcmp(buf, "loX w") == 0);
    CHECK(ec_doc_copy(&d, 3, 8, buf, 4) == 5 && strcmp(buf, "loX") == 0);   /* returns the full length, writes what fits */
    char *s = ec_doc_slice(&d, 2, 11);
    CHECK(s && strcmp(s, "lloX worl") == 0);
    free(s);
    CHECK(ec_doc_delete(&d, 5, 1) && same_as(&d, "hello world", 11));
    ec_doc_free(&d);
}

static void test_undo(void) {
    ec_doc d;
    ec_sel caret = {99, 99};
    ec_doc_init(&d);
    CHECK(!ec_doc_can_undo(&d) && !ec_doc_can_redo(&d));
    CHECK(!ec_doc_undo(&d, &caret) && !ec_doc_redo(&d, &caret));

    /* typed characters make one step */
    CHECK(ec_doc_insert(&d, 0, "a", 1) && ec_doc_insert(&d, 1, "bc", 2));
    CHECK(ec_doc_can_undo(&d) && !ec_doc_can_redo(&d));
    CHECK(ec_doc_undo(&d, &caret) && d.len == 0 && caret.caret == 0);
    CHECK(!ec_doc_can_undo(&d) && ec_doc_can_redo(&d));
    CHECK(ec_doc_redo(&d, &caret) && same_as(&d, "abc", 3) && caret.caret == 3);

    /* a new group is a step of its own */
    ec_doc_break_undo(&d);
    CHECK(ec_doc_insert(&d, 3, "def", 3));
    CHECK(ec_doc_undo(&d, &caret) && same_as(&d, "abc", 3) && caret.caret == 3);
    CHECK(ec_doc_undo(&d, &caret) && d.len == 0);
    CHECK(!ec_doc_can_undo(&d));
    CHECK(ec_doc_redo(&d, NULL) && ec_doc_redo(&d, NULL) && same_as(&d, "abcdef", 6));
    CHECK(!ec_doc_can_redo(&d));

    /* Backspace removes what the step typed: still one step */
    CHECK(ec_doc_delete(&d, 5, 1) && ec_doc_delete(&d, 4, 1) && same_as(&d, "abcd", 4));
    CHECK(ec_doc_undo(&d, &caret) && same_as(&d, "abcdef", 6) && caret.caret == 6);
    CHECK(ec_doc_redo(&d, &caret) && same_as(&d, "abcd", 4) && caret.caret == 4);

    /* the Delete key removes more in one place: still one step */
    CHECK(ec_doc_delete(&d, 2, 2) && same_as(&d, "ab", 2));
    CHECK(ec_doc_undo(&d, &caret) && same_as(&d, "abcd", 4) && caret.caret == 4);

    /* an edit after an undo throws away what could have been redone */
    CHECK(ec_doc_undo(&d, &caret) && same_as(&d, "abcdef", 6));
    CHECK(ec_doc_undo(&d, NULL) && same_as(&d, "abc", 3) && ec_doc_can_redo(&d));
    CHECK(ec_doc_undo(&d, NULL) && d.len == 0 && ec_doc_can_redo(&d));
    ec_doc_break_undo(&d);
    CHECK(ec_doc_insert(&d, 0, "z", 1) && !ec_doc_can_redo(&d));
    CHECK(ec_doc_undo(&d, NULL) && d.len == 0 && ec_doc_can_redo(&d));   /* the z itself can be redone */

    /* replacing is one step, and the caret lands after the inserted text */
    ec_doc_break_undo(&d);
    CHECK(ec_doc_insert(&d, 0, "one two", 7));
    ec_doc_break_undo(&d);
    CHECK(ec_doc_replace(&d, 0, 3, "ONE", 3) && same_as(&d, "ONE two", 7));
    CHECK(ec_doc_undo(&d, &caret) && same_as(&d, "one two", 7) && caret.caret == 3);

    /* undo brings back the selection a step began with, redo the one it ended with */
    CHECK(ec_doc_set_text(&d, "one two three", 13) && !ec_doc_can_undo(&d));
    ec_doc_set_selection(&d, 4, 7);                 /* "two" selected, caret at its end */
    ec_doc_break_undo(&d);
    CHECK(ec_doc_replace(&d, 4, 3, "TO", 2) && same_as(&d, "one TO three", 12));
    ec_doc_set_selection(&d, 8, 5);                 /* afterwards: something selected the other way round */
    ec_doc_break_undo(&d);                          /* the next step begins, so the last one is over */
    CHECK(ec_doc_undo(&d, &caret) && same_as(&d, "one two three", 13) && caret.anchor == 4 && caret.caret == 7);
    CHECK(ec_doc_redo(&d, &caret) && same_as(&d, "one TO three", 12) && caret.anchor == 8 && caret.caret == 5);
    CHECK(ec_doc_undo(&d, &caret) && caret.anchor == 4 && caret.caret == 7);

    /* read only refuses edits, and leaves the history alone */
    d.read_only = true;
    CHECK(!ec_doc_insert(&d, 0, "x", 1) && !ec_doc_delete(&d, 0, 1) && !ec_doc_replace(&d, 0, 1, "x", 1));
    CHECK(same_as(&d, "one two three", 13) && ec_doc_can_redo(&d));
    d.read_only = false;

    /* clearing drops the history */
    ec_doc_clear(&d);
    CHECK(d.len == 0 && !ec_doc_can_undo(&d) && !ec_doc_can_redo(&d));
    CHECK(ec_doc_line_count(&d) == 1);
    ec_doc_free(&d);
}

static void test_attributes(void) {
    ec_doc d;
    ec_doc_init(&d);
    CHECK(ec_doc_set_path(&d, "C:\\work\\notes\\readme.txt"));
    CHECK(d.path && strcmp(d.path, "C:\\work\\notes\\readme.txt") == 0);
    CHECK(d.name && strcmp(d.name, "readme.txt") == 0 && d.untitled_no == 0);
    CHECK(ec_doc_set_path(&d, "/home/me/a/b/c.cpp") && d.name && strcmp(d.name, "c.cpp") == 0);
    CHECK(ec_doc_set_path(&d, NULL) && d.path == NULL && d.name == NULL);
    CHECK(strcmp(ec_eol_name(EC_EOL_CRLF), "PC") == 0 && strcmp(ec_eol_name(EC_EOL_LF), "UNIX") == 0 && strcmp(ec_eol_name(EC_EOL_CR), "Mac") == 0);
    CHECK(ec_eol_len(EC_EOL_CRLF) == 2 && ec_eol_len(EC_EOL_LF) == 1 && strcmp(ec_eol_bytes(EC_EOL_CR), "\r") == 0);
    int tl = 9;
    CHECK(ec_eol_at("a\r\nb", 4, 1, &tl) == EC_EOL_CRLF && tl == 2);
    CHECK(ec_eol_at("a\nb", 4, 1, &tl) == EC_EOL_LF && tl == 1);
    CHECK(ec_eol_at("ab", 2, 1, &tl) == (ec_eol)-1 && tl == 0);
    ec_doc_free(&d);
}

/* ---- files ---- */

static char g_path[1024];

static void put(const char *bytes, size_t n) {
    FILE *f = fopen(g_path, "wb");
    CHECK(f != NULL);
    if (f) { CHECK(fwrite(bytes, 1, n, f) == n); fclose(f); }
}

static char *read_back(size_t *n) {
    FILE *f = fopen(g_path, "rb");
    static char buf[4096];
    *n = 0;
    if (!f) return NULL;
    *n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    return buf;
}

/* a Latin-1 codec stands in for the system code page */
static bool latin1_to_utf8(const char *src, size_t len, char **out, size_t *out_len) {
    char *o = (char *)malloc(len * 2 + 1);
    size_t n = 0;
    if (!o) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c < 0x80) o[n++] = (char)c;
        else { o[n++] = (char)(0xC0 | (c >> 6)); o[n++] = (char)(0x80 | (c & 0x3F)); }
    }
    o[n] = 0;
    *out = o;
    *out_len = n;
    return true;
}

static bool utf8_to_latin1(const char *src, size_t len, char **out, size_t *out_len) {
    char *o = (char *)malloc(len + 1);
    size_t i = 0, n = 0;
    if (!o) return false;
    while (i < len) {
        uint32_t cp = 0;
        i += (size_t)ec_utf8_decode(src, len, i, &cp);
        if (cp >= 0x100) { free(o); return false; }
        o[n++] = (char)cp;
    }
    o[n] = 0;
    *out = o;
    *out_len = n;
    return true;
}

static int mapped_reads, mapped_writes;

static FILE *mapped_open(const char *path, const char *mode) {
    if (strcmp(path, "virtual/文档.txt") != 0) return NULL;
    if (strcmp(mode, "rb") == 0) mapped_reads++;
    if (strcmp(mode, "wb") == 0) mapped_writes++;
    return fopen(g_path, mode);
}

static void test_file_opener(void) {
    const char *path = "virtual/文档.txt";
    const char *dir = getenv("TEMP");
    ec_doc d;
    char err[128];
    snprintf(g_path, sizeof g_path, "%s/ec_test_doc_opener.tmp", dir ? dir : ".");
    ec_doc_init(&d);
    ec_io_set_file_opener(mapped_open);
    CHECK(ec_doc_set_text(&d, "content", strlen("content")));
    CHECK(ec_doc_save(&d, path, err, sizeof err));
    CHECK(ec_doc_load(&d, path, err, sizeof err));
    CHECK(mapped_reads == 1 && mapped_writes == 1);
    CHECK(d.path && strcmp(d.path, path) == 0 && same_as(&d, "content", strlen("content")));
    ec_io_set_file_opener(NULL);
    ec_doc_free(&d);
    remove(g_path);
}

static void test_files(void) {
    ec_doc d;
    char err[256];
    size_t n;
    const char *dir = getenv("TEMP");
    snprintf(g_path, sizeof g_path, "%s/ec_test_doc.tmp", dir ? dir : ".");
    remove(g_path);                                           /* a run that ended badly may have left it */

    ec_doc_init(&d);
    CHECK(!ec_doc_load(&d, g_path, err, sizeof err));      /* not there yet */
    CHECK(err[0] != 0);

    /* Bound the file and decoded text separately, before changing the old document. */
    const char bounded[] = "a\r\nb\nc\r";
    ec_load_limits limits = { strlen(bounded), strlen(bounded), 3 };
    put(bounded, strlen(bounded));
    CHECK(ec_doc_load_limited(&d, g_path, EC_ENC_UTF8, &limits, err, sizeof err));
    CHECK(same_as(&d, bounded, strlen(bounded)) && ec_doc_line_count(&d) == limits.lines + 1);
    CHECK(ec_doc_insert(&d, 0, "!", 1));
    uint64_t sequence = d.edit_seq;
    limits.lines--;
    CHECK(!ec_doc_load_limited(&d, g_path, EC_ENC_UTF8, &limits, err, sizeof err) && strstr(err, "line limit"));
    limits.lines++;
    limits.file_bytes--;
    CHECK(!ec_doc_load_limited(&d, g_path, EC_ENC_UTF8, &limits, err, sizeof err) && strstr(err, "file exceeds"));
    const unsigned char expanded[] = {0xff, 0xfe, 0xe5, 0x65};
    put((const char *)expanded, sizeof expanded);
    limits = (ec_load_limits){sizeof expanded, strlen("日") - 1, 1};
    CHECK(!ec_doc_load_limited(&d, g_path, (ec_enc)-1, &limits, err, sizeof err) && strstr(err, "decoded"));
    CHECK(d.edit_seq == sequence && d.modified && ec_doc_can_undo(&d));
    limits.text_bytes++;
    CHECK(ec_doc_load_limited(&d, g_path, (ec_enc)-1, &limits, err, sizeof err) && same_as(&d, "日", strlen("日")));
    put("", 0);
    limits = (ec_load_limits){0};
    CHECK(ec_doc_load_limited(&d, g_path, EC_ENC_UTF8, &limits, err, sizeof err) && !d.len);

    /* UTF-8 without BOM, Unix line breaks: byte for byte the same going back */
    put("h\xc3\xa9llo\nw\xe6\x97\xa5rld\n", 15);
    err[0] = 0;
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && err[0] == 0);
    CHECK(d.len == 15 && d.enc == EC_ENC_UTF8 && d.eol == EC_EOL_LF && !d.modified);
    CHECK(d.name && strcmp(d.name, "ec_test_doc.tmp") == 0 && ec_doc_line_count(&d) == 3);
    CHECK(ec_doc_save(&d, g_path, err, sizeof err));
    CHECK(memcmp(read_back(&n), "h\xc3\xa9llo\nw\xe6\x97\xa5rld\n", 15) == 0 && n == 15 && !d.modified);

    /* a UTF-8 byte order mark is remembered */
    put("\xEF\xBB\xBF" "abc", 6);
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && d.enc == EC_ENC_UTF8_BOM && d.len == 3 && same_as(&d, "abc", 3));
    CHECK(ec_doc_save(&d, g_path, err, sizeof err));
    CHECK(memcmp(read_back(&n), "\xEF\xBB\xBF" "abc", 6) == 0 && n == 6);

    /* UTF-16, little and big endian, with a character outside the basic plane */
    const char *wide = "A\xc3\xa9\xe6\x97\xa5\xf0\x9f\x98\x80\n";
    static const unsigned char le[] = { 0xFF, 0xFE, 'A', 0, 0xE9, 0, 0xE5, 0x65, 0x3D, 0xD8, 0x00, 0xDE, '\n', 0 };
    static const unsigned char be[] = { 0xFE, 0xFF, 0, 'A', 0, 0xE9, 0x65, 0xE5, 0xD8, 0x3D, 0xDE, 0x00, 0, '\n' };
    put((const char *)le, sizeof le);
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && d.enc == EC_ENC_UTF16LE && same_as(&d, wide, strlen(wide)));
    CHECK(ec_doc_save(&d, g_path, err, sizeof err) && memcmp(read_back(&n), le, sizeof le) == 0 && n == sizeof le);
    put((const char *)be, sizeof be);
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && d.enc == EC_ENC_UTF16BE && same_as(&d, wide, strlen(wide)));
    CHECK(ec_doc_save(&d, g_path, err, sizeof err) && memcmp(read_back(&n), be, sizeof be) == 0);
    static const unsigned char lone[] = { 0xFF, 0xFE, 'a', 0, 0x00, 0xD8, 'b', 0 };   /* an unpaired surrogate */
    put((const char *)lone, sizeof lone);
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && same_as(&d, "a\xEF\xBF\xBD" "b", 5));
    /* characters that take more room in UTF-8 than in UTF-16 (two bytes there, three here) */
    static unsigned char cjk[2 + 2 * 100];
    char utf8[3 * 100 + 1];
    for (size_t i = 0; i < 100; i++) { cjk[2 + 2 * i] = 0xE5; cjk[3 + 2 * i] = 0x65; memcpy(utf8 + 3 * i, "\xe6\x97\xa5", 3); }
    cjk[0] = 0xFF;
    cjk[1] = 0xFE;
    put((const char *)cjk, sizeof cjk);
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && d.len == 300 && same_as(&d, utf8, 300));

    /* mixed line breaks survive a round trip, and the first one names the file */
    put("a\r\nb\nc\r", 7);
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && d.eol == EC_EOL_CRLF && ec_doc_line_count(&d) == 4);
    CHECK(ec_doc_insert(&d, 1, "\n", 1) && same_as(&d, "a\n\r\nb\nc\r", 8));   /* new lines take the document's kind */
    d.eol = EC_EOL_CRLF;
    CHECK(ec_doc_delete(&d, 1, 1));
    CHECK(ec_doc_save(&d, g_path, err, sizeof err) && memcmp(read_back(&n), "a\r\nb\nc\r", 7) == 0);

    /* a file in the system code page goes through the codec, both ways */
    put("caf\xe9", 4);
    CHECK(!ec_doc_load(&d, g_path, err, sizeof err));     /* no converter: refused, with a reason */
    CHECK(err[0] != 0);
    ec_io_set_system_codec(latin1_to_utf8, utf8_to_latin1);
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && d.enc == EC_ENC_SYSTEM && same_as(&d, "caf\xc3\xa9", 5));
    CHECK(ec_doc_save(&d, g_path, err, sizeof err) && memcmp(read_back(&n), "caf\xe9", 4) == 0 && n == 4);
    CHECK(ec_doc_insert(&d, 4, "\xe6\x97\xa5", 3));       /* not a Latin-1 character: cannot be saved in that code page */
    CHECK(!ec_doc_save(&d, g_path, err, sizeof err) && err[0] != 0 && d.modified);
    ec_io_set_system_codec(NULL, NULL);

    /* an empty file */
    put("", 0);
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && d.len == 0 && ec_doc_line_count(&d) == 1);
    remove(g_path);
    ec_doc_free(&d);
}

/* Reload As: the file read as the encoding named, whatever a byte order mark
 * or a guess would say; what cannot be read that way leaves the document as
 * it was. */
static void test_load_as(void) {
    ec_doc d;
    char err[256];
    size_t n;
    const char *dir = getenv("TEMP");
    const char *wide = "A\xc3\xa9\xe6\x97\xa5\xf0\x9f\x98\x80\n";
    static const unsigned char le[] = { 0xFF, 0xFE, 'A', 0, 0xE9, 0, 0xE5, 0x65, 0x3D, 0xD8, 0x00, 0xDE, '\n', 0 };
    static const unsigned char be[] = { 0, 'A', 0, 0xE9, 0x65, 0xE5, 0xD8, 0x3D, 0xDE, 0x00, 0, '\n' };   /* big endian, without a mark */
    snprintf(g_path, sizeof g_path, "%s/ec_test_doc.tmp", dir ? dir : ".");
    remove(g_path);
    ec_doc_init(&d);

    /* UTF-8, with or without the mark: what is named is what it is saved as */
    put("h\xc3\xa9llo", 6);
    CHECK(ec_doc_load_as(&d, g_path, EC_ENC_UTF8_BOM, err, sizeof err) && err[0] == 0 && d.enc == EC_ENC_UTF8_BOM && same_as(&d, "h\xc3\xa9llo", 6) && !d.modified);
    CHECK(ec_doc_save(&d, g_path, err, sizeof err) && memcmp(read_back(&n), "\xEF\xBB\xBF" "h\xc3\xa9llo", 9) == 0 && n == 9);
    CHECK(ec_doc_load_as(&d, g_path, EC_ENC_UTF8, err, sizeof err) && d.enc == EC_ENC_UTF8 && same_as(&d, "h\xc3\xa9llo", 6));
    CHECK(ec_doc_save(&d, g_path, err, sizeof err) && memcmp(read_back(&n), "h\xc3\xa9llo", 6) == 0 && n == 6);

    /* UTF-16 without a mark: nothing tells which it is, and it is not UTF-8 text */
    put((const char *)be, sizeof be);
    CHECK(!ec_doc_load(&d, g_path, err, sizeof err) && err[0] != 0);
    CHECK(ec_doc_load_as(&d, g_path, EC_ENC_UTF16BE, err, sizeof err) && err[0] == 0 && d.enc == EC_ENC_UTF16BE && same_as(&d, wide, strlen(wide)));
    CHECK(ec_doc_load_as(&d, g_path, EC_ENC_UTF16LE, err, sizeof err) && d.enc == EC_ENC_UTF16LE && !same_as(&d, wide, strlen(wide)));   /* named the other way: other text */
    CHECK(ec_doc_load_as(&d, g_path, EC_ENC_UTF16BE, err, sizeof err) && same_as(&d, wide, strlen(wide)));
    CHECK(ec_doc_save(&d, g_path, err, sizeof err) && memcmp(read_back(&n), "\xFE\xFF", 2) == 0 && n == sizeof be + 2);   /* saved with a mark */
    put((const char *)le, sizeof le);
    CHECK(ec_doc_load_as(&d, g_path, EC_ENC_UTF16LE, err, sizeof err) && d.enc == EC_ENC_UTF16LE && same_as(&d, wide, strlen(wide)));
    CHECK(ec_doc_save(&d, g_path, err, sizeof err) && memcmp(read_back(&n), le, sizeof le) == 0 && n == sizeof le);

    /* what cannot be read that way: refused, and the document is as it was */
    put("caf\xe9", 4);
    CHECK(ec_doc_set_text(&d, "kept", 4) && ec_doc_set_path(&d, "somewhere"));
    CHECK(!ec_doc_load_as(&d, g_path, EC_ENC_UTF8, err, sizeof err) && err[0] != 0);
    CHECK(same_as(&d, "kept", 4) && d.path && strcmp(d.path, "somewhere") == 0);
    ec_io_set_system_codec(latin1_to_utf8, utf8_to_latin1);
    CHECK(ec_doc_load_as(&d, g_path, EC_ENC_SYSTEM, err, sizeof err) && d.enc == EC_ENC_SYSTEM && same_as(&d, "caf\xc3\xa9", 5) && !d.modified);
    ec_io_set_system_codec(NULL, NULL);
    remove(g_path);
    CHECK(!ec_doc_load_as(&d, g_path, EC_ENC_UTF8, err, sizeof err) && err[0] != 0 && same_as(&d, "caf\xc3\xa9", 5));

    /* Save Copy As: the file gets the text in the document's encoding; the document keeps its path and its changes */
    put("one", 3);
    CHECK(ec_doc_load(&d, g_path, err, sizeof err) && d.enc == EC_ENC_UTF8 && ec_doc_set_path(&d, "somewhere/original.txt"));
    CHECK(ec_doc_insert(&d, 3, " two", 4) && d.modified);
    CHECK(ec_doc_save_copy(&d, "one two", 7, g_path, err, sizeof err) && err[0] == 0 && memcmp(read_back(&n), "one two", 7) == 0 && n == 7);
    CHECK(d.modified && d.path && strcmp(d.path, "somewhere/original.txt") == 0 && d.name && strcmp(d.name, "original.txt") == 0 && same_as(&d, "one two", 7));
    d.enc = EC_ENC_UTF16BE;
    CHECK(ec_doc_save_copy(&d, "one two", 7, g_path, err, sizeof err) && memcmp(read_back(&n), "\xFE\xFF" "\x00" "o", 4) == 0 && n == 16 && d.modified);
    CHECK(ec_doc_save_copy(&d, "other text", 10, g_path, err, sizeof err) && memcmp(read_back(&n), "\xFE\xFF" "\x00" "o", 4) == 0 && n == 22);   /* the text given, not the document's */
    d.enc = EC_ENC_SYSTEM;                             /* a character the code page cannot write, and no converter: refused */
    CHECK(!ec_doc_save_copy(&d, "caf\xc3\xa9", 5, g_path, err, sizeof err) && err[0] != 0 && d.modified && strcmp(d.path, "somewhere/original.txt") == 0);
    ec_doc_free(&d);
}

static void test_markers(void) {
    ec_doc d;
    size_t line;
    ec_doc_init(&d);
    CHECK(ec_doc_set_text(&d, "a\nb\nc\nd\ne", 9) && ec_doc_marker_count(&d) == 0);
    CHECK(!ec_doc_marker_has(&d, 1));
    CHECK(ec_doc_marker_toggle(&d, 1) && ec_doc_marker_has(&d, 1) && ec_doc_marker_count(&d) == 1);
    CHECK(!ec_doc_marker_toggle(&d, 1) && !ec_doc_marker_has(&d, 1));
    ec_doc_marker_set(&d, 1, true);
    ec_doc_marker_set(&d, 3, true);
    ec_doc_marker_set(&d, 4, true);
    CHECK(ec_doc_marker_count(&d) == 3);
    CHECK(ec_doc_marker_next(&d, 0, &line) && line == 1);
    CHECK(ec_doc_marker_next(&d, 1, &line) && line == 3);
    CHECK(ec_doc_marker_next(&d, 3, &line) && line == 4);
    CHECK(!ec_doc_marker_next(&d, 4, &line) && !ec_doc_marker_next(&d, 100, &line));
    CHECK(ec_doc_marker_prev(&d, 4, &line) && line == 3);
    CHECK(ec_doc_marker_prev(&d, 3, &line) && line == 1);
    CHECK(!ec_doc_marker_prev(&d, 1, &line) && !ec_doc_marker_prev(&d, 0, &line));
    {
        size_t out[5];
        CHECK(ec_doc_markers_get(&d, out, 5) == 3 && out[0] == 1 && out[1] == 3 && out[2] == 4);
    }
    /* markers follow their lines through edits: a line before them shifts them all */
    CHECK(ec_doc_insert(&d, 0, "x\n", 2));
    CHECK(ec_doc_marker_count(&d) == 3 && ec_doc_marker_has(&d, 2) && ec_doc_marker_has(&d, 4) && ec_doc_marker_has(&d, 5));
    CHECK(ec_doc_undo(&d, NULL));
    CHECK(ec_doc_marker_count(&d) == 3 && ec_doc_marker_has(&d, 1) && ec_doc_marker_has(&d, 3) && ec_doc_marker_has(&d, 4));
    /* the line a marker sits on is erased: its marker goes, the others follow
     * (deleting line "a" leaves "b","d","e" at lines 0, 2, 3) */
    CHECK(ec_doc_delete(&d, 0, 2) && ec_doc_marker_count(&d) == 3);
    CHECK(ec_doc_marker_has(&d, 0) && ec_doc_marker_has(&d, 2) && ec_doc_marker_has(&d, 3) && !ec_doc_marker_has(&d, 1));
    CHECK(ec_doc_undo(&d, NULL) && ec_doc_marker_count(&d) == 3 && ec_doc_marker_has(&d, 1));
    /* an edit inside a marked line keeps the marker on it */
    CHECK(ec_doc_insert(&d, 0, "A", 1) && ec_doc_marker_has(&d, 1) && ec_doc_marker_count(&d) == 3);
    CHECK(ec_doc_undo(&d, NULL));
    /* invert over five lines: 1, 3, 4 were marked, now 0, 2 are */
    ec_doc_markers_invert(&d, 5);
    CHECK(ec_doc_marker_count(&d) == 2 && ec_doc_marker_has(&d, 0) && ec_doc_marker_has(&d, 2));
    ec_doc_markers_clear(&d);
    CHECK(ec_doc_marker_count(&d) == 0);
    ec_doc_free(&d);
}

/* Folds (code folding) sit on lines as the markers do: they follow their lines
 * through edits and undo, and they are a set of their own. */
static void test_folds(void) {
    ec_doc d;
    size_t out[4];
    ec_doc_init(&d);
    CHECK(ec_doc_set_text(&d, "a\nb\nc\nd\ne", 9) && ec_doc_fold_count(&d) == 0);
    CHECK(!ec_doc_fold_has(&d, 1));
    CHECK(ec_doc_fold_toggle(&d, 1) && ec_doc_fold_has(&d, 1) && ec_doc_fold_count(&d) == 1);
    CHECK(!ec_doc_fold_toggle(&d, 1) && !ec_doc_fold_has(&d, 1));
    CHECK(ec_doc_fold_set(&d, 1, true) && ec_doc_fold_set(&d, 3, true) && ec_doc_fold_set(&d, 3, true));
    CHECK(ec_doc_fold_count(&d) == 2);               /* setting one that is set changes nothing */
    CHECK(ec_doc_folds_get(&d, out, 4) == 2 && out[0] == 1 && out[1] == 3);
    CHECK(ec_doc_folds_get(&d, out, 1) == 1 && out[0] == 1);
    ec_doc_marker_set(&d, 0, true);
    CHECK(ec_doc_fold_count(&d) == 2 && ec_doc_marker_count(&d) == 1 && !ec_doc_fold_has(&d, 0) && !ec_doc_marker_has(&d, 1));
    /* a line before them shifts them all */
    CHECK(ec_doc_insert(&d, 0, "x\n", 2));
    CHECK(ec_doc_fold_count(&d) == 2 && ec_doc_fold_has(&d, 2) && ec_doc_fold_has(&d, 4) && !ec_doc_fold_has(&d, 1));
    CHECK(ec_doc_undo(&d, NULL) && ec_doc_fold_count(&d) == 2 && ec_doc_fold_has(&d, 1) && ec_doc_fold_has(&d, 3));
    /* the line a fold sits on is erased: its fold goes with it onto the line
     * before (deleting line "a" leaves "b","d","e" at lines 0, 2, 3), the others follow */
    CHECK(ec_doc_delete(&d, 0, 2) && ec_doc_fold_count(&d) == 2);
    CHECK(ec_doc_fold_has(&d, 0) && ec_doc_fold_has(&d, 2) && !ec_doc_fold_has(&d, 1));
    CHECK(ec_doc_undo(&d, NULL) && ec_doc_fold_has(&d, 1) && ec_doc_fold_count(&d) == 2);
    /* an edit inside a folded line keeps the fold on it */
    CHECK(ec_doc_insert(&d, 0, "A", 1) && ec_doc_fold_has(&d, 1) && ec_doc_fold_count(&d) == 2);
    CHECK(ec_doc_fold_set(&d, 1, false) && !ec_doc_fold_has(&d, 1) && ec_doc_fold_count(&d) == 1 && ec_doc_fold_has(&d, 3));
    ec_doc_folds_clear(&d);
    CHECK(ec_doc_fold_count(&d) == 0 && !ec_doc_fold_has(&d, 3) && ec_doc_marker_count(&d) == 1);
    CHECK(ec_doc_fold_set(&d, 2, true) && ec_doc_fold_count(&d) == 1);
    CHECK(ec_doc_set_text(&d, "new", 3) && ec_doc_fold_count(&d) == 0);   /* new text: nothing of the old folds is left */
    ec_doc_free(&d);
}

/* Several edits made as one step: undone together, redone together, with the
 * selections the step began and ended with. */
static void test_compound_steps(void) {
    ec_doc d;
    ec_sel caret = {99, 99};
    ec_doc_init(&d);
    CHECK(ec_doc_set_text(&d, "one two three four", 18) && !ec_doc_can_undo(&d));
    ec_doc_set_selection(&d, 0, 0);
    ec_doc_break_undo(&d);
    /* what Replace All does: the lines are changed from the last one back, all in one step */
    ec_doc_begin_step(&d);
    CHECK(ec_doc_replace(&d, 14, 4, "FOUR", 4));
    CHECK(ec_doc_replace(&d, 8, 5, "THREE", 5));
    CHECK(ec_doc_replace(&d, 0, 3, "ONE", 3));
    ec_doc_end_step(&d);
    CHECK(same_as(&d, "ONE two THREE FOUR", 18));
    ec_doc_set_selection(&d, 18, 0);                /* what the step ended with */
    ec_doc_break_undo(&d);
    CHECK(ec_doc_can_undo(&d));
    CHECK(ec_doc_undo(&d, &caret) && same_as(&d, "one two three four", 18));   /* one undo takes all three back */
    CHECK(!ec_doc_can_undo(&d) && caret.anchor == 0 && caret.caret == 0);
    CHECK(ec_doc_redo(&d, &caret) && same_as(&d, "ONE two THREE FOUR", 18));   /* one redo brings all three back */
    CHECK(!ec_doc_can_redo(&d) && caret.anchor == 18 && caret.caret == 0);
    /* what comes after the step is a step of its own, even right next to it */
    CHECK(ec_doc_insert(&d, 3, "!", 1) && same_as(&d, "ONE! two THREE FOUR", 19));
    CHECK(ec_doc_insert(&d, 4, "!", 1) && ec_doc_can_undo(&d));
    CHECK(ec_doc_undo(&d, NULL) && same_as(&d, "ONE two THREE FOUR", 18));   /* the two insertions typed as one: both go */
    CHECK(ec_doc_undo(&d, NULL) && same_as(&d, "one two three four", 18));
    CHECK(!ec_doc_can_undo(&d));
    /* an edit inside a step does not merge with the step before it, even when it touches it */
    CHECK(ec_doc_redo(&d, NULL) && ec_doc_redo(&d, NULL) && same_as(&d, "ONE!! two THREE FOUR", 20));   /* the step, then the two ! */
    ec_doc_break_undo(&d);
    ec_doc_begin_step(&d);
    CHECK(ec_doc_insert(&d, 0, "x", 1) && ec_doc_insert(&d, 1, "y", 1));   /* typed one after the other: two edits of the step */
    ec_doc_end_step(&d);
    CHECK(same_as(&d, "xyONE!! two THREE FOUR", 22));
    CHECK(ec_doc_undo(&d, NULL) && same_as(&d, "ONE!! two THREE FOUR", 20));
    /* a step of one edit behaves like any step */
    ec_doc_break_undo(&d);
    ec_doc_begin_step(&d);
    CHECK(ec_doc_replace(&d, 0, 3, "1", 1));
    ec_doc_end_step(&d);
    CHECK(same_as(&d, "1!! two THREE FOUR", 18) && ec_doc_undo(&d, NULL) && same_as(&d, "ONE!! two THREE FOUR", 20));
    /* markers set before the step stay on their lines, and a step on an empty history is a step */
    CHECK(ec_doc_set_text(&d, "a\nb\nc\n", 6) && !ec_doc_can_undo(&d));
    CHECK(ec_doc_marker_toggle(&d, 2));
    ec_doc_begin_step(&d);
    CHECK(ec_doc_insert(&d, 4, "BB", 2) && ec_doc_insert(&d, 2, "AA", 2));
    ec_doc_end_step(&d);
    CHECK(same_as(&d, "a\nAAb\nBBc\n", 10) && ec_doc_marker_has(&d, 2));
    CHECK(ec_doc_undo(&d, NULL) && same_as(&d, "a\nb\nc\n", 6) && ec_doc_marker_has(&d, 2));
    CHECK(ec_doc_redo(&d, NULL) && same_as(&d, "a\nAAb\nBBc\n", 10) && ec_doc_marker_has(&d, 2));
    ec_doc_free(&d);
}

/* A step that follows an undo begins with the selection the undo put back. The selection as last reported is where
 * the caret stood before the undo: once that step is gone the place may be past the end of the text, and undoing
 * the new step used to send the caret there. The selection is reported here as the view reports it: after an edit,
 * where the caret is then; after an undo or a redo, what it put back. */
static void test_conversion_undo(void) {
    ec_doc d;
    ec_sel sel;
    const char *before = "a\r\nb", *after = "a\nb";
    ec_doc_init(&d);
    CHECK(ec_doc_set_text(&d, before, strlen(before)));
    d.eol = EC_EOL_CRLF;
    CHECK(ec_doc_replace(&d, 0, d.len, after, strlen(after)));
    ec_doc_record_eol(&d, EC_EOL_LF);
    CHECK(d.eol == EC_EOL_LF && same_as(&d, after, strlen(after)));
    CHECK(ec_doc_undo(&d, &sel) && d.eol == EC_EOL_CRLF && same_as(&d, before, strlen(before)));
    CHECK(ec_doc_redo(&d, &sel) && d.eol == EC_EOL_LF && same_as(&d, after, strlen(after)));
    CHECK(ec_doc_undo(&d, &sel));
    CHECK(ec_doc_insert(&d, d.len, "!", 1) && ec_doc_undo(&d, &sel));
    CHECK(d.eol == EC_EOL_CRLF && same_as(&d, before, strlen(before)));
    ec_doc_free(&d);
}

static void test_undo_then_edit(void) {
    ec_doc d;
    ec_sel caret = {99, 99};
    ec_doc_init(&d);
    CHECK(ec_doc_insert(&d, 0, "abc", 3));
    ec_doc_set_selection(&d, 3, 3);
    CHECK(ec_doc_undo(&d, &caret) && d.len == 0 && caret.anchor == 0 && caret.caret == 0);
    ec_doc_set_selection(&d, 0, 0);
    CHECK(ec_doc_insert(&d, 0, "de", 2));
    ec_doc_set_selection(&d, 2, 2);
    CHECK(ec_doc_undo(&d, &caret) && d.len == 0 && caret.anchor == 0 && caret.caret == 0);   /* it used to be 3, 3: where "abc" had ended */
    ec_doc_set_selection(&d, 0, 0);
    CHECK(ec_doc_redo(&d, &caret) && same_as(&d, "de", 2) && caret.anchor == 2 && caret.caret == 2);
    /* the same after a redo */
    ec_doc_set_selection(&d, 2, 2);
    CHECK(ec_doc_insert(&d, 2, "f", 1));
    ec_doc_set_selection(&d, 3, 3);
    CHECK(ec_doc_undo(&d, &caret) && same_as(&d, "de", 2) && caret.anchor == 2 && caret.caret == 2);
    /* a selection the view moved to is the start of the next step, as anywhere else */
    ec_doc_set_selection(&d, 1, 2);
    ec_doc_break_undo(&d);
    CHECK(ec_doc_replace(&d, 1, 1, "E", 1) && same_as(&d, "dE", 2));
    CHECK(ec_doc_undo(&d, &caret) && same_as(&d, "de", 2) && caret.anchor == 1 && caret.caret == 2);
    ec_doc_free(&d);
}

/* the bytes are the first `count` of `want` (a literal's, with BYTES) */
static bool bytes_are(const unsigned char *bytes, size_t n, const void *want, size_t count) {
    return bytes && n == count && memcmp(bytes, want, count) == 0;
}
#define BYTES(literal) (literal), sizeof(literal) - 1

/* The bytes of a document's file, as Save would write them (Edit > Hex Viewer
 * shows them): the text in the file's encoding, the byte order mark included. */
static void test_encode_text(void) {
    /* "a", 中 (U+4E2D), a line break of CR and LF; the UTF-16 files begin with their byte order mark, as the loader looks for */
    static const char utf8[] = "a\xE4\xB8\xAD\r\n", utf16le[] = "\xFF\xFE" "a\x00" "\x2D\x4E" "\r\x00" "\n\x00", utf16be[] = "\xFE\xFF" "\x00" "a" "\x4E\x2D" "\x00" "\r" "\x00" "\n";
    ec_doc d;
    unsigned char *bytes;
    size_t n = 99;
    ec_doc_init(&d);
    d.enc = EC_ENC_UTF8;
    bytes = ec_doc_encode_text(&d, utf8, sizeof utf8 - 1, &n);
    CHECK(bytes_are(bytes, n, BYTES(utf8)));
    free(bytes);
    d.enc = EC_ENC_UTF8_BOM;
    bytes = ec_doc_encode_text(&d, utf8, sizeof utf8 - 1, &n);
    CHECK(bytes && n == sizeof utf8 + 2 && memcmp(bytes, "\xEF\xBB\xBF", 3) == 0 && memcmp(bytes + 3, utf8, sizeof utf8 - 1) == 0);
    free(bytes);
    d.enc = EC_ENC_UTF16LE;
    bytes = ec_doc_encode_text(&d, utf8, sizeof utf8 - 1, &n);
    CHECK(bytes_are(bytes, n, BYTES(utf16le)));
    free(bytes);
    d.enc = EC_ENC_UTF16BE;
    bytes = ec_doc_encode_text(&d, utf8, sizeof utf8 - 1, &n);
    CHECK(bytes_are(bytes, n, BYTES(utf16be)));
    free(bytes);
    ec_io_set_system_codec(NULL, NULL);               /* as where the system has no converter */
    d.enc = EC_ENC_SYSTEM;
    bytes = ec_doc_encode_text(&d, "ab\n", 3, &n);
    CHECK(bytes_are(bytes, n, BYTES("ab\n")));        /* what is the same in every code page can be written */
    free(bytes);
    n = 99;
    bytes = ec_doc_encode_text(&d, utf8, sizeof utf8 - 1, &n);   /* the rest cannot */
    CHECK(bytes == NULL);
    free(bytes);
    d.enc = EC_ENC_UTF8;                              /* nothing to write is no bytes, with a mark or without */
    bytes = ec_doc_encode_text(&d, "", 0, &n);
    CHECK(bytes && n == 0);
    free(bytes);
    d.enc = EC_ENC_UTF8_BOM;
    bytes = ec_doc_encode_text(&d, "", 0, &n);
    CHECK(bytes_are(bytes, n, BYTES("\xEF\xBB\xBF")));
    free(bytes);
    ec_doc_free(&d);
}

/* An unavailable point must leave even the output selection untouched. */
static void check_saved_gone(ec_doc *d, const char *text) {
    ec_sel sel = { SIZE_MAX, SIZE_MAX };
    uint64_t seq = d->edit_seq;
    bool dirty = d->modified, undo = ec_doc_can_undo(d), redo = ec_doc_can_redo(d);
    CHECK(!ec_doc_can_to_saved(d));
    CHECK(ec_doc_to_saved(d, &sel) == EC_SAVED_GONE);
    CHECK(sel.anchor == SIZE_MAX && sel.caret == SIZE_MAX);
    CHECK(d->modified == dirty && d->edit_seq == seq && same_as(d, text, strlen(text)));
    CHECK(ec_doc_can_undo(d) == undo && ec_doc_can_redo(d) == redo);
}

static void test_to_saved(void) {
    static const char saved[] = "one two", typed[] = "one two!?z", all[] = "one two!?z tail";
    const size_t end = strlen(saved);
    const char *dir = getenv("TEMP");
    char err[200], copy[sizeof g_path + sizeof ".copy"];
    ec_doc d;
    ec_sel caret = {0, 0};
    snprintf(g_path, sizeof g_path, "%s/ec_test_doc_saved.tmp", dir ? dir : ".");
    snprintf(copy, sizeof copy, "%s.copy", g_path);
    remove(g_path);
    ec_doc_init(&d);
    check_saved_gone(&d, "");
    CHECK(!ec_doc_load(&d, g_path, err, sizeof err));
    CHECK(ec_doc_insert(&d, 0, BYTES("one")));
    ec_doc_break_undo(&d);
    CHECK(ec_doc_insert(&d, d.len, BYTES(" two")) && d.modified);
    check_saved_gone(&d, saved);
    ec_doc_set_selection(&d, end, end);
    CHECK(ec_doc_save(&d, g_path, err, sizeof err) && !d.modified && !ec_doc_can_to_saved(&d));
    CHECK(ec_doc_insert(&d, d.len, BYTES("!")) && ec_doc_insert(&d, d.len, BYTES("?z")));
    ec_doc_break_undo(&d);
    CHECK(ec_doc_insert(&d, d.len, BYTES(" tail")) && same_as(&d, BYTES(all)));
    CHECK(ec_doc_save_copy(&d, BYTES("copy"), copy, err, sizeof err) && d.modified);
    ec_io_set_file_opener(mapped_open);  /* refuse these paths */
    CHECK(!ec_doc_save(&d, g_path, err, sizeof err) && d.modified);
    CHECK(!ec_doc_load(&d, g_path, err, sizeof err) && d.modified);
    ec_io_set_file_opener(NULL);
    d.read_only = true;
    check_saved_gone(&d, all);
    d.read_only = false;
    CHECK(ec_doc_can_to_saved(&d) && ec_doc_to_saved(&d, &caret) == EC_SAVED_UNDONE);
    CHECK(!d.modified && same_as(&d, BYTES(saved)) && caret.anchor == end && caret.caret == end);
    CHECK(ec_doc_can_redo(&d) && ec_doc_can_undo(&d));
    CHECK(ec_doc_redo(&d, NULL) && same_as(&d, BYTES(typed)) && d.modified);
    CHECK(ec_doc_undo(&d, NULL) && same_as(&d, BYTES(saved)) && d.modified);
    CHECK(ec_doc_can_to_saved(&d) && ec_doc_to_saved(&d, NULL) == EC_SAVED_ALREADY && !d.modified);
    CHECK(!ec_doc_can_to_saved(&d) && ec_doc_to_saved(&d, NULL) == EC_SAVED_ALREADY);
    CHECK(ec_doc_undo(&d, NULL) && ec_doc_undo(&d, NULL) && d.len == 0 && d.modified);
    d.read_only = true;
    check_saved_gone(&d, "");
    d.read_only = false;
    CHECK(ec_doc_to_saved(&d, &caret) == EC_SAVED_REDONE && same_as(&d, BYTES(saved)) && !d.modified);
    CHECK(caret.anchor == end && caret.caret == end && ec_doc_can_redo(&d));

    /* A fork AT the save keeps it, even with several records in one step. */
    ec_doc_begin_step(&d);
    CHECK(ec_doc_insert(&d, d.len, BYTES("A")) && ec_doc_insert(&d, d.len, BYTES("B")));
    ec_doc_end_step(&d);
    CHECK(!ec_doc_can_redo(&d) && same_as(&d, BYTES("one twoAB")));
    CHECK(ec_doc_to_saved(&d, NULL) == EC_SAVED_UNDONE && same_as(&d, BYTES(saved)));
    CHECK(ec_doc_redo(&d, NULL) && same_as(&d, BYTES("one twoAB")));
    CHECK(ec_doc_save(&d, g_path, err, sizeof err));
    CHECK(ec_doc_undo(&d, &caret) && ec_doc_to_saved(&d, &caret) == EC_SAVED_REDONE);
    CHECK(same_as(&d, BYTES("one twoAB")) && !d.modified);
    /* Fork BEFORE the save and reuse the same record positions. */
    CHECK(ec_doc_undo(&d, &caret));
    CHECK(ec_doc_insert(&d, d.len, BYTES("X")) && ec_doc_undo(&d, &caret));
    CHECK(caret.caret == end && caret.anchor == end && d.modified);
    check_saved_gone(&d, saved);
    CHECK(ec_doc_redo(&d, NULL));
    ec_doc_break_undo(&d);
    CHECK(ec_doc_insert(&d, d.len, BYTES("Y")));
    check_saved_gone(&d, "one twoXY");
    /* Saving with redo records present replaces the lost point. */
    CHECK(ec_doc_undo(&d, NULL) && ec_doc_save(&d, g_path, err, sizeof err));
    CHECK(ec_doc_redo(&d, NULL) && ec_doc_to_saved(&d, NULL) == EC_SAVED_UNDONE);
    CHECK(same_as(&d, BYTES("one twoX")) && !d.modified);
    CHECK(ec_doc_undo(&d, NULL) && ec_doc_to_saved(&d, NULL) == EC_SAVED_REDONE);
    CHECK(same_as(&d, BYTES("one twoX")) && !d.modified);

    /* A load establishes a point even before the first edit. */
    CHECK(ec_doc_load_as(&d, g_path, EC_ENC_UTF8, err, sizeof err));
    CHECK(ec_doc_to_saved(&d, NULL) == EC_SAVED_ALREADY && !ec_doc_can_to_saved(&d));
    CHECK(ec_doc_insert(&d, d.len, BYTES("!")));
    d.enc = EC_ENC_UTF8_BOM;
    check_saved_gone(&d, "one twoX!");
    d.enc = EC_ENC_UTF8;
    ec_eol eol = d.eol;
    d.eol = EC_EOL_CR;
    check_saved_gone(&d, "one twoX!");
    d.eol = eol;
    CHECK(ec_doc_to_saved(&d, NULL) == EC_SAVED_UNDONE && same_as(&d, BYTES("one twoX")));
    CHECK(ec_doc_redo(&d, NULL));
    ec_doc_invalidate_saved(&d);
    check_saved_gone(&d, "one twoX!");
    CHECK(ec_doc_undo(&d, NULL) && d.modified);
    check_saved_gone(&d, "one twoX");

    /* A recovered buffer can have a path and be dirty without any edits. */
    CHECK(ec_doc_load(&d, g_path, err, sizeof err));
    d.modified = true;
    check_saved_gone(&d, "one twoX");
    CHECK(ec_doc_insert(&d, d.len, BYTES("!")));
    check_saved_gone(&d, "one twoX!");
    CHECK(ec_doc_load(&d, g_path, err, sizeof err));
    CHECK(ec_doc_set_text(&d, BYTES("recovered")) && d.path);
    d.modified = true;
    check_saved_gone(&d, "recovered");
    CHECK(ec_doc_insert(&d, d.len, BYTES("!")));
    check_saved_gone(&d, "recovered!");
    ec_doc_clear(&d);
    check_saved_gone(&d, "");
    CHECK(ec_doc_save(&d, g_path, err, sizeof err));
    CHECK(ec_doc_insert(&d, 0, BYTES("new")) && ec_doc_to_saved(&d, NULL) == EC_SAVED_UNDONE);
    CHECK(!d.len && !d.modified);
    CHECK(ec_doc_insert(&d, 0, BYTES("abc")) && ec_doc_delete(&d, strlen("ab"), strlen("c")));
    CHECK(ec_doc_to_saved(&d, NULL) == EC_SAVED_UNDONE && !d.len && !d.modified);

    /* History can restore EOL when the conversion itself was recorded. */
    put(BYTES("a\r\nb"));
    CHECK(ec_doc_load(&d, g_path, err, sizeof err));
    CHECK(ec_doc_replace(&d, 0, d.len, BYTES("a\nb")));
    ec_doc_record_eol(&d, EC_EOL_LF);
    CHECK(ec_doc_can_to_saved(&d) && ec_doc_to_saved(&d, NULL) == EC_SAVED_UNDONE);
    CHECK(d.eol == EC_EOL_CRLF && same_as(&d, BYTES("a\r\nb")) && !d.modified);
    CHECK(ec_doc_redo(&d, NULL) && ec_doc_save(&d, g_path, err, sizeof err));
    CHECK(ec_doc_undo(&d, NULL) && d.eol == EC_EOL_CRLF && d.modified);
    CHECK(ec_doc_to_saved(&d, NULL) == EC_SAVED_REDONE && d.eol == EC_EOL_LF && !d.modified);
    CHECK(same_as(&d, BYTES("a\nb")));
    ec_doc_free(&d);
    remove(g_path);
    remove(copy);
}

int main(void) {
    ec_test_start();
    test_lines_and_eol();
    test_index_after_edits();
    test_utf8();
    test_gap_access();
    test_undo();
    test_compound_steps();
    test_attributes();
    test_markers();
    test_folds();
    test_files();
    test_load_as();
    test_file_opener();
    test_undo_then_edit();
    test_conversion_undo();
    test_to_saved();
    test_encode_text();
    test_random();
    return TEST_RESULT("ec_doc");
}
