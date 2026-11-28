/* ec_view: what one editor pane shows of a document: the caret, the
 * selection and the scroll position, plus every editing operation as plain
 * logic. Nothing here knows about pixels beyond the character cell size the
 * widget reports, so all of it is unit tested without a window.
 * Pure C99: no CUI, no platform. */
#ifndef EC_VIEW_H
#define EC_VIEW_H

#include "core/ec_doc.h"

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

typedef struct ec_view {
    ec_doc *doc;
    size_t caret, anchor;      /* the selection runs from one to the other; equal = none */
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
bool ec_view_has_sel(const ec_view *v);
void ec_view_sel(const ec_view *v, size_t *a, size_t *b);         /* ordered */
size_t ec_view_caret_line(const ec_view *v);
int ec_view_col(const ec_view *v, size_t pos);                    /* the column of pos on its line, tabs expanded */
size_t ec_view_pos_at(const ec_view *v, size_t line, int col);    /* the position closest to a column */
int ec_view_visible_lines(const ec_view *v);

/* Movement. `extend` keeps the anchor (Shift). Each move starts a new undo step. */
void ec_view_move(ec_view *v, size_t pos, bool extend);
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

#ifdef __cplusplus
}
#endif
#endif
