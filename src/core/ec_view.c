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
    v->want_col = -1;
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
    while (i < pos) {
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

void ec_view_set_virtual_space(ec_view *v, bool enabled) {
    if (v->allow_virtual_space == enabled) return;
    v->allow_virtual_space = enabled;
    v->virtual_cells = 0;
    v->want_col = -1;
}

/* -------------------------------------------------------- movement */

void ec_view_move(ec_view *v, size_t pos, bool extend) {
    if (ec_view_column_mode(v) != EC_COLUMN_MARK) ec_view_column_clear(v);
    if (pos > v->doc->len) pos = v->doc->len;
    v->caret = pos;
    v->virtual_cells = 0;
    v->want_col = -1;
    if (!extend) v->anchor = pos;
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
            if (col > real_col) { ec__move_virtual(v, pos, col - real_col); return; }
        }
    }
    ec_view_move(v, pos, extend);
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

/* a vertical move: every one of them returns to the column the last one left */
static void ec__vertical(ec_view *v, size_t line, bool extend) {
    if (v->want_col < 0) v->want_col = ec_view_caret_col(v);
    int col = v->want_col;
    ec_view_move_to_column(v, line, col, extend);
    v->want_col = col;
}

void ec_view_up(ec_view *v, bool extend) {
    size_t line = ec_view_caret_line(v);
    if (line > 0) ec__vertical(v, line - 1, extend);
}

void ec_view_down(ec_view *v, bool extend) {
    size_t line = ec_view_caret_line(v);
    if (line + 1 < ec_doc_line_count(v->doc)) ec__vertical(v, line + 1, extend);
}

static size_t ec__first_non_blank(const ec_doc *d, size_t line) {
    size_t a, b, i;
    ec__content(d, line, &a, &b);
    for (i = a; i < b && (ec_doc_char(d, i) == ' ' || ec_doc_char(d, i) == '\t'); i = ec_doc_next(d, i)) {}
    return i;
}

/* Home: the first non-blank character, then the column 0, then back */
void ec_view_home(ec_view *v, bool extend) {
    const ec_doc *d = v->doc;
    size_t line = ec_view_caret_line(v), fb = ec__first_non_blank(d, line);
    ec_view_move(v, v->caret != fb ? fb : ec_doc_line_start(d, line), extend);
}

void ec_view_end(ec_view *v, bool extend) {
    size_t a, b;
    ec__content(v->doc, ec_view_caret_line(v), &a, &b);
    ec_view_move(v, b, extend);
}

void ec_view_page_up(ec_view *v, bool extend) {
    size_t line = ec_view_caret_line(v), page = (size_t)(ec_view_visible_lines(v) - 1);
    ec__vertical(v, page < line ? line - page : 0, extend);
}

void ec_view_page_down(ec_view *v, bool extend) {
    size_t line = ec_view_caret_line(v), last = ec_doc_line_count(v->doc) - 1, page = (size_t)(ec_view_visible_lines(v) - 1);
    ec__vertical(v, line + page < last ? line + page : last, extend);
}

void ec_view_doc_home(ec_view *v, bool extend) { ec_view_move(v, 0, extend); }
void ec_view_doc_end(ec_view *v, bool extend) { ec_view_move(v, v->doc->len, extend); }

/* ------------------------------------------------------- selections */

void ec_view_select(ec_view *v, size_t a, size_t b) {
    if (ec_view_column_mode(v) != EC_COLUMN_MARK) ec_view_column_clear(v);
    if (a > v->doc->len) a = v->doc->len;
    if (b > v->doc->len) b = v->doc->len;
    v->anchor = a;
    v->caret = b;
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

void ec_view_select_word(ec_view *v) {
    size_t a, b;
    ec__run(v->doc, v->caret, &a, &b);
    ec_view_select(v, a, b);
}

void ec_view_select_line(ec_view *v) {
    size_t line = ec_view_caret_line(v);
    ec_view_select(v, ec_doc_line_start(v->doc, line), ec_doc_line_end(v->doc, line));
}

void ec_view_select_all(ec_view *v) { ec_view_select(v, 0, v->doc->len); }

/* -------------------------------------------------------- scrolling */

void ec_view_scroll_lines(ec_view *v, int lines) {
    long top = (long)v->top_line + lines, n = (long)ec_doc_line_count(v->doc);
    v->top_line = (size_t)(top < 0 ? 0 : top >= n ? n - 1 : top);
}

void ec_view_scroll_to_line(ec_view *v, size_t line) {
    size_t n = ec_doc_line_count(v->doc);
    v->top_line = line < n ? line : n - 1;
}

void ec_view_scroll_x(ec_view *v, int px) { v->scroll_x = px > 0 ? px : 0; }

void ec_view_ensure_visible(ec_view *v) {
    size_t line = ec_view_caret_line(v), n = ec_doc_line_count(v->doc);
    int vis = ec_view_visible_lines(v);
    if (line < v->top_line) v->top_line = line;
    else if (vis > 0 && line >= v->top_line + (size_t)vis) v->top_line = line - (size_t)vis + 1;
    if (v->top_line + 1 > n) v->top_line = n - 1;
    if (v->m.char_w > 0 && v->m.view_w > v->m.char_w) {
        double x = (double)ec_view_caret_col(v) * v->m.char_w;
        double right = (double)v->scroll_x + v->m.view_w - v->m.char_w;
        if (x < v->scroll_x) v->scroll_x = (int)x;
        else if (x > right) {
            double scroll = x - (v->m.view_w - v->m.char_w);
            v->scroll_x = scroll < INT_MAX ? (int)scroll : INT_MAX;
        }
    }
}

void ec_view_center(ec_view *v) {
    size_t n = ec_doc_line_count(v->doc), line = ec_view_caret_line(v);
    size_t half = (size_t)(ec_view_visible_lines(v) / 2);
    v->top_line = line > half ? line - half : 0;
    if (v->top_line + 1 > n) v->top_line = n - 1;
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
    ec_doc *d = v->doc;
    size_t a, b;
    ec_view_sel(v, &a, &b);
    int cells = ec_view_virtual_cells(v);
    if (cells && pad_virtual) {
        if (!len) return true;
        if (!ec__put_virtual(v, text, &len, cells)) return false;
    } else if (a != b) {
        if (!ec_doc_replace(d, a, b - a, text, len)) return false;
    } else if (v->overtype && len > 0 && !memchr(text, '\n', len) && !memchr(text, '\r', len)) {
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

bool ec_view_type(ec_view *v, const char *text, size_t len) {
    if (v->doc->read_only || !text) return false;
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED)
        return ec_view_column_replace(v, text, len);
    size_t nlen = len;
    char *norm = ec__normalize(v->doc, text, len, &nlen);
    if (nlen != len && !norm) return false;
    bool ok = ec__put(v, norm ? norm : text, nlen, true);
    free(norm);
    return ok;
}

bool ec_view_insert_clip(ec_view *v, const char *body) {
    ec_doc *doc = v->doc;
    ec_column_mode mode = ec_view_column_mode(v);
    if (!body || !*body || doc->read_only || mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) return false;
    size_t a, b;
    ec_view_sel(v, &a, &b);
    size_t n = strlen(body), selected = b - a, length = 0, hotspot = SIZE_MAX;
    if (selected == SIZE_MAX || n > (SIZE_MAX - selected - 1) / 2) return false;
    char *out = malloc(2 * n + selected + 1);
    if (!out) return false;
    const char *eol = ec_eol_bytes(doc->eol);
    size_t eol_len = ec_eol_len(doc->eol);
    for (size_t i = 0; i < n; i++) {
        if (body[i] == '^' && i + 1 < n) {
            char next = body[i + 1];
            if (next == '!') {
                if (hotspot == SIZE_MAX) {
                    hotspot = length;
                    ec_doc_copy(doc, a, b, out + length, selected + 1);
                    length += selected;
                }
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
    if (!length) { free(out); return false; }
    bool reverse = v->caret < v->anchor, overtype = v->overtype;
    ec_doc_set_selection(doc, v->anchor, v->caret);
    ec_doc_break_undo(doc);
    v->overtype = false;
    bool ok = ec__put(v, out, length, true);
    v->overtype = overtype;
    free(out);
    if (!ok) return false;
    if (hotspot != SIZE_MAX) {
        size_t start = v->caret - length + hotspot;
        ec_view_select(v, reverse ? start + selected : start, reverse ? start : start + selected);
    } else ec_doc_break_undo(doc);
    return true;
}

/* a new line, with the indentation of the line it breaks when that is on */
static bool ec__newline(ec_view *v) {
    const ec_doc *d = v->doc;
    size_t a, b, line, ls, fb, il, el = ec_eol_len(d->eol);
    char *text;
    bool ok;
    if (!v->auto_indent) return ec__put(v, ec_eol_bytes(d->eol), el, false);
    ec_view_sel(v, &a, &b);
    line = ec_doc_line_of(d, a);
    fb = ec__first_non_blank(d, line);
    ls = ec_doc_line_start(d, line);
    if (a < fb) return ec__put(v, ec_eol_bytes(d->eol), el, false);   /* inside the indentation: the rest of it is already there */
    il = fb - ls;
    text = (char *)malloc(il + el + 1);   /* ec_doc_copy ends what it writes with a NUL */
    if (!text) return false;
    memcpy(text, ec_eol_bytes(d->eol), el);
    ec_doc_copy(d, ls, fb, text + el, il + 1);
    ok = ec__put(v, text, il + el, false);
    free(text);
    return ok;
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
    if (a > b) { size_t t = a; a = b; b = t; }
    if (a == b) return false;
    ec__sync(v);
    ec_doc_break_undo(v->doc);
    if (!ec_doc_delete(v->doc, a, b - a)) return false;
    v->caret = v->anchor = a;
    v->virtual_cells = 0;
    v->want_col = -1;
    ec__sync(v);
    return true;
}

bool ec_view_backspace(ec_view *v) {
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

bool ec_view_copy(ec_view *v) {
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) return ec_view_column_copy(v);
    size_t a, b;
    char *t;
    ec_view_sel(v, &a, &b);
    if (a == b || !v->clip.set) return false;
    t = ec_doc_slice(v->doc, a, b);
    if (!t) return false;
    v->clip.set(v->clip.user, t, b - a);
    free(t);
    return true;
}

bool ec_view_paste(ec_view *v) {
    char *t;
    bool ok;
    if (!v->clip.get) return false;
    t = v->clip.get(v->clip.user);
    if (!t) return false;
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED)
        ok = ec_view_column_paste(v, t, strlen(t));
    else
        ok = ec_view_type(v, t, strlen(t));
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
    ec_view_column_clear(v);
    v->caret = s.caret;
    v->anchor = s.anchor;
    v->virtual_cells = 0;
    v->want_col = -1;
    ec__sync(v);
    return true;
}
