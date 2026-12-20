/* ec_view_wrap: the rows a line is shown on when Document > Word-wrap is on.
 * A row is a stretch of a line told in the line's columns (ec_view.h). The
 * rows of one line are kept from one call to the next, so that a long line
 * is not laid out again for every row of it that is drawn.
 * Pure C99: no CUI, no platform. */
#include "core/ec_view.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define EC_WRAP_MAX_TAB 64        /* as in ec_view.c */
enum { EC_WRAP_MIN_CELLS = 8 };   /* a row holds at least this many cells, however narrow the window is */

void ec_view_rows_free(ec_view *v) {
    ec_view_words_clear(v);
    free(v->rows.row);
    memset(&v->rows, 0, sizeof v->rows);
    ec_fold_map_free(&v->folds);                   /* the lines it showed were of the old text too */
}

void ec_view_folding(ec_view *v, bool use) {
    if (v->folds.use == use) return;
    v->folds.use = use;
    v->folds.valid = false;
}

void ec_view_set_wrap(ec_view *v, ec_wrap wrap) {
    if (wrap != EC_WRAP_OFF) v->wrap_last = wrap;
    if (v->wrap == wrap) return;
    v->wrap = wrap;
    v->top_row = 0;                 /* the top line is shown from its first row again */
    v->caret_row_pos = SIZE_MAX;    /* the rows are other ones: nothing is said of the caret's */
    v->want_col = -1;
    v->virtual_cells = 0;
    v->scroll_x = 0;
}

int ec_view_wrap_limit(const ec_view *v) {
    if (v->wrap == EC_WRAP_WINDOW) return v->wrap_cells > EC_WRAP_MIN_CELLS ? v->wrap_cells : EC_WRAP_MIN_CELLS;
    if (v->wrap == EC_WRAP_COLUMN) return v->wrap_col > 0 ? v->wrap_col : 1;
    return 0;
}

/* -------------------------------------------------------------- layout ---- */

static bool ec__push(ec_wrap_rows *r, size_t start, size_t end, int indent, int col) {
    if (r->n == r->cap) {
        size_t cap = r->cap ? r->cap * 2 : 8;
        ec_wrap_row *bigger;
        if (cap > SIZE_MAX / sizeof *bigger) return false;
        bigger = (ec_wrap_row *)realloc(r->row, cap * sizeof *bigger);
        if (!bigger) return false;
        r->row = bigger;
        r->cap = cap;
    }
    r->row[r->n].start = start;
    r->row[r->n].end = end;
    r->row[r->n].indent = indent;
    r->row[r->n].col = col;
    r->n++;
    return true;
}

static bool ec__blank(const ec_doc *d, size_t i) {
    char c = ec_doc_char(d, i);
    return c == ' ' || c == '\t';
}

/* the cells the character at i takes on when the line's column there is `col` */
static int ec__width(const ec_doc *d, size_t i, int col, int ts) {
    uint32_t cp = 0;
    int w;
    if (ec_doc_char(d, i) == '\t') return ts - col % ts;
    ec_doc_decode(d, i, &cp);
    w = ec_char_width(cp);
    return w > 0 ? w : 0;
}

/* The text [a,b) as rows of at most `limit` cells, with tabs stopping at every
 * `ts` cells. Each row is pushed when the next one begins, so that it knows
 * where what it shows ends. When nothing more can be allocated the text stays
 * as the rows made so far, the last of them running on to the end. */
bool ec_view_layout_rows(const ec_doc *d, size_t a, size_t b, int limit, int ts, ec_wrap_rows *r) {
    size_t i = a, from = a, blank = 0;
    int col = 0, at = 0, blank_col = 0;
    bool ok = true;
    if (limit < 1) limit = 1;
    if (ts > EC_WRAP_MAX_TAB) ts = EC_WRAP_MAX_TAB;
    r->n = 0;
    while (ok) {
        int w;
        if (i >= b) {
            ok = ec__push(r, from, b, at, col);
            break;
        }
        w = ec__width(d, i, col, ts);
        if (i > from && ((col - at) + w > limit || col > INT_MAX - EC_WRAP_MAX_TAB)) {
            /* The character does not fit on this row. A blank ends the row
             * where it is; anything else ends it after the last blank that
             * fit, so that a word stays whole, or right here when no blank
             * fit. */
            size_t next = i, end = i;
            int next_col = col, end_col = col;          /* end_col: the column after the last cell the row shows */
            if (!ec__blank(d, i) && blank > from) { next = end = blank; next_col = blank_col; end_col = blank_col; }
            while (next < b && ec__blank(d, next)) {   /* the blanks at the break are not carried over */
                next_col += ec__width(d, next, next_col, ts);
                next = ec_doc_next(d, next);
            }
            if (next >= b) {                           /* nothing but blanks to the end of the line: they stay on this row */
                ok = ec__push(r, from, b, at, next_col);
                break;
            }
            ok = ec__push(r, from, end, at, end_col);
            from = next;
            at = next_col;
            blank = 0;
            i = next;
            col = next_col;
            continue;                                  /* the character is measured again on the new row */
        }
        if (ec__blank(d, i)) {
            blank = ec_doc_next(d, i);
            blank_col = col + w;
        }
        col += w;
        i = ec_doc_next(d, i);
    }
    return ok;
}

/* the line as rows of at most `limit` cells */
static bool ec__layout(const ec_view *v, ec_wrap_rows *r, size_t line) {
    const ec_doc *d = v->doc;
    size_t a = ec_doc_line_start(d, line);
    size_t b = ec_doc_line_end(d, line) - (size_t)ec_doc_line_term(d, line);
    return ec_view_layout_rows(d, a, b, ec_view_wrap_limit(v), v->tab_size > 0 ? v->tab_size : 4, r);
}

/* the rows of a line, laid out again when the document, the line or the
 * width changed since they were made. NULL without word wrap, or when the
 * rows could not be made: the line is one row then. */
static const ec_wrap_rows *ec__rows(const ec_view *v, size_t line) {
    ec_wrap_rows *r = (ec_wrap_rows *)&v->rows;       /* a cache: it is filled in on the way, nothing else of the view changes */
    int limit = ec_view_wrap_limit(v), tab = v->tab_size > 0 ? v->tab_size : 4;
    if (!limit) return NULL;
    if (r->n && r->seq == v->doc->edit_seq && r->line == line && r->limit == limit && r->tab == tab) return r;
    if (!ec__layout(v, r, line)) return NULL;
    r->line = line;
    r->seq = v->doc->edit_seq;
    r->limit = limit;
    r->tab = tab;
    return r;
}

/* the whole line, as the one row it is without word wrap */
static void ec__whole(const ec_view *v, size_t line, size_t *start, size_t *end, int *indent) {
    *start = ec_doc_line_start(v->doc, line);
    *end = ec_doc_line_end(v->doc, line) - (size_t)ec_doc_line_term(v->doc, line);
    *indent = 0;
}

size_t ec_view_row_count(const ec_view *v, size_t line) {
    const ec_wrap_rows *r = ec__rows(v, line);
    return r ? r->n : 1;
}

/* the row the column is on: the last row that begins at or before it */
static size_t ec__row_at(const ec_view *v, size_t line, int col) {
    size_t lo = 0, hi;
    const ec_wrap_rows *r = ec__rows(v, line);
    if (!r || r->n < 2) return 0;
    hi = r->n - 1;
    while (lo < hi) {
        size_t mid = lo + (hi - lo + 1) / 2;
        if (r->row[mid].indent <= col) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

size_t ec_view_row_at(const ec_view *v, size_t line, int col) {
    return ec__row_at(v, line, col);
}

size_t ec_view_row_of(const ec_view *v, size_t pos) {
    size_t line = ec_doc_line_of(v->doc, pos);
    const ec_wrap_rows *r = ec__rows(v, line);
    size_t row = ec__row_at(v, line, ec_view_col(v, pos));
    /* where a row ends and the next begins, the row that ends: from the last
     * character before the place (a mark of no width included) up to the place itself */
    if (r && row > 0 && r->row[row].indent == r->row[row - 1].col && pos <= r->row[row].start) row--;
    return row;
}

size_t ec_view_caret_row(const ec_view *v) {
    size_t line = ec_view_caret_line(v), row = ec_view_row_of(v, v->caret);
    /* said to be on the row that begins where the caret is, and only that */
    if (v->caret_row_pos == v->caret && v->caret_row_seq == v->doc->edit_seq && v->caret_row == row + 1 && v->caret_row < ec_view_row_count(v, line)) return v->caret_row;
    return row;
}

void ec_view_caret_on_row(ec_view *v, size_t row) {
    v->caret_row_pos = v->caret;
    v->caret_row_seq = v->doc->edit_seq;
    v->caret_row = row;
}

void ec_view_caret_at_column(ec_view *v, size_t line, int col) {
    ec_view_caret_on_row(v, ec_view_row_at(v, line, col));
}

void ec_view_row_range(const ec_view *v, size_t line, size_t row, size_t *start, size_t *end) {
    const ec_wrap_rows *r = ec__rows(v, line);
    int indent;
    if (!r || row >= r->n) ec__whole(v, line, start, end, &indent);
    else { *start = r->row[row].start; *end = r->row[row].end; }
}

int ec_view_row_indent(const ec_view *v, size_t line, size_t row) {
    const ec_wrap_rows *r = ec__rows(v, line);
    size_t start, end;
    int indent;
    if (!r || row >= r->n) {
        ec__whole(v, line, &start, &end, &indent);
        return indent;
    }
    return r->row[row].indent;
}

int ec_view_row_width(const ec_view *v, size_t line, size_t row) {
    const ec_wrap_rows *r = ec__rows(v, line);
    if (!r || row >= r->n) {
        /* the whole line: its end column, less what a row would begin at (nothing) */
        return ec_view_col(v, ec_doc_line_end(v->doc, line) - (size_t)ec_doc_line_term(v->doc, line));
    }
    return r->row[row].col - r->row[row].indent;
}

int ec_view_row_col(const ec_view *v, size_t pos) {
    size_t line = ec_doc_line_of(v->doc, pos);
    return ec_view_col(v, pos) - ec_view_row_indent(v, line, ec_view_row_of(v, pos));
}

size_t ec_view_row_pos(const ec_view *v, size_t line, size_t row, int col) {
    const ec_wrap_rows *r = ec__rows(v, line);
    size_t a, b, pos, last;
    int indent, want;
    ec__whole(v, line, &a, &b, &indent);
    if (!r || row >= r->n) return ec_view_pos_at(v, line, col);
    if (col <= 0) return r->row[row].start;
    indent = r->row[row].indent;
    want = col > INT_MAX - indent ? INT_MAX : indent + col;
    pos = ec_view_pos_at(v, line, want);
    last = row + 1 < r->n ? r->row[row].end : b;   /* the row shows up to where it ends; the last one to the end of the line */
    return pos > last ? last : pos;
}

int ec_view_caret_x(const ec_view *v) {
    int x, cells;
    size_t line = ec_view_caret_line(v), row = ec_view_caret_row(v);
    if (ec_view_column_mode(v) == EC_COLUMN_TRACK || ec_view_column_mode(v) == EC_COLUMN_SELECTED) {
        x = v->column.col - ec_view_row_indent(v, line, row);   /* the corner of the rectangle, on the row the caret is shown on */
    } else {
        x = ec_view_col(v, v->caret) - ec_view_row_indent(v, line, row);
    }
    cells = ec_view_virtual_cells(v);
    return cells > INT_MAX - x ? INT_MAX : x + cells;
}

/* From the row `row` of the line `line`, `rows` rows on (negative: back) among
 * the rows shown: the lines a collapsed fold hides are passed over. A line
 * that is not shown is as good as the next one that is, or the last one before it. */
void ec_view_rows_move(const ec_view *v, size_t line, size_t row, long rows, size_t *out_line, size_t *out_row) {
    size_t n = ec_doc_line_count(v->doc), step;
    const ec_fold_map *folds = ec_fold_view(v);
    if (line >= n) { line = n ? ec_fold_line_at(folds, v->doc, ec_fold_count(folds, v->doc) - 1) : 0; row = 0; }
    if (ec_fold_hidden(folds, v->doc, line)) {
        step = ec_fold_next(folds, v->doc, line);
        line = step < n ? step : ec_fold_prev(folds, v->doc, line);
        row = 0;
    }
    for (; rows < 0 && !(line == 0 && row == 0); rows++) {
        if (row > 0) row--;
        else {
            step = ec_fold_prev(folds, v->doc, line);
            if (step >= n) break;                        /* nothing is shown above */
            line = step;
            row = ec_view_row_count(v, line) - 1;
        }
    }
    while (rows > 0) {
        if (row + 1 < ec_view_row_count(v, line)) row++;
        else {
            step = ec_fold_next(folds, v->doc, line);
            if (step >= n) break;                        /* the last row of the document */
            line = step;
            row = 0;
        }
        rows--;
    }
    *out_line = line;
    *out_row = row;
}

long ec_view_rows_between(const ec_view *v, size_t line, size_t row, size_t to_line, size_t to_row) {
    long count = 0;
    const ec_fold_map *folds = ec_fold_view(v);
    size_t n = ec_doc_line_count(v->doc), step;
    if (to_line < line || (to_line == line && to_row < row)) {
        return -ec_view_rows_between(v, to_line, to_row, line, row);
    }
    if (ec_fold_hidden(folds, v->doc, line)) {          /* a line that is not shown has no rows on the screen: count from the next one that is */
        step = ec_fold_next(folds, v->doc, line);
        if (step >= n || step > to_line) return 0;
        line = step;
        row = 0;
    }
    for (; line < to_line; line = ec_fold_next(folds, v->doc, line)) count += (long)ec_view_row_count(v, line) - (long)row, row = 0;
    return count + (long)to_row - (long)row;
}

/* room for `need` more bytes at the end of the buffer */
static bool ec__room(char **out, size_t *cap, size_t used, size_t need) {
    while (used + need + 1 > *cap) {
        char *bigger;
        if (*cap > SIZE_MAX / 2) return false;
        bigger = (char *)realloc(*out, *cap * 2);
        if (!bigger) return false;
        *out = bigger;
        *cap *= 2;
    }
    return true;
}

char *ec_view_wrapped_text(const ec_view *v, size_t *len) {
    const ec_doc *d = v->doc;
    size_t lines = ec_doc_line_count(d), l, cap = d->len + 64, n = 0;
    const char *eol = ec_eol_bytes(d->eol);
    size_t eol_len = ec_eol_len(d->eol);
    char *out = (char *)malloc(cap);
    *len = 0;
    if (!out) return NULL;
    for (l = 0; l < lines; l++) {
        const ec_wrap_rows *r = ec__rows(v, l);
        size_t a = ec_doc_line_start(d, l), b = ec_doc_line_end(d, l), k;
        if (r) {
            for (k = 0; k + 1 < r->n; k++) {      /* every row but the last ends with a line break */
                size_t piece = r->row[k + 1].start - r->row[k].start;
                if (!ec__room(&out, &cap, n, piece + eol_len)) goto fail;
                ec_doc_copy(d, r->row[k].start, r->row[k + 1].start, out + n, piece + 1);
                n += piece;
                memcpy(out + n, eol, eol_len);
                n += eol_len;
            }
            a = r->row[r->n - 1].start;
        }
        if (!ec__room(&out, &cap, n, b - a)) goto fail;
        ec_doc_copy(d, a, b, out + n, b - a + 1);
        n += b - a;
    }
    *len = n;
    return out;
fail:
    free(out);
    return NULL;
}
