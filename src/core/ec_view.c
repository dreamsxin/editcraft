/* ec_view: the caret, selection and scroll position of one editor pane, and
 * the editing operations on them. See ec_view.h. */
#include "core/ec_view.h"
#include "core/ec_cliptext.h"

#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#define EC_MAX_TAB 64   /* also the size of the scratch buffers Tab fills */

/* tell the document where the selection is, so that undo steps can put it back */
static void ec__sync(ec_view *v) { ec_doc_set_selection(v->doc, v->anchor, v->caret); }

static bool ec__clip_active(const ec_view *v) {
    if (!v->clip_ranges || v->clip_seq != v->doc->edit_seq) return false;
    const ec_clip_range *field = &v->clip_ranges[v->clip_index];
    return v->anchor >= field->start && v->anchor <= field->end &&
           v->caret >= field->start && v->caret <= field->end;
}

bool ec_view_clip_cancel(ec_view *v) {
    bool active = ec__clip_active(v);
    free(v->clip_ranges);
    v->clip_ranges = NULL;
    return active;
}

static void ec__clip_check(ec_view *v) {
    if (v->clip_ranges && !ec__clip_active(v)) ec_view_clip_cancel(v);
}

/* A contained edit resizes the active field and shifts subsequent fields.
 * Earlier fields stay fixed even when two markers share a byte position. */
static void ec__clip_edit(ec_view *v, uint64_t previous, size_t start, size_t end, size_t inserted) {
    if (!v->clip_ranges || previous == v->doc->edit_seq) return;
    ec_clip_range *field = &v->clip_ranges[v->clip_index];
    if (v->clip_seq != previous || start < field->start || end > field->end) {
        ec_view_clip_cancel(v);
        return;
    }
    size_t removed = end - start;
    field->end = field->end - removed + inserted;
    for (size_t i = v->clip_index + 1; i < v->clip_count; i++) {
        v->clip_ranges[i].start = v->clip_ranges[i].start - removed + inserted;
        v->clip_ranges[i].end = v->clip_ranges[i].end - removed + inserted;
    }
    v->clip_end = v->clip_end - removed + inserted;
    v->clip_seq = v->doc->edit_seq;
}

bool ec_view_clip_step(ec_view *v, bool backwards) {
    ec__clip_check(v);
    if (!v->clip_ranges) return false;
    if (backwards) {
        if (v->clip_index == 0) return true;
        v->clip_index--;
    } else {
        if (v->clip_index + 1 == v->clip_count) {
            size_t end = v->clip_end;
            ec_view_clip_cancel(v);
            ec_view_select(v, end, end);
            return true;
        }
        v->clip_index++;
    }
    ec_clip_range field = v->clip_ranges[v->clip_index];
    ec_view_select(v, field.start, field.end);
    return true;
}

static int ec__tab(const ec_view *v) {
    int ts = v->tab_size > 0 ? v->tab_size : 4;
    return ts > EC_MAX_TAB ? EC_MAX_TAB : ts;
}

/* word characters are letters, digits, underscore and everything non-ASCII (1);
 * line breaks and blanks are 0; the rest is punctuation (2) */
static int ec__class(const ec_doc *d, size_t pos) {
    unsigned char c = (unsigned char)ec_doc_char(d, pos);
    if (c == 0) return 0;
    if (c >= 0x80) return 1;
    if (isalnum(c) || c == '_') return 1;
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') return 0;
    return 2;
}

/* columns a character takes on: most take one, the wide characters of the
 * East Asian scripts two, combining marks none */
static int ec__width(const ec_doc *d, size_t i) {
    uint32_t cp = 0;
    ec_doc_decode(d, i, &cp);
    return ec_char_width(cp);
}

/* the content of a line: where it starts and where its terminator begins */
static void ec__content(const ec_doc *d, size_t line, size_t *start, size_t *end) {
    *start = ec_doc_line_start(d, line);
    *end = ec_doc_line_end(d, line) - (size_t)ec_doc_line_term(d, line);
}

size_t ec_view_line_len(const ec_view *v, size_t line) {
    size_t a, b;
    ec__content(v->doc, line, &a, &b);
    return b - a;
}

/* ---------------------------------------------------------- basics */

void ec_view_init(ec_view *v, ec_doc *doc) {
    memset(v, 0, sizeof *v);
    v->doc = doc;
    v->tab_size = 4;
    v->auto_indent = true;        /* Document > Auto Indent is on unless turned off */
    v->indent_open = '{';         /* Tab/Indent, as EditPlus has them */
    v->indent_close = '}';
    v->end_statement = ';';
    v->wrap_col = 80;             /* Word Wrap Options: the format column, as in EditPlus */
    v->want_col = -1;
    v->wrap_last = EC_WRAP_WINDOW;   /* Word-wrap Options: at the window edge unless said otherwise */
    v->caret_row_pos = SIZE_MAX;
    v->m.line_h = 18;
    v->m.char_w = 8;
}

bool ec_view_has_sel(const ec_view *v) { return v->caret != v->anchor; }

void ec_view_sel(const ec_view *v, size_t *a, size_t *b) {
    if (v->caret < v->anchor) { *a = v->caret; *b = v->anchor; }
    else { *a = v->anchor; *b = v->caret; }
}

size_t ec_view_caret_line(const ec_view *v) { return ec_doc_line_of(v->doc, v->caret); }

int ec_view_visible_lines(const ec_view *v) { return v->m.line_h > 0 ? v->m.view_h / v->m.line_h : 1; }

int ec_view_col(const ec_view *v, size_t pos) {
    const ec_doc *d = v->doc;
    int ts = ec__tab(v), col = 0;
    size_t i = ec_doc_line_start(d, ec_doc_line_of(d, pos));
    while (i < pos && i < d->len) {                 /* a position past the end is the end: to walk on from there would never end */
        int width = ec_doc_char(d, i) == '\t' ? ts - col % ts : ec__width(d, i);
        if (width > INT_MAX - 1 - col) return INT_MAX - 1;
        col += width;
        i = ec_doc_next(d, i);
    }
    return col;
}

size_t ec_view_pos_at(const ec_view *v, size_t line, int col) {
    const ec_doc *d = v->doc;
    size_t n = ec_doc_line_count(d), a, b;
    if (line >= n) line = n - 1;
    ec__content(d, line, &a, &b);
    if (col <= 0) return a;
    int ts = ec__tab(v), c = 0;
    for (size_t i = a; i < b;) {
        int w = ec_doc_char(d, i) == '\t' ? ts - c % ts : ec__width(d, i);
        if (w > col - c) return col - c <= w - (col - c) ? i : ec_doc_next(d, i);   /* inside a tab: the nearer edge */
        c += w;
        i = ec_doc_next(d, i);
        if (c == col) return i;
    }
    return b;
}

int ec_view_virtual_cells(const ec_view *v) {
    if (!v->allow_virtual_space || !v->virtual_cells || ec_view_has_sel(v) ||
        v->virtual_pos != v->caret || v->virtual_seq != v->doc->edit_seq) return 0;
    return v->virtual_cells;
}

int ec_view_caret_col(const ec_view *v) {
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) return v->column.col;
    int column = ec_view_col(v, v->caret), cells = ec_view_virtual_cells(v);
    return cells <= INT_MAX - 1 - column ? column + cells : INT_MAX - 1;
}

void ec_view_sticky_select(ec_view *v, bool on) {
    v->sticky_select = on;
}

void ec_view_set_virtual_space(ec_view *v, bool enabled) {
    if (v->allow_virtual_space == enabled) return;
    v->allow_virtual_space = enabled;
    v->virtual_cells = 0;
    v->want_col = -1;
}

/* -------------------------------------------------------- movement */

void ec_view_move(ec_view *v, size_t pos, bool extend) {
    ec_view_words_clear(v);
    if (v->sticky_select) extend = true;            /* Begin/End Selection: the move extends the selection */
    if (ec_view_column_mode(v) != EC_COLUMN_MARK) ec_view_column_clear(v);
    if (pos > v->doc->len) pos = v->doc->len;
    v->caret = pos;
    v->virtual_cells = 0;
    v->want_col = -1;
    v->caret_row_pos = SIZE_MAX;      /* a move by bytes: at the end of a row, not at the start of the next */
    if (!extend) v->anchor = pos;
    ec__clip_check(v);
    ec__sync(v);
    ec_doc_break_undo(v->doc);
}

static void ec__move_virtual(ec_view *v, size_t pos, int cells) {
    ec_view_move(v, pos, false);
    v->virtual_cells = cells;
    v->virtual_pos = v->caret;
    v->virtual_seq = v->doc->edit_seq;
}

void ec_view_move_to_column(ec_view *v, size_t line, int col, bool extend) {
    size_t pos = ec_view_pos_at(v, line, col);
    if (v->allow_virtual_space && !extend && col > 0) {
        size_t start, end;
        ec__content(v->doc, ec_doc_line_of(v->doc, pos), &start, &end);
        if (pos == end) {
            int real_col = ec_view_col(v, pos);
            if (col == INT_MAX) col--;
            if (col > real_col) { ec__move_virtual(v, pos, col - real_col); goto shown; }
        }
    }
    ec_view_move(v, pos, extend);
shown:
    if (v->wrap != EC_WRAP_OFF) ec_view_caret_at_column(v, line, col);   /* a column is on the row that shows it */
}

void ec_view_left(ec_view *v, bool extend) {
    int cells = ec_view_virtual_cells(v);
    if (cells > 0) ec__move_virtual(v, v->caret, cells - 1);
    else ec_view_move(v, ec_doc_prev(v->doc, v->caret), extend);
}

void ec_view_right(ec_view *v, bool extend) {
    if (v->allow_virtual_space && !extend && !ec_view_has_sel(v)) {
        size_t start, end;
        ec__content(v->doc, ec_view_caret_line(v), &start, &end);
        if (v->caret == end) {
            if (ec_view_caret_col(v) < INT_MAX - 1) ec__move_virtual(v, end, ec_view_virtual_cells(v) + 1);
            return;
        }
    }
    ec_view_move(v, ec_doc_next(v->doc, v->caret), extend);
}

static size_t ec__word_left(const ec_doc *d, size_t pos) {
    if (pos == 0) return 0;
    size_t p = ec_doc_prev(d, pos);
    int c = ec__class(d, p);
    while (p > 0 && ec__class(d, ec_doc_prev(d, p)) == c) p = ec_doc_prev(d, p);
    if (c == 0 && p > 0) {           /* blanks: go on to the word or the marks before them */
        c = ec__class(d, ec_doc_prev(d, p));
        while (p > 0 && ec__class(d, ec_doc_prev(d, p)) == c) p = ec_doc_prev(d, p);
    }
    return p;
}

static size_t ec__word_right(const ec_doc *d, size_t pos) {
    if (pos >= d->len) return d->len;
    int c = ec__class(d, pos);
    size_t p = ec_doc_next(d, pos);
    while (p < d->len && ec__class(d, p) == c) p = ec_doc_next(d, p);
    if (c == 0 && p < d->len) {      /* blanks: go on to the end of what follows */
        c = ec__class(d, p);
        while (p < d->len && ec__class(d, p) == c) p = ec_doc_next(d, p);
    }
    return p;
}

void ec_view_word_left(ec_view *v, bool extend) { ec_view_move(v, ec__word_left(v->doc, v->caret), extend); }
void ec_view_word_right(ec_view *v, bool extend) { ec_view_move(v, ec__word_right(v->doc, v->caret), extend); }

/* the caret goes to `col` cells into a row: virtual space past the end of the line's text when that is allowed */
void ec_view_move_to_row(ec_view *v, size_t line, size_t row, int col, bool extend) {
    size_t pos = ec_view_row_pos(v, line, row, col);
    if (v->allow_virtual_space && !extend && col > 0) {
        size_t start, end;
        ec__content(v->doc, line, &start, &end);
        if (pos == end) {
            int real_col = ec_view_row_col(v, pos);
            if (col == INT_MAX) col--;
            if (col > real_col) { ec__move_virtual(v, pos, col - real_col); goto shown; }
        }
    }
    ec_view_move(v, pos, extend);
shown:
    ec_view_caret_on_row(v, row);      /* it was put there for this row */
}

/* a vertical move: every one of them returns to the column the last one left */
static void ec__vertical(ec_view *v, size_t line, size_t row, bool extend) {
    if (v->want_col < 0) v->want_col = ec_view_caret_x(v);
    int col = v->want_col;
    ec_view_move_to_row(v, line, row, col, extend);
    v->want_col = col;
}

/* the row the caret is shown on */
static void ec__caret_row(const ec_view *v, size_t *line, size_t *row) {
    *line = ec_view_caret_line(v);
    *row = ec_view_caret_row(v);
}

void ec_view_up(ec_view *v, bool extend) {
    size_t line, row, step;
    const ec_fold_map *folds = ec_fold_view(v);
    ec__caret_row(v, &line, &row);
    if (row > 0) { ec__vertical(v, line, row - 1, extend); return; }
    step = ec_fold_prev(folds, v->doc, line);        /* the line before it that is shown */
    if (step < ec_doc_line_count(v->doc)) ec__vertical(v, step, ec_view_row_count(v, step) - 1, extend);
}

void ec_view_down(ec_view *v, bool extend) {
    size_t line, row, step;
    const ec_fold_map *folds = ec_fold_view(v);
    ec__caret_row(v, &line, &row);
    if (row + 1 < ec_view_row_count(v, line)) { ec__vertical(v, line, row + 1, extend); return; }
    step = ec_fold_next(folds, v->doc, line);        /* the line after it that is shown */
    if (step < ec_doc_line_count(v->doc)) ec__vertical(v, step, 0, extend);
}

static size_t ec__first_non_blank(const ec_doc *d, size_t from, size_t to) {
    size_t i = from;
    while (i < to && (ec_doc_char(d, i) == ' ' || ec_doc_char(d, i) == '\t')) i = ec_doc_next(d, i);
    return i;
}

/* brackets of any kind, as plain characters: what a statement is read by below */
static bool ec__opener(char c) { return c == '(' || c == '[' || c == '{'; }
static bool ec__closer(char c) { return c == ')' || c == ']' || c == '}'; }

/* Home: the first non-blank character of the row, then the start of the row, then back */
void ec_view_home(ec_view *v, bool extend) {
    size_t line, row, start, end, fb;
    ec__caret_row(v, &line, &row);
    ec_view_row_range(v, line, row, &start, &end);
    fb = ec__first_non_blank(v->doc, start, end);
    ec_view_move(v, v->caret != fb ? fb : start, extend);
    ec_view_caret_on_row(v, row);      /* Home is of the row the caret is shown on, and keeps it there */
}

/* End: the end of what the row shows */
void ec_view_end(ec_view *v, bool extend) {
    size_t line, row, start, end;
    ec__caret_row(v, &line, &row);
    ec_view_row_range(v, line, row, &start, &end);
    ec_view_move(v, end, extend);
}

/* a page is the rows of the view but one, up or down from the row the caret is on */
static void ec__page(ec_view *v, bool up, bool extend) {
    size_t line, row;
    long page = (long)ec_view_visible_lines(v) - 1;
    ec__caret_row(v, &line, &row);
    if (page <= 0) return;
    ec_view_rows_move(v, line, row, up ? -page : page, &line, &row);
    ec__vertical(v, line, row, extend);
}

void ec_view_page_up(ec_view *v, bool extend) { ec__page(v, true, extend); }

void ec_view_page_down(ec_view *v, bool extend) { ec__page(v, false, extend); }

void ec_view_doc_home(ec_view *v, bool extend) { ec_view_move(v, 0, extend); }
void ec_view_doc_end(ec_view *v, bool extend) { ec_view_move(v, v->doc->len, extend); }

/* ------------------------------------------------------- selections */

void ec_view_select(ec_view *v, size_t a, size_t b) {
    ec_view_words_clear(v);
    if (ec_view_column_mode(v) != EC_COLUMN_MARK) ec_view_column_clear(v);
    if (a > v->doc->len) a = v->doc->len;
    if (b > v->doc->len) b = v->doc->len;
    v->anchor = a;
    v->caret = b;
    ec__clip_check(v);
    v->virtual_cells = 0;
    v->want_col = -1;
    ec__sync(v);
    ec_doc_break_undo(v->doc);
}

/* the run of one kind of character around the caret; blanks do not run across lines */
static void ec__run(const ec_doc *d, size_t pos, size_t *a, size_t *b) {
    int c = ec__class(d, pos < d->len ? pos : ec_doc_prev(d, pos));
    size_t p = pos, q = pos;
    while (p > 0 && ec__class(d, ec_doc_prev(d, p)) == c && ec_doc_char(d, ec_doc_prev(d, p)) != '\r' && ec_doc_char(d, ec_doc_prev(d, p)) != '\n') p = ec_doc_prev(d, p);
    while (q < d->len && ec__class(d, q) == c && ec_doc_char(d, q) != '\r' && ec_doc_char(d, q) != '\n') q = ec_doc_next(d, q);
    *a = p;
    *b = q;
}

static bool ec__digit_at(const ec_doc *d, size_t at) {
    return at < d->len && ec_doc_char(d, at) >= '0' && ec_doc_char(d, at) <= '9';
}

static bool ec__number_part(const ec_doc *d, size_t at) {
    char c = ec_doc_char(d, at);
    return ec__digit_at(d, at) || ((c == ',' || c == '.') && at &&
           ec__digit_at(d, at - 1) && ec__digit_at(d, at + 1));
}

bool ec_view_select_number(ec_view *v) {
    ec_doc *d = v->doc;
    size_t a = v->caret, b = a;
    if (a >= d->len || !ec__number_part(d, a)) return false;
    while (a && ec__number_part(d, a - 1)) a--;
    while (b < d->len && ec__number_part(d, b)) b++;
    if ((a && ec__class(d, a - 1) == 1) || (b < d->len && ec__class(d, b) == 1)) return false;
    ec_view_select(v, a, b);
    return true;
}

void ec_view_select_word(ec_view *v) {
    size_t a, b;
    ec__run(v->doc, v->caret, &a, &b);
    ec_view_select(v, a, b);
}

void ec_view_words_clear(ec_view *v) {
    free(v->words.start);
    v->words = (ec_word_selection){ 0 };
}

size_t ec_view_word_count(const ec_view *v) {
    const ec_word_selection *w = &v->words;
    if (!w->count || w->seq != v->doc->edit_seq || v->anchor != w->start[w->primary] ||
        v->caret != v->anchor + w->len) return 0;
    return w->count;
}

size_t ec_view_select_word_all(ec_view *v) {
    ec_doc *d = v->doc;
    ec_word_selection w = { 0 };
    size_t a, b, cap = 0;
    if (ec_view_virtual_cells(v) || !ec_view_word_at(v, v->caret, &a, &b)) return 0;
    w.len = b - a;
    w.seq = d->edit_seq;
    for (size_t i = 0; i < d->len;) {
        if (ec__class(d, i) != 1) { i = ec_doc_next(d, i); continue; }
        size_t start = i;
        do { i = ec_doc_next(d, i); } while (i < d->len && ec__class(d, i) == 1);
        if (i - start != w.len) continue;
        size_t k = 0;
        while (k < w.len && ec_doc_char(d, start + k) == ec_doc_char(d, a + k)) k++;
        if (k != w.len) continue;
        if (w.count == cap) {
            if (cap > SIZE_MAX / sizeof *w.start / 2) { free(w.start); return 0; }
            cap = cap ? cap * 2 : 16;
            size_t *grown = realloc(w.start, cap * sizeof *grown);
            if (!grown) { free(w.start); return 0; }
            w.start = grown;
        }
        if (start == a) w.primary = w.count;
        w.start[w.count++] = start;
    }
    if (!w.count || w.start[w.primary] != a) { free(w.start); return 0; }
    ec_view_clip_cancel(v);
    ec_view_column_clear(v);
    ec_view_select(v, a, b);
    v->words = w;
    return w.count;
}

/* Work backwards in the old coordinates, then translate all insertion points
 * together. Undo restores the primary selection that started the edit. */
/* erase is -1 or +1 for Backspace or Delete at empty carets, 0 for replacement. */
static bool ec__put_words(ec_view *v, const char *text, size_t len, int erase) {
    ec_word_selection *w = &v->words;
    ec_doc *d = v->doc;
    if (d->read_only || len > (SIZE_MAX - (d->len - w->count * w->len)) / w->count) return false;
    ec__sync(v);
    ec_doc_break_undo(d);
    ec_doc_begin_step(d);
    bool ok = true;
    /* Save widths before editing: a deletion can join two line terminators. */
    size_t *width = NULL;
    if (erase) {
        width = malloc(w->count * sizeof *width);
        if (!width) { ec_doc_end_step(d); return false; }
        for (size_t i = 0; i < w->count; i++) {
            size_t pos = w->start[i];
            width[i] = erase < 0 ? (pos ? pos - ec_doc_prev(d, pos) : 0)
                                 : (pos < d->len ? ec_doc_next(d, pos) - pos : 0);
        }
    }
    for (size_t i = w->count; i > 0; i--) {
        size_t n = width ? width[i - 1] : w->len;
        size_t pos = w->start[i - 1] - (erase < 0 ? n : 0);
        if (!ec_doc_replace(d, pos, n, text, len)) { ok = false; break; }
    }
    ec_doc_end_step(d);
    if (ok) {
        size_t removed = 0, kept = 0, primary = w->primary;
        for (size_t i = 0; i < w->count; i++) {
            size_t n = width ? width[i] : w->len;
            size_t at = w->start[i] - removed - (erase < 0 ? n : 0) + (i + 1) * len;
            removed += n;
            if (!kept || at != w->start[kept - 1]) w->start[kept++] = at;
            if (i == primary) w->primary = kept - 1;
        }
        w->count = kept;
        w->len = 0;
        w->seq = d->edit_seq;
        v->caret = v->anchor = w->start[w->primary];
    } else {
        ec_view_words_clear(v);
        if (v->caret > d->len) v->caret = d->len;
        v->anchor = v->caret;
    }
    free(width);
    v->want_col = -1;
    ec__sync(v);
    ec_doc_break_undo(d);
    return ok;
}

void ec_view_select_line(ec_view *v) {
    size_t line = ec_view_caret_line(v);
    ec_view_select(v, ec_doc_line_start(v->doc, line), ec_doc_line_end(v->doc, line));
}

void ec_view_select_all(ec_view *v) { ec_view_select(v, 0, v->doc->len); }

/* -------------------------------------------------------- scrolling */

void ec_view_scroll_lines(ec_view *v, int lines) {
    /* by the rows shown: without word wrap a line is one, and the lines a fold hides are passed over */
    ec_view_rows_move(v, v->top_line, v->wrap != EC_WRAP_OFF ? v->top_row : 0, lines, &v->top_line, &v->top_row);
}

void ec_view_top_shown(ec_view *v) {
    size_t n = ec_doc_line_count(v->doc), step;
    const ec_fold_map *folds = ec_fold_view(v);
    if (v->top_line >= n) v->top_line = n ? n - 1 : 0;
    if (!ec_fold_hidden(folds, v->doc, v->top_line)) return;
    step = ec_fold_next(folds, v->doc, v->top_line); /* the next line that is shown, or the last one before it */
    v->top_line = step < n ? step : ec_fold_prev(folds, v->doc, v->top_line);
    v->top_row = 0;
}

void ec_view_scroll_to_line(ec_view *v, size_t line) {
    v->top_line = line;
    v->top_row = 0;
    ec_view_top_shown(v);
}

void ec_view_scroll_x(ec_view *v, int px) { v->scroll_x = px > 0 ? px : 0; }

void ec_view_scroll_to(ec_view *v, size_t line, size_t row, int px) {
    size_t n = ec_doc_line_count(v->doc);
    if (line >= n) line = n ? n - 1 : 0;
    v->top_line = line;
    v->top_row = v->wrap != EC_WRAP_OFF && row && row < ec_view_row_count(v, line) ? row : 0;
    ec_view_top_shown(v);
    ec_view_scroll_x(v, px);
}

void ec_view_ensure_visible(ec_view *v) {
    size_t line = ec_view_caret_line(v);
    size_t row = ec_view_caret_row(v);
    int vis = ec_view_visible_lines(v);
    long off = ec_view_rows_between(v, v->top_line, v->top_row, line, row);   /* rows from the top to the caret; negative when it is above */
    if (off < 0) { v->top_line = line; v->top_row = row; }
    else if (vis > 0 && off >= vis) ec_view_rows_move(v, line, row, -(vis - 1), &v->top_line, &v->top_row);
    ec_view_top_shown(v);                          /* within the document, and a line that is shown */
    if (v->top_row && v->top_row >= ec_view_row_count(v, v->top_line)) v->top_row = 0;   /* the top line has fewer rows than it did */
    if (v->wrap == EC_WRAP_WINDOW && !ec_view_virtual_cells(v)) v->scroll_x = 0;       /* every row is as wide as the window */
    else if (v->m.char_w > 0 && v->m.view_w > v->m.char_w) {
        double x = (double)ec_view_caret_x(v) * v->m.char_w;
        double right = (double)v->scroll_x + v->m.view_w - v->m.char_w;
        if (x < v->scroll_x) v->scroll_x = (int)x;
        else if (x > right) {
            double scroll = x - (v->m.view_w - v->m.char_w);
            v->scroll_x = scroll < INT_MAX ? (int)scroll : INT_MAX;
        }
    }
}

void ec_view_center(ec_view *v) {
    size_t line, row;
    long half = (long)(ec_view_visible_lines(v) / 2);
    ec__caret_row(v, &line, &row);
    ec_view_rows_move(v, line, row, -half, &v->top_line, &v->top_row);
    ec_view_top_shown(v);
}

/* ---------------------------------------------------------- editing */

/* replace the selection (or nothing) with text, leaving the caret after it */
static bool ec__put_virtual(ec_view *v, const char *text, size_t *used, int cells) {
    size_t len = *used;
    int col = ec_view_col(v, v->caret), tab = ec__tab(v);
    size_t padding = 0;
    char *buffer;
    if ((size_t)cells > SIZE_MAX - len || len + (size_t)cells > SIZE_MAX - v->doc->len) return false;
    buffer = malloc(len + (size_t)cells);
    if (!buffer) return false;
    if (v->use_tabs) {
        for (int advance = tab - col % tab; advance <= cells; advance = tab) {
            buffer[padding++] = '\t';
            cells -= advance;
        }
    }
    memset(buffer + padding, ' ', (size_t)cells);
    padding += (size_t)cells;
    memcpy(buffer + padding, text, len);
    bool ok = ec_doc_insert(v->doc, v->caret, buffer, padding + len);
    free(buffer);
    if (ok) *used += padding;
    return ok;
}

static bool ec__put(ec_view *v, const char *text, size_t len, bool pad_virtual) {
    if (ec_view_word_count(v)) return ec__put_words(v, text, len, 0);
    ec_doc *d = v->doc;
    size_t a, b;
    ec__clip_check(v);
    uint64_t previous = d->edit_seq;
    ec_view_sel(v, &a, &b);
    int cells = ec_view_virtual_cells(v);
    if (cells && pad_virtual) {
        if (!len) return true;
        if (!ec__put_virtual(v, text, &len, cells)) return false;
    } else if (a != b) {
        if (!ec_doc_replace(d, a, b - a, text, len)) return false;
    } else if (v->overtype && !v->clip_ranges && len > 0 && !memchr(text, '\n', len) && !memchr(text, '\r', len)) {
        /* overtype writes over what is there, up to the end of the line */
        size_t ca, cb, e = v->caret, i = 0;
        ec__content(d, ec_view_caret_line(v), &ca, &cb);
        while (i < len && e < cb) { i++; e = ec_doc_next(d, e); }
        if (!ec_doc_replace(d, v->caret, e - v->caret, text, len)) return false;
        v->caret = v->anchor = v->caret + len;
        v->virtual_cells = 0;
        v->want_col = -1;
        ec__sync(v);
        return true;
    } else if (!ec_doc_insert(d, v->caret, text, len)) return false;
    ec__clip_edit(v, previous, a, b, len);
    v->caret = v->anchor = a + len;
    v->virtual_cells = 0;
    v->want_col = -1;
    ec__sync(v);
    return true;
}

/* line breaks in pasted or typed text take the document's own kind */
static char *ec__normalize(const ec_doc *d, const char *text, size_t len, size_t *out_len) {
    size_t i, any = 0;
    for (i = 0; i < len && !any; i++) any = text[i] == '\r' || text[i] == '\n';
    *out_len = len;
    if (!any) return NULL;
    const char *eol = ec_eol_bytes(d->eol);
    size_t el = ec_eol_len(d->eol), cap = len * el + 1;
    char *out = (char *)malloc(cap), *o = out;
    if (!out) return NULL;
    for (i = 0; i < len; i++) {
        if (text[i] == '\r') { if (i + 1 < len && text[i + 1] == '\n') i++; memcpy(o, eol, el); o += el; }
        else if (text[i] == '\n') { memcpy(o, eol, el); o += el; }
        else *o++ = text[i];
    }
    *out_len = (size_t)(o - out);
    return out;
}

static bool ec__type_close(ec_view *v, char close);

bool ec_view_type(ec_view *v, const char *text, size_t len) {
    if (v->doc->read_only || !text) return false;
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED)
        return ec_view_column_replace(v, text, len);
    if (!ec_view_word_count(v) && len == 1 && text[0] == v->indent_close && ec__type_close(v, text[0])) return true;
    size_t nlen = len;
    char *norm = ec__normalize(v->doc, text, len, &nlen);
    if (nlen != len && !norm) return false;
    bool ok = ec__put(v, norm ? norm : text, nlen, true);
    free(norm);
    return ok;
}

static bool ec__expand_clip(ec_view *v, const char *body, const char *date, size_t a, size_t b,
                            bool completion, bool quick) {
    ec_doc *doc = v->doc;
    ec_column_mode mode = ec_view_column_mode(v);
    if (!body || !*body || doc->read_only || mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) return false;
    size_t n = strlen(body), date_len = date ? strlen(date) : 0;
    size_t selected = completion ? 0 : b - a, length = 0, first = SIZE_MAX;
    size_t factor = date_len > 4 ? date_len : 4;
    if (selected == SIZE_MAX || n > (SIZE_MAX - selected - 1) / factor ||
        (date_len && !ec_utf8_valid(date, date_len))) return false;
    size_t count = 0;
    for (size_t i = 0; i + 1 < n; i++) {
        if (body[i] != '^') continue;
        if (body[i + 1] == '!') count++;
        if (body[i + 1] == '!' || body[i + 1] == '^' || body[i + 1] == '#') i++;
    }
    if (count > SIZE_MAX / sizeof(ec_clip_range)) return false;
    ec_clip_range *fields = count > 1 ? malloc(count * sizeof *fields) : NULL;
    if (count > 1 && !fields) return false;
    char *out = malloc(n * factor + selected + 1);
    if (!out) { free(fields); return false; }
    size_t field_index = 0;
    const char *eol = ec_eol_bytes(doc->eol);
    size_t eol_len = ec_eol_len(doc->eol);
    for (size_t i = 0; i < n; i++) {
        if (body[i] == '^' && i + 1 < n) {
            char next = body[i + 1];
            if (next == '@' && date) {
                memcpy(out + length, date, date_len);
                length += date_len;
                i++;
                continue;
            }
            if (next == '%' && i + 3 < n) {
                uint32_t codepoint = 0;
                size_t digits = 0;
                while (i + 2 + digits < n && digits < 6) {
                    unsigned char c = (unsigned char)body[i + 2 + digits];
                    unsigned char hex = c >= '0' && c <= '9' ? (unsigned char)(c - '0') :
                                        c >= 'A' && c <= 'F' ? (unsigned char)(c - 'A' + 10) :
                                        c >= 'a' && c <= 'f' ? (unsigned char)(c - 'a' + 10) : 255;
                    if (hex > 15) break;
                    codepoint = (codepoint << 4) | hex;
                    digits++;
                }
                if (digits >= 2 && codepoint <= 0x10FFFF && !(codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
                    char encoded[4];
                    int bytes = ec_utf8_encode(encoded, codepoint);
                    if (bytes > 0) {
                        memcpy(out + length, encoded, (size_t)bytes);
                        length += (size_t)bytes;
                        i += 1 + digits;
                        continue;
                    }
                }
            }
            if (next == '!') {
                size_t start = length;
                if (first == SIZE_MAX) {
                    first = length;
                    if (selected) ec_doc_copy(doc, a, b, out + length, selected + 1);
                    length += selected;
                }
                if (fields) fields[field_index++] = (ec_clip_range){start, length};
                i++;
                continue;
            }
            if (next == '^' || next == '#') i++;
        }
        int term;
        ec_eol_at(body, n, i, &term);
        if (term) {
            memcpy(out + length, eol, eol_len);
            length += eol_len;
            i += (size_t)term - 1;
        } else out[length++] = body[i];
    }
    if (!length) { free(out); free(fields); return false; }
    if (quick && first == SIZE_MAX) {
        for (size_t i = 1; i < length; i++) {
            if (out[i - 1] == '(' && out[i] == ')') { first = i; break; }
        }
    }
    bool reverse = v->caret < v->anchor, ok;
    ec_view_clip_cancel(v);
    ec_doc_set_selection(doc, v->anchor, v->caret);
    ec_doc_break_undo(doc);
    if (completion) {
        /* Keep the pre-completion caret as the start of this undo step. */
        ok = ec_doc_replace(doc, a, b - a, out, length);
        if (ok) ec_view_select(v, a + length, a + length);
    } else {
        bool overtype = v->overtype;
        v->overtype = false;
        ok = ec__put(v, out, length, true);
        v->overtype = overtype;
    }
    free(out);
    if (!ok) { free(fields); return false; }
    size_t end = v->caret, base = end - length;
    if (first != SIZE_MAX) {
        size_t start = base + first;
        ec_view_select(v, reverse ? start + selected : start, reverse ? start : start + selected);
    } else ec_doc_break_undo(doc);
    if (fields) {
        for (size_t i = 0; i < count; i++) {
            fields[i].start += base;
            fields[i].end += base;
        }
        v->clip_ranges = fields;
        v->clip_count = count;
        v->clip_index = 0;
        v->clip_end = end;
        v->clip_seq = doc->edit_seq;
    }
    return true;
}

bool ec_view_insert_clip(ec_view *v, const char *body, const char *date) {
    size_t a, b;
    ec_view_sel(v, &a, &b);
    return ec__expand_clip(v, body, date, a, b, false, false);
}

bool ec_view_complete_clip(ec_view *v, size_t start, size_t end, const char *body, const char *date, bool quick) {
    if (start > end || end > v->doc->len || ec_view_virtual_cells(v) || ec_view_word_count(v) ||
        ec_view_column_mode(v) != EC_COLUMN_NONE) return false;
    return ec__expand_clip(v, body, date, start, end, true, quick);
}

/* The indentation a new line gets (Tab/Indent): `from` is the line whose
 * indentation it copies, `more` the levels on top of it. */
static void ec__newline_indent(const ec_view *v, size_t caret, size_t ls, size_t *from, int *more) {
    const ec_doc *d = v->doc;
    size_t i = caret, stop = caret > (64u << 10) ? caret - (64u << 10) : 0, depth = 0;
    char last = 0;
    *from = ls;
    *more = 0;
    while (i > ls && (ec_doc_char(d, i - 1) == ' ' || ec_doc_char(d, i - 1) == '\t')) i--;
    if (i > ls) last = ec_doc_char(d, i - 1);       /* the last character before the caret that is not a blank */
    if (v->indent_open && last == v->indent_open) { *more = 1; return; }
    if (!v->end_statement || last != v->end_statement) return;
    /* The statement ends here. When its last group spans lines, the new line
     * takes the indentation of the line the group opens on. The search stops
     * at a statement that ended before, at the start of a line, or at a
     * bracket that encloses the whole statement (a block, usually). */
    i--;
    while (i > stop) {
        char c = ec_doc_char(d, --i);
        if (ec__closer(c)) { depth++; continue; }
        if (ec__opener(c)) {
            if (depth > 0 && --depth == 0) { *from = ec_doc_line_start(d, ec_doc_line_of(d, i)); return; }
            if (depth == 0) return;
            continue;
        }
        if (depth == 0 && (c == v->end_statement || c == '\r' || c == '\n')) return;
    }
}

/* a new line, with the indentation of the line it breaks when that is on */
static bool ec__newline(ec_view *v) {
    const ec_doc *d = v->doc;
    size_t a, b, line, ls, fb, il, from, el = ec_eol_len(d->eol), unit;
    int more;
    char *text;
    bool ok;
    if (!v->auto_indent) return ec__put(v, ec_eol_bytes(d->eol), el, false);
    ec_view_sel(v, &a, &b);
    line = ec_doc_line_of(d, a);
    ec__content(d, line, &ls, &fb);
    fb = ec__first_non_blank(d, ls, fb);
    if (a < fb) return ec__put(v, ec_eol_bytes(d->eol), el, false);   /* inside the indentation: the rest of it is already there */
    from = ls;
    ec__newline_indent(v, a, ls, &from, &more);
    fb = ec__first_non_blank(d, from, ec_doc_line_end(d, ec_doc_line_of(d, from)));
    il = fb - from;
    unit = v->use_tabs ? 1 : (size_t)ec__tab(v);
    text = (char *)malloc(il + el + (size_t)more * unit + 1);   /* ec_doc_copy ends what it writes with a NUL */
    if (!text) return false;
    memcpy(text, ec_eol_bytes(d->eol), el);
    ec_doc_copy(d, from, fb, text + el, il + 1);
    memset(text + el + il, v->use_tabs ? '\t' : ' ', (size_t)more * unit);
    ok = ec__put(v, text, il + el + (size_t)more * unit, false);
    free(text);
    return ok;
}

/* Tab/Indent: the close character typed as the first character of an
 * indented line takes the place of one level of the indentation. */
static bool ec__type_close(ec_view *v, char close) {
    ec_doc *d = v->doc;
    size_t ls, le, fb, il, unit, keep;
    char *text;
    bool ok;
    if (!v->auto_indent || v->overtype || v->clip_ranges || v->caret != v->anchor) return false;
    ls = ec_doc_line_start(d, ec_view_caret_line(v));
    le = ec_doc_line_end(d, ec_view_caret_line(v));
    fb = ec__first_non_blank(d, ls, le);
    il = fb - ls;
    if (v->caret != fb || il == 0) return false;      /* not after the indentation of a line that has some */
    unit = v->use_tabs ? 1 : (size_t)ec__tab(v);
    keep = ec_doc_char(d, ls) == '\t' ? 1 : (il < unit ? il : unit);   /* one level comes off the front of the indentation */
    text = (char *)malloc(il - keep + 2);
    if (!text) return false;
    ec_doc_copy(d, ls + keep, fb, text, il - keep + 1);
    text[il - keep] = close;
    text[il - keep + 1] = 0;
    ec__sync(v);
    ec_doc_break_undo(d);
    ok = ec_doc_replace(d, ls, il, text, il - keep + 1);   /* the indentation becomes one level less, then the character */
    free(text);
    if (!ok) return false;
    v->anchor = v->caret = fb - keep + 1;
    v->want_col = -1;
    v->virtual_cells = 0;
    ec__sync(v);
    return true;
}

/* Enter. The new line ends the undo step: what is typed on it is a step of
 * its own, so Undo takes away the last line typed, not the one before it. */
bool ec_view_newline(ec_view *v) {
    bool ok = ec__newline(v);
    if (ok) ec_doc_break_undo(v->doc);
    return ok;
}

/* remove a range and put the caret at its start */
static bool ec__kill(ec_view *v, size_t a, size_t b) {
    if (ec_view_word_count(v) && v->words.len && a == v->anchor && b == v->caret)
        return ec__put_words(v, "", 0, 0);
    if (a > b) { size_t t = a; a = b; b = t; }
    if (a == b) return false;
    ec__clip_check(v);
    uint64_t previous = v->doc->edit_seq;
    ec__sync(v);
    ec_doc_break_undo(v->doc);
    if (!ec_doc_delete(v->doc, a, b - a)) return false;
    ec__clip_edit(v, previous, a, b, 0);
    v->caret = v->anchor = a;
    v->virtual_cells = 0;
    v->want_col = -1;
    ec__sync(v);
    return true;
}

bool ec_view_backspace(ec_view *v) {
    if (ec_view_word_count(v) && !v->words.len) return ec__put_words(v, "", 0, -1);
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED)
        return ec_view_column_replace(v, "", 0);
    size_t a, b;
    if (ec_view_virtual_cells(v)) {
        if (v->doc->read_only) return false;
        ec_view_left(v, false);
        return true;
    }
    ec_view_sel(v, &a, &b);
    if (a == b) { if (a == 0) return false; a = ec_doc_prev(v->doc, a); }
    return ec__kill(v, a, b);
}

bool ec_view_delete(ec_view *v) {
    if (ec_view_word_count(v) && !v->words.len) return ec__put_words(v, "", 0, 1);
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED)
        return ec_view_column_replace(v, "", 0);
    if (ec_view_virtual_cells(v)) return false;
    size_t a, b;
    ec_view_sel(v, &a, &b);
    if (a == b) { if (a >= v->doc->len) return false; b = ec_doc_next(v->doc, a); }
    return ec__kill(v, a, b);
}

bool ec_view_delete_word_left(ec_view *v) {
    if (ec_view_virtual_cells(v)) return false;
    size_t a, b;
    ec_view_sel(v, &a, &b);
    return a != b ? ec__kill(v, a, b) : ec__kill(v, ec__word_left(v->doc, a), a);
}

bool ec_view_delete_word_end(ec_view *v) {      /* from the caret to the end of the word, or of the blanks, it is on */
    if (ec_view_virtual_cells(v)) return false;
    const ec_doc *d = v->doc;
    size_t a, b, e;
    int c;
    ec_view_sel(v, &a, &b);
    if (a != b) return ec__kill(v, a, b);
    if (a >= d->len) return false;
    c = ec__class(d, a);
    e = ec_doc_next(d, a);
    while (e < d->len && ec__class(d, e) == c && ec_doc_char(d, e) != '\r' && ec_doc_char(d, e) != '\n') e = ec_doc_next(d, e);
    return ec__kill(v, a, e);
}

bool ec_view_delete_word(ec_view *v) {          /* the whole word, or run of blanks, under the caret */
    if (ec_view_virtual_cells(v)) return false;
    size_t a, b, x, y;
    ec_view_sel(v, &a, &b);
    if (a != b) return ec__kill(v, a, b);
    ec__run(v->doc, a, &x, &y);
    return ec__kill(v, x, y);
}

bool ec_view_delete_word_right(ec_view *v) {
    if (ec_view_virtual_cells(v)) return false;
    size_t a, b;
    ec_view_sel(v, &a, &b);
    return a != b ? ec__kill(v, a, b) : ec__kill(v, b, ec__word_right(v->doc, b));
}

bool ec_view_delete_to_line_end(ec_view *v) {
    if (ec_view_virtual_cells(v)) return false;
    size_t a, b, ca, cb, line;
    ec_view_sel(v, &a, &b);
    if (a != b) return ec__kill(v, a, b);
    line = ec_view_caret_line(v);
    ec__content(v->doc, line, &ca, &cb);
    if (a == cb) cb = ec_doc_line_end(v->doc, line);   /* already at the end: take the line break too */
    return ec__kill(v, a, cb);
}

bool ec_view_delete_line(ec_view *v) {
    const ec_doc *d = v->doc;
    size_t line = ec_view_caret_line(v), n = ec_doc_line_count(d), a, b;
    a = ec_doc_line_start(d, line);
    b = ec_doc_line_end(d, line);
    if (line + 1 >= n && line > 0) a = ec_doc_line_end(d, line - 1) - (size_t)ec_doc_line_term(d, line - 1);   /* the last line: take the break before it */
    return ec__kill(v, a, b);
}

/* the lines a selection covers; one that ends at the start of a line does not include it */
void ec_view_sel_lines(const ec_view *v, size_t *l1, size_t *l2) {
    const ec_doc *d = v->doc;
    size_t a, b;
    ec_view_sel(v, &a, &b);
    *l1 = ec_doc_line_of(d, a);
    *l2 = a == b ? *l1 : ec_doc_line_of(d, b);
    if (a != b && *l2 > *l1 && b == ec_doc_line_start(d, *l2)) *l2 -= 1;
}

bool ec_view_tab(ec_view *v) {
    ec_doc *d = v->doc;
    size_t a, b, l1, l2, n = ec_doc_line_count(d), il, o = 0, start, end;
    int ts = ec__tab(v);
    char sp[EC_MAX_TAB];
    if (d->read_only) return false;
    ec_view_sel(v, &a, &b);
    if (a == b) {      /* no selection: a tab character, or blanks up to the next tab stop */
        int col = ec_view_caret_col(v), count = v->use_tabs ? 1 : ts - col % ts;
        memset(sp, v->use_tabs ? '\t' : ' ', (size_t)count);
        return ec__put(v, sp, (size_t)count, true);
    }
    /* with a selection, every line it covers moves one tab stop to the right */
    ec_view_sel_lines(v, &l1, &l2);
    if (l2 >= n) l2 = n - 1;
    il = v->use_tabs ? 1 : (size_t)ts;
    for (size_t l = l1; l <= l2; l++) o += ec_doc_line_end(d, l) - ec_doc_line_start(d, l) + il;
    char *text = (char *)malloc(o + 1);
    if (!text) return false;
    memset(sp, v->use_tabs ? '\t' : ' ', il);
    o = 0;
    for (size_t l = l1; l <= l2; l++) {
        size_t ls = ec_doc_line_start(d, l), le = ec_doc_line_end(d, l);
        memcpy(text + o, sp, il);
        ec_doc_copy(d, ls, le, text + o + il, le - ls + 1);
        o += il + le - ls;
    }
    start = ec_doc_line_start(d, l1);
    end = ec_doc_line_end(d, l2);
    ec__sync(v);
    ec_doc_break_undo(d);
    if (!ec_doc_replace(d, start, end - start, text, o)) { free(text); return false; }
    free(text);
    v->anchor = start;
    v->caret = start + o;
    v->want_col = -1;
    ec__sync(v);
    return true;
}

bool ec_view_cut(ec_view *v) {
    if (v->doc->read_only) return false;
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED)
        return ec_view_column_copy(v) && ec_view_column_replace(v, "", 0);
    size_t a, b;
    ec_view_sel(v, &a, &b);
    if (a == b || !v->clip.set || !ec_view_copy(v)) return false;
    return ec__kill(v, a, b);
}

/* Accumulate decimal digits, not binary floating point. The result fits in
 * the status bar even when both sides of the decimal point are full. */
enum { EC_SUM_SCALE = 64, EC_SUM_DIGITS = 2 * EC_SUM_SCALE };

static bool ec__digit(char c) { return c >= '0' && c <= '9'; }

/* A comma groups thousands only after one to three digits and before a
 * group of exactly three. Other commas separate numbers. */
static size_t ec__sum_number(const char *s, size_t n, unsigned char *digits) {
    size_t end = 0;
    while (end < n && ec__digit(s[end])) end++;
    if (end && end <= 3) {
        while (n - end >= 4 && s[end] == ',' && ec__digit(s[end + 1]) && ec__digit(s[end + 2]) &&
               ec__digit(s[end + 3]) && (n - end == 4 || !ec__digit(s[end + 4]))) end += 4;
    }
    size_t whole = end, fraction = 0;
    if (end + 1 < n && s[end] == '.' && ec__digit(s[end + 1])) {
        end++;
        while (end < n && ec__digit(s[end])) { fraction++; end++; }
    }
    int shift = 0;
    if (end < n && (s[end] == 'e' || s[end] == 'E')) {
        size_t i = end + 1;
        bool negative = i < n && s[i] == '-';
        if (i < n && (negative || s[i] == '+')) i++;
        if (i < n && ec__digit(s[i])) {
            while (i < n && ec__digit(s[i])) {
                if (shift > 10000) return 0;
                shift = shift * 10 + s[i++] - '0';
            }
            if (negative) shift = -shift;
            end = i;
        }
    }
    /* Little-endian base 10. Separate signs are subtracted only once. */
    if (whole + fraction > (size_t)INT_MAX / 2) return 0;
    int place = EC_SUM_SCALE + shift - (int)fraction;
    for (size_t i = whole + (fraction ? fraction + 1 : 0); i > 0; i--) {
        char c = s[i - 1];
        if (!ec__digit(c)) continue;
        int carry = c - '0';
        for (int k = place; carry; k++) {
            if (k < 0 || k >= EC_SUM_DIGITS) return 0;
            carry += digits[k];
            digits[k] = (unsigned char)(carry % 10);
            carry /= 10;
        }
        place++;
    }
    return end;
}

/* A rectangular selection and the ranges of Select Word All are joined by lines. */
static char *ec__selected(ec_view *v, size_t *length) {
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) return ec_view_column_text(v, length);
    size_t a, b;
    ec_view_sel(v, &a, &b);
    if (a == b) return NULL;
    size_t count = ec_view_word_count(v), len = b - a;
    if (count <= 1) {
        *length = len;
        return ec_doc_slice(v->doc, a, b);
    }
    size_t el = ec_eol_len(v->doc->eol);
    if (len + el < len || count > (SIZE_MAX - 1) / (len + el)) return NULL;
    char *out = malloc(count * (len + el) + 1);
    if (!out) return NULL;
    size_t at = 0;
    for (size_t i = 0; i < count; i++) {
        if (i) { memcpy(out + at, ec_eol_bytes(v->doc->eol), el); at += el; }
        ec_doc_copy(v->doc, v->words.start[i], v->words.start[i] + len, out + at, len + 1);
        at += len;
    }
    *length = at;
    return out;
}

ec_sum_result ec_view_sum(ec_view *v, char *result, size_t cap, size_t *count) {
    unsigned char pos[EC_SUM_DIGITS] = { 0 }, neg[EC_SUM_DIGITS] = { 0 };
    size_t len = 0, used = 0;
    char *s = ec__selected(v, &len);
    *count = 0;
    if (cap) result[0] = 0;
    if (!s) return EC_SUM_EMPTY;
    for (size_t i = 0; i < len;) {
        bool minus = s[i] == '-';
        if (minus || s[i] == '+') i++;
        if (i == len) break;
        if (!ec__digit(s[i]) && !(s[i] == '.' && i + 1 < len && ec__digit(s[i + 1]))) { i++; continue; }
        size_t consumed = ec__sum_number(s + i, len - i, minus ? neg : pos);
        if (!consumed) { free(s); return EC_SUM_RANGE; }
        (*count)++;
        i += consumed;
    }
    free(s);
    if (!*count) return EC_SUM_EMPTY;
    int high = EC_SUM_DIGITS - 1, low = 0, borrow = 0;
    while (high > 0 && pos[high] == neg[high]) high--;
    bool negative = neg[high] > pos[high];
    for (int k = 0; k < EC_SUM_DIGITS; k++) {
        int diff = (negative ? neg[k] - pos[k] : pos[k] - neg[k]) - borrow;
        borrow = diff < 0;
        pos[k] = (unsigned char)(diff + borrow * 10);
    }
    if (high < EC_SUM_SCALE) high = EC_SUM_SCALE;
    while (high > EC_SUM_SCALE && !pos[high]) high--;
    while (low < EC_SUM_SCALE && !pos[low]) low++;
    if (cap <= (size_t)(high - low + 1 + negative + (low < EC_SUM_SCALE))) return EC_SUM_RANGE;
    if (negative) result[used++] = '-';
    for (int k = high; k >= low; k--) {
        if (k == EC_SUM_SCALE - 1) result[used++] = '.';
        result[used++] = (char)('0' + pos[k]);
    }
    result[used] = 0;
    return EC_SUM_OK;
}

bool ec_view_copy(ec_view *v) {
    if (!v->clip.set) return false;
    size_t len = 0;
    char *text = ec__selected(v, &len);
    if (!text) return false;
    v->clip.set(v->clip.user, text, len);
    free(text);
    return true;
}

/* `text` goes after what the clipboard holds; it is freed here whatever happens */
static bool ec__copy_append(ec_view *v, char *text, size_t len) {
    char *old = v->clip.get ? v->clip.get(v->clip.user) : NULL, *out = NULL;
    size_t before = old ? strlen(old) : 0;
    bool ok = v->clip.set && text;
    if (ok && before) {
        ok = (out = (char *)malloc(before + len + 1)) != NULL;
        if (ok) {
            memcpy(out, old, before);
            memcpy(out + before, text, len);
            v->clip.set(v->clip.user, out, before + len);
        }
    } else if (ok) v->clip.set(v->clip.user, text, len);   /* the clipboard was empty: this is the copy alone */
    free(old);
    free(out);
    free(text);
    return ok;
}

bool ec_view_copy_append(ec_view *v) {
    size_t len = 0;
    char *text = ec__selected(v, &len);
    return ec__copy_append(v, text, len);
}

bool ec_view_cut_append(ec_view *v) {
    ec_column_mode mode = ec_view_column_mode(v);
    size_t a, b, len = 0;
    char *text;
    if (v->doc->read_only) return false;
    text = ec__selected(v, &len);
    if (!text || !ec__copy_append(v, text, len)) return false;
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) return ec_view_column_replace(v, "", 0);
    ec_view_sel(v, &a, &b);
    return ec__kill(v, a, b);
}

/* Shift a pasted block by its common whitespace prefix, preserving nested
 * indentation, blank lines, mixed tabs/spaces and a final line break. */
static char *ec__indent_paste(const ec_view *v, const char *text, size_t len, size_t *used) {
    size_t at = v->caret < v->anchor ? v->caret : v->anchor;
    size_t ls = ec_doc_line_start(v->doc, ec_doc_line_of(v->doc, at));
    size_t indent = ec__first_non_blank(v->doc, ls, at) - ls;
    size_t common = 0, lines = 0;
    const char *prefix = NULL;
    for (size_t i = 0; i < len;) {
        size_t start = i;
        while (i < len && (text[i] == ' ' || text[i] == '\t')) i++;
        if (i < len && text[i] != '\r' && text[i] != '\n') {
            if (!prefix) { prefix = text + start; common = i - start; }
            else {
                size_t k = 0;
                while (k < common && start + k < i && text[start + k] == prefix[k]) k++;
                common = k;
            }
            lines++;
        }
        while (i < len && text[i] != '\r' && text[i] != '\n') i++;
        int term;
        ec_eol_at(text, len, i, &term);
        i += (size_t)term;
    }
    if (indent && lines > (SIZE_MAX - len - 1) / indent) return NULL;
    char *out = malloc(len + lines * indent + 1);
    if (!out) return NULL;
    size_t n = 0;
    for (size_t i = 0; i < len;) {
        size_t start = i;
        while (i < len && text[i] != '\r' && text[i] != '\n') i++;
        size_t content = start;
        while (content < i && (text[content] == ' ' || text[content] == '\t')) content++;
        if (content < i) {
            if (start && indent) {
                ec_doc_copy(v->doc, ls, ls + indent, out + n, indent + 1);
                n += indent;
            }
            start += common;
        }
        int term;
        ec_eol_at(text, len, i, &term);
        i += (size_t)term;
        memcpy(out + n, text + start, i - start);
        n += i - start;
    }
    out[n] = 0;
    *used = n;
    return out;
}

bool ec_view_paste_text(ec_view *v, const char *text, size_t len) {
    if (!text || !len || len == SIZE_MAX || v->doc->read_only) return false;
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) return ec_view_column_paste(v, text, len);
    char *adjusted = NULL;
    if (v->indent_on_paste && ec_view_word_count(v) <= 1 && (memchr(text, '\r', len) || memchr(text, '\n', len))) {
        adjusted = ec__indent_paste(v, text, len, &len);
        if (!adjusted) return false;
        text = adjusted;
    }
    ec_doc_set_selection(v->doc, v->anchor, v->caret);
    ec_doc_break_undo(v->doc);
    bool ok = ec_view_type(v, text, len);
    if (ok) ec_doc_break_undo(v->doc);
    free(adjusted);
    return ok;
}

bool ec_view_paste(ec_view *v) {
    if (!v->clip.get) return false;
    char *t = v->clip.get(v->clip.user);
    if (!t) return false;
    bool ok = ec_view_paste_text(v, t, strlen(t));
    free(t);
    return ok;
}

/* a line as text to move around: its content and then a line break (its own,
 * or the document's when it is the last line and has none) */
static size_t ec__line_text(const ec_doc *d, size_t line, char *out) {
    size_t a, b, n;
    ec__content(d, line, &a, &b);
    n = b - a;
    ec_doc_copy(d, a, b, out, n + 1);
    if (line + 1 < ec_doc_line_count(d)) {
        size_t t = ec_doc_line_end(d, line) - b;
        ec_doc_copy(d, b, b + t, out + n, t + 1);
        return n + t;
    }
    memcpy(out + n, ec_eol_bytes(d->eol), ec_eol_len(d->eol));
    return n + ec_eol_len(d->eol);
}

/* Ctrl+J: a copy of the caret's line appears below it, caret and all. A line
 * that has a break of its own is copied with it, twice over. The last line
 * has none: the copy takes the document's kind of break between the two, and
 * the document still does not end with a break. */
bool ec_view_duplicate_line(ec_view *v) {
    ec_doc *d = v->doc;
    size_t a, b, line, ls, cl, tl, span, total;
    char *text;
    bool ok;
    ec_view_sel(v, &a, &b);
    if (a != b || d->read_only) return false;
    line = ec_view_caret_line(v);
    ls = ec_doc_line_start(d, line);
    cl = ec_view_line_len(v, line);                 /* the content */
    span = ec_doc_line_end(d, line) - ls;           /* the content and its own break, when it has one */
    text = (char *)malloc(cl * 2 + 5);              /* twice the content and twice a break (2 bytes at most) */
    if (!text) return false;
    tl = ec__line_text(d, line, text);              /* the content, then a break */
    total = span > cl ? tl * 2 : tl + cl;
    memcpy(text + tl, text, total - tl);
    ec__sync(v);
    ec_doc_break_undo(d);
    ok = ec_doc_replace(d, ls, span, text, total);
    free(text);
    if (!ok) return false;
    v->caret = v->anchor = ls + tl + (v->caret - ls);
    v->want_col = -1;
    ec__sync(v);
    return true;
}

/* Copy and Cut with nothing selected (EditPlus, while Copy on Selection Only
 * is off): the current line, its line break included. Cut takes the line away
 * as Delete Line does. The empty last line of a document that ends with a
 * line break is not one: there is nothing to copy or take. */
bool ec_view_copy_line(ec_view *v) {
    size_t line = ec_view_caret_line(v), len;
    char *text;
    if (!v->clip.set) return false;
    if (line + 1 >= ec_doc_line_count(v->doc) && ec_view_line_len(v, line) == 0) return false;
    text = (char *)malloc(ec_view_line_len(v, line) + 2 + 1);
    if (!text) return false;
    len = ec__line_text(v->doc, line, text);
    v->clip.set(v->clip.user, text, len);
    free(text);
    return true;
}

bool ec_view_cut_line(ec_view *v) {
    const ec_doc *d = v->doc;
    size_t line = ec_view_caret_line(v), n = ec_doc_line_count(d), a, b;
    if (d->read_only || !v->clip.set) return false;
    a = ec_doc_line_start(d, line);
    b = ec_doc_line_end(d, line);
    if (line + 1 >= n && line > 0) a = ec_doc_line_end(d, line - 1) - (size_t)ec_doc_line_term(d, line - 1);   /* the last line: take the break before it */
    if (a == b) return false;
    return ec_view_copy_line(v) && ec__kill(v, a, b);
}

/* Drag and drop: the selection, or a copy of it, goes to `pos` */
bool ec_view_drop_selection(ec_view *v, size_t pos, bool copy) {
    ec_doc *d = v->doc;
    size_t a, b, len, at;
    char *text;
    bool ok;
    if (d->read_only || ec_view_column_mode(v) != EC_COLUMN_NONE) return false;
    ec_view_sel(v, &a, &b);
    if (a == b || (pos >= a && pos <= b)) return false; /* nothing selected, or dropped onto itself or its own edges */
    if (pos > d->len) pos = d->len;
    len = b - a;
    text = ec_doc_slice(d, a, b);
    if (!text) return false;
    ec_view_clip_cancel(v);                           /* the places it remembers are of the text as it was */
    ec__sync(v);
    ec_doc_break_undo(d);
    ec_doc_begin_step(d);
    /* what is dropped goes in first: should taking the original away fail
     * then, the text is copied, not lost */
    ok = ec_doc_insert(d, pos, text, len);
    if (ok && !copy) ok = ec_doc_delete(d, pos >= b ? a : a + len, len);
    ec_doc_end_step(d);
    free(text);
    at = pos;
    if (pos >= b) at = copy ? pos : pos - len;         /* where what was dropped lies now */
    v->caret = v->anchor = at > d->len ? d->len : at;
    v->virtual_cells = 0;
    v->want_col = -1;
    if (ok) v->caret = v->anchor + len;                /* what was dropped is the selection */
    ec__sync(v);
    ec_doc_break_undo(d);                              /* the next step begins with this selection, not the one before the drop */
    return ok;
}

bool ec_view_word_at(const ec_view *v, size_t pos, size_t *a, size_t *b) {
    const ec_doc *d = v->doc;
    size_t p, q;
    if (!d->len) return false;
    if (pos > d->len) pos = d->len;
    p = q = pos;
    if (pos < d->len && ec__class(d, pos) == 1) {     /* in a word: the run goes on to the right */
        while (q < d->len && ec__class(d, q) == 1) q = ec_doc_next(d, q);
    } else if (pos == 0 || ec__class(d, ec_doc_prev(d, pos)) != 1) return false;   /* blanks, punctuation, a line break */
    while (p > 0 && ec__class(d, ec_doc_prev(d, p)) == 1) p = ec_doc_prev(d, p);
    *a = p;
    *b = q;
    return p < q;
}

/* move the lines of the selection (or the caret's line) over their neighbour */
bool ec_view_move_lines(ec_view *v, bool up) {
    ec_doc *d = v->doc;
    size_t a, b, l1, l2, n = ec_doc_line_count(d), el = ec_eol_len(d->eol);
    size_t start, end, bl, bt, ol, ot, pad, len, rs, re;
    char *text;
    bool ok;
    if (d->read_only) return false;
    ec_view_sel(v, &a, &b);
    ec_view_sel_lines(v, &l1, &l2);
    if (up ? l1 == 0 : l2 + 1 >= n) return false;

    start = ec_doc_line_start(d, l1);
    end = ec_doc_line_end(d, l2);
    bl = end - start;                               /* the block: its lines with their own breaks */
    bt = (size_t)ec_doc_line_term(d, l2);           /* the last line of the document has none */
    if (up) {                                       /* the line above: its content and its break */
        ol = start - ec_doc_line_start(d, l1 - 1);
        ot = (size_t)ec_doc_line_term(d, l1 - 1);
    } else {                                        /* the line below */
        ol = ec_doc_line_end(d, l2 + 1) - end;
        ot = (size_t)ec_doc_line_term(d, l2 + 1);
    }
    /* Every line keeps the break it had, except in two cases. A block that
     * moves up over the end of the document needs a break of its own, and
     * the line it displaces loses its. A block that moves down over a last
     * line without a break gives its own break up, and that line takes one. */
    pad = up ? (bt ? 0 : el) : (ot ? 0 : el);
    len = up ? bl + ol + pad - (pad ? ot : 0) : (bl - bt) + ol + pad;
    text = (char *)malloc(len + 1);
    if (!text) return false;
    if (up) {            /* the block, then the line above, without its break when it ends up last */
        ec_doc_copy(d, start, end, text, bl + 1);
        if (pad) memcpy(text + bl, ec_eol_bytes(d->eol), el);
        ec_doc_copy(d, start - ol, start - (pad ? ot : 0), text + bl + pad, ol - (pad ? ot : 0) + 1);
        rs = start - ol;
        re = end;
    } else {             /* the line below with a break, then the block without its last break */
        ec_doc_copy(d, end, end + ol, text, ol + 1);
        if (pad) memcpy(text + ol, ec_eol_bytes(d->eol), el);
        ec_doc_copy(d, start, end - bt, text + ol + pad, bl - bt + 1);
        rs = start;
        re = end + ol;
    }
    ec__sync(v);
    ec_doc_break_undo(d);
    ok = ec_doc_replace(d, rs, re - rs, text, len);
    free(text);
    if (!ok) return false;
    if (a == b) {
        v->caret = v->anchor = up ? a - ol : a + ol + pad;
    } else if (up) {
        v->anchor = rs;
        v->caret = rs + bl + pad;
    } else {
        v->anchor = rs + ol + pad;
        v->caret = rs + len;
    }
    v->want_col = -1;
    ec__sync(v);
    return true;
}

bool ec_view_transpose(ec_view *v) {
    ec_doc *d = v->doc;
    size_t a, b, ca, cb, p1, p2, p3;
    char *text;
    bool ok;
    ec_view_sel(v, &a, &b);
    if (a != b) return false;
    ec__content(d, ec_view_caret_line(v), &ca, &cb);
    if (v->caret == ca) return false;                   /* nothing before the caret */
    if (v->caret < cb) { p2 = v->caret; p1 = ec_doc_prev(d, p2); p3 = ec_doc_next(d, p2); }
    else { p3 = cb; p2 = ec_doc_prev(d, p3); p1 = ec_doc_prev(d, p2); }
    if (p1 >= p2 || p2 >= p3) return false;             /* a line with one character */
    text = (char *)malloc(p3 - p1 + 1);
    if (!text) return false;
    ec_doc_copy(d, p2, p3, text, p3 - p2 + 1);
    ec_doc_copy(d, p1, p2, text + (p3 - p2), p2 - p1 + 1);
    ec__sync(v);
    ec_doc_break_undo(d);
    ok = ec_doc_replace(d, p1, p3 - p1, text, p3 - p1);
    free(text);
    if (!ok) return false;
    v->caret = v->anchor = p3;
    v->want_col = -1;
    ec__sync(v);
    return true;
}

bool ec_view_change_case(ec_view *v, int mode) {
    ec_doc *d = v->doc;
    size_t a, b, i, o = 0;
    char *text;
    bool ok, first = true;
    ec_view_sel(v, &a, &b);
    if (a == b) ec__run(d, a, &a, &b);                  /* no selection: the word at the caret */
    if (a == b) return false;
    text = (char *)malloc((b - a) * 4 + 1);
    if (!text) return false;
    for (i = a; i < b;) {
        uint32_t cp = 0;
        wchar_t wc;
        char u[4];
        int n = ec_doc_decode(d, i, &cp);
        if (n <= 0) break;
        wc = (wchar_t)cp;
        switch (mode) {
        case EC_CASE_UPPER: wc = towupper(wc); break;
        case EC_CASE_LOWER: wc = towlower(wc); break;
        case EC_CASE_INVERT: wc = iswupper(wc) ? towlower(wc) : towupper(wc); break;
        default:
            if (iswalpha(wc)) { wc = first ? towupper(wc) : towlower(wc); first = false; }
            break;
        }
        int k = ec_utf8_encode(u, (uint32_t)wc);
        memcpy(text + o, u, (size_t)k);
        o += (size_t)k;
        i += (size_t)n;
    }
    ec__sync(v);
    ec_doc_break_undo(d);
    ok = ec_doc_replace(d, a, b - a, text, o);
    free(text);
    if (!ok) return false;
    v->anchor = a;
    v->caret = a + o;
    v->want_col = -1;
    ec__sync(v);
    return true;
}

/* Undo brings back the selection the step began with, redo the one it ended with. */
bool ec_view_undo(ec_view *v) {
    ec_sel s;
    if (!ec_doc_undo(v->doc, &s)) return false;
    ec_view_words_clear(v);
    ec_view_clip_cancel(v);
    ec_view_column_clear(v);
    v->caret = s.caret;
    v->anchor = s.anchor;
    v->virtual_cells = 0;
    v->want_col = -1;
    ec__sync(v);
    return true;
}

bool ec_view_redo(ec_view *v) {
    ec_sel s;
    if (!ec_doc_redo(v->doc, &s)) return false;
    ec_view_words_clear(v);
    ec_view_clip_cancel(v);
    ec_view_column_clear(v);
    v->caret = s.caret;
    v->anchor = s.anchor;
    v->virtual_cells = 0;
    v->want_col = -1;
    ec__sync(v);
    return true;
}

ec_saved ec_view_to_saved(ec_view *v) {
    ec_sel s;
    ec_saved result = ec_doc_to_saved(v->doc, &s);
    if (result != EC_SAVED_UNDONE && result != EC_SAVED_REDONE) return result;
    ec_view_words_clear(v);
    ec_view_clip_cancel(v);
    ec_view_column_clear(v);
    v->caret = s.caret;
    v->anchor = s.anchor;
    v->virtual_cells = 0;
    v->want_col = -1;
    ec__sync(v);
    return result;
}
