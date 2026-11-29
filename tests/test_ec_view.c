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
    open_doc("    if (x) {");
    at(g_doc.len);
    CHECK(ec_view_newline(&g_v) && is_text("    if (x) {\n    ") && g_v.caret == g_doc.len);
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
        CHECK(ec_view_insert_clip(&g_v, clips.entries[2].body));
        CHECK(is_text("left <^#字> right") && g_v.anchor == where("left <^#字> right", ">") &&
              g_v.caret == where("left <^#字> right", "字"));
        CHECK(ec_view_undo(&g_v) && is_text("left 字 right"));
        CHECK(ec_view_redo(&g_v) && is_text("left <^#字> right"));
    }
    CHECK(!ec_clip_library_parse(&clips, "#T=invalid", strlen("#T=invalid")) && clips.count == 3);
    ec_clip_library_free(&clips);

    open_doc("a\r\nb");
    at(strlen("a"));
    CHECK(ec_view_insert_clip(&g_v, "\n^!start\n^!end"));
    CHECK(is_text("a\r\nstart\r\nend\r\nb") && g_v.caret == where("a\r\nstart\r\nend\r\nb", "start"));
    CHECK(ec_view_undo(&g_v) && is_text("a\r\nb"));
    g_doc.read_only = true;
    CHECK(!ec_view_insert_clip(&g_v, "x") && is_text("a\r\nb"));
}

int main(void) {
    ec_test_start();
    test_columns();
    test_movement();
    test_selections();
    test_editing();
    test_undo();
    test_virtual_space();
    test_scrolling();
    test_line_commands();
    test_more_line_commands();
    test_transforms();
    test_fill_selection();
    test_column_selection();
    test_fixed_column_paste();
    test_matching();
    test_cliptext();
    ec_doc_free(&g_doc);
    return TEST_RESULT("ec_view");
}
