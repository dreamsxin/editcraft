/* Tests for the view model: movement, selection, columns with tabs, and the
 * editing operations, each against the text it must produce. */
#include "test_util.h"
#include "core/ec_cliptext.h"
#include "core/ec_view.h"

#include <stdlib.h>
#include <string.h>

static ec_doc g_doc;
static ec_view g_v;
static char g_clip[1024];

static char *dupstr(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

static char *clip_get(void *user) { (void)user; return g_clip[0] ? dupstr(g_clip) : NULL; }

static void clip_set(void *user, const char *text, size_t len) {
    (void)user;
    if (len >= sizeof g_clip) len = sizeof g_clip - 1;
    memcpy(g_clip, text, len);
    g_clip[len] = 0;
}

/* a document with the text, line breaks of the text's own kind (LF when it has
 * none), and a 10 line by 50 column viewport */
static void open_doc(const char *text) {
    ec_eol e;
    ec_view_clip_cancel(&g_v);
    ec_view_rows_free(&g_v);                    /* the view is made again: it keeps no rows */
    ec_doc_free(&g_doc);
    ec_doc_init(&g_doc);
    ec_doc_set_text(&g_doc, text, strlen(text));
    e = ec_doc_detect_eol(&g_doc);
    g_doc.eol = e == (ec_eol)-1 ? EC_EOL_LF : e;
    ec_view_init(&g_v, &g_doc);
    g_v.clip.user = NULL;
    g_v.clip.get = clip_get;
    g_v.clip.set = clip_set;
    g_v.m.line_h = 18;
    g_v.m.char_w = 8;
    g_v.m.view_h = 180;
    g_v.m.view_w = 400;
    g_clip[0] = 0;
}

static bool is_text(const char *want) {
    char *t = ec_doc_slice(&g_doc, 0, g_doc.len);
    bool ok = t && strcmp(t, want) == 0;
    if (!ok) fprintf(stderr, "  text differs: got \"%s\", want \"%s\"\n", t ? t : "(null)", want);
    free(t);
    return ok;
}

static void at(size_t pos) { ec_view_move(&g_v, pos, false); }

static bool sel_is(size_t a, size_t b) {
    size_t x, y;
    ec_view_sel(&g_v, &x, &y);
    return x == a && y == b && g_v.caret == b;
}

static void test_columns(void) {
    open_doc("\tabc\tx");     /* cells: the tab at 0-3, a b c at 4 5 6, the tab at 7, x at 8 */
    g_v.tab_size = 4;
    CHECK(ec_view_col(&g_v, 0) == 0 && ec_view_col(&g_v, 1) == 4 && ec_view_col(&g_v, 4) == 7 && ec_view_col(&g_v, 5) == 8 && ec_view_col(&g_v, 6) == 9);
    CHECK(ec_view_pos_at(&g_v, 0, 0) == 0);
    CHECK(ec_view_pos_at(&g_v, 0, 2) == 0);     /* the left half of the tab: its left edge */
    CHECK(ec_view_pos_at(&g_v, 0, 3) == 1);     /* the right half: its right edge */
    CHECK(ec_view_pos_at(&g_v, 0, 4) == 1);
    CHECK(ec_view_pos_at(&g_v, 0, 7) == 4);     /* the second tab */
    CHECK(ec_view_pos_at(&g_v, 0, 8) == 5);     /* the x */
    CHECK(ec_view_pos_at(&g_v, 0, 9) == 6);     /* past the end of the line: its end */
}

static void test_movement(void) {
    open_doc("abcde\nxy\nabcdefghij");     /* the lines start at 0, 6, 9 */
    at(3);
    ec_view_down(&g_v, false);
    CHECK(g_v.caret == 8);                 /* the short line: the end of it, but the column is remembered */
    ec_view_down(&g_v, false);
    CHECK(g_v.caret == 12);
    ec_view_up(&g_v, false);
    CHECK(g_v.caret == 8);
    ec_view_up(&g_v, false);
    CHECK(g_v.caret == 3);
    ec_view_up(&g_v, false);
    CHECK(g_v.caret == 3);                 /* the first line: stays */
    at(15);
    ec_view_down(&g_v, false);
    CHECK(g_v.caret == 15);                /* the last line: stays */
    ec_view_left(&g_v, false);
    CHECK(g_v.caret == 14);
    ec_view_right(&g_v, true);
    CHECK(sel_is(14, 15));
    ec_view_right(&g_v, false);
    CHECK(!ec_view_has_sel(&g_v) && g_v.caret == 16);

    open_doc("foo bar, baz");              /* foo at 0-2, the blank at 3, bar at 4-6, the comma at 7, baz at 9-11 */
    at(0);
    ec_view_word_right(&g_v, false);
    CHECK(g_v.caret == 3);
    ec_view_word_right(&g_v, false);
    CHECK(g_v.caret == 7);
    ec_view_word_right(&g_v, false);
    CHECK(g_v.caret == 8);
    ec_view_word_right(&g_v, false);
    CHECK(g_v.caret == 12);
    ec_view_word_right(&g_v, false);
    CHECK(g_v.caret == 12);                /* the end of the document: stays */
    ec_view_word_left(&g_v, false);
    CHECK(g_v.caret == 9);
    ec_view_word_left(&g_v, false);
    CHECK(g_v.caret == 7);
    ec_view_word_left(&g_v, false);
    CHECK(g_v.caret == 4);
    ec_view_word_left(&g_v, false);
    CHECK(g_v.caret == 0);

    open_doc("    abc");
    at(6);
    ec_view_home(&g_v, false);
    CHECK(g_v.caret == 4);                 /* the first non-blank character */
    ec_view_home(&g_v, false);
    CHECK(g_v.caret == 0);                 /* then the column 0 */
    ec_view_home(&g_v, false);
    CHECK(g_v.caret == 4);                 /* and back */
    ec_view_end(&g_v, false);
    CHECK(g_v.caret == 7);
    ec_view_doc_home(&g_v, false);
    CHECK(g_v.caret == 0);
    ec_view_doc_end(&g_v, false);
    CHECK(g_v.caret == 7);

    /* UTF-8: one character is one step, whatever its byte count */
    open_doc("a\xe6\x97\xa5" "b");         /* a at 0, the three byte character at 1-3, b at 4 */
    at(5);
    ec_view_left(&g_v, false);
    CHECK(g_v.caret == 4);
    ec_view_left(&g_v, false);
    CHECK(g_v.caret == 1);
    ec_view_left(&g_v, false);
    CHECK(g_v.caret == 0);
    ec_view_right(&g_v, false);
    CHECK(g_v.caret == 1);
    ec_view_right(&g_v, false);
    CHECK(g_v.caret == 4);
    ec_view_right(&g_v, false);
    CHECK(g_v.caret == 5);

    /* pages: a viewport of 10 lines moves the caret 9 lines */
    static char many[128];
    many[0] = 0;
    for (int i = 0; i < 30; i++) strcat(many, "l\n");   /* 31 lines of 2 bytes */
    open_doc(many);
    at(0);
    ec_view_page_down(&g_v, false);
    CHECK(g_v.caret == 18);
    ec_view_page_up(&g_v, false);
    CHECK(g_v.caret == 0);
    ec_view_doc_end(&g_v, false);
    CHECK(g_v.caret == 60 && ec_view_caret_line(&g_v) == 30);
    ec_view_page_up(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == 21);
}

static void test_selections(void) {
    open_doc("foo bar");
    at(5);
    ec_view_select_word(&g_v);
    CHECK(sel_is(4, 7));
    at(3);
    ec_view_select_word(&g_v);
    CHECK(sel_is(3, 4));                   /* on the blank: the run of blanks */
    at(7);
    ec_view_select_word(&g_v);
    CHECK(sel_is(4, 7));                   /* at the end of a word: the word before it */
    open_doc("ab\ncd");                    /* ab at 0-1, the break at 2, cd at 3-4 */
    at(4);
    ec_view_select_line(&g_v);
    CHECK(sel_is(3, 5));
    ec_view_select_all(&g_v);
    CHECK(sel_is(0, 5));
}

static void test_editing(void) {
    open_doc("abc");
    ec_view_select(&g_v, 1, 3);
    CHECK(ec_view_type(&g_v, "XY", 2) && is_text("aXY") && g_v.caret == 3 && !ec_view_has_sel(&g_v));

    /* line breaks in typed text take the document's kind */
    open_doc("a\r\nb");
    ec_view_select_all(&g_v);
    CHECK(ec_view_type(&g_v, "p\nq\r\nr\rs", 8) && is_text("p\r\nq\r\nr\r\ns"));

    /* a new line takes the indentation of the one before it */
    open_doc("    if (x)");
    at(g_doc.len);
    CHECK(ec_view_newline(&g_v) && is_text("    if (x)\n    ") && g_v.caret == g_doc.len);   /* after an open character or a statement end there is more: test_indent_brackets */
    open_doc("    abc");
    at(2);
    CHECK(ec_view_newline(&g_v) && is_text("  \n  abc"));     /* inside the indentation: nothing is added */
    open_doc("  a");
    g_v.auto_indent = false;
    at(g_doc.len);
    CHECK(ec_view_newline(&g_v) && is_text("  a\n"));

    open_doc("abc");                      /* a b c at 0 1 2 */
    at(1);
    CHECK(ec_view_backspace(&g_v) && is_text("bc") && g_v.caret == 0);   /* the character before the caret */
    CHECK(ec_view_delete(&g_v) && is_text("c"));                         /* the character at the caret */
    at(1);
    CHECK(!ec_view_delete(&g_v) && is_text("c"));                        /* the end of the document */
    CHECK(ec_view_backspace(&g_v) && is_text(""));
    at(0);
    CHECK(!ec_view_backspace(&g_v));                                     /* the start of the document */

    open_doc("foo bar");
    at(7);
    CHECK(ec_view_delete_word_left(&g_v) && is_text("foo ") && g_v.caret == 4);
    CHECK(ec_view_delete_word_left(&g_v) && is_text(""));
    open_doc("foo bar");
    at(0);
    CHECK(ec_view_delete_word_right(&g_v) && is_text(" bar") && g_v.caret == 0);
    CHECK(ec_view_delete_word_right(&g_v) && is_text(""));               /* from a blank: past the word after it */

    /* to the end of the word; and the word under the caret */
    open_doc("foo bar");
    at(1);
    CHECK(ec_view_delete_word_end(&g_v) && is_text("f bar"));     /* from the caret: the rest of the word */
    open_doc("foo bar");
    at(3);                                                          /* on the blank */
    CHECK(ec_view_delete_word_end(&g_v) && is_text("foobar"));
    open_doc("foo bar");
    at(5);
    CHECK(ec_view_delete_word(&g_v) && is_text("foo ") && g_v.caret == 4);
    open_doc("foo bar");
    at(3);
    CHECK(ec_view_delete_word(&g_v) && is_text("foobar"));

    open_doc("abc\ndef");
    at(1);
    CHECK(ec_view_delete_to_line_end(&g_v) && is_text("a\ndef"));
    CHECK(ec_view_delete_to_line_end(&g_v) && is_text("adef"));   /* already at the end: the line break goes */

    open_doc("a\nb\nc");                  /* a at 0, b at 2, c at 4 */
    at(2);
    CHECK(ec_view_delete_line(&g_v) && is_text("a\nc") && g_v.caret == 2);
    at(3);
    CHECK(ec_view_delete_line(&g_v) && is_text("a") && g_v.caret == 1);   /* the last line: the break before it goes too */
    open_doc("abc");
    at(1);
    CHECK(ec_view_delete_line(&g_v) && is_text(""));

    /* Tab: blanks up to the next stop, or a tab character; with a selection it indents lines */
    open_doc("ab");
    at(2);
    CHECK(ec_view_tab(&g_v) && is_text("ab  "));
    open_doc("ab");
    at(1);
    CHECK(ec_view_tab(&g_v) && is_text("a   b"));
    open_doc("ab");
    g_v.use_tabs = true;
    at(2);
    CHECK(ec_view_tab(&g_v) && is_text("ab\t"));
    open_doc("a\nbb\nccc\nd");            /* the lines start at 0, 2, 5, 9 */
    g_v.use_tabs = true;
    ec_view_select(&g_v, 2, 8);
    CHECK(ec_view_tab(&g_v) && is_text("a\n\tbb\n\tccc\nd") && sel_is(2, 11));
    open_doc("a\nbb\nccc\nd");
    g_v.use_tabs = true;
    ec_view_select(&g_v, 2, 5);           /* ends where the third line starts: two lines only */
    CHECK(ec_view_tab(&g_v) && is_text("a\n\tbb\nccc\nd"));
    open_doc("a\nbb\nccc\nd");            /* blanks: every line gets a full tab stop */
    ec_view_select(&g_v, 2, 8);
    CHECK(ec_view_tab(&g_v) && is_text("a\n    bb\n    ccc\nd") && sel_is(2, 17));

    /* the clipboard */
    open_doc("hello world");
    ec_view_select(&g_v, 0, 5);
    CHECK(ec_view_cut(&g_v) && is_text(" world") && strcmp(g_clip, "hello") == 0 && g_v.caret == 0);
    CHECK(ec_view_paste(&g_v) && is_text("hello world") && g_v.caret == 5);
    CHECK(ec_view_paste(&g_v) && is_text("hellohello world"));
    ec_view_select(&g_v, 0, 5);
    CHECK(ec_view_copy(&g_v) && is_text("hellohello world") && strcmp(g_clip, "hello") == 0);
    at(3);
    CHECK(!ec_view_cut(&g_v) && !ec_view_copy(&g_v));     /* nothing selected */

    /* Ctrl+J */
    open_doc("a\nbc");
    at(3);
    CHECK(ec_view_duplicate_line(&g_v) && is_text("a\nbc\nbc") && g_v.caret == 6);
    open_doc("bc");
    at(1);
    CHECK(ec_view_duplicate_line(&g_v) && is_text("bc\nbc") && g_v.caret == 4);

    /* a line that has a break of its own: the copy is a line of its own, with the same kind of break
     * (the self test found the copy without its break, which joined it to the line below) */
    open_doc("a\nbc\n");
    at(0);
    CHECK(ec_view_duplicate_line(&g_v) && is_text("a\na\nbc\n") && g_v.caret == 2);
    open_doc("one\r\ntwo\n");
    at(0);
    CHECK(ec_view_duplicate_line(&g_v) && is_text("one\r\none\r\ntwo\n") && g_v.caret == 5);
    at(10);                                                          /* the start of "two", after the two kinds of break */
    CHECK(ec_view_duplicate_line(&g_v) && is_text("one\r\none\r\ntwo\ntwo\n") && g_v.caret == 14);
    open_doc("x\r\n");                                                /* the line before the empty last line */
    at(1);
    CHECK(ec_view_duplicate_line(&g_v) && is_text("x\r\nx\r\n") && g_v.caret == 4);

    /* Alt+Shift+Up and Down */
    open_doc("a\nb\nc");
    at(2);
    CHECK(ec_view_move_lines(&g_v, true) && is_text("b\na\nc") && g_v.caret == 0);
    open_doc("a\nb\nc");
    at(2);
    CHECK(ec_view_move_lines(&g_v, false) && is_text("a\nc\nb") && g_v.caret == 4);
    open_doc("a\nb\nc");
    at(0);
    CHECK(!ec_view_move_lines(&g_v, true));
    at(4);
    CHECK(!ec_view_move_lines(&g_v, false) && is_text("a\nb\nc"));
    open_doc("a\nb\nc");
    at(4);
    CHECK(ec_view_move_lines(&g_v, true) && is_text("a\nc\nb") && g_v.caret == 2);    /* a last line with no break, upwards */
    open_doc("1\n2\n3\n4");
    ec_view_select(&g_v, 2, 6);
    CHECK(ec_view_move_lines(&g_v, false) && is_text("1\n4\n2\n3") && sel_is(4, 7));
    open_doc("1\n2\n3\n4");
    ec_view_select(&g_v, 2, 6);
    CHECK(ec_view_move_lines(&g_v, true) && is_text("2\n3\n1\n4") && sel_is(0, 4));
    open_doc("a\nb\nc");
    ec_view_select(&g_v, 2, 5);            /* the block already reaches the last line */
    CHECK(!ec_view_move_lines(&g_v, false) && is_text("a\nb\nc"));
    open_doc("a\nb\nc");
    ec_view_select(&g_v, 2, 4);            /* moves down over a last line that has no break */
    CHECK(ec_view_move_lines(&g_v, false) && is_text("a\nc\nb") && sel_is(4, 5));

    /* Ctrl+T */
    open_doc("abc");
    at(1);
    CHECK(ec_view_transpose(&g_v) && is_text("bac") && g_v.caret == 2);
    open_doc("abc");
    at(3);
    CHECK(ec_view_transpose(&g_v) && is_text("acb") && g_v.caret == 3);
    at(0);
    CHECK(!ec_view_transpose(&g_v));

    /* case */
    open_doc("hello World");
    ec_view_select_all(&g_v);
    CHECK(ec_view_change_case(&g_v, EC_CASE_UPPER) && is_text("HELLO WORLD") && sel_is(0, 11));
    CHECK(ec_view_change_case(&g_v, EC_CASE_LOWER) && is_text("hello world"));
    CHECK(ec_view_change_case(&g_v, EC_CASE_INVERT) && is_text("HELLO WORLD"));
    open_doc("hello world");
    at(0);
    CHECK(ec_view_change_case(&g_v, EC_CASE_CAPITALIZE) && is_text("Hello world"));
    open_doc("caf\xc3\xa9");
    ec_view_select_all(&g_v);
    CHECK(ec_view_change_case(&g_v, EC_CASE_UPPER));       /* the C locale maps ASCII only: the rest stays as it is */
    CHECK(g_doc.len == 5 && ec_doc_char(&g_doc, 0) == 'C' && ec_doc_char(&g_doc, 1) == 'A' && ec_doc_char(&g_doc, 2) == 'F');
    CHECK((unsigned char)ec_doc_char(&g_doc, 3) == 0xC3);  /* still a valid two byte character */

    /* overtype writes over the text, up to the end of the line */
    open_doc("abc");
    g_v.overtype = true;
    CHECK(ec_view_type(&g_v, "XY", 2) && is_text("XYc") && g_v.caret == 2);
    CHECK(ec_view_type(&g_v, "Z", 1) && is_text("XYZ"));
    CHECK(ec_view_type(&g_v, "W", 1) && is_text("XYZW"));

    /* read only */
    open_doc("abc");
    g_doc.read_only = true;
    at(3);
    CHECK(!ec_view_type(&g_v, "d", 1) && !ec_view_backspace(&g_v) && !ec_view_newline(&g_v) && is_text("abc"));
}

static void test_undo(void) {
    open_doc("");
    CHECK(ec_view_type(&g_v, "a", 1) && ec_view_type(&g_v, "b", 1) && ec_view_type(&g_v, "c", 1));
    CHECK(ec_view_backspace(&g_v) && is_text("ab"));
    CHECK(ec_view_undo(&g_v) && is_text("abc") && g_v.caret == 3);
    CHECK(ec_view_undo(&g_v) && is_text("") && g_v.caret == 0);
    CHECK(!ec_view_undo(&g_v));
    CHECK(ec_view_redo(&g_v) && is_text("abc") && g_v.caret == 3);
    CHECK(ec_view_redo(&g_v) && is_text("ab") && g_v.caret == 2);
    CHECK(!ec_view_redo(&g_v));

    /* moving the caret ends the step */
    open_doc("");
    CHECK(ec_view_type(&g_v, "ab", 2));
    at(0);
    CHECK(ec_view_type(&g_v, "X", 1) && is_text("Xab"));
    CHECK(ec_view_undo(&g_v) && is_text("ab") && g_v.caret == 0);
    CHECK(ec_view_undo(&g_v) && is_text(""));

    /* Enter ends the step: the line typed after it is a step of its own */
    open_doc("");
    CHECK(ec_view_type(&g_v, "ab", 2) && ec_view_newline(&g_v) && ec_view_type(&g_v, "cd", 2));
    CHECK(is_text("ab\ncd"));
    CHECK(ec_view_undo(&g_v) && is_text("ab\n"));
    CHECK(ec_view_undo(&g_v) && is_text(""));

    /* replacing a selection, then undoing, restores the text and the caret */
    open_doc("one two three");
    ec_view_select(&g_v, 4, 7);
    CHECK(ec_view_type(&g_v, "TO", 2) && is_text("one TO three"));
    CHECK(ec_view_undo(&g_v) && is_text("one two three") && g_v.caret == 7);
    CHECK(ec_view_redo(&g_v) && is_text("one TO three") && g_v.caret == 6);

    /* a line operation is one step */
    open_doc("a\nb\nc");
    at(2);
    CHECK(ec_view_move_lines(&g_v, true) && is_text("b\na\nc"));
    CHECK(ec_view_undo(&g_v) && is_text("a\nb\nc") && g_v.caret == 2);
    at(2);
    CHECK(ec_view_delete_line(&g_v) && is_text("a\nc"));
    CHECK(ec_view_undo(&g_v) && is_text("a\nb\nc") && g_v.caret == 2);

    /* type, undo, type again, undo again: the second undo puts the caret back where the second text was typed. It
     * used to put it where the first text had ended, which is past the end of the document once that is gone */
    open_doc("");
    CHECK(ec_view_type(&g_v, "abc", 3) && ec_view_undo(&g_v) && g_v.caret == 0);
    CHECK(ec_view_type(&g_v, "de", 2) && ec_view_undo(&g_v) && is_text("") && g_v.caret == 0 && g_v.anchor == 0);
    CHECK(ec_view_redo(&g_v) && is_text("de") && g_v.caret == 2);
    open_doc("");
    CHECK(ec_view_type(&g_v, "1", 1) && ec_view_type(&g_v, "2", 1) && ec_view_undo(&g_v) && g_v.caret == 0);
    CHECK(ec_view_type(&g_v, "3", 1) && ec_view_undo(&g_v) && is_text("") && g_v.caret == 0);
    CHECK(ec_view_redo(&g_v) && is_text("3") && g_v.caret == 1);
    CHECK(ec_view_undo(&g_v) && is_text("") && g_v.caret == 0);   /* undo right after a redo */
    /* a selection replaced after an undo: undoing that brings the selection back, not the place of the older text */
    open_doc("");
    CHECK(ec_view_type(&g_v, "abcd", 4) && ec_view_undo(&g_v) && g_v.caret == 0);
    CHECK(ec_view_type(&g_v, "xy", 2));
    ec_view_select(&g_v, 1, 2);
    CHECK(ec_view_type(&g_v, "Z", 1) && is_text("xZ"));
    CHECK(ec_view_undo(&g_v) && is_text("xy") && g_v.caret == 2 && g_v.anchor == 1);
    /* a position past the end of the document is that of its end, not a walk that never ends */
    CHECK(ec_view_col(&g_v, 9) == 2 && ec_view_col(&g_v, 2) == 2);
}

static void test_virtual_space(void) {
    static const char original[] = "\t中\r\nx\r\nabcdefghij";
    const int wide_end = 4 + ec_char_width(0x4e2d);
    size_t end, x;

    open_doc(original);
    ec_view_move_to_column(&g_v, 0, wide_end + 2, false);
    CHECK(ec_view_caret_col(&g_v) == wide_end && ec_view_virtual_cells(&g_v) == 0);
    ec_view_right(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == 1);                       /* disabled: Right crosses the break */
    ec_view_set_virtual_space(&g_v, true);
    ec_view_move_to_column(&g_v, 0, wide_end + 2, false);
    end = ec_doc_line_end(&g_doc, 0) - ec_doc_line_term(&g_doc, 0);
    CHECK(g_v.caret == end && !ec_view_has_sel(&g_v) && ec_view_caret_col(&g_v) == wide_end + 2);
    ec_view_down(&g_v, false);
    x = ec_doc_line_start(&g_doc, 1) + strlen("x");
    CHECK(g_v.caret == x && ec_view_caret_col(&g_v) == wide_end + 2);
    ec_view_down(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == 2 && ec_view_virtual_cells(&g_v) == 0 && ec_view_caret_col(&g_v) == wide_end + 2);
    ec_view_up(&g_v, false);
    CHECK(g_v.caret == x && ec_view_caret_col(&g_v) == wide_end + 2);
    ec_view_left(&g_v, false);
    CHECK(g_v.caret == x && ec_view_caret_col(&g_v) == wide_end + 1);
    ec_view_right(&g_v, false);
    CHECK(g_v.caret == x && ec_view_caret_col(&g_v) == wide_end + 2);
    CHECK(!ec_view_delete(&g_v) && !ec_view_delete_word_left(&g_v));
    CHECK(ec_view_backspace(&g_v) && g_v.caret == x && ec_view_caret_col(&g_v) == wide_end + 1);
    CHECK(is_text(original) && !g_doc.modified && !ec_doc_can_undo(&g_doc));
    ec_view_move_to_column(&g_v, 0, wide_end + 30, false);
    g_v.m.view_w = 4 * g_v.m.char_w;
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.scroll_x > 0);
    ec_view_end(&g_v, false);
    CHECK(ec_view_caret_col(&g_v) == wide_end && ec_view_virtual_cells(&g_v) == 0);
    ec_view_right(&g_v, false);
    ec_view_set_virtual_space(&g_v, false);
    CHECK(ec_view_caret_col(&g_v) == wide_end && !ec_view_virtual_cells(&g_v));
    ec_view_set_virtual_space(&g_v, true);
    ec_view_move_to_column(&g_v, 0, wide_end + 2, false);
    CHECK(ec_view_type(&g_v, "字", strlen("字")) && is_text("\t中  字\r\nx\r\nabcdefghij"));
    CHECK(ec_view_virtual_cells(&g_v) == 0 && ec_view_caret_col(&g_v) == wide_end + 2 + ec_char_width(0x5b57));
    CHECK(ec_view_undo(&g_v) && is_text(original) && !ec_doc_can_undo(&g_doc) && g_v.caret == end);
    CHECK(ec_view_redo(&g_v) && is_text("\t中  字\r\nx\r\nabcdefghij"));
    CHECK(ec_view_undo(&g_v) && is_text(original));
    ec_view_move_to_column(&g_v, 0, wide_end + 1, false);
    clip_set(NULL, "A\nB", strlen("A\nB"));
    CHECK(ec_view_paste(&g_v) && is_text("\t中 A\r\nB\r\nx\r\nabcdefghij"));
    CHECK(ec_view_undo(&g_v) && is_text(original) && !ec_doc_can_undo(&g_doc));

    open_doc("a\nb");
    ec_view_set_virtual_space(&g_v, true);
    g_v.use_tabs = true;
    g_v.overtype = true;
    ec_view_move_to_column(&g_v, 0, 6, false);
    CHECK(ec_view_type(&g_v, "!", 1) && is_text("a\t  !\nb"));
    CHECK(ec_view_undo(&g_v));
    ec_view_move_to_column(&g_v, 0, 6, false);
    CHECK(ec_view_tab(&g_v) && is_text("a\t  \t\nb") && ec_view_caret_col(&g_v) == 8);
    CHECK(ec_view_undo(&g_v));
    ec_view_move_to_column(&g_v, 0, 6, false);
    CHECK(ec_view_newline(&g_v) && is_text("a\n\nb"));
    CHECK(ec_view_undo(&g_v));
    ec_view_move_to_column(&g_v, 0, 6, false);
    ec_view_down(&g_v, true);
    CHECK(ec_view_has_sel(&g_v) && ec_view_caret_col(&g_v) == 1);

    open_doc("");
    ec_view_set_virtual_space(&g_v, true);
    ec_view_right(&g_v, false);
    CHECK(ec_view_caret_col(&g_v) == 1 && ec_view_virtual_cells(&g_v) == 1);
    g_doc.read_only = true;
    CHECK(!ec_view_type(&g_v, "x", 1) && ec_view_virtual_cells(&g_v) == 1 && is_text(""));
}

static void test_scrolling(void) {
    static char many[600];
    many[0] = 0;
    for (int i = 0; i < 100; i++) strcat(many, "line\n");   /* 5 bytes a line, so line n starts at 5n */
    open_doc(many);
    at(250);                                /* line 50 */
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.top_line == 41);              /* the last of the 10 rows */
    at(0);
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.top_line == 0);
    ec_view_scroll_lines(&g_v, 5);
    CHECK(g_v.top_line == 5);
    ec_view_scroll_lines(&g_v, -100);
    CHECK(g_v.top_line == 0);
    ec_view_scroll_lines(&g_v, 1000);
    CHECK(g_v.top_line == 100);             /* 100 lines, and the empty one after the last break */
    at(250);
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.top_line == 50);
    ec_view_center(&g_v);
    CHECK(g_v.top_line == 45);

    /* sideways: 50 columns fit */
    static char wide[200];
    for (int i = 0; i < 120; i++) wide[i] = (char)('0' + i % 10);
    wide[120] = 0;
    open_doc(wide);
    at(80);
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.scroll_x == 248);             /* column 80 is the last one in view */
    at(0);
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.scroll_x == 0);
    at(30);
    ec_view_scroll_x(&g_v, 50);
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.scroll_x == 50);              /* column 30 is still in view */
    ec_view_scroll_x(&g_v, 248);
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.scroll_x == 240);             /* column 30 scrolled out of view: back to its left edge */
}

/* Window > Others > Scroll Sync gives the other documents the place of the one
 * scrolled; Edit > Clipboard > Undo/Redo to Last Save goes to the saved state
 * from either side. */
static void test_scroll_to_and_saved(void) {
    static char many[600];
    many[0] = 0;
    for (int i = 0; i < 100; i++) strcat(many, "line\n");
    open_doc(many);
    ec_view_scroll_to(&g_v, 30, 3, 40);
    CHECK(g_v.top_line == 30 && g_v.top_row == 0 && g_v.scroll_x == 40);   /* without word wrap a line is one row */
    ec_view_scroll_to(&g_v, 100000, 2, -5);
    CHECK(g_v.top_line == 100 && g_v.top_row == 0 && g_v.scroll_x == 0);   /* the empty line after the last break; never left of column 0 */
    /* with word wrap the row is one the line has */
    open_doc("aaaa bbbb  cccc\ndddd\neeee ffff  gggg\n");
    ec_view_set_wrap(&g_v, EC_WRAP_COLUMN);
    g_v.wrap_col = 9;
    ec_view_scroll_to(&g_v, 0, 1, 0);
    CHECK(g_v.top_line == 0 && g_v.top_row == 1);
    ec_view_scroll_to(&g_v, 1, 1, 0);
    CHECK(g_v.top_line == 1 && g_v.top_row == 0);                          /* "dddd" has the one row */
    ec_view_scroll_to(&g_v, 2, 7, 0);
    CHECK(g_v.top_line == 2 && g_v.top_row == 0);

    /* Undo/Redo to Last Save: the caret is where the step it stops at had it */
    open_doc("one");
    at(3);
    ec_view_type(&g_v, " two", 4);
    ec_doc_mark_saved(&g_doc);
    ec_view_type(&g_v, "!", 1);
    ec_view_type(&g_v, "!", 1);
    CHECK(is_text("one two!!") && g_doc.modified);
    CHECK(ec_view_to_saved(&g_v) == EC_SAVED_UNDONE && is_text("one two") && !g_doc.modified && g_v.caret == strlen("one two"));
    CHECK(ec_view_to_saved(&g_v) == EC_SAVED_ALREADY && !g_doc.modified);
    CHECK(ec_view_redo(&g_v) && is_text("one two!!") && g_doc.modified && g_v.caret == strlen("one two!!"));
    CHECK(ec_view_undo(&g_v) && ec_view_undo(&g_v) && is_text("one") && g_doc.modified);   /* "one" is the text it began as */
    CHECK(ec_view_to_saved(&g_v) == EC_SAVED_REDONE && is_text("one two") && !g_doc.modified && g_v.caret == strlen("one two"));
    /* a selection made since is gone afterwards, as after undo and redo */
    ec_view_redo(&g_v);
    ec_view_select(&g_v, 0, 3);
    CHECK(ec_view_to_saved(&g_v) == EC_SAVED_UNDONE && g_v.caret == strlen("one two") && g_v.anchor == g_v.caret);
    ec_view_set_wrap(&g_v, EC_WRAP_OFF);
}

static void test_line_commands(void) {
    /* trailing blanks */
    open_doc("a  \nb\t \tc  \n");
    at(1);
    CHECK(ec_view_map_lines(&g_v, EC_LINES_TRIM_TRAILING) && is_text("a\nb\t \tc\n"));
    CHECK(!ec_view_map_lines(&g_v, EC_LINES_TRIM_TRAILING));       /* nothing left to do */
    CHECK(ec_view_undo(&g_v) && is_text("a  \nb\t \tc  \n"));
    open_doc(" a \n b \n");
    ec_view_select(&g_v, 0, 3);                                      /* the first line only */
    CHECK(ec_view_map_lines(&g_v, EC_LINES_TRIM_TRAILING) && is_text(" a\n b \n"));

    /* tabs and spaces: a tab stop every 4 columns */
    open_doc("\ta\nb\tc\n");
    CHECK(ec_view_map_lines(&g_v, EC_LINES_TABS_TO_SPACES) && is_text("    a\nb   c\n"));
    open_doc("\ta\tb\n");
    CHECK(ec_view_map_lines(&g_v, EC_LINES_LEADING_TABS_TO_SPACES) && is_text("    a\tb\n"));
    open_doc("    a\nb   c\n   x\n");                                /* blanks from one stop to the next make a tab; the rest stay blanks */
    CHECK(ec_view_map_lines(&g_v, EC_LINES_SPACES_TO_TABS) && is_text("\ta\nb\tc\n   x\n"));
    open_doc("  \tx\ty\n");
    CHECK(!ec_view_map_lines(&g_v, EC_LINES_LEADING_SPACES_TO_TABS) && is_text("  \tx\ty\n"));   /* already as tight as it gets */
    open_doc("    a\n  b\n");
    CHECK(ec_view_map_lines(&g_v, EC_LINES_STRIP_LEADING) && is_text("a\nb\n"));

    /* blank and duplicated lines */
    open_doc("a\n\n  \nb\na\n\t\n");
    CHECK(ec_view_map_lines(&g_v, EC_LINES_DROP_BLANK) && is_text("a\nb\na\n"));
    open_doc("a\nb\na\nc\nb\n");
    at(7);                                                           /* on the last b: a duplicate, which goes */
    CHECK(ec_view_map_lines(&g_v, EC_LINES_DROP_DUPLICATES) && is_text("a\nb\nc\n"));
    CHECK(g_v.caret == 5);                                           /* the caret is on the line that took its place */
    open_doc("x\nx\n");
    at(0);
    CHECK(ec_view_map_lines(&g_v, EC_LINES_DROP_DUPLICATES) && is_text("x\n") && g_v.caret == 0);

    /* in the other order */
    open_doc("1\n2\n3\n");
    at(4);                                                           /* on the 3 */
    CHECK(ec_view_map_lines(&g_v, EC_LINES_REVERSE) && is_text("3\n2\n1\n") && g_v.caret == 0);

    /* indentation: the lines of a selection, else the caret's line; blank lines stay as they are */
    open_doc("a\n\n  b\n");
    ec_view_select_all(&g_v);
    CHECK(ec_view_indent(&g_v, 1) && is_text("    a\n\n      b\n"));
    CHECK(ec_view_indent(&g_v, -1) && is_text("a\n\n  b\n"));
    open_doc("a\nb\n");
    at(2);                                                           /* on the b: the caret's line is the one indented */
    CHECK(ec_view_indent(&g_v, 2) && is_text("a\n        b\n") && g_v.caret == 10);
    CHECK(ec_view_indent(&g_v, -1) && is_text("a\n    b\n") && g_v.caret == 6);
    open_doc("  a\n   b\n    c\nx\n");                               /* fewer blanks than a tab stop are one level too */
    ec_view_select_all(&g_v);
    CHECK(ec_view_indent(&g_v, -1) && is_text("a\nb\nc\nx\n"));
    open_doc("a\n\tb\n");
    at(2);
    g_v.use_tabs = true;
    CHECK(ec_view_indent(&g_v, -1) && is_text("a\nb\n"));
    open_doc("a\nb\n");
    at(1);
    g_v.use_tabs = true;
    CHECK(ec_view_indent(&g_v, 1) && is_text("\ta\nb\n") && g_v.caret == 2);
    g_v.use_tabs = false;

    /* joining lines */
    open_doc("ab\ncd\nef\n");
    at(3);
    CHECK(ec_view_join_lines(&g_v) && is_text("ab\ncdef\n") && g_v.caret == 5);   /* the caret's line and the next; the caret where they met */
    open_doc("ab\ncd\nef\n");
    ec_view_select(&g_v, 0, 7);
    CHECK(ec_view_join_lines(&g_v) && is_text("abcdef\n"));
    open_doc("ab\n");
    at(1);
    CHECK(ec_view_join_lines(&g_v) && is_text("ab"));               /* with the empty line after it: the line break goes */

    /* the kind of line break */
    open_doc("a\r\nb\nc\r");
    at(5);
    CHECK(ec_view_set_eol(&g_v, EC_EOL_LF) && is_text("a\nb\nc\n") && g_doc.eol == EC_EOL_LF && g_v.caret == 4);
    CHECK(ec_view_set_eol(&g_v, EC_EOL_CRLF) && is_text("a\r\nb\r\nc\r\n") && g_doc.eol == EC_EOL_CRLF);
    CHECK(!ec_view_set_eol(&g_v, EC_EOL_CRLF));                     /* already */
    CHECK(ec_view_undo(&g_v) && is_text("a\nb\nc\n"));

    /* read only */
    open_doc("a\n");
    g_doc.read_only = true;
    CHECK(!ec_view_map_lines(&g_v, EC_LINES_REVERSE) && !ec_view_indent(&g_v, 1) && !ec_view_join_lines(&g_v) && !ec_view_set_eol(&g_v, EC_EOL_LF));

    /* a wide character takes two columns: a, the wide one at 1-3, b at 4 */
    g_doc.read_only = false;
    open_doc("a\xe6\x97\xa5" "b");
    CHECK(ec_view_col(&g_v, 1) == 1 && ec_view_col(&g_v, 4) == 3 && ec_view_col(&g_v, 5) == 4);
    CHECK(ec_view_pos_at(&g_v, 0, 2) == 1 && ec_view_pos_at(&g_v, 0, 3) == 4);
}

static void test_more_line_commands(void) {
    /* split at the last blank before the column; a hard break without one */
    open_doc("aaa bbb ccc");
    CHECK(ec_view_split_lines(&g_v, 8) && is_text("aaa bbb\nccc") && g_v.caret == 0);
    CHECK(ec_view_undo(&g_v) && is_text("aaa bbb ccc"));
    open_doc("abcdefghijkl");
    CHECK(ec_view_split_lines(&g_v, 5) && is_text("abcde\nfghij\nkl"));
    CHECK(!ec_view_split_lines(&g_v, 5));            /* already split: no step */
    open_doc("short");
    CHECK(!ec_view_split_lines(&g_v, 80));

    /* reformat: the lines of the selection join into paragraphs, blanks separate them */
    open_doc("aaa\nbb cc\n\nddd ee");
    CHECK(ec_view_reformat(&g_v, 6) && is_text("aaa bb\ncc\n\nddd ee"));
    CHECK(ec_view_undo(&g_v) && is_text("aaa\nbb cc\n\nddd ee"));

    /* line comments, at the start and at the indent; blanks stay.
     * Comment and Uncomment work on the selection, or the caret's line. */
    open_doc("int x;\n\ny();");
    ec_view_select_all(&g_v);
    CHECK(ec_view_line_comment(&g_v, "//", false) && is_text("//int x;\n\n//y();"));
    ec_view_select_all(&g_v);
    CHECK(ec_view_line_uncomment(&g_v, "//") && is_text("int x;\n\ny();"));
    CHECK(!ec_view_line_uncomment(&g_v, "//"));      /* nothing to remove */
    open_doc("  x;\ny();");
    ec_view_select_all(&g_v);
    CHECK(ec_view_line_comment(&g_v, "#", true) && is_text("  #x;\n#y();"));
    ec_view_select_all(&g_v);
    CHECK(ec_view_line_uncomment(&g_v, "#") && is_text("  x;\ny();"));
    open_doc("just one line");
    CHECK(ec_view_line_comment(&g_v, "//", false) && is_text("//just one line"));   /* the caret's line alone */

    /* align: the selection, or the caret's line */
    open_doc("ab\nabc\n");
    ec_view_select_all(&g_v);
    CHECK(ec_view_align(&g_v, EC_ALIGN_RIGHT, 8) && is_text("      ab\n     abc\n"));
    open_doc("ab\nabc\n");
    ec_view_select_all(&g_v);
    CHECK(ec_view_align(&g_v, EC_ALIGN_CENTER, 8) && is_text("   ab\n  abc\n"));
    open_doc("ab\nabc\n");
    CHECK(!ec_view_align(&g_v, EC_ALIGN_LEFT, 8));   /* nothing to strip: no step */
    open_doc("  x\ny\n");
    ec_view_select_all(&g_v);
    CHECK(ec_view_align(&g_v, EC_ALIGN_LEFT, 8) && is_text("x\ny\n"));
    open_doc("x = 1\nlonger = 2\nz = 3");
    ec_view_select_all(&g_v);
    CHECK(ec_view_align(&g_v, EC_ALIGN_EQUAL_SIGNS, 0) && is_text("x      = 1\nlonger = 2\nz      = 3"));   /* every '=' at column 7 */
    open_doc("no marks\nneither\n");
    CHECK(!ec_view_align(&g_v, EC_ALIGN_EQUAL_SIGNS, 0));   /* no '=' in the caret's line */

    /* duplicates */
    open_doc("abc\n");
    at(4);
    CHECK(ec_view_duplicate_char(&g_v) && is_text("abc\na") && g_v.caret == 5);
    open_doc("ab\nxyz");
    at(6);                                            /* the caret is at the end of "xyz": the line above ends at column 2 */
    CHECK(!ec_view_duplicate_char(&g_v));
    open_doc("ab");
    at(1);
    CHECK(!ec_view_duplicate_char(&g_v));            /* the first line has no line above it */
    open_doc("hello world");
    ec_view_select(&g_v, 6, 11);
    CHECK(ec_view_duplicate_selection(&g_v) && is_text("hello worldworld") && sel_is(11, 16));
    open_doc("hello world");
    at(0);
    CHECK(!ec_view_duplicate_selection(&g_v));       /* nothing selected */

    /* paste as column */
    open_doc("abc\nlonger line\nx");
    at(2);
    strcpy(g_clip, "A1\nB2\nC3");
    CHECK(ec_view_paste_column(&g_v) && is_text("abA1c\nloB2nger line\nx C3"));   /* "x" is shorter than the column: blanks up to it */
    open_doc("a\nb");
    at(1);
    strcpy(g_clip, "X\nY\nZ");
    CHECK(ec_view_paste_column(&g_v) && is_text("aX\nbY\n Z"));   /* new lines under the text, blanks up to the column */

    /* marked lines */
    open_doc("a\nb\nc\nd");
    at(2);                                           /* line 1 */
    CHECK(ec_doc_marker_toggle(&g_doc, ec_view_caret_line(&g_v)) && ec_doc_marker_count(&g_doc) == 1);
    at(6);                                           /* line 3 */
    CHECK(ec_doc_marker_toggle(&g_doc, ec_view_caret_line(&g_v)) && ec_doc_marker_count(&g_doc) == 2);
    CHECK(ec_view_delete_lines_where(&g_v, true) && is_text("a\nc") && ec_doc_marker_count(&g_doc) == 0);
    at(0);
    CHECK(!ec_view_delete_lines_where(&g_v, true));  /* no markers: nothing to delete */
    open_doc("x\ny\nx\nz\ny");
    CHECK(ec_view_mark_duplicates(&g_v) && ec_doc_marker_count(&g_doc) == 4);
    CHECK(ec_doc_marker_has(&g_doc, 0) && ec_doc_marker_has(&g_doc, 1) && ec_doc_marker_has(&g_doc, 2) && ec_doc_marker_has(&g_doc, 4));
    CHECK(ec_view_delete_lines_where(&g_v, true) && is_text("z"));
}

static void test_transforms(void) {
    open_doc("hello");
    ec_view_select_all(&g_v);
    CHECK(ec_view_transform(&g_v, EC_TEXT_BASE64_ENCODE) && is_text("aGVsbG8=") && g_v.caret == 0);
    CHECK(ec_view_transform(&g_v, EC_TEXT_BASE64_DECODE) && is_text("hello"));
    open_doc("hi!");
    ec_view_select_all(&g_v);
    CHECK(ec_view_transform(&g_v, EC_TEXT_BASE64_ENCODE) && is_text("aGkh"));
    open_doc("a");                                   /* one character is not a Base64 group */
    ec_view_select_all(&g_v);
    CHECK(!ec_view_transform(&g_v, EC_TEXT_BASE64_DECODE) && is_text("a"));
    open_doc("aGVs\nbG8=");                          /* blanks between the groups are skipped */
    ec_view_select_all(&g_v);
    CHECK(ec_view_transform(&g_v, EC_TEXT_BASE64_DECODE) && is_text("hello"));
    open_doc("a b/c~");
    ec_view_select_all(&g_v);
    CHECK(ec_view_transform(&g_v, EC_TEXT_URL_ENCODE) && is_text("a%20b%2Fc~"));
    CHECK(ec_view_transform(&g_v, EC_TEXT_URL_DECODE) && is_text("a b/c~"));
    open_doc("%41B%7C");
    ec_view_select_all(&g_v);
    CHECK(ec_view_transform(&g_v, EC_TEXT_URL_DECODE) && is_text("AB|"));
    open_doc("100%");
    ec_view_select_all(&g_v);
    CHECK(!ec_view_transform(&g_v, EC_TEXT_URL_DECODE) && is_text("100%"));
    open_doc("");
    at(0);
    CHECK(!ec_view_transform(&g_v, EC_TEXT_URL_ENCODE));
}

/* ---------------------------------------------------------- matching ---- */

/* where `sub` is in `text` */
static size_t where(const char *text, const char *sub) {
    const char *p = strstr(text, sub);
    return p ? (size_t)(p - text) : (size_t)-1;
}

static void test_line_and_number_commands(void) {
    const char *mixed = "one\r\ntwo\nthree";
    open_doc(mixed);
    at(where(mixed, "two"));
    CHECK(ec_view_map_lines(&g_v, EC_LINES_REVERSE) && is_text("three\r\ntwo\none"));
    CHECK(ec_view_undo(&g_v) && is_text(mixed));
    ec_view_select(&g_v, strlen(mixed), where(mixed, "two"));
    CHECK(ec_view_map_lines(&g_v, EC_LINES_REVERSE) && is_text("one\r\nthree\ntwo"));
    CHECK(ec_view_undo(&g_v) && is_text(mixed));
    CHECK(ec_view_type(&g_v, "x", 1) && ec_view_undo(&g_v) && is_text(mixed));
    open_doc("  first  \r\n\tsecond\n\n  中文\t\r\n");
    ec_view_select_all(&g_v);
    CHECK(ec_view_join_lines_spaces(&g_v) && is_text("  first second 中文\t\r\n"));
    CHECK(g_v.caret == strlen("  first"));
    CHECK(ec_view_undo(&g_v));
    open_doc("a\nb\nc");
    CHECK(ec_view_join_lines_spaces(&g_v) && is_text("a b\nc"));
    g_doc.read_only = true;
    CHECK(!ec_view_join_lines_spaces(&g_v));
    const char *amounts = "total 1,234.50, -34.5\n.1 .2 +2e2";
    open_doc(amounts);
    at(where(amounts, ",234"));
    CHECK(ec_view_select_number(&g_v) && sel_is(where(amounts, "1,"), where(amounts, ", -")));
    at(where(amounts, ".50"));
    CHECK(ec_view_select_number(&g_v) && sel_is(where(amounts, "1,"), where(amounts, ", -")));
    char sum[150];
    size_t count;
    g_doc.read_only = true;
    ec_view_select(&g_v, strlen(amounts), 0);
    CHECK(ec_view_sum(&g_v, sum, sizeof sum, &count) == EC_SUM_OK && count == 5 && !strcmp(sum, "1400.3"));
    CHECK(g_v.anchor == strlen(amounts) && !g_v.caret && !g_doc.modified);
    open_doc("9007199254740993 -9007199254740992 -1.125");
    ec_view_select_all(&g_v);
    CHECK(ec_view_sum(&g_v, sum, sizeof sum, &count) == EC_SUM_OK && !strcmp(sum, "-0.125"));
    open_doc("1,2,3 -6");
    ec_view_select_all(&g_v);
    CHECK(ec_view_sum(&g_v, sum, sizeof sum, &count) == EC_SUM_OK && !strcmp(sum, "0"));
    open_doc("1e1000");
    CHECK(ec_view_sum(&g_v, sum, sizeof sum, &count) == EC_SUM_EMPTY);
    ec_view_select_all(&g_v);
    CHECK(ec_view_sum(&g_v, sum, sizeof sum, &count) == EC_SUM_RANGE);
    open_doc("foo123.45");
    at(where("foo123.45", "123"));
    CHECK(!ec_view_select_number(&g_v));
    open_doc("aa 12 88\nbb 25 99");
    ec_view_column_start(&g_v, 0, (int)strlen("aa "));
    ec_view_column_to(&g_v, 1, (int)strlen("bb 25"));
    ec_view_column_finish(&g_v);
    CHECK(ec_view_sum(&g_v, sum, sizeof sum, &count) == EC_SUM_OK && count == 2 && !strcmp(sum, "37"));
    open_doc("42 42 420");
    CHECK(ec_view_select_word_all(&g_v) == 2);
    CHECK(ec_view_sum(&g_v, sum, sizeof sum, &count) == EC_SUM_OK && !strcmp(sum, "84"));
}

static void test_utilities(void) {
    const char *html = "before <p title='a>b'>中文<!-- <b> -->&amp;</p> after";
    open_doc(html);
    size_t a = where(html, "<p"), b = where(html, " after");
    ec_view_select(&g_v, b, a);
    CHECK(ec_view_transform(&g_v, EC_TEXT_STRIP_HTML) && is_text("before 中文&amp; after"));
    CHECK(ec_view_undo(&g_v) && is_text(html) && g_v.anchor == b && g_v.caret == a);
    open_doc("2 < 3 > 1<br/>x <unfinished");
    CHECK(ec_view_transform(&g_v, EC_TEXT_STRIP_HTML) && is_text("2 < 3 > 1x <unfinished"));
    open_doc("<br>");
    CHECK(ec_view_transform(&g_v, EC_TEXT_STRIP_HTML) && is_text(""));
    open_doc("Été ß Ä Ö ü ñ 中文 &amp;");
    CHECK(ec_view_transform(&g_v, EC_TEXT_ANSI_TO_ENTITY) && is_text("&Eacute;t&eacute; &szlig; &Auml; &Ouml; &uuml; &ntilde; 中文 &amp;"));
    CHECK(ec_view_transform(&g_v, EC_TEXT_ENTITY_TO_ANSI) && is_text("Été ß Ä Ö ü ñ 中文 &amp;"));
    open_doc("&#233; &#xC4; &bogus; &#xD800; &ouml");
    CHECK(ec_view_transform(&g_v, EC_TEXT_ENTITY_TO_ANSI) && is_text("é Ä &bogus; &#xD800; &ouml"));
    const char *json = "{\"a\":[true,false,null,-0.01E+3],\"b\":{},\"a\":\"\\\",[]\\u0020\"}\r\n";
    open_doc(json);
    g_v.tab_size = 2;
    g_v.use_tabs = false;
    CHECK(ec_view_transform(&g_v, EC_TEXT_JSON_BEAUTIFY));
    CHECK(is_text("{\r\n  \"a\": [\r\n    true,\r\n    false,\r\n    null,\r\n    -0.01E+3\r\n  ],\r\n  \"b\": {},\r\n  \"a\": \"\\\",[]\\u0020\"\r\n}\r\n"));
    CHECK(!ec_view_transform(&g_v, EC_TEXT_JSON_BEAUTIFY));
    CHECK(ec_view_undo(&g_v) && is_text(json));
    open_doc("[[],{}]");
    g_v.use_tabs = true;
    CHECK(ec_view_transform(&g_v, EC_TEXT_JSON_BEAUTIFY) && is_text("[\n\t[],\n\t{}\n]"));
    static const char *const bad[] = { "[1,]", "{\"a\":1,}", "true false", "01", "1.e2", "[1e+]", "{a:1}", "[1", "\"\\uD800\"", "\"\\q\"", "\"a\nb\"" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        open_doc(bad[i]);
        ec_view_select_all(&g_v);
        CHECK(!ec_view_transform(&g_v, EC_TEXT_JSON_BEAUTIFY) && is_text(bad[i]));
        CHECK(!ec_doc_can_undo(&g_doc) && !g_doc.modified && sel_is(0, strlen(bad[i])));
    }
    open_doc("\"\\u4e2d\\u6587\\n\\uD83D\\uDE00\\t\\/\\\\\\\"\"");
    CHECK(ec_view_transform(&g_v, EC_TEXT_JSON_UNESCAPE) && is_text("中文\n😀\t/\\\""));
    open_doc("a\\tb\\nc");
    CHECK(ec_view_transform(&g_v, EC_TEXT_JSON_UNESCAPE) && is_text("a\tb\nc"));
    open_doc("\\uDC00");
    CHECK(!ec_view_transform(&g_v, EC_TEXT_JSON_UNESCAPE) && !ec_doc_can_undo(&g_doc));
    open_doc("\"\"");
    CHECK(ec_view_transform(&g_v, EC_TEXT_JSON_UNESCAPE) && is_text(""));
    open_doc("<b>x</b>");
    CHECK(ec_view_transform(&g_v, EC_TEXT_STRIP_HTML) && is_text("x"));
    CHECK(ec_view_undo(&g_v) && is_text("<b>x</b>"));
    CHECK(ec_view_type(&g_v, "!", 1) && ec_view_undo(&g_v) && is_text("<b>x</b>"));
    open_doc("<b>x</b>");
    g_doc.read_only = true;
    CHECK(!ec_view_transform(&g_v, EC_TEXT_STRIP_HTML) && is_text("<b>x</b>"));
}

static void test_indent_paste(void) {
    const char *base = "before\r\n\t  target";
    open_doc(base);
    size_t pos = where(base, "target");
    ec_view_select(&g_v, strlen(base), pos);
    g_v.indent_on_paste = true;
    strcpy(g_clip, "  one\n    two\r\n\r  three\n");
    CHECK(ec_view_paste(&g_v) && is_text("before\r\n\t  one\r\n\t    two\r\n\r\n\t  three\r\n"));
    CHECK(ec_view_undo(&g_v) && is_text(base) && g_v.anchor == strlen(base) && g_v.caret == pos);
    strcpy(g_clip, "  single");
    CHECK(ec_view_paste(&g_v) && is_text("before\r\n\t    single"));
    CHECK(ec_view_undo(&g_v) && is_text(base));
    g_v.indent_on_paste = false;
    strcpy(g_clip, "  one\ntwo");
    CHECK(ec_view_paste(&g_v) && is_text("before\r\n\t    one\r\ntwo"));
    open_doc("  call(");
    at(g_doc.len);
    g_v.indent_on_paste = true;
    strcpy(g_clip, "a\n b");
    CHECK(ec_view_paste(&g_v) && is_text("  call(a\n   b"));
    CHECK(ec_view_undo(&g_v) && is_text("  call("));
}

static void test_select_word_all(void) {
    static const char words[] = "id ID id_ idx\r\nid. id";
    static const char changed[] = "索引 ID id_ idx\r\n索引. 索引";
    size_t primary = where(words, "id.");
    open_doc(words);
    at(primary);
    CHECK(ec_view_select_word_all(&g_v) == 3 && sel_is(primary, primary + strlen("id")));
    CHECK(ec_view_copy(&g_v) && !strcmp(g_clip, "id\r\nid\r\nid"));
    CHECK(ec_view_type(&g_v, "索引", strlen("索引")) && is_text(changed));
    CHECK(g_v.caret == where(changed, ". ") && ec_view_word_count(&g_v) == 3);
    CHECK(ec_view_type(&g_v, "2", strlen("2")) && is_text("索引2 ID id_ idx\r\n索引2. 索引2"));
    CHECK(ec_view_undo(&g_v) && is_text(changed) && !ec_view_word_count(&g_v));
    CHECK(ec_view_undo(&g_v) && is_text(words) && sel_is(primary, primary + strlen("id")));
    CHECK(ec_view_redo(&g_v) && is_text(changed) && g_v.caret == where(changed, ". "));
    CHECK(ec_view_undo(&g_v) && ec_view_type(&g_v, "X", strlen("X")) && is_text("id ID id_ idx\r\nX. id"));
    CHECK(ec_view_undo(&g_v) && is_text(words) && g_v.caret <= g_doc.len);
    CHECK(ec_view_select_word_all(&g_v) == 3);
    CHECK(ec_view_cut(&g_v) && is_text(" ID id_ idx\r\n. ") && !strcmp(g_clip, "id\r\nid\r\nid"));
    CHECK(ec_view_undo(&g_v) && is_text(words));
    open_doc("中文 中文词 中文");
    at(g_doc.len);
    CHECK(ec_view_select_word_all(&g_v) == 2);
    g_doc.read_only = true;
    CHECK(!ec_view_delete(&g_v) && !ec_view_type(&g_v, "!", 1) && ec_view_word_count(&g_v) == 2);
    g_doc.read_only = false;
    strcpy(g_clip, "x");
    CHECK(ec_view_paste(&g_v) && is_text("x 中文词 x"));
    at(0);
    CHECK(!ec_view_word_count(&g_v) && ec_view_select_word_all(&g_v) == 2);
    CHECK(ec_doc_insert(&g_doc, g_doc.len, "!", 1) && !ec_view_word_count(&g_v));
    open_doc("id id id");
    at(g_doc.len);
    CHECK(ec_view_select_word_all(&g_v) == 3 && ec_view_type(&g_v, "中", strlen("中")));
    CHECK(ec_view_backspace(&g_v) && is_text("  ") && ec_view_word_count(&g_v) == 3);
    CHECK(ec_view_delete(&g_v) && is_text("") && ec_view_word_count(&g_v) == 1 && g_v.caret == 0);
    CHECK(ec_view_undo(&g_v) && is_text("  "));
    CHECK(ec_view_undo(&g_v) && is_text("中 中 中"));
    CHECK(ec_view_undo(&g_v) && is_text("id id id"));
    CHECK(ec_view_select_word_all(&g_v) == 3);
    strcpy(g_clip, "prefix:");
    CHECK(ec_view_cut_append(&g_v) && !strcmp(g_clip, "prefix:id\nid\nid") && is_text("  "));
    open_doc("  abc  ");
    CHECK(!ec_view_select_word_all(&g_v));
    at(where("  abc  ", "abc"));
    CHECK(ec_view_select_word_all(&g_v) == 1);
    ec_view_column_begin(&g_v, false);
    CHECK(!ec_view_word_count(&g_v));
}

static void test_fill_selection(void) {
    static const char original[] = "skip\r\n\talpha\r\n\rbravo\nlast";
    static const char filled[] = "skip\r\n前\t\talpha\r\n前\t\r前\tbravo\nlast";
    size_t anchor = where(original, "last"), caret = where(original, "alpha");

    open_doc(original);
    CHECK(!ec_view_fill_selection(&g_v, "x"));
    ec_view_select(&g_v, anchor, caret);                /* backward, ending at the next line's start */
    CHECK(!ec_view_fill_selection(&g_v, ""));
    CHECK(!ec_view_fill_selection(&g_v, "x\ny"));
    CHECK(!ec_view_fill_selection(&g_v, "x\ry"));
    CHECK(!ec_view_fill_selection(&g_v, "\xff"));
    g_doc.read_only = true;
    CHECK(!ec_view_fill_selection(&g_v, "x"));
    g_doc.read_only = false;
    CHECK(is_text(original) && !ec_doc_can_undo(&g_doc));
    ec_doc_marker_set(&g_doc, ec_doc_line_of(&g_doc, caret), true);
    ec_doc_marker_set(&g_doc, ec_doc_line_of(&g_doc, where(original, "bravo")), true);

    CHECK(ec_view_fill_selection(&g_v, "前\t"));
    CHECK(is_text(filled));
    CHECK(g_v.anchor == where(filled, "last") && g_v.caret == where(filled, "alpha"));
    CHECK(ec_doc_marker_has(&g_doc, ec_doc_line_of(&g_doc, where(filled, "alpha"))));
    CHECK(ec_doc_marker_has(&g_doc, ec_doc_line_of(&g_doc, where(filled, "bravo"))));
    CHECK(ec_view_undo(&g_v) && is_text(original) && !ec_doc_can_undo(&g_doc));
    CHECK(g_v.anchor == anchor && g_v.caret == caret);
    CHECK(ec_doc_marker_has(&g_doc, ec_doc_line_of(&g_doc, where(original, "bravo"))));
    CHECK(ec_view_redo(&g_v) && is_text(filled));
    CHECK(g_v.anchor == where(filled, "last") && g_v.caret == where(filled, "alpha"));

    open_doc("alpha\nbeta");
    ec_view_select_all(&g_v);
    CHECK(ec_view_fill_selection(&g_v, "[ ") && is_text("[ alpha\n[ beta"));
    CHECK(sel_is(0, strlen("[ alpha\n[ beta")));
}

static void select_column(size_t first, int left, size_t last, int right) {
    ec_view_column_start(&g_v, first, left);
    ec_view_column_to(&g_v, last, right);
    ec_view_column_finish(&g_v);
}

static void test_column_selection(void) {
    size_t first, last;
    int left, right;
    open_doc("abcd\r\na\r\nxyzw\r\n");
    ec_doc_marker_set(&g_doc, 1, true);
    select_column(2, 3, 0, 1);                         /* reversed endpoints */
    CHECK(ec_view_column_range(&g_v, &first, &left, &last, &right));
    CHECK(first == 0 && last == 2 && left == 1 && right == 3);
    CHECK(!ec_view_has_sel(&g_v));
    CHECK(ec_view_copy(&g_v) && strcmp(g_clip, "bc\r\n  \r\nyz") == 0);
    CHECK(ec_view_fill_column(&g_v, "中", EC_FILL_REPLACE));
    CHECK(is_text("a中d\r\na中\r\nx中w\r\n"));
    CHECK(ec_doc_marker_has(&g_doc, 1));
    CHECK(ec_view_undo(&g_v) && is_text("abcd\r\na\r\nxyzw\r\n"));
    CHECK(!ec_doc_can_undo(&g_doc) && ec_doc_marker_has(&g_doc, 1));
    CHECK(ec_view_redo(&g_v) && is_text("a中d\r\na中\r\nx中w\r\n"));

    open_doc("abcdef\n\tZ\n一ก\n");
    g_v.tab_size = 4;
    select_column(0, 1, 3, 3);                         /* split tab, wide glyph, empty line */
    CHECK(ec_view_column_cells(&g_v, 2, &left, &right) && left == 0 && right == 3);
    CHECK(ec_view_copy(&g_v) && strcmp(g_clip, "bc\n  \n一ก\n  ") == 0);
    CHECK(ec_view_delete(&g_v) && is_text("adef\n  Z\n\n"));
    CHECK(ec_view_undo(&g_v) && is_text("abcdef\n\tZ\n一ก\n"));

    open_doc("a12345Z\n\nabcdefg");
    select_column(0, 1, 2, 6);
    CHECK(ec_view_fill_column(&g_v, "中", EC_FILL_REPEAT));
    CHECK(is_text("a中中 Z\n 中中 \na中中 g"));
    CHECK(ec_view_undo(&g_v));
    select_column(0, 1, 2, 6);
    CHECK(ec_view_fill_column(&g_v, ">", EC_FILL_INSERT) && is_text(">a12345Z\n>\n>abcdefg"));

    open_doc("ab\n\ncd");
    select_column(0, 1, 2, 2);
    CHECK(!ec_view_type(&g_v, "one\ntwo", strlen("one\ntwo")) && is_text("ab\n\ncd"));
    g_doc.read_only = true;
    CHECK(!ec_view_cut(&g_v) && !ec_view_delete(&g_v));
    g_doc.read_only = false;
    strcpy(g_clip, "x\r\n\rZ");
    CHECK(ec_view_paste(&g_v) && is_text("ax\n\ncZ"));
    CHECK(ec_view_undo(&g_v));
    select_column(0, 1, 2, 2);
    CHECK(ec_view_cut(&g_v) && strcmp(g_clip, "b\n \nd") == 0 && is_text("a\n\nc"));

    open_doc("abc\ndef");
    ec_view_move_to_column(&g_v, 0, 1, false);
    ec_view_column_begin(&g_v, true);
    ec_view_move_to_column(&g_v, 1, 3, false);
    ec_view_column_finish(&g_v);
    CHECK(ec_view_column_range(&g_v, &first, &left, &last, &right));
    CHECK(first == 0 && last == 1 && left == 1 && right == 3);
    ec_view_move(&g_v, 0, false);
    CHECK(ec_view_column_mode(&g_v) == EC_COLUMN_NONE);
    select_column(0, 1, 1, 1);
    CHECK(ec_view_column_mode(&g_v) == EC_COLUMN_NONE);
    select_column(0, 1, 1, 3);
    CHECK(ec_doc_insert(&g_doc, 0, "!", strlen("!")));
    CHECK(ec_view_column_mode(&g_v) == EC_COLUMN_NONE);   /* external revision invalidates the rectangle */
}

static void test_fixed_column_paste(void) {
    static const char original[] = "abcde\ncdefg\nxyz12";
    static const char pasted[] = "aXde\ncYfg\nxZ12";
    open_doc(original);
    strcpy(g_clip, "X\r\nY\nZ");
    select_column(0, 1, 2, 3);
    CHECK(ec_view_paste(&g_v) && is_text(pasted));
    CHECK(ec_view_caret_line(&g_v) == 0 && ec_view_caret_col(&g_v) == 2);
    CHECK(ec_view_undo(&g_v) && is_text(original));

    g_v.fixed_column_paste = true;
    select_column(0, 1, 2, 3);
    CHECK(ec_view_paste(&g_v) && is_text(pasted));
    CHECK(ec_view_column_mode(&g_v) == EC_COLUMN_NONE);
    CHECK(ec_view_caret_line(&g_v) == 2 && ec_view_caret_col(&g_v) == 3);
    CHECK(sel_is(where(pasted, "2"), where(pasted, "2")));
    CHECK(ec_view_undo(&g_v) && is_text(original) && !ec_doc_can_undo(&g_doc));
    CHECK(sel_is(where(original, "12"), where(original, "12")));
    CHECK(ec_view_redo(&g_v) && is_text(pasted) && sel_is(where(pasted, "2"), where(pasted, "2")));

    open_doc("abcd\nxy");
    g_v.fixed_column_paste = true;
    g_v.allow_virtual_space = true;
    select_column(1, 1, 0, 4);                         /* the active end is above the origin */
    strcpy(g_clip, "A\n界");
    CHECK(ec_view_paste_column(&g_v) && is_text("aA\nx界"));
    CHECK(ec_view_caret_line(&g_v) == 0 && ec_view_caret_col(&g_v) == 4 && ec_view_virtual_cells(&g_v) == 2);
    CHECK(g_v.caret == strlen("aA"));

    open_doc("abcd\nxy");
    g_v.fixed_column_paste = true;
    select_column(1, 1, 0, 4);
    strcpy(g_clip, "A\n界");
    g_doc.read_only = true;
    CHECK(!ec_view_paste(&g_v) && is_text("abcd\nxy"));
    CHECK(ec_view_column_mode(&g_v) == EC_COLUMN_SELECTED && !ec_doc_can_undo(&g_doc));
    g_doc.read_only = false;
    CHECK(ec_view_paste(&g_v) && is_text("aA\nx界"));
    CHECK(ec_view_caret_line(&g_v) == 0 && g_v.caret == strlen("aA") && ec_view_caret_col(&g_v) == 2);

    open_doc("abcde\nxyz12");
    g_v.fixed_column_paste = true;
    select_column(0, 1, 1, 3);
    CHECK(ec_view_type(&g_v, "!", strlen("!")) && is_text("a!de\nx!12"));
    CHECK(ec_view_caret_line(&g_v) == 0 && ec_view_caret_col(&g_v) == 2);
    strcpy(g_clip, "+");
    CHECK(ec_view_paste(&g_v) && is_text("a!+de\nx!12") && ec_view_caret_col(&g_v) == 3);
}

static void test_matching(void) {
    static const char stx[] = "#TITLE=T\n#QUOTATION1='\n#QUOTATION2=\"\n#LINECOMMENT=//\n#COMMENTON=/*\n#COMMENTOFF=*/\n#CASE=y\n#KEYWORD=K\nif\n";
    static const char code[] = "if (a[0] == \"(\") { f(\"x\"); }";
    static const char html[] = "<div id=x><p>hello</p><br/><div>n</div></div>";
    ec_syntax syn;
    ec_lexer lx, none = { NULL, NULL };
    ec_lex_cache cache;
    size_t from, to, oa, ob, ca, cb, last = strlen(code) - 1;
    char err[128] = "";
    ec_syntax_init(&syn);
    CHECK(ec_syntax_parse(&syn, stx, strlen(stx), err, sizeof err));
    memset(&cache, 0, sizeof cache);
    lx.syn = &syn;
    lx.host = NULL;

    /* brackets: the one at the caret, or the one just before it */
    open_doc(code);
    at(where(code, "(a"));
    CHECK(!ec_view_find_bracket(&g_v, NULL, NULL, &from, &to, 0));                 /* without a lexer the ( in the string is counted: the one at the caret never closes */
    CHECK(ec_view_find_bracket(&g_v, &lx, &cache, &from, &to, 0) && from == where(code, "(a") && to == where(code, "\") {") + 1);
    at(strlen(code));                                                              /* after the last bracket, the } */
    CHECK(ec_view_find_bracket(&g_v, &lx, &cache, &from, &to, 0) && from == last && to == where(code, ") {") + 2);
    CHECK(ec_view_find_bracket(&g_v, NULL, NULL, &from, &to, 0) && from == last && to == where(code, ") {") + 2);
    at(where(code, "0]"));                                                     /* on the 0: the [ before the caret */
    CHECK(ec_view_find_bracket(&g_v, &lx, &cache, &from, &to, 0) && from == where(code, "[0") && to == where(code, "0]") + 1);
    at(where(code, ") {") + 2);
    CHECK(ec_view_find_bracket(&g_v, &lx, &cache, &from, &to, 0) && from == where(code, ") {") + 2 && to == where(code, "; }") + 2);
    CHECK(ec_view_select_bracket(&g_v, &lx, &cache) && sel_is(where(code, ") {") + 2, where(code, "; }") + 3));
    CHECK(ec_view_match_bracket(&g_v, &lx, &cache) && g_v.caret == where(code, ") {") + 2);   /* onto the opening bracket */
    CHECK(ec_view_match_bracket(&g_v, &lx, &cache) && g_v.caret == where(code, "; }") + 3);   /* and past the closing one again */
    /* a bracket in a comment, or one that has no partner */
    open_doc("f(); // (x)");
    at(strlen("f(); // (x)"));
    CHECK(!ec_view_find_bracket(&g_v, &lx, &cache, &from, &to, 0));
    at(where("f(); // (x)", "(x"));
    CHECK(!ec_view_find_bracket(&g_v, &lx, &cache, &from, &to, 0));
    open_doc("if (x");
    at(3);
    CHECK(!ec_view_find_bracket(&g_v, &lx, &cache, &from, &to, 0));
    /* over line breaks, and past a comment that runs over them */
    open_doc("a( /* ( */\n  b\n)");
    at(1);
    CHECK(ec_view_find_bracket(&g_v, &lx, &cache, &from, &to, 0) && to == where("a( /* ( */\n  b\n)", "\n)") + 1);
    open_doc("a( /* (\n */ b\n)");
    at(1);
    CHECK(ec_view_find_bracket(&g_v, &lx, &cache, &from, &to, 0) && to == where("a( /* (\n */ b\n)", "\n)") + 1);
    /* the search gives up at the limit */
    open_doc("(                              )");
    at(0);
    CHECK(!ec_view_find_bracket(&g_v, NULL, NULL, &from, &to, 8) && ec_view_find_bracket(&g_v, NULL, NULL, &from, &to, 0));

    /* tags: by name, nested ones counted */
    open_doc(html);
    at(where(html, "hel"));                                                    /* in the text of <p> */
    CHECK(ec_view_find_tag(&g_v, &oa, &ob, &ca, &cb) && oa == where(html, "<p>") && ob == oa + 2 && ca == where(html, "</p>") && cb == ca + 3);
    at(where(html, "id="));                                                    /* in the opening tag */
    CHECK(ec_view_find_tag(&g_v, &oa, &ob, &ca, &cb) && oa == 0 && ob == where(html, ">") && ca == where(html, "</div></div>") + 6 && cb == ca + 5);
    at(where(html, "</p>") + 2);                                               /* in the closing tag */
    CHECK(ec_view_find_tag(&g_v, &oa, &ob, &ca, &cb) && oa == where(html, "<p>") && ca == where(html, "</p>"));
    at(where(html, ">n<") + 1);                                                /* in the inner div */
    CHECK(ec_view_find_tag(&g_v, &oa, &ob, &ca, &cb) && oa == where(html, "<div>n") && ca == where(html, "</div></div>"));
    at(where(html, "<br") + 2);
    CHECK(!ec_view_find_tag(&g_v, &oa, &ob, &ca, &cb));                        /* <br/> has no partner */
    at(where(html, "hel"));
    CHECK(ec_view_match_tag(&g_v) && g_v.caret == where(html, "<br/>"));        /* past the closing tag */
    CHECK(ec_view_match_tag(&g_v) && g_v.caret == where(html, "<p>"));          /* and back to the opening one */
    CHECK(ec_view_select_tag(&g_v) && sel_is(where(html, "<p>"), where(html, "<br/>")));
    (void)none;
    ec_lex_cache_free(&cache);
    ec_syntax_free(&syn);
}

static void test_cliptext(void) {
    static const char library[] = "\xef\xbb\xbf#TITLE=Examples\r\n#INFO\r\nnotes\r\n#SORT=y\r\n"
                                  "#T=Wrap\r\n<^^^#^!>\r\n#\r\n#T=Empty body\r\n#T=Line\rline\rmore";
    ec_clip_library clips = {0};
    CHECK(ec_clip_library_parse(&clips, library, sizeof library - 1));
    CHECK(clips.count == 3 && strcmp(clips.title, "Examples") == 0);
    if (clips.count == 3) {
        CHECK(strcmp(clips.entries[0].name, "Empty body") == 0 && strcmp(clips.entries[0].body, "Empty body") == 0);
        CHECK(strcmp(clips.entries[1].body, "line\rmore") == 0);
        CHECK(strcmp(clips.entries[2].body, "<^^^#^!>") == 0);
        open_doc("left 字 right");
        size_t pos = where("left 字 right", "字");
        ec_view_select(&g_v, pos + strlen("字"), pos);
        CHECK(ec_view_insert_clip(&g_v, clips.entries[2].body, NULL));
        CHECK(is_text("left <^#字> right") && g_v.anchor == where("left <^#字> right", ">") &&
              g_v.caret == where("left <^#字> right", "字"));
        CHECK(ec_view_undo(&g_v) && is_text("left 字 right"));
        CHECK(ec_view_redo(&g_v) && is_text("left <^#字> right"));
    }
    CHECK(!ec_clip_library_parse(&clips, "#T=invalid", strlen("#T=invalid")) && clips.count == 3);
    ec_clip_library_free(&clips);

    open_doc("");
    CHECK(ec_view_insert_clip(&g_v, "^@ ^%41 ^%1F642 ^%E4 ^%D800 ^%G", "02/03/2004"));
    CHECK(is_text("02/03/2004 A 🙂 ä ^%D800 ^%G"));
    open_doc("");
    CHECK(ec_view_insert_clip(&g_v, "^%41^!^%1F642", NULL));
    CHECK(is_text("A🙂") && g_v.caret == 1 && !ec_view_clip_step(&g_v, false));
    open_doc("");
    CHECK(ec_view_insert_clip(&g_v, "^%41", NULL) && is_text("A"));
    g_doc.read_only = true;
    CHECK(!ec_view_insert_clip(&g_v, "^%41", NULL) && is_text("A"));
    open_doc("");
    CHECK(ec_view_insert_clip(&g_v, "^@^!^%41^!", "02/03/2004"));
    CHECK(is_text("02/03/2004A"));
    CHECK(g_v.caret == strlen("02/03/2004") && ec_view_clip_step(&g_v, false));
    CHECK(g_v.caret == strlen("02/03/2004A"));

    open_doc("a\r\nb");
    at(strlen("a"));
    CHECK(ec_view_insert_clip(&g_v, "\n^!start\n^!end", NULL));
    CHECK(is_text("a\r\nstart\r\nend\r\nb") && g_v.caret == where("a\r\nstart\r\nend\r\nb", "start"));
    CHECK(ec_view_undo(&g_v) && is_text("a\r\nb"));
    g_doc.read_only = true;
    CHECK(!ec_view_insert_clip(&g_v, "x", NULL) && is_text("a\r\nb"));
}

static void test_completion(void) {
    const char *source = "pre log suffix\r\n";
    size_t start = where(source, "log"), end = where(source, " suffix");
    open_doc(source);
    at(end);
    g_v.overtype = true;
    CHECK(ec_view_complete_clip(&g_v, start, end, "call(^!)\n^!;", NULL, true));
    CHECK(is_text("pre call()\r\n; suffix\r\n") && sel_is(strlen("pre call("), strlen("pre call(")) && g_v.overtype);
    CHECK(ec_view_undo(&g_v) && is_text(source) && sel_is(end, end));
    CHECK(ec_view_redo(&g_v) && is_text("pre call()\r\n; suffix\r\n") && g_v.caret == strlen("pre call("));
    CHECK(ec_view_undo(&g_v) && ec_view_type(&g_v, "!", 1) && ec_view_undo(&g_v) && is_text(source));
    CHECK(ec_view_complete_clip(&g_v, start, end, "call() ^!then ^!", NULL, true));
    CHECK(g_v.caret == strlen("pre call() ") && !ec_view_has_sel(&g_v));
    CHECK(ec_view_type(&g_v, "A", 1) && ec_view_clip_step(&g_v, false));
    CHECK(g_v.caret == strlen("pre call() Athen "));
    open_doc("func");
    at(g_doc.len);
    CHECK(ec_view_complete_clip(&g_v, 0, g_doc.len, "printf();", NULL, false));
    CHECK(is_text("printf();") && g_v.caret == g_doc.len);
    CHECK(ec_view_undo(&g_v) && ec_view_complete_clip(&g_v, 0, g_doc.len, "printf();", NULL, true));
    CHECK(g_v.caret == strlen("printf("));
    CHECK(!ec_view_complete_clip(&g_v, g_doc.len, 0, "x", NULL, false));
    open_doc("stamp");
    at(g_doc.len);
    CHECK(ec_view_complete_clip(&g_v, 0, g_doc.len, "^# ^^ ^@ ^%4E2D", "date", false));
    CHECK(is_text("# ^ date 中"));
    g_doc.read_only = true;
    CHECK(!ec_view_complete_clip(&g_v, 0, g_doc.len, "x", NULL, false));

    const char *tabbed = "a\tb\n\tc";
    open_doc(tabbed);
    ec_view_select(&g_v, where(tabbed, "b"), 0);
    CHECK(ec_view_expand_all_tabs(&g_v) && is_text("a   b\n    c"));
    CHECK(ec_view_undo(&g_v) && is_text(tabbed) && g_v.anchor == where(tabbed, "b") && !g_v.caret);
    CHECK(ec_view_set_eol(&g_v, EC_EOL_CR) && g_doc.eol == EC_EOL_CR);
    CHECK(ec_view_undo(&g_v) && is_text(tabbed) && g_doc.eol == EC_EOL_LF);
    CHECK(ec_view_redo(&g_v) && is_text("a\tb\r\tc") && g_doc.eol == EC_EOL_CR);
    CHECK(ec_view_undo(&g_v) && ec_view_type(&g_v, "!", 1) && ec_view_undo(&g_v) && is_text(tabbed));
    /* Tabs to Spaces in Files should not inherit the duplicate table's 16-bit limit. */
    size_t lines = (size_t)UINT16_MAX + 1;
    char *many = malloc(lines + 2);
    CHECK(many != NULL);
    if (many) {
        memset(many, '\n', lines);
        many[lines] = '\t';
        many[lines + 1] = 0;
        open_doc(many);
        CHECK(ec_view_map_lines(&g_v, EC_LINES_TABS_TO_SPACES));
        CHECK(g_doc.len == lines + (size_t)g_v.tab_size && ec_doc_char(&g_doc, lines) == ' ');
        CHECK(ec_view_undo(&g_v) && is_text(many));
        free(many);
    }
}

static void test_clip_hotspots(void) {
    open_doc("prefix\r\n");
    at(g_doc.len);
    CHECK(ec_view_insert_clip(&g_v, "[^!]\n[^!][^!]tail", NULL));
    CHECK(is_text("prefix\r\n[]\r\n[][]tail"));
    CHECK(ec_view_type(&g_v, "字", strlen("字")));
    CHECK(ec_view_clip_step(&g_v, false));
    CHECK(g_v.caret == where("prefix\r\n[字]\r\n[][]tail", "[][]tail") + strlen("["));
    CHECK(ec_view_type(&g_v, "ab", strlen("ab")));
    CHECK(ec_view_backspace(&g_v));
    CHECK(ec_view_clip_step(&g_v, false));
    CHECK(g_v.caret == where("prefix\r\n[字]\r\n[a][]tail", "[]tail") + strlen("["));
    CHECK(ec_view_clip_step(&g_v, true));
    CHECK(sel_is(where("prefix\r\n[字]\r\n[a][]tail", "a]"), where("prefix\r\n[字]\r\n[a][]tail", "a]") + strlen("a")));
    CHECK(ec_view_type(&g_v, "long", strlen("long")));
    CHECK(ec_view_clip_step(&g_v, false));
    CHECK(ec_view_type(&g_v, "last", strlen("last")));
    CHECK(ec_view_clip_step(&g_v, false));
    CHECK(is_text("prefix\r\n[字]\r\n[long][last]tail") && g_v.caret == g_doc.len);
    CHECK(!ec_view_clip_step(&g_v, false));

    open_doc("left item right");
    size_t word = where("left item right", "item");
    ec_view_select(&g_v, word + strlen("item"), word);
    CHECK(ec_view_insert_clip(&g_v, "<^!>^^!^!", NULL));
    CHECK(is_text("left <item>^! right"));
    CHECK(ec_view_clip_step(&g_v, false) && g_v.caret == where("left <item>^! right", " right"));
    CHECK(ec_view_clip_step(&g_v, true) && sel_is(where("left <item>^! right", "item"), where("left <item>^! right", ">")));
    CHECK(ec_view_undo(&g_v) && is_text("left item right") && !ec_view_clip_step(&g_v, false));
    CHECK(ec_view_redo(&g_v) && is_text("left <item>^! right") && !ec_view_clip_step(&g_v, false));

    open_doc("");
    CHECK(ec_view_insert_clip(&g_v, "<^!|^!>", NULL));
    CHECK(ec_view_clip_cancel(&g_v) && !ec_view_clip_step(&g_v, false));
    CHECK(ec_view_insert_clip(&g_v, "<^!|^!>", NULL));
    ec_view_doc_end(&g_v, false);
    CHECK(!ec_view_clip_step(&g_v, false));
    CHECK(ec_view_insert_clip(&g_v, "<^!|^!>", NULL));
    CHECK(ec_doc_insert(&g_doc, 0, "x", strlen("x")) && !ec_view_clip_step(&g_v, false));

    open_doc("");
    CHECK(ec_view_insert_clip(&g_v, "<^!^!>", NULL));
    CHECK(ec_view_type(&g_v, "A", strlen("A")) && ec_view_clip_step(&g_v, false));
    CHECK(ec_view_type(&g_v, "B", strlen("B")) && ec_view_clip_step(&g_v, true));
    CHECK(is_text("<AB>") && sel_is(strlen("<"), strlen("<A")));
}

/* ---- word wrap ----
 * The texts and the columns they are wrapped at are chosen so that each rule
 * of the layout has a case of its own. */
static void test_word_wrap(void) {
    static const char words[] = "aaaa bbbb  cccc\ndddd\neeee ffff  gggg\n";
    static const char wrapped_want[] = "aaaa bbbb  \ncccc\ndddd\n";
    static char long_line[160];
    size_t start, end, line, row, n;
    char *wrapped;
    const char *dir = getenv("TEMP");
    char path[300], err[128];
    ec_doc loaded;

    /* making the document again makes the view again: word wrap is off until it is asked for */
#define WRAP(col) do { ec_view_set_wrap(&g_v, EC_WRAP_COLUMN); g_v.wrap_col = (col); } while (0)

    /* without word wrap a line is one row, from its first byte and column 0 */
    open_doc(words);
    CHECK(g_v.wrap == EC_WRAP_OFF && ec_view_wrap_limit(&g_v) == 0 && ec_view_row_count(&g_v, 0) == 1);
    CHECK(ec_view_row_of(&g_v, 11) == 0 && ec_view_row_col(&g_v, 11) == 11 && ec_view_row_indent(&g_v, 2, 0) == 0);
    ec_view_row_range(&g_v, 2, 0, &start, &end);
    CHECK(start == 21 && end == 36);

    /* after a column: a row ends at the blank that does not fit; the blanks
     * that do not fit are not carried over to the next row */
    ec_view_set_wrap(&g_v, EC_WRAP_COLUMN);
    g_v.wrap_col = 9;
    CHECK(ec_view_wrap_limit(&g_v) == 9 && g_v.top_row == 0);
    CHECK(ec_view_row_count(&g_v, 0) == 2 && ec_view_row_count(&g_v, 1) == 1 && ec_view_row_count(&g_v, 2) == 2);
    ec_view_row_range(&g_v, 0, 0, &start, &end);
    CHECK(start == 0 && end == 9);
    ec_view_row_range(&g_v, 0, 1, &start, &end);
    CHECK(start == 11 && end == 15 && ec_view_row_indent(&g_v, 0, 1) == 11);
    ec_view_row_range(&g_v, 2, 1, &start, &end);
    CHECK(start == 32 && end == 36 && ec_view_row_indent(&g_v, 2, 1) == 11);
    CHECK(ec_view_row_width(&g_v, 0, 0) == 9 && ec_view_row_width(&g_v, 0, 1) == 4 && ec_view_row_width(&g_v, 1, 0) == 4);
    /* the two blanks that did not fit are on the first row, past what it shows */
    CHECK(ec_view_row_of(&g_v, 0) == 0 && ec_view_row_of(&g_v, 9) == 0 && ec_view_row_of(&g_v, 10) == 0);
    CHECK(ec_view_row_of(&g_v, 11) == 1 && ec_view_row_of(&g_v, 15) == 1 && ec_view_row_of(&g_v, 20) == 0);   /* 15 and 20 end lines: the last rows of them */
    CHECK(ec_view_row_col(&g_v, 11) == 0 && ec_view_row_col(&g_v, 14) == 3 && ec_view_row_col(&g_v, 10) == 10);
    /* a place in a row: never past what the row shows */
    CHECK(ec_view_row_pos(&g_v, 0, 0, 0) == 0 && ec_view_row_pos(&g_v, 0, 0, 3) == 3 && ec_view_row_pos(&g_v, 0, 0, 30) == 9);
    CHECK(ec_view_row_pos(&g_v, 0, 1, 0) == 11 && ec_view_row_pos(&g_v, 0, 1, 2) == 13 && ec_view_row_pos(&g_v, 0, 1, 30) == 15);
    CHECK(ec_view_row_pos(&g_v, 1, 0, 2) == 18 && ec_view_row_pos(&g_v, 1, 0, -1) == 16);

    /* up and down go by rows, and come back to the column they left */
    at(16);                                                   /* dddd: the start of its row */
    ec_view_up(&g_v, false);
    CHECK(g_v.caret == 11);
    ec_view_up(&g_v, false);
    CHECK(g_v.caret == 0);
    ec_view_up(&g_v, false);
    CHECK(g_v.caret == 0);                                    /* the first row of the document */
    ec_view_down(&g_v, false);
    CHECK(g_v.caret == 11);
    ec_view_down(&g_v, false);
    CHECK(g_v.caret == 16);
    ec_view_down(&g_v, false);
    CHECK(g_v.caret == 21);
    ec_view_down(&g_v, false);
    CHECK(g_v.caret == 32);
    ec_view_down(&g_v, false);
    CHECK(g_v.caret == 37);                                   /* the empty line the text ends with, as without word wrap */
    at(14);
    ec_view_up(&g_v, false);
    CHECK(g_v.caret == 3);                                    /* the same column, three cells into the row above */
    ec_view_down(&g_v, false);
    CHECK(g_v.caret == 14);

    /* Home and End are of the row */
    at(3);
    ec_view_end(&g_v, false);
    CHECK(g_v.caret == 9);
    ec_view_end(&g_v, false);
    CHECK(g_v.caret == 9);
    ec_view_home(&g_v, false);
    CHECK(g_v.caret == 0);
    at(13);
    ec_view_home(&g_v, false);
    CHECK(g_v.caret == 11);
    ec_view_home(&g_v, false);
    CHECK(g_v.caret == 11);
    at(11);
    ec_view_end(&g_v, false);
    CHECK(g_v.caret == 15);
    /* left and right go by bytes, through the blanks the row does not show */
    at(9);
    ec_view_right(&g_v, false);
    CHECK(g_v.caret == 10 && ec_view_row_of(&g_v, 10) == 0);
    ec_view_right(&g_v, false);
    CHECK(g_v.caret == 11 && ec_view_row_of(&g_v, 11) == 1);

    /* places told in rows */
    CHECK(ec_view_rows_between(&g_v, 0, 0, 2, 0) == 3 && ec_view_rows_between(&g_v, 2, 1, 0, 0) == -4);
    CHECK(ec_view_rows_between(&g_v, 0, 1, 0, 0) == -1 && ec_view_rows_between(&g_v, 1, 0, 1, 0) == 0);
    ec_view_rows_move(&g_v, 0, 0, 3, &line, &row);
    CHECK(line == 2 && row == 0);
    ec_view_rows_move(&g_v, 0, 0, 5, &line, &row);
    CHECK(line == 3 && row == 0);                            /* the empty line the text ends with is a line of its own */
    ec_view_rows_move(&g_v, 0, 0, 50, &line, &row);
    CHECK(line == 3 && row == 0);                            /* the last row of the document */
    ec_view_rows_move(&g_v, 1, 0, -1, &line, &row);
    CHECK(line == 0 && row == 1);
    ec_view_rows_move(&g_v, 0, 0, -5, &line, &row);
    CHECK(line == 0 && row == 0);

    /* the view scrolls by rows */
    ec_view_scroll_lines(&g_v, 1);
    CHECK(g_v.top_line == 0 && g_v.top_row == 1);
    ec_view_scroll_lines(&g_v, 1);
    CHECK(g_v.top_line == 1 && g_v.top_row == 0);
    ec_view_scroll_lines(&g_v, 10);
    CHECK(g_v.top_line == 3 && g_v.top_row == 0);
    ec_view_scroll_lines(&g_v, -10);
    CHECK(g_v.top_line == 0 && g_v.top_row == 0);
    ec_view_scroll_lines(&g_v, -1);
    CHECK(g_v.top_line == 0 && g_v.top_row == 0);

    /* a line of twenty-one words is eleven rows; ten rows fit in the view */
    for (n = 0; n < 21; n++) memcpy(long_line + n * 5, n < 20 ? "aaaa " : "aaaa", n < 20 ? 5 : 4);
    memcpy(long_line + 104, "\ndddd\ndddd\n", 11);
    open_doc(long_line);
    ec_view_set_wrap(&g_v, EC_WRAP_COLUMN);
    g_v.wrap_col = 9;
    CHECK(ec_view_row_count(&g_v, 0) == 11);
    ec_view_row_range(&g_v, 0, 10, &start, &end);
    CHECK(start == 100 && end == 104);
    at(100);
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.top_line == 0 && g_v.top_row == 1);             /* its row is the last one shown */
    at(0);
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.top_line == 0 && g_v.top_row == 0);
    at(105);                                                  /* the second line: nine rows below its top */
    ec_view_ensure_visible(&g_v);
    CHECK(g_v.top_line == 0 && g_v.top_row == 2);
    at(0);
    ec_view_page_down(&g_v, false);
    CHECK(g_v.caret == 90);
    ec_view_page_down(&g_v, false);
    CHECK(g_v.caret == 115);                                  /* past the last row of the first line and the two lines after it: the empty line */
    ec_view_page_up(&g_v, false);
    CHECK(g_v.caret == 40);
    at(105);
    ec_view_center(&g_v);
    CHECK(g_v.top_line == 0 && g_v.top_row == 6);             /* eleven rows above it, ten in view: the sixth row of the first line is the top one */
    /* turning word wrap off shows the top line from its first row */
    g_v.top_row = 3;
    ec_view_set_wrap(&g_v, EC_WRAP_OFF);
    CHECK(g_v.top_row == 0 && ec_view_row_count(&g_v, 0) == 1 && ec_view_wrap_limit(&g_v) == 0);

    /* a word longer than the row is cut where the row ends */
    open_doc("aaaaaaaaaaaa bb");
    WRAP(5);
    CHECK(ec_view_row_count(&g_v, 0) == 3);
    ec_view_row_range(&g_v, 0, 1, &start, &end);
    CHECK(start == 5 && end == 10);
    ec_view_row_range(&g_v, 0, 2, &start, &end);
    CHECK(start == 10 && end == 15);

    /* a wide character is never cut in two */
    open_doc("\xe4\xb8\xad\xe6\x96\x87\xe4\xb8\xad\xe6\x96\x87\xe4\xb8\xad\xe6\x96\x87");   /* six characters two cells wide
                                                                                             * (written as UTF-8 bytes) */
    WRAP(5);
    CHECK(ec_view_row_count(&g_v, 0) == 3);
    ec_view_row_range(&g_v, 0, 1, &start, &end);
    CHECK(start == 6 && end == 12 && ec_view_row_indent(&g_v, 0, 1) == 4);
    CHECK(ec_view_row_col(&g_v, 6) == 4 && ec_view_row_pos(&g_v, 0, 1, 1) == 6 && ec_view_row_pos(&g_v, 0, 1, 2) == 9);   /* 6 is where the first row ends and the second begins */

    /* a tab in a row that is not the first takes the cells up to its stop */
    open_doc("ab\tcd");
    WRAP(5);
    CHECK(ec_view_row_count(&g_v, 0) == 2);
    ec_view_row_range(&g_v, 0, 1, &start, &end);
    CHECK(start == 3 && end == 5 && ec_view_row_indent(&g_v, 0, 1) == 4 && ec_view_row_col(&g_v, 3) == 4);   /* 3 is where the first row ends and the second begins */
    CHECK(ec_view_row_width(&g_v, 0, 0) == 4 && ec_view_row_width(&g_v, 0, 1) == 2);
    /* the indentation stays with what follows it when a blank is what does not fit */
    open_doc("    return value;");
    WRAP(10);
    CHECK(ec_view_row_count(&g_v, 0) == 2);
    ec_view_row_range(&g_v, 0, 0, &start, &end);
    CHECK(start == 0 && end == 10);
    ec_view_row_range(&g_v, 0, 1, &start, &end);
    CHECK(start == 11 && end == 17);
    /* blanks to the end of the line stay on the row */
    open_doc("aaaa bbbb      ");
    WRAP(9);
    CHECK(ec_view_row_count(&g_v, 0) == 1);
    ec_view_row_range(&g_v, 0, 0, &start, &end);
    CHECK(start == 0 && end == 15);
    open_doc("");
    WRAP(9);
    CHECK(ec_view_row_count(&g_v, 0) == 1 && ec_view_row_pos(&g_v, 0, 0, 4) == 0);

    /* the rows follow an edit, an undo, and the column */
    open_doc("aaaa bbbb");
    WRAP(9);
    CHECK(ec_view_row_count(&g_v, 0) == 1);
    CHECK(ec_doc_insert(&g_doc, 9, " cccc", 5) && ec_view_row_count(&g_v, 0) == 2);
    CHECK(ec_doc_undo(&g_doc, NULL) && ec_view_row_count(&g_v, 0) == 1);
    g_v.wrap_col = 4;
    CHECK(ec_view_row_count(&g_v, 0) == 2);
    g_v.wrap_col = 9;

    /* where a row ends and the next begins (the blank that ends the row fits):
     * the caret is at the end of the row that ends, unless it was put there
     * for the row that begins */
    open_doc("aaaa bbbb cccc");
    WRAP(10);
    ec_view_row_range(&g_v, 0, 0, &start, &end);
    CHECK(start == 0 && end == 10);
    ec_view_row_range(&g_v, 0, 1, &start, &end);
    CHECK(start == 10 && end == 14);
    CHECK(ec_view_row_of(&g_v, 9) == 0 && ec_view_row_of(&g_v, 10) == 0 && ec_view_row_of(&g_v, 11) == 1);
    CHECK(ec_view_row_at(&g_v, 0, 9) == 0 && ec_view_row_at(&g_v, 0, 10) == 1 && ec_view_row_at(&g_v, 0, 13) == 1);
    at(0);
    ec_view_end(&g_v, false);
    CHECK(g_v.caret == 10 && ec_view_caret_row(&g_v) == 0 && ec_view_caret_x(&g_v) == 10 && ec_view_row_col(&g_v, 10) == 10);
    ec_view_end(&g_v, false);
    CHECK(g_v.caret == 10 && ec_view_caret_row(&g_v) == 0);   /* End again stays where it is */
    at(11);
    ec_view_left(&g_v, false);                           /* by bytes: the end of the row above */
    CHECK(g_v.caret == 10 && ec_view_caret_row(&g_v) == 0);
    ec_view_right(&g_v, false);
    CHECK(g_v.caret == 11 && ec_view_caret_row(&g_v) == 1);
    ec_view_move_to_row(&g_v, 0, 1, 0, false);           /* the pointer on the first cell of the second row */
    CHECK(g_v.caret == 10 && ec_view_caret_row(&g_v) == 1 && ec_view_caret_x(&g_v) == 0);
    ec_view_home(&g_v, false);
    CHECK(g_v.caret == 10 && ec_view_caret_row(&g_v) == 1);
    ec_view_end(&g_v, false);
    CHECK(g_v.caret == 14 && ec_view_caret_row(&g_v) == 1);
    ec_view_move_to_row(&g_v, 0, 1, 0, false);
    ec_view_up(&g_v, false);                             /* from the first cell of the second row: the row above, the same column */
    CHECK(g_v.caret == 0 && ec_view_caret_row(&g_v) == 0);
    at(5);
    ec_view_down(&g_v, false);                           /* a column past what the second row shows: its end */
    CHECK(g_v.caret == 14 && ec_view_caret_row(&g_v) == 1 && ec_view_caret_x(&g_v) == 4);
    ec_view_up(&g_v, false);                             /* and back to the column that was left */
    CHECK(g_v.caret == 5);
    ec_view_move_to_column(&g_v, 0, 10, false);          /* a column is on the row that shows it */
    CHECK(g_v.caret == 10 && ec_view_caret_row(&g_v) == 1);
    ec_view_move_to_column(&g_v, 0, 8, false);
    CHECK(g_v.caret == 8 && ec_view_caret_row(&g_v) == 0);
    /* typing at the place, and the rows made otherwise, end what was said of the caret's row */
    ec_view_move_to_row(&g_v, 0, 1, 0, false);
    CHECK(ec_view_type(&g_v, "-", 1) && is_text("aaaa bbbb -cccc") && g_v.caret == 11 && ec_view_caret_row(&g_v) == 1);
    CHECK(ec_view_undo(&g_v) && is_text("aaaa bbbb cccc"));
    CHECK(g_v.caret == 10 && ec_view_caret_row(&g_v) == 0);   /* undo brings the caret back to the place; the text was edited, so nothing is said of its row */
    ec_view_move_to_row(&g_v, 0, 1, 0, false);
    g_v.wrap_col = 14;
    CHECK(g_v.caret == 10 && ec_view_caret_row(&g_v) == 0);   /* the line is one row now */

    /* at the window edge: the width is the widget's to say */
    open_doc("aaaa bbbb  cccc");
    ec_view_set_wrap(&g_v, EC_WRAP_WINDOW);
    CHECK(ec_view_wrap_limit(&g_v) == 8);                     /* nothing was said yet: the least a row holds */
    g_v.wrap_cells = 5;
    CHECK(ec_view_wrap_limit(&g_v) == 8);
    g_v.wrap_cells = 30;
    CHECK(ec_view_wrap_limit(&g_v) == 30 && ec_view_row_count(&g_v, 0) == 1);
    g_v.wrap_cells = 12;
    CHECK(ec_view_wrap_limit(&g_v) == 12 && ec_view_row_count(&g_v, 0) == 2);
    ec_view_row_range(&g_v, 0, 0, &start, &end);
    CHECK(start == 0 && end == 11);                          /* both blanks fit here: they end the row */
    g_v.wrap_cells = 0;

    /* virtual space past the end of the last row; the row above has no room past its text */
    open_doc("aaaa bbbb  cccc");
    ec_view_set_wrap(&g_v, EC_WRAP_COLUMN);
    g_v.wrap_col = 9;
    ec_view_set_virtual_space(&g_v, true);
    at(15);
    ec_view_right(&g_v, false);
    CHECK(ec_view_virtual_cells(&g_v) == 1 && ec_view_caret_x(&g_v) == 5);
    ec_view_up(&g_v, false);
    CHECK(g_v.caret == 5 && ec_view_virtual_cells(&g_v) == 0);
    ec_view_set_virtual_space(&g_v, false);

    /* Save wrapped lines with CR/LF: a line break where each row but the last ends, every character kept */
    open_doc("aaaa bbbb  cccc\ndddd\n");
    WRAP(9);
    wrapped = ec_view_wrapped_text(&g_v, &n);
    CHECK(wrapped != NULL && n == strlen(wrapped_want) && strcmp(wrapped, wrapped_want) == 0);
    snprintf(path, sizeof path, "%s/ec_test_view_wrap.tmp", dir ? dir : ".");
    CHECK(wrapped != NULL && ec_doc_save_text(&g_doc, wrapped, n, path, err, sizeof err));
    free(wrapped);
    ec_doc_init(&loaded);
    CHECK(ec_doc_load(&loaded, path, err, sizeof err) && loaded.len == strlen(wrapped_want));
    wrapped = ec_doc_slice(&loaded, 0, loaded.len);
    CHECK(wrapped != NULL && strcmp(wrapped, wrapped_want) == 0);
    free(wrapped);
    ec_doc_free(&loaded);
    remove(path);
    ec_view_set_wrap(&g_v, EC_WRAP_OFF);
    wrapped = ec_view_wrapped_text(&g_v, &n);
    CHECK(wrapped != NULL && n == g_doc.len && strcmp(wrapped, "aaaa bbbb  cccc\ndddd\n") == 0);
    free(wrapped);
    ec_view_rows_free(&g_v);                   /* the rows are the view's to let go */
}

/* ---- Tab/Indent: the auto indent characters ----
 * Enter after the open character gives a level more; the close character
 * typed first on an indented line takes a level away; Enter after the end of
 * a statement lines the new line up with the line the statement begins on. */
static void test_indent_brackets(void) {
    static const char open[] = "if (x) {";
    size_t end;

    end = strlen(open);
    open_doc(open);
    at(end);
    ec_view_newline(&g_v);
    CHECK(is_text("if (x) {\n    ") && g_v.caret == strlen("if (x) {\n    "));
    open_doc("x {  ");                                /* blanks before the caret do not hide it */
    at(strlen("x {  "));
    ec_view_newline(&g_v);
    CHECK(is_text("x {  \n    "));
    open_doc("x + ");                                 /* another character does */
    at(strlen("x + "));
    ec_view_newline(&g_v);
    CHECK(is_text("x + \n"));
    open_doc(open);                                   /* with tabs the level is a tab */
    g_v.use_tabs = true;
    at(end);
    ec_view_newline(&g_v);
    CHECK(is_text("if (x) {\n\t"));
    open_doc(open);                                   /* no open character: nothing more */
    g_v.indent_open = 0;
    at(end);
    ec_view_newline(&g_v);
    CHECK(is_text("if (x) {\n"));
    open_doc("    if (x) {");                         /* its own indentation stays, and one level goes on top */
    at(strlen("    if (x) {"));
    ec_view_newline(&g_v);
    CHECK(is_text("    if (x) {\n        "));
    open_doc("if (x) {\n\tf();");                   /* the indentation copied is that of the line being left, in its own characters */
    g_v.use_tabs = true;
    at(strlen("if (x) {\n\tf();"));
    ec_view_newline(&g_v);
    CHECK(is_text("if (x) {\n\tf();\n\t"));

    /* the close character typed first on an indented line */
    open_doc("if (x) {\n    f();\n    ");
    end = strlen("if (x) {\n    f();\n    ");
    at(end);
    CHECK(ec_view_type(&g_v, "}", 1) && is_text("if (x) {\n    f();\n}") && g_v.caret == strlen("if (x) {\n    f();\n}"));
    open_doc("    a;\n        ");
    end = strlen("    a;\n        ");
    at(end);
    CHECK(ec_view_type(&g_v, "}", 1) && is_text("    a;\n    }"));
    CHECK(ec_doc_undo(&g_doc, NULL) && is_text("    a;\n        "));   /* one step */
    CHECK(ec_doc_redo(&g_doc, NULL) && is_text("    a;\n    }"));
    open_doc("\ta;\n\t\t");
    g_v.use_tabs = true;
    at(strlen("\ta;\n\t\t"));
    CHECK(ec_view_type(&g_v, "}", 1) && is_text("\ta;\n\t}"));
    open_doc("   ");                                  /* less indentation than a level: all of it goes */
    at(3);
    CHECK(ec_view_type(&g_v, "}", 1) && is_text("}"));
    open_doc("    x");                                /* not the first character of the line: typed where the caret is */
    at(strlen("    x"));
    CHECK(ec_view_type(&g_v, "}", 1) && is_text("    x}"));
    open_doc("    ab");                               /* inside the indentation */
    at(2);
    CHECK(ec_view_type(&g_v, "}", 1) && is_text("  }  ab"));
    open_doc("    ab");                               /* over a selection */
    at(4);
    ec_view_move(&g_v, 6, true);
    CHECK(ec_view_type(&g_v, "}", 1) && is_text("    }"));
    open_doc("    ");                                 /* auto indent off */
    g_v.auto_indent = false;
    at(4);
    CHECK(ec_view_type(&g_v, "}", 1) && is_text("    }"));
    open_doc("    ");                                 /* no close character */
    g_v.indent_close = 0;
    at(4);
    CHECK(ec_view_type(&g_v, "}", 1) && is_text("    }"));

    /* Enter after the end of a statement */
    open_doc("a;");
    at(2);
    ec_view_newline(&g_v);
    CHECK(is_text("a;\n"));
    open_doc("    foo(a,\n        b);");
    end = strlen("    foo(a,\n        b);");
    at(end);
    ec_view_newline(&g_v);
    CHECK(is_text("    foo(a,\n        b);\n    "));    /* the group opens on the first line: the new line is beside it */
    open_doc("    a();\n        b();");
    at(strlen("    a();\n        b();"));
    ec_view_newline(&g_v);
    CHECK(is_text("    a();\n        b();\n        "));   /* the group opens on the same line: as any new line */
    open_doc("int main() {\n    a();");
    at(strlen("int main() {\n    a();"));
    ec_view_newline(&g_v);
    CHECK(is_text("int main() {\n    a();\n    "));      /* the block is not where the statement begins */
    open_doc("    foo(a,\n        b);");
    g_v.end_statement = 0;
    at(strlen("    foo(a,\n        b);"));
    ec_view_newline(&g_v);
    CHECK(is_text("    foo(a,\n        b);\n        "));
}

static ec_sort sort_opts(bool descending, int column, bool case_sensitive, bool unique, bool numeric) {
    ec_sort o;
    o.descending = descending;
    o.column = column;
    o.case_sensitive = case_sensitive;
    o.unique = unique;
    o.numeric = numeric;
    return o;
}

/* Tools > Sort: the text of the lines changes places while the line breaks
 * stay where they were; the options say what is compared and which lines are
 * left out. */
static void test_sort(void) {
    ec_sort o = sort_opts(false, 0, false, false, false);

    open_doc("pear\napple\nApple\nbanana");
    at(strlen("pear\napp"));                             /* nothing selected: the document, wherever the caret is */
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("apple\nApple\nbanana\npear") && !ec_view_has_sel(&g_v) && g_v.caret == 0);   /* equal without regard to case: in their order */
    CHECK(!ec_view_sort_lines(&g_v, &o) && ec_doc_can_undo(&g_doc));   /* in order already: nothing done, no step added */
    CHECK(ec_view_undo(&g_v) && is_text("pear\napple\nApple\nbanana") && !ec_doc_can_undo(&g_doc));   /* one step */
    CHECK(ec_view_redo(&g_v) && is_text("apple\nApple\nbanana\npear"));
    g_doc.read_only = true;
    CHECK(!ec_view_sort_lines(&g_v, &o) && is_text("apple\nApple\nbanana\npear"));
    g_doc.read_only = false;

    o = sort_opts(false, 0, true, false, false);          /* case */
    open_doc("b\nB\na");
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("B\na\nb"));
    open_doc("b\nB\na");
    o.case_sensitive = false;
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\nb\nB"));          /* lines that compare equal keep their order */
    open_doc("b\nB\na\nC");
    o.descending = true;
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("C\nb\nB\na"));       /* descending too */

    o = sort_opts(false, 0, false, false, true);          /* numeric: digits at the same place are a number */
    open_doc("10\n9\nb2\nb10\n2\nfile01\nfile1");
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("2\n9\n10\nb2\nb10\nfile1\nfile01"));
    open_doc("10\n9\nb2\nb10\n2\nfile01\nfile1");
    o.numeric = false;
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("10\n2\n9\nb10\nb2\nfile01\nfile1"));
    open_doc("2\n10\n9");
    o.descending = true;
    o.numeric = true;
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("10\n9\n2"));

    o = sort_opts(false, 2, false, false, false);         /* starting column */
    open_doc("a2\nb1");
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("b1\na2"));           /* only "1" and "2" are compared */
    open_doc("b1\na2");
    o.column = 1;
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a2\nb1"));
    open_doc("zé\naa");                                   /* the column counts characters, not bytes */
    o.column = 2;
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("aa\nzé"));
    open_doc("ab\nz");                                    /* what is left of a short line compares as nothing, and comes first */
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("z\nab"));
    open_doc("日b\nza");                                  /* past a character of three bytes: the column is still counted in characters */
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("za\n日b"));
    open_doc("zé\naa");
    o.column = 3;
    CHECK(!ec_view_sort_lines(&g_v, &o) && is_text("zé\naa"));          /* nothing left of either: nothing to compare, nothing done */

    o = sort_opts(false, 0, false, true, false);          /* remove duplicates */
    open_doc("b\na\nb\nc\na");
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\nb\nc"));
    open_doc("b\na\nb");                                  /* no line break at the end before: none after */
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\nb"));
    open_doc("b\na\nb\n");
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\nb\n"));
    open_doc("b\r\na\nb");
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\r\nb"));
    open_doc("b\nB\na");                                  /* without regard to case the two b's are one */
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\nb"));
    o.case_sensitive = true;
    open_doc("b\nB\na");                                  /* with regard to case they are two, and B comes before the small letters */
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("B\na\nb"));

    o = sort_opts(false, 0, false, false, false);         /* the line breaks stay */
    open_doc("b\r\na");
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\r\nb"));
    open_doc("b\na\r\nc");
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\nb\r\nc"));
    open_doc("b\na\n");                                   /* the empty line a line break at the end leaves is not one of the lines: it stays last */
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\nb\n"));
    open_doc("b\na\n");
    at(strlen("b\na\n"));                                 /* the caret on that last line changes nothing */
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("a\nb\n") && g_v.caret == 0);

    open_doc("pear\ncherry\nbanana\napple");             /* the selected lines only */
    at(strlen("pear\n"));
    ec_view_move(&g_v, strlen("pear\ncherry\nbanana\n"), true);   /* to the start of a line: that line is not in it */
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("pear\nbanana\ncherry\napple") && g_v.caret == strlen("pear\n"));
    open_doc("pear\napple\nbanana\ncherry");
    at(2);
    ec_view_move(&g_v, strlen("pear\napple\nba"), true);
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("apple\nbanana\npear\ncherry") && g_v.caret == 0);

    open_doc("b 2\na 3\nc 1");                            /* a column selection is the key: the lines it spans go by what is inside it */
    select_column(0, 2, 2, 3);
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("c 1\nb 2\na 3") && ec_view_column_mode(&g_v) == EC_COLUMN_NONE && g_v.caret == 0);
    o.unique = true;                                      /* ... and says which lines are the same */
    open_doc("b 2\na 2\nc 1");
    select_column(0, 2, 2, 3);
    CHECK(ec_view_sort_lines(&g_v, &o) && is_text("c 1\nb 2"));
    o.unique = false;
}

/* Begin/End Selection: while it is on, every move of the caret extends the
 * selection from where it began; off again, moves are as before. */
static void test_sticky_selection(void) {
    open_doc("hello\nworld");
    at(1);
    ec_view_sticky_select(&g_v, true);
    ec_view_right(&g_v, false);
    CHECK(sel_is(1, 2));
    ec_view_word_right(&g_v, false);
    CHECK(sel_is(1, strlen("hello")));
    ec_view_down(&g_v, false);
    CHECK(sel_is(1, strlen("hello\nworld")));             /* the column is kept: the end of the second line */
    ec_view_end(&g_v, false);
    CHECK(sel_is(1, strlen("hello\nworld")));
    at(strlen("hello\nwo"));                              /* a move to a place, as from the mouse, extends too */
    CHECK(sel_is(1, strlen("hello\nwo")));
    ec_view_up(&g_v, false);
    CHECK(sel_is(1, strlen("he")));
    ec_view_sticky_select(&g_v, false);
    ec_view_right(&g_v, false);
    CHECK(!ec_view_has_sel(&g_v) && g_v.caret == strlen("hel"));
    ec_view_down(&g_v, false);
    CHECK(!ec_view_has_sel(&g_v));
    ec_view_sticky_select(&g_v, true);                    /* back on: from where the caret is now */
    ec_view_end(&g_v, false);
    CHECK(sel_is(strlen("hello\nwor"), strlen("hello\nworld")));
    CHECK(!ec_view_undo(&g_v));                           /* none of this was an edit */
    ec_view_sticky_select(&g_v, false);
}

/* Copy Append / Cut Append, the text of a column selection, and Cut/Copy Marked Lines */
static void test_clipboard_more(void) {
    static const char block[] = "bc\n  \nyz";
    size_t len = 0;
    char *text;

    /* what is copied follows the clipboard's text */
    open_doc("hello world");
    at(3);
    CHECK(!ec_view_copy_append(&g_v) && !ec_view_cut_append(&g_v));     /* nothing selected */
    ec_view_select(&g_v, 0, 5);
    CHECK(ec_view_copy_append(&g_v) && is_text("hello world") && strcmp(g_clip, "hello") == 0);     /* the clipboard was empty */
    ec_view_select(&g_v, 6, 11);
    CHECK(ec_view_copy_append(&g_v) && strcmp(g_clip, "helloworld") == 0);
    ec_view_select(&g_v, 0, 6);
    CHECK(ec_view_cut_append(&g_v) && is_text("world") && strcmp(g_clip, "helloworldhello ") == 0 && g_v.caret == 0);
    CHECK(ec_view_undo(&g_v) && is_text("hello world") && strcmp(g_clip, "helloworldhello ") == 0); /* one step; the clipboard is not undone */
    g_doc.read_only = true;
    ec_view_select(&g_v, 0, 5);
    CHECK(!ec_view_cut_append(&g_v) && is_text("hello world") && strcmp(g_clip, "helloworldhello ") == 0);
    CHECK(ec_view_copy_append(&g_v) && strcmp(g_clip, "helloworldhello hello") == 0);               /* copying goes */
    g_doc.read_only = false;

    /* a column selection */
    open_doc("abcd\na\nxyzw\n");
    text = ec_view_column_text(&g_v, &len);
    CHECK(text == NULL);                                             /* there is none */
    free(text);
    select_column(0, 1, 2, 3);
    text = ec_view_column_text(&g_v, &len);
    CHECK(text && len == strlen(block) && strcmp(text, block) == 0 && text[len] == 0);
    free(text);
    CHECK(ec_view_copy_append(&g_v) && strcmp(g_clip, block) == 0 && is_text("abcd\na\nxyzw\n"));
    CHECK(ec_view_cut_append(&g_v) && strcmp(g_clip, "bc\n  \nyzbc\n  \nyz") == 0 && is_text("ad\na\nxw\n"));
    CHECK(ec_view_undo(&g_v) && is_text("abcd\na\nxyzw\n"));
    ec_view_clip_cancel(&g_v);

    /* the marked lines, each with the line break it had */
    open_doc("one\r\ntwo\r\nthree\r\nfour");
    CHECK(!ec_view_copy_marked_lines(&g_v) && !ec_view_cut_marked_lines(&g_v));     /* no line is marked */
    ec_doc_marker_set(&g_doc, 1, true);
    ec_doc_marker_set(&g_doc, 3, true);
    CHECK(ec_view_copy_marked_lines(&g_v) && strcmp(g_clip, "two\r\nfour") == 0 && is_text("one\r\ntwo\r\nthree\r\nfour"));
    CHECK(ec_view_cut_marked_lines(&g_v) && strcmp(g_clip, "two\r\nfour") == 0 && is_text("one\r\nthree") && ec_doc_marker_count(&g_doc) == 0);
    CHECK(ec_view_undo(&g_v) && is_text("one\r\ntwo\r\nthree\r\nfour"));
    g_doc.read_only = true;
    ec_doc_markers_clear(&g_doc);
    ec_doc_marker_set(&g_doc, 0, true);
    CHECK(!ec_view_cut_marked_lines(&g_v) && is_text("one\r\ntwo\r\nthree\r\nfour"));
    CHECK(ec_view_copy_marked_lines(&g_v) && strcmp(g_clip, "one\r\n") == 0);        /* copying goes */
    g_doc.read_only = false;

    /* a document that ends with a line break keeps it when lines are cut or deleted */
    open_doc("one\r\ntwo\r\nthree\r\nfour\r\n");
    ec_doc_marker_set(&g_doc, 1, true);
    CHECK(ec_view_cut_marked_lines(&g_v) && strcmp(g_clip, "two\r\n") == 0 && is_text("one\r\nthree\r\nfour\r\n"));
    ec_doc_marker_set(&g_doc, 2, true);                    /* the last line that has text */
    CHECK(ec_view_delete_lines_where(&g_v, true) && is_text("one\r\nthree\r\n"));
    CHECK(!ec_view_delete_lines_where(&g_v, true));
    ec_view_undo(&g_v);
    ec_view_undo(&g_v);
    CHECK(is_text("one\r\ntwo\r\nthree\r\nfour\r\n"));              /* the markers do not come back with undo: they follow the text */
}

/* Copy and Cut with nothing selected (the whole line), drag and drop of a
 * selection, and the word at a position */
static void test_line_clipboard_and_drop(void) {
    static const char text[] = "one two\nthree four\nfive";
    static const char words[] = "foo bar, baz\nqux";
    size_t a, b;

    /* Copy: the line and its break; the last line gets the document's break */
    open_doc("one\r\ntwo\r\nthree");
    at(where("one\r\ntwo\r\nthree", "tw"));
    CHECK(ec_view_copy_line(&g_v) && strcmp(g_clip, "two\r\n") == 0 && is_text("one\r\ntwo\r\nthree"));
    at(0);
    g_clip[0] = 0;
    CHECK(ec_view_copy_line(&g_v) && strcmp(g_clip, "one\r\n") == 0);
    at(g_doc.len);
    CHECK(ec_view_copy_line(&g_v) && strcmp(g_clip, "three\r\n") == 0);
    /* Cut: the line goes as Delete Line takes it; the last line takes the break before it */
    at(where("one\r\ntwo\r\nthree", "tw"));
    CHECK(ec_view_cut_line(&g_v) && strcmp(g_clip, "two\r\n") == 0 && is_text("one\r\nthree"));
    CHECK(ec_view_undo(&g_v) && is_text("one\r\ntwo\r\nthree"));
    at(g_doc.len);
    CHECK(ec_view_cut_line(&g_v) && strcmp(g_clip, "three\r\n") == 0 && is_text("one\r\ntwo"));
    CHECK(ec_view_undo(&g_v) && is_text("one\r\ntwo\r\nthree"));
    /* the empty line a document that ends with a line break has: nothing to copy or take */
    open_doc("a\nb\n");
    at(g_doc.len);
    CHECK(!ec_view_copy_line(&g_v) && !ec_view_cut_line(&g_v) && is_text("a\nb\n") && g_clip[0] == 0);
    open_doc("");
    CHECK(!ec_view_copy_line(&g_v) && !ec_view_cut_line(&g_v));
    open_doc("a\nb");
    at(0);
    g_doc.read_only = true;
    CHECK(!ec_view_cut_line(&g_v) && is_text("a\nb") && ec_view_copy_line(&g_v) && strcmp(g_clip, "a\n") == 0);
    g_doc.read_only = false;
    g_v.clip.set = NULL;
    CHECK(!ec_view_copy_line(&g_v) && !ec_view_cut_line(&g_v) && is_text("a\nb"));
    g_v.clip.set = clip_set;

    /* Drag and drop: what is dropped is the selection afterwards */
    open_doc(text);                                   /* one two / three four / five */
    ec_view_select(&g_v, where(text, "two"), where(text, "two") + 3);
    CHECK(!ec_view_drop_selection(&g_v, where(text, "wo"), false));                /* dropped onto itself */
    CHECK(!ec_view_drop_selection(&g_v, where(text, "two"), false));               /* or onto one of its edges */
    CHECK(!ec_view_drop_selection(&g_v, where(text, "two") + 3, false));
    CHECK(!ec_doc_can_undo(&g_doc));
    CHECK(ec_view_drop_selection(&g_v, where(text, "four"), false) && is_text("one \nthree twofour\nfive"));
    CHECK(sel_is(where("one \nthree twofour\nfive", "two"), where("one \nthree twofour\nfive", "two") + 3));
    CHECK(ec_view_undo(&g_v) && is_text(text) && sel_is(where(text, "two"), where(text, "two") + 3));   /* one step, the selection with it */
    CHECK(ec_view_redo(&g_v) && is_text("one \nthree twofour\nfive"));
    CHECK(sel_is(where("one \nthree twofour\nfive", "two"), where("one \nthree twofour\nfive", "two") + 3));
    open_doc(text);
    ec_view_select(&g_v, where(text, "four"), where(text, "four") + 4);
    CHECK(ec_view_drop_selection(&g_v, where(text, "two"), false) && is_text("one fourtwo\nthree \nfive"));
    CHECK(sel_is(where("one fourtwo\nthree \nfive", "four"), where("one fourtwo\nthree \nfive", "four") + 4));
    CHECK(ec_view_undo(&g_v) && is_text(text) && sel_is(where(text, "four"), where(text, "four") + 4));
    /* a copy, and the original stays */
    ec_view_select(&g_v, where(text, "five"), where(text, "five") + 4);
    CHECK(ec_view_drop_selection(&g_v, where(text, "two"), true) && is_text("one fivetwo\nthree four\nfive"));
    CHECK(sel_is(where("one fivetwo\nthree four\nfive", "five"), where("one fivetwo\nthree four\nfive", "five") + 4));
    CHECK(ec_view_undo(&g_v) && is_text(text));
    /* several lines, dropped past their own end */
    ec_view_select(&g_v, where(text, "two\nth"), where(text, "three") + 5);
    CHECK(ec_view_drop_selection(&g_v, g_doc.len, false) && is_text("one  four\nfivetwo\nthree"));
    CHECK(sel_is(where("one  four\nfivetwo\nthree", "two"), g_doc.len));
    CHECK(ec_view_undo(&g_v) && is_text(text));
    /* what is typed over the dropped text is a step of its own, and undoing it leaves the dropped text selected */
    ec_view_select(&g_v, where(text, "two"), where(text, "two") + 3);
    CHECK(ec_view_drop_selection(&g_v, where(text, "four"), false) && is_text("one \nthree twofour\nfive"));
    CHECK(ec_view_type(&g_v, "X", 1) && is_text("one \nthree Xfour\nfive"));
    CHECK(ec_view_undo(&g_v) && is_text("one \nthree twofour\nfive") && sel_is(where("one \nthree twofour\nfive", "two"), where("one \nthree twofour\nfive", "two") + 3));
    /* nothing selected, a column selection, a read-only document */
    open_doc(text);
    at(0);
    CHECK(!ec_view_drop_selection(&g_v, 3, false) && is_text(text) && !ec_doc_can_undo(&g_doc));
    select_column(0, 1, 1, 3);
    CHECK(!ec_view_drop_selection(&g_v, where(text, "five"), false) && is_text(text));
    ec_view_column_clear(&g_v);
    ec_view_select(&g_v, where(text, "two"), where(text, "two") + 3);
    g_doc.read_only = true;
    CHECK(!ec_view_drop_selection(&g_v, where(text, "four"), false) && is_text(text));
    g_doc.read_only = false;
    /* a position past the end is the end */
    CHECK(ec_view_drop_selection(&g_v, (size_t)-1, false) && is_text("one \nthree four\nfivetwo"));

    /* the word at a position: as Select Word would take it, without selecting */
    open_doc(words);
    CHECK(ec_view_word_at(&g_v, where(words, "bar") + 1, &a, &b) && a == where(words, "bar") && b == a + 3 && !ec_view_has_sel(&g_v));
    CHECK(ec_view_word_at(&g_v, where(words, "bar"), &a, &b) && b == a + 3);          /* at its start */
    CHECK(ec_view_word_at(&g_v, where(words, "bar") + 3, &a, &b) && b == a + 3);      /* at its end, before the comma */
    CHECK(!ec_view_word_at(&g_v, where(words, " baz"), &a, &b));                       /* on a blank */
    open_doc(",, x");                                                                 /* a run of punctuation is no word */
    CHECK(!ec_view_word_at(&g_v, 1, &a, &b));
    open_doc(words);
    CHECK(ec_view_word_at(&g_v, where(words, "\n"), &a, &b) && a == where(words, "baz") && b == where(words, "\n"));   /* the end of a line is the end of its last word */
    CHECK(ec_view_word_at(&g_v, g_doc.len, &a, &b) && a == where(words, "qux") && b == g_doc.len);
    open_doc("");
    CHECK(!ec_view_word_at(&g_v, 0, &a, &b));
}

/* the line the first `part` of `text` is on: counted from the line breaks before it */
static size_t line_of(const char *text, const char *part) {
    const char *p = strstr(text, part), *s;
    size_t line = 0;
    CHECK(p != NULL);
    if (!p) return 0;
    for (s = text; s < p; s++) line += *s == '\n';
    return line;
}

/* View > Code Folding: the blocks by the indentation, the lines a fold hides,
 * and the caret, the scrolling and the rows passing over them */
static void test_folding(void) {
    static const char code[] =
        "def a():\n"          /* a block of its own: down to the blank line after y */
        "    if x:\n"        /* a block inside it: pass, the blank line and return */
        "        pass\n"
        "\n"
        "        return\n"
        "    y = 1\n"
        "\n"
        "def b():\n"          /* a block of one line */
        "    pass\n"
        "z = 0\n";
    size_t a = line_of(code, "def a():"), iff = line_of(code, "    if x:"), pass = line_of(code, "        pass"), blank = line_of(code, "\n\n") + 1,   /* the line break pair ends the line before the blank one */
           ret = line_of(code, "        return"), y = line_of(code, "    y = 1"), gap = y + 1, b = line_of(code, "def b():"), z = line_of(code, "z = 0"), n, l2, r2, shown;
    const ec_fold_map *m;
    open_doc(code);
    n = ec_doc_line_count(&g_doc);
    g_v.tab_size = 4;

    /* the hierarchy is that of the indentation */
    CHECK(ec_fold_indent(&g_doc, a, 4) == 0 && ec_fold_indent(&g_doc, iff, 4) == 4 && ec_fold_indent(&g_doc, pass, 4) == 8 && ec_fold_indent(&g_doc, blank, 4) == 0);
    CHECK(ec_fold_blank(&g_doc, blank) && !ec_fold_blank(&g_doc, a));
    CHECK(ec_fold_point(&g_doc, a, 4) && ec_fold_point(&g_doc, iff, 4) && ec_fold_point(&g_doc, b, 4));
    CHECK(!ec_fold_point(&g_doc, pass, 4) && !ec_fold_point(&g_doc, blank, 4) && !ec_fold_point(&g_doc, y, 4) && !ec_fold_point(&g_doc, z, 4) && !ec_fold_point(&g_doc, n - 1, 4));
    CHECK(ec_fold_end(&g_doc, a, 4) == gap && ec_fold_end(&g_doc, iff, 4) == ret && ec_fold_end(&g_doc, b, 4) == b + 1);
    CHECK(ec_fold_end(&g_doc, pass, 4) == pass && ec_fold_end(&g_doc, z, 4) == z && ec_fold_end(&g_doc, blank, 4) == blank);
    CHECK(ec_fold_parent(&g_doc, pass, 4) == iff && ec_fold_parent(&g_doc, iff, 4) == a && ec_fold_parent(&g_doc, blank, 4) == iff && ec_fold_parent(&g_doc, gap, 4) == a);
    CHECK(ec_fold_parent(&g_doc, y, 4) == a && ec_fold_parent(&g_doc, b + 1, 4) == b);
    CHECK(ec_fold_parent(&g_doc, a, 4) == EC_FOLD_NONE && ec_fold_parent(&g_doc, b, 4) == EC_FOLD_NONE && ec_fold_parent(&g_doc, z, 4) == EC_FOLD_NONE);

    /* tabs count to the next stop of the tab width */
    open_doc("\tif x:\n\t\tpass\n\tz\n");
    g_v.tab_size = 4;
    CHECK(ec_fold_indent(&g_doc, 0, 4) == 4 && ec_fold_indent(&g_doc, 1, 4) == 8 && ec_fold_indent(&g_doc, 1, 8) == 16);
    CHECK(ec_fold_point(&g_doc, 0, 4) && ec_fold_end(&g_doc, 0, 4) == 1 && ec_fold_parent(&g_doc, 1, 4) == 0 && ec_fold_parent(&g_doc, 2, 4) == EC_FOLD_NONE);

    /* a fold hides the lines of its block, while View > Use Code Folding is on */
    open_doc(code);
    g_v.tab_size = 4;
    CHECK(ec_doc_fold_set(&g_doc, a, true) && ec_doc_fold_has(&g_doc, a));
    m = ec_fold_view(&g_v);
    CHECK(!ec_fold_hidden(m, &g_doc, a + 1) && ec_fold_count(m, &g_doc) == n);   /* off: the fold hides nothing */
    ec_view_folding(&g_v, true);
    m = ec_fold_view(&g_v);
    CHECK(!ec_fold_hidden(m, &g_doc, a) && ec_fold_hidden(m, &g_doc, a + 1) && ec_fold_hidden(m, &g_doc, gap));
    CHECK(!ec_fold_hidden(m, &g_doc, b) && !ec_fold_hidden(m, &g_doc, z) && !ec_fold_hidden(m, &g_doc, n - 1));
    CHECK(ec_fold_next(m, &g_doc, a) == b && ec_fold_prev(m, &g_doc, b) == a && ec_fold_next(m, &g_doc, z) == z + 1 && ec_fold_next(m, &g_doc, n - 1) == n);
    CHECK(ec_fold_prev(m, &g_doc, a) == n && ec_fold_prev(m, &g_doc, z + 1) == z);
    shown = ec_fold_count(m, &g_doc);
    CHECK(shown == n - (gap - a) && ec_fold_index(m, &g_doc, a) == 0 && ec_fold_index(m, &g_doc, b) == 1 && ec_fold_index(m, &g_doc, blank) == 1);
    CHECK(ec_fold_line_at(m, &g_doc, 0) == a && ec_fold_line_at(m, &g_doc, 1) == b && ec_fold_line_at(m, &g_doc, shown - 1) == n - 1 && ec_fold_line_at(m, &g_doc, shown) == n);

    /* the caret passes over the lines that are hidden */
    at((size_t)(strstr(code, "def a():") - code));
    ec_view_down(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == b);               /* over the whole block of def a */
    ec_view_down(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == b + 1);
    ec_view_down(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == z);
    ec_view_up(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == b + 1);
    ec_view_up(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == b);
    ec_view_up(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == a);
    ec_view_rows_move(&g_v, a, 0, 1, &l2, &r2);
    CHECK(l2 == b && r2 == 0);
    ec_view_rows_move(&g_v, b, 0, -1, &l2, &r2);
    CHECK(l2 == a && r2 == 0);
    ec_view_rows_move(&g_v, blank, 0, 1, &l2, &r2);  /* a line that is hidden counts as the next one that is shown: one row on is the line after that */
    CHECK(l2 == b + 1 && r2 == 0);
    CHECK(ec_view_rows_between(&g_v, a, 0, z, 0) == 3 && ec_view_rows_between(&g_v, z, 0, a, 0) == -3 && ec_view_rows_between(&g_v, a, 0, a, 0) == 0);

    /* so does the scrolling: a line that is hidden is not scrolled to, the next one that is shown is */
    ec_view_scroll_to_line(&g_v, iff);
    CHECK(g_v.top_line == b);
    ec_view_scroll_to_line(&g_v, z + 5);
    CHECK(g_v.top_line == n - 1);
    ec_view_scroll_lines(&g_v, -1);
    CHECK(g_v.top_line == z);
    ec_view_scroll_to_line(&g_v, b);
    ec_view_scroll_lines(&g_v, -1);
    CHECK(g_v.top_line == a);
    ec_view_scroll_lines(&g_v, 1);
    CHECK(g_v.top_line == b);
    g_v.top_line = blank;
    ec_view_top_shown(&g_v);
    CHECK(g_v.top_line == b);
    g_v.top_line = n + 3;
    ec_view_top_shown(&g_v);
    CHECK(g_v.top_line == n - 1);

    /* a block inside a block: the outer one opened, the one inside stays closed */
    CHECK(ec_doc_fold_set(&g_doc, iff, true) && ec_doc_fold_set(&g_doc, a, false));
    m = ec_fold_view(&g_v);
    CHECK(!ec_fold_hidden(m, &g_doc, iff) && ec_fold_hidden(m, &g_doc, pass) && ec_fold_hidden(m, &g_doc, blank) && ec_fold_hidden(m, &g_doc, ret));
    CHECK(!ec_fold_hidden(m, &g_doc, y) && !ec_fold_hidden(m, &g_doc, gap));
    CHECK(ec_fold_next(m, &g_doc, iff) == y && ec_fold_prev(m, &g_doc, y) == iff && ec_fold_count(m, &g_doc) == n - (ret - pass + 1));
    at((size_t)(strstr(code, "    y = 1") - code));
    ec_view_up(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == iff);
    /* where a fold hides the line of the caret, the folds around it open; on a line nothing hides, nothing happens */
    CHECK(ec_doc_fold_set(&g_doc, a, true));
    ec_fold_reveal(&g_doc, ret, 4);
    m = ec_fold_view(&g_v);
    CHECK(!ec_doc_fold_has(&g_doc, iff) && !ec_doc_fold_has(&g_doc, a) && !ec_fold_hidden(m, &g_doc, ret));
    CHECK(ec_doc_fold_set(&g_doc, b, true));
    ec_fold_reveal(&g_doc, z, 4);
    CHECK(ec_doc_fold_has(&g_doc, b) && ec_doc_fold_count(&g_doc) == 1);

    /* a fold on a line that begins no block hides nothing */
    ec_doc_folds_clear(&g_doc);
    CHECK(ec_doc_fold_set(&g_doc, z, true));
    m = ec_fold_view(&g_v);
    CHECK(ec_fold_count(m, &g_doc) == n && !ec_fold_hidden(m, &g_doc, z + 1) && ec_fold_next(m, &g_doc, a) == a + 1 && ec_fold_index(m, &g_doc, z) == z);

    /* the folds sit on their lines through edits and undo */
    ec_doc_folds_clear(&g_doc);
    CHECK(ec_doc_fold_set(&g_doc, a, true) && ec_doc_insert(&g_doc, 0, "# head\n", 7));
    m = ec_fold_view(&g_v);
    CHECK(!ec_doc_fold_has(&g_doc, a) && ec_doc_fold_has(&g_doc, a + 1));
    CHECK(ec_fold_hidden(m, &g_doc, a + 2) && !ec_fold_hidden(m, &g_doc, a + 1) && !ec_fold_hidden(m, &g_doc, b + 1) && ec_fold_next(m, &g_doc, a + 1) == b + 1);
    CHECK(ec_doc_undo(&g_doc, NULL));
    m = ec_fold_view(&g_v);
    CHECK(ec_doc_fold_has(&g_doc, a) && ec_fold_hidden(m, &g_doc, a + 1) && ec_fold_next(m, &g_doc, a) == b);

    /* Use Code Folding off again: every line is shown, and the folds stay where they are */
    ec_view_folding(&g_v, false);
    m = ec_fold_view(&g_v);
    CHECK(!ec_fold_hidden(m, &g_doc, a + 1) && ec_fold_next(m, &g_doc, a) == a + 1 && ec_fold_count(m, &g_doc) == n && ec_doc_fold_count(&g_doc) == 1);
    at((size_t)(strstr(code, "def a():") - code));
    ec_view_down(&g_v, false);
    CHECK(ec_view_caret_line(&g_v) == iff);

    /* the tab width is part of what a block is: here the second line is under the first only while a tab is one cell */
    open_doc("\tx\n  b\n");
    g_v.tab_size = 1;
    ec_view_folding(&g_v, true);
    CHECK(ec_fold_point(&g_doc, 0, 1) && ec_doc_fold_set(&g_doc, 0, true));
    m = ec_fold_view(&g_v);
    CHECK(ec_fold_hidden(m, &g_doc, 1) && ec_fold_hidden(m, &g_doc, 2) && ec_fold_count(m, &g_doc) == 1);   /* the block, and the empty line the text ends with, which is blank: it goes with the block */
    g_v.tab_size = 4;
    m = ec_fold_view(&g_v);
    CHECK(!ec_fold_point(&g_doc, 0, 4) && !ec_fold_hidden(m, &g_doc, 1) && ec_fold_count(m, &g_doc) == 3);
}

int main(void) {
    ec_test_start();
    test_columns();
    test_movement();
    test_selections();
    test_select_word_all();
    test_editing();
    test_undo();
    test_virtual_space();
    test_scrolling();
    test_scroll_to_and_saved();
    test_line_commands();
    test_more_line_commands();
    test_transforms();
    test_utilities();
    test_line_and_number_commands();
    test_indent_paste();
    test_fill_selection();
    test_column_selection();
    test_fixed_column_paste();
    test_matching();
    test_cliptext();
    test_clip_hotspots();
    test_completion();
    test_word_wrap();
    test_folding();
    test_indent_brackets();
    test_sort();
    test_sticky_selection();
    test_clipboard_more();
    test_line_clipboard_and_drop();
    ec_view_clip_cancel(&g_v);
    ec_view_rows_free(&g_v);
    ec_doc_free(&g_doc);
    return TEST_RESULT("ec_view");
}
