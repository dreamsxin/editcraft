/* ec_view: what one editor pane shows of a document: the caret, the
 * selection and the scroll position, plus every editing operation as plain
 * logic. Nothing here knows about pixels beyond the character cell size the
 * widget reports, so all of it is unit tested without a window.
 * Pure C99: no CUI, no platform. */
#ifndef EC_VIEW_H
#define EC_VIEW_H

#include "core/ec_doc.h"
#include "core/ec_syntax.h"
#include "core/ec_fold.h"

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

typedef struct ec_clip_range { size_t start, end; } ec_clip_range;

/* ---- word wrap ----
 * With word wrap a line is shown on several rows. A row is a stretch of one
 * line told in the line's columns (tabs expanded): it begins at the byte
 * `start` and the column `indent`, and shows the text up to `end`. A row
 * breaks after a blank when there is one, else before the character that
 * does not fit; a character never is cut in two. The blanks between a row's
 * end and the next row's start are not carried over to the next row. */
typedef enum ec_wrap { EC_WRAP_OFF = 0, EC_WRAP_WINDOW, EC_WRAP_COLUMN } ec_wrap;

typedef struct ec_wrap_row {
    size_t start, end;          /* bytes: the text the row shows */
    int indent;                 /* the line column the row begins at */
    int col;                    /* the line column after the last cell it shows */
} ec_wrap_row;

/* The rows of the line laid out last: made again when the document, the line
 * or the width changes. */
typedef struct ec_wrap_rows {
    size_t line;
    uint64_t seq;               /* the document's revision it was made for */
    int limit, tab;
    ec_wrap_row *row;
    size_t n, cap;
} ec_wrap_rows;

/* Select Word All: ordered, disjoint ranges of equal byte length. After
 * replacement each start becomes a caret for subsequent typing. */
typedef struct ec_word_selection {
    size_t *start, count, primary, len;
    uint64_t seq;
} ec_word_selection;

typedef struct ec_view {
    ec_doc *doc;
    size_t caret, anchor;      /* the selection runs from one to the other; equal = none */
    size_t virtual_pos;        /* the byte offset that owns the virtual caret */
    uint64_t virtual_seq;      /* the document revision when the position was set */
    int virtual_cells;         /* extra display columns past the physical end of the line */
    bool allow_virtual_space;
    bool indent_on_paste;    /* ordinary multiline clipboard text, independent of Enter */
    bool fixed_column_paste;   /* preserve the active end when pasting into a rectangle */
    ec_column_selection column;
    ec_word_selection words;
    ec_clip_range *clip_ranges; /* owned byte ranges, moved with the view */
    size_t clip_count, clip_index, clip_end;
    uint64_t clip_seq;
    int want_col;              /* the column vertical moves come back to; -1 = none */
    size_t top_line;           /* the first line shown */
    int scroll_x;              /* pixels scrolled off the left edge */
    ec_wrap wrap;              /* Document > Word-wrap: off, at the window edge, or after a column */
    ec_wrap wrap_last;         /* the method Word-wrap comes back to when it is turned on again */
    bool wrap_save;            /* Word Wrap Options: the wrapped lines are saved with line breaks */
    int wrap_col;              /* the column wrapped after (EC_WRAP_COLUMN) */
    int wrap_cells;            /* the cells a row holds (EC_WRAP_WINDOW); the widget sets it from its width */
    size_t top_row;            /* the row of the top line that is shown first */
    ec_wrap_rows rows;         /* the line laid out last */
    ec_fold_map folds;         /* code folding: the lines of the document that are shown (ec_fold.c); freed with the rows */
    /* With word wrap a place can be the end of one row and the start of the
     * next. The caret at such a place is shown at the end of the row that
     * ends there, unless it was put there for the row that begins there (a
     * move by rows, Home, the pointer on that row): caret_row says so while
     * the caret is at caret_row_pos and the text is as it was. */
    size_t caret_row_pos, caret_row;
    uint64_t caret_row_seq;
    int tab_size;              /* columns per tab stop */
    bool use_tabs;             /* Tab inserts a tab character instead of spaces */
    bool auto_indent;          /* a new line starts with the indentation of the previous one */
    char indent_open, indent_close, end_statement;   /* Tab/Indent: Enter after the open one indents a level more; the close
                                                     * one typed first on a line takes a level away; Enter after the end of a
                                                     * statement takes the indentation of the line the statement begins on. 0: none */
    bool overtype;             /* typing replaces */
    bool sticky_select;        /* Begin/End Selection is on: every move of the caret extends the selection */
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
/* Begin/End Selection (Edit > Select): while it is on, every move of the
 * caret extends the selection from its anchor, Shift or not. What sets a
 * selection outright (Select Word, Select Line, Select All) is not a move. */
void ec_view_sticky_select(ec_view *v, bool on);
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
bool ec_view_select_number(ec_view *v);    /* double click: punctuation between digits belongs to the number */
/* Sum selected decimal numbers without changing the document or clipboard. */
typedef enum ec_sum_result { EC_SUM_EMPTY, EC_SUM_OK, EC_SUM_RANGE } ec_sum_result;
ec_sum_result ec_view_sum(ec_view *v, char *result, size_t cap, size_t *count);
size_t ec_view_select_word_all(ec_view *v);
size_t ec_view_word_count(const ec_view *v);
void ec_view_words_clear(ec_view *v);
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
/* The text of the column selection: its rows, separated by the document's line
 * breaks, terminated; NULL when there is none. The caller frees it. */
char *ec_view_column_text(ec_view *v, size_t *len);
bool ec_view_column_copy(ec_view *v);
bool ec_view_column_replace(ec_view *v, const char *text, size_t len);
bool ec_view_column_paste(ec_view *v, const char *text, size_t len);
bool ec_view_fill_column(ec_view *v, const char *text, ec_fill_mode mode);

/* Scrolling */
void ec_view_ensure_visible(ec_view *v);
void ec_view_scroll_lines(ec_view *v, int lines);
void ec_view_scroll_to_line(ec_view *v, size_t line);
void ec_view_scroll_x(ec_view *v, int px);
/* The view shows `line` from its row `row`, with `px` scrolled off the left,
 * as far as the document goes (Window > Others > Scroll Sync: the other
 * documents take the place of the one that was scrolled). */
void ec_view_scroll_to(ec_view *v, size_t line, size_t row, int px);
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
bool ec_view_copy_append(ec_view *v);          /* what is copied follows the clipboard's text (Edit > Clipboard > Copy Append) */
bool ec_view_cut_append(ec_view *v);
bool ec_view_paste(ec_view *v);
bool ec_view_paste_text(ec_view *v, const char *text, size_t len);
bool ec_view_duplicate_line(ec_view *v);
bool ec_view_move_lines(ec_view *v, bool up);
bool ec_view_transpose(ec_view *v);
bool ec_view_change_case(ec_view *v, int mode);
bool ec_view_undo(ec_view *v);
bool ec_view_redo(ec_view *v);
/* Undo/Redo to Last Save (Edit > Clipboard): ec_doc_to_saved, with the view
 * put as undo and redo put it (one selection, no column or word selection). */
ec_saved ec_view_to_saved(ec_view *v);

/* the lines a selection covers (the caret's line without one); a selection
 * that ends at the start of a line does not include it */
void ec_view_sel_lines(const ec_view *v, size_t *l1, size_t *l2);

/* ---- code folding (ec_fold.c) ----
 * The lines a collapsed fold hides are not shown: the caret does not move
 * through them, and scrolling, the rows and the pages pass over them. */
void ec_view_folding(ec_view *v, bool use);              /* View > Use Code Folding: whether the folds of the document hide lines here */
void ec_view_top_shown(ec_view *v);                      /* the top line is within the document, and one that is shown */

/* ---- word wrap (ec_view_wrap.c) ----
 * Without word wrap every line is one row that begins at its first byte and
 * column 0, so each of these comes to what its name says of a line. */
void ec_view_set_wrap(ec_view *v, ec_wrap wrap);
int ec_view_wrap_limit(const ec_view *v);              /* the cells a row holds; 0 without word wrap */
size_t ec_view_row_count(const ec_view *v, size_t line);
/* The text [a,b), which is without line breaks, as rows of at most `limit`
 * cells with tabs stopping at every `tab`: the way Word Wrap lays a line out,
 * for a width of the caller's own (printing lays its pages out with it). The
 * rows are as a view's: `indent` is the column of the text a row begins at.
 * False when they could not be made: `rows` is empty then. */
bool ec_view_layout_rows(const ec_doc *d, size_t a, size_t b, int limit, int tab, ec_wrap_rows *rows);
size_t ec_view_row_of(const ec_view *v, size_t pos);   /* the row of its line a position is shown on: where a row ends and the next begins, the row that ends */
size_t ec_view_caret_row(const ec_view *v);            /* the row the caret is shown on */
size_t ec_view_row_at(const ec_view *v, size_t line, int col);   /* the row the line's column `col` is on; one that begins there */
/* what the row shows: from `start` to `end`; the row starts at the line column `indent` */
void ec_view_row_range(const ec_view *v, size_t line, size_t row, size_t *start, size_t *end);
int ec_view_row_indent(const ec_view *v, size_t line, size_t row);
int ec_view_row_width(const ec_view *v, size_t line, size_t row);   /* the cells the row shows, tabs and wide characters expanded */
int ec_view_row_col(const ec_view *v, size_t pos);     /* cells from the start of its row to a position */
/* the position nearest to `col` cells into the row: never past what the row shows */
size_t ec_view_row_pos(const ec_view *v, size_t line, size_t row, int col);
/* The caret goes to `col` cells into the row, past the end of the line's text
 * when virtual space allows that; the row is the one it is shown on. */
void ec_view_move_to_row(ec_view *v, size_t line, size_t row, int col, bool extend);
/* The caret, which is on `line`, is shown on `row` / on the row the column is
 * on: said by what put it there (ec_view_move_to_column says so itself). */
void ec_view_caret_on_row(ec_view *v, size_t row);
void ec_view_caret_at_column(ec_view *v, size_t line, int col);
int ec_view_caret_x(const ec_view *v);                 /* the caret's place in its row, virtual space included */
/* `rows` visual rows away from a place (below 0: up), stopping at the first or the last row of the document */
void ec_view_rows_move(const ec_view *v, size_t line, size_t row, long rows, size_t *out_line, size_t *out_row);
/* how many visual rows one place is below another (above: negative) */
long ec_view_rows_between(const ec_view *v, size_t line, size_t row, size_t to_line, size_t to_row);
/* The text as Word Wrap Options > Save wrapped lines with CR/LF writes it:
 * a line break where every row but the last of a line ends. malloc'd; the
 * text as it is without word wrap. NULL when out of memory. */
char *ec_view_wrapped_text(const ec_view *v, size_t *len);
void ec_view_rows_free(ec_view *v);

/* ---- Tools > Sort ----
 * The lines of the selection are put in order, or those of the whole
 * document without one; with a column selection the lines it spans are
 * ordered by the text inside it. Only the text of the lines changes places:
 * the line breaks stay where they were. */
typedef struct ec_sort {
    bool descending;           /* Order: descending instead of ascending */
    bool case_sensitive;       /* Case sensitive */
    bool unique;               /* Remove duplicates: of lines whose compared text is the same, the first in order stays */
    bool numeric;              /* Numeric sort: digits at the same place in both lines are a number, compared by value */
    int column;                /* Starting column: what precedes it (characters, counted from 1) is left out of the comparison; below 2: all of the line. Not used with a column selection */
} ec_sort;
/* One undo step; the caret is at the start of the sorted lines. false when
 * there is nothing to change, the document is read only, or the memory ran
 * out. */
bool ec_view_sort_lines(ec_view *v, const ec_sort *sort);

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
bool ec_view_expand_all_tabs(ec_view *v);    /* ignore selection for the range, keep it for Undo */
bool ec_view_indent(ec_view *v, int levels);      /* the selected lines, or the caret's; below 0 takes a level away */
bool ec_view_join_lines_spaces(ec_view *v);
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
/* Copy Marked Lines: the marked lines, each with its line break, replace the
 * clipboard. Cut Marked Lines copies them so and deletes them in one step.
 * false when no line is marked. */
bool ec_view_copy_marked_lines(ec_view *v);
bool ec_view_cut_marked_lines(ec_view *v);
/* Set Marker Dup Lines: a marker on every line whose text appears twice. */
bool ec_view_mark_duplicates(ec_view *v);

/* Copy and Cut with nothing selected, as EditPlus has them (the option Copy on
 * Selection Only is off): the current line, its line break included. Cut
 * takes the line away as Delete Line does. false when there is no clipboard,
 * when the document is read only (Cut), or when the line is the empty one a
 * document that ends with a line break has (Cut: nothing to take). */
bool ec_view_copy_line(ec_view *v);
bool ec_view_cut_line(ec_view *v);

/* Drag and drop (Edit > Others > Allow Drag & Drop): the stream selection, or
 * a copy of it, goes to `pos`, and what was dropped is the selection
 * afterwards. Nothing happens when `pos` is inside the selection or on one of
 * its edges, when it is a column selection, or when the document is read
 * only. One undo step. */
bool ec_view_drop_selection(ec_view *v, size_t pos, bool copy);

/* The word at `pos`, as Select Word would select it, without selecting
 * anything: a run of letters, digits, the underscore and non-ASCII characters.
 * false on blanks, on a line break, on punctuation and in an empty document. */
bool ec_view_word_at(const ec_view *v, size_t pos, size_t *a, size_t *b);

/* ---- text transforms (ec_view_text.c) ----
 * The selection, or the whole document without one, as one undo step.
 * false when there is nothing to do or the text does not fit the transform
 * (bad Base64, a stray '%' in URL decode). */
typedef enum ec_view_text_op {
    EC_TEXT_BASE64_ENCODE = 0, EC_TEXT_BASE64_DECODE, EC_TEXT_URL_ENCODE, EC_TEXT_URL_DECODE,
    EC_TEXT_STRIP_HTML, EC_TEXT_ANSI_TO_ENTITY, EC_TEXT_ENTITY_TO_ANSI, EC_TEXT_JSON_BEAUTIFY, EC_TEXT_JSON_UNESCAPE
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
