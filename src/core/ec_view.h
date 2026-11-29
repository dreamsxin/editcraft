/* ec_view: what one editor pane shows of a document: the caret, the
 * selection and the scroll position, plus every editing operation as plain
 * logic. Nothing here knows about pixels beyond the character cell size the
 * widget reports, so all of it is unit tested without a window.
 * Pure C99: no CUI, no platform. */
#ifndef EC_VIEW_H
#define EC_VIEW_H

#include "core/ec_doc.h"
#include "core/ec_syntax.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The widget fills these in every frame, before geometry is used. */
typedef struct ec_view_metrics {
    int line_h;      /* pixels per line */
    int char_w;      /* pixels per character cell */
    int view_h;      /* height of the text area in pixels */
    int view_w;      /* width of the text area in pixels, without the gutter */
} ec_view_metrics;

typedef struct ec_clipboard {
    void *user;
    char *(*get)(void *user);                        /* UTF-8, malloc'd; NULL when empty */
    void (*set)(void *user, const char *text, size_t len);
} ec_clipboard;

typedef enum ec_column_mode {
    EC_COLUMN_NONE, EC_COLUMN_TRACK, EC_COLUMN_MARK, EC_COLUMN_SELECTED
} ec_column_mode;

typedef struct ec_column_selection {
    ec_column_mode mode;
    uint64_t seq;
    size_t origin_line, line;
    int origin_col, col;
} ec_column_selection;

typedef enum ec_fill_mode { EC_FILL_INSERT, EC_FILL_REPLACE, EC_FILL_REPEAT } ec_fill_mode;

typedef struct ec_view {
    ec_doc *doc;
    size_t caret, anchor;      /* the selection runs from one to the other; equal = none */
    size_t virtual_pos;        /* the byte offset that owns the virtual caret */
    uint64_t virtual_seq;      /* the document revision when the position was set */
    int virtual_cells;         /* extra display columns past the physical end of the line */
    bool allow_virtual_space;
    bool fixed_column_paste;   /* preserve the active end when pasting into a rectangle */
    ec_column_selection column;
    int want_col;              /* the column vertical moves come back to; -1 = none */
    size_t top_line;           /* the first line shown */
    int scroll_x;              /* pixels scrolled off the left edge */
    int tab_size;              /* columns per tab stop */
    bool use_tabs;             /* Tab inserts a tab character instead of spaces */
    bool auto_indent;          /* a new line starts with the indentation of the previous one */
    bool overtype;             /* typing replaces */
    ec_view_metrics m;
    ec_clipboard clip;
} ec_view;

enum { EC_CASE_UPPER, EC_CASE_LOWER, EC_CASE_INVERT, EC_CASE_CAPITALIZE };

void ec_view_init(ec_view *v, ec_doc *doc);

/* Selection and geometry */
bool ec_view_has_sel(const ec_view *v);                           /* stream selection */
void ec_view_sel(const ec_view *v, size_t *a, size_t *b);         /* ordered */
size_t ec_view_caret_line(const ec_view *v);
int ec_view_col(const ec_view *v, size_t pos);                    /* the column of pos on its line, tabs expanded */
int ec_view_caret_col(const ec_view *v);                         /* display column, including virtual space */
int ec_view_virtual_cells(const ec_view *v);                     /* current virtual distance, if any */
void ec_view_set_virtual_space(ec_view *v, bool enabled);
size_t ec_view_pos_at(const ec_view *v, size_t line, int col);    /* the position closest to a column */
int ec_view_visible_lines(const ec_view *v);

/* Movement. `extend` keeps the anchor (Shift). Each move starts a new undo step. */
void ec_view_move(ec_view *v, size_t pos, bool extend);
void ec_view_move_to_column(ec_view *v, size_t line, int col, bool extend);
void ec_view_left(ec_view *v, bool extend);
void ec_view_right(ec_view *v, bool extend);
void ec_view_word_left(ec_view *v, bool extend);
void ec_view_word_right(ec_view *v, bool extend);
void ec_view_up(ec_view *v, bool extend);
void ec_view_down(ec_view *v, bool extend);
void ec_view_home(ec_view *v, bool extend);      /* first non-blank, then column 0, then back */
void ec_view_end(ec_view *v, bool extend);
void ec_view_page_up(ec_view *v, bool extend);
void ec_view_page_down(ec_view *v, bool extend);
void ec_view_doc_home(ec_view *v, bool extend);
void ec_view_doc_end(ec_view *v, bool extend);

/* Selections */
void ec_view_select(ec_view *v, size_t a, size_t b);             /* the selection becomes a..b, caret at b */
void ec_view_select_word(ec_view *v);
void ec_view_select_line(ec_view *v);
void ec_view_select_all(ec_view *v);

/* Rectangles use display cells. Their byte caret and anchor stay together. */
ec_column_mode ec_view_column_mode(const ec_view *v);
void ec_view_column_begin(ec_view *v, bool mark);    /* mark keeps the origin during normal navigation */
void ec_view_column_start(ec_view *v, size_t line, int col);
void ec_view_column_to(ec_view *v, size_t line, int col);
void ec_view_column_finish(ec_view *v);
void ec_view_column_clear(ec_view *v);
bool ec_view_column_range(const ec_view *v, size_t *first, int *left, size_t *last, int *right);
bool ec_view_column_cells(const ec_view *v, size_t line, int *left, int *right);
bool ec_view_column_copy(ec_view *v);
bool ec_view_column_replace(ec_view *v, const char *text, size_t len);
bool ec_view_column_paste(ec_view *v, const char *text, size_t len);
bool ec_view_fill_column(ec_view *v, const char *text, ec_fill_mode mode);

/* Scrolling */
void ec_view_ensure_visible(ec_view *v);
void ec_view_scroll_lines(ec_view *v, int lines);
void ec_view_scroll_to_line(ec_view *v, size_t line);
void ec_view_scroll_x(ec_view *v, int px);
void ec_view_center(ec_view *v);

/* Editing. Each is one undo step. */
bool ec_view_type(ec_view *v, const char *text, size_t len);     /* replaces the selection; new lines take the document's EOL */
bool ec_view_newline(ec_view *v);
bool ec_view_backspace(ec_view *v);
bool ec_view_delete(ec_view *v);
bool ec_view_delete_word_left(ec_view *v);
bool ec_view_delete_word_right(ec_view *v);
bool ec_view_delete_word_end(ec_view *v);    /* from the caret to the end of the word or of the blanks it is on */
bool ec_view_delete_word(ec_view *v);        /* the whole word, or run of blanks, under the caret */
bool ec_view_delete_to_line_end(ec_view *v);
bool ec_view_delete_line(ec_view *v);
bool ec_view_tab(ec_view *v);
bool ec_view_cut(ec_view *v);
bool ec_view_copy(ec_view *v);
bool ec_view_paste(ec_view *v);
bool ec_view_duplicate_line(ec_view *v);
bool ec_view_move_lines(ec_view *v, bool up);
bool ec_view_transpose(ec_view *v);
bool ec_view_change_case(ec_view *v, int mode);
bool ec_view_undo(ec_view *v);
bool ec_view_redo(ec_view *v);

/* the lines a selection covers (the caret's line without one); a selection
 * that ends at the start of a line does not include it */
void ec_view_sel_lines(const ec_view *v, size_t *l1, size_t *l2);

/* Text a line occupies: its content, without the terminator. */
size_t ec_view_line_len(const ec_view *v, size_t line);

/* ---- commands over lines (ec_view_lines.c) ----
 * Each is one undo step, and works on the lines of the selection or, without
 * one, on the whole document. false when nothing changed. */
typedef enum ec_view_line_op {
    EC_LINES_TRIM_TRAILING = 0, EC_LINES_TABS_TO_SPACES, EC_LINES_LEADING_TABS_TO_SPACES,
    EC_LINES_SPACES_TO_TABS, EC_LINES_LEADING_SPACES_TO_TABS, EC_LINES_STRIP_LEADING,
    EC_LINES_DROP_BLANK, EC_LINES_DROP_DUPLICATES, EC_LINES_REVERSE
} ec_view_line_op;
bool ec_view_map_lines(ec_view *v, ec_view_line_op op);
bool ec_view_indent(ec_view *v, int levels);      /* the selected lines, or the caret's; below 0 takes a level away */
bool ec_view_join_lines(ec_view *v);              /* the selected lines become one; the caret's line and the next without a selection */
bool ec_view_set_eol(ec_view *v, ec_eol eol);     /* every line break becomes this kind; new lines take it too */

/* Split Lines (Ctrl+Shift+K): every selected line is cut into chunks of at
 * most `col` columns, at the last blank before the limit when there is one.
 * Reformat (Ctrl+Shift+R): the selected lines are joined into paragraphs
 * (a blank line starts a new one) and split the same way. */
bool ec_view_split_lines(ec_view *v, int col);
bool ec_view_reformat(ec_view *v, int col);

/* Line Comment / Line Comment Indent / Line Uncomment. The comment prefix
 * comes from the file type. Blank lines stay as they are. */
bool ec_view_line_comment(ec_view *v, const char *prefix, bool at_indent);
bool ec_view_line_uncomment(ec_view *v, const char *prefix);
/* Fill Selection / Insert: prepend a single-line UTF-8 string to each
 * selected line. Keep the selection and make one undo step. */
bool ec_view_fill_selection(ec_view *v, const char *prefix);

enum { EC_ALIGN_LEFT = 0, EC_ALIGN_CENTER, EC_ALIGN_RIGHT, EC_ALIGN_EQUAL_SIGNS };
/* Align Left strips the leading blanks; Center and Right pad the content to
 * `col` columns; Align Equal Signs lines the first '=' of every line up. */
bool ec_view_align(ec_view *v, int mode, int col);

bool ec_view_duplicate_selection(ec_view *v);     /* a copy of the selection right after it, selected */
bool ec_view_duplicate_char(ec_view *v);          /* the character the previous line has at the same position, inserted at the caret */
bool ec_view_paste_column(ec_view *v);            /* the clipboard's lines side by side, from the caret's column on */

/* Delete Marked Lines / Delete Unmarked Lines: the whole document. */
bool ec_view_delete_lines_where(ec_view *v, bool marked);
/* Set Marker Dup Lines: a marker on every line whose text appears twice. */
bool ec_view_mark_duplicates(ec_view *v);

/* ---- text transforms (ec_view_text.c) ----
 * The selection, or the whole document without one, as one undo step.
 * false when there is nothing to do or the text does not fit the transform
 * (bad Base64, a stray '%' in URL decode). */
typedef enum ec_view_text_op {
    EC_TEXT_BASE64_ENCODE = 0, EC_TEXT_BASE64_DECODE, EC_TEXT_URL_ENCODE, EC_TEXT_URL_DECODE
} ec_view_text_op;
bool ec_view_transform(ec_view *v, ec_view_text_op op);

/* ---- matching (ec_view_match.c) ---- */
/* The bracket at the caret or the one just before it, and the one that goes
 * with it: ( ) [ ] { }. With a lexer (NULL: none), brackets inside strings
 * and comments do not count. `limit` bounds how far the search goes in bytes
 * (0: 8 MB). false when there is no bracket or no partner. */
bool ec_view_find_bracket(const ec_view *v, const ec_lexer *lx, ec_lex_cache *cache, size_t *from, size_t *to, size_t limit);
/* The element the caret is in: its opening tag and its closing tag, each
 * from its < to its >. The caret may be in either tag or between them.
 * false outside any element with both tags. */
bool ec_view_find_tag(const ec_view *v, size_t *open_a, size_t *open_b, size_t *close_a, size_t *close_b);
/* Match Brace (Ctrl+]) and Match Tag (Ctrl+[): the caret goes to the partner.
 * Select Brace (Ctrl+Shift+]) selects from one bracket to the other, both in
 * it; Select Tag (Ctrl+Shift+[) the whole element. */
bool ec_view_match_bracket(ec_view *v, const ec_lexer *lx, ec_lex_cache *cache);
bool ec_view_select_bracket(ec_view *v, const ec_lexer *lx, ec_lex_cache *cache);
bool ec_view_match_tag(ec_view *v);
bool ec_view_select_tag(ec_view *v);

#ifdef __cplusplus
}
#endif
#endif
