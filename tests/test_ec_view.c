/* Tests for the view model: movement, selection, columns with tabs, and the
 * editing operations, each against the text it must produce. */
#include "test_util.h"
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

int main(void) {
    ec_test_start();
    test_columns();
    test_movement();
    test_selections();
    test_editing();
    test_undo();
    test_scrolling();
    test_line_commands();
    ec_doc_free(&g_doc);
    return TEST_RESULT("ec_view");
}
