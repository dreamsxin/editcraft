/* Column selection and editing on the display grid. Pure C99. */
#include "core/ec_view.h"
#include "core/ec_cliptext.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

ec_column_mode ec_view_column_mode(const ec_view *v) {
    return v->column.seq == v->doc->edit_seq ? v->column.mode : EC_COLUMN_NONE;
}

void ec_view_column_clear(ec_view *v) { v->column.mode = EC_COLUMN_NONE; }

static int ec__column_limit(int col) { return col < 0 ? 0 : col >= INT_MAX ? INT_MAX - 1 : col; }

void ec_view_column_to(ec_view *v, size_t line, int col) {
    ec_column_selection block = v->column;
    if (ec_view_column_mode(v) != EC_COLUMN_TRACK) return;
    size_t count = ec_doc_line_count(v->doc);
    block.line = line < count ? line : count - 1;
    block.col = ec__column_limit(col);
    if (block.line != v->column.line || block.col != v->column.col || v->caret != v->anchor ||
        ec_view_pos_at(v, block.line, block.col) != v->caret)
        ec_view_move_to_column(v, block.line, block.col, false);
    v->column = block;
}

void ec_view_column_start(ec_view *v, size_t line, int col) {
    ec_view_clip_cancel(v);
    size_t count = ec_doc_line_count(v->doc);
    if (line >= count) line = count - 1;
    col = ec__column_limit(col);
    ec_view_move_to_column(v, line, col, false);
    v->column = (ec_column_selection){ EC_COLUMN_TRACK, v->doc->edit_seq, line, line, col, col };
}

void ec_view_column_begin(ec_view *v, bool mark) {
    size_t line = ec_view_caret_line(v);
    int col = ec_view_caret_col(v);
    ec_view_column_start(v, line, col);
    if (mark) v->column.mode = EC_COLUMN_MARK;
}

void ec_view_column_finish(ec_view *v) {
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_MARK) {
        size_t line = ec_view_caret_line(v);
        int col = ec_view_caret_col(v);
        v->column.mode = EC_COLUMN_TRACK;
        ec_view_column_to(v, line, col);
    } else if (mode != EC_COLUMN_TRACK) return;
    v->column.mode = v->column.col == v->column.origin_col ? EC_COLUMN_NONE : EC_COLUMN_SELECTED;
}

bool ec_view_column_range(const ec_view *v, size_t *first, int *left, size_t *last, int *right) {
    ec_column_mode mode = ec_view_column_mode(v);
    const ec_column_selection *block = &v->column;
    if ((mode != EC_COLUMN_TRACK && mode != EC_COLUMN_SELECTED) || block->origin_col == block->col) return false;
    *first = block->origin_line < block->line ? block->origin_line : block->line;
    *last = block->origin_line > block->line ? block->origin_line : block->line;
    *left = block->origin_col < block->col ? block->origin_col : block->col;
    *right = block->origin_col > block->col ? block->origin_col : block->col;
    return true;
}

typedef struct {
    size_t first, last;       /* byte range covered on this line */
    int left, right;          /* display cells, snapped outwards at a wide character */
    int first_col;           /* display column of the first byte */
    int before, after;       /* unselected cells of tabs split by either edge */
} ec_column_slice;

static int ec__tab_size(const ec_view *v) { return v->tab_size > 0 && v->tab_size <= 64 ? v->tab_size : 4; }

static int ec__doc_width(const ec_doc *doc, size_t pos) {
    uint32_t cp = 0;
    ec_doc_decode(doc, pos, &cp);
    return ec_char_width(cp);
}

static ec_column_slice ec__slice(const ec_view *v, size_t line, int left, int right) {
    const ec_doc *doc = v->doc;
    size_t start = ec_doc_line_start(doc, line), end = start + ec_view_line_len(v, line);
    int col = 0, tab_size = ec__tab_size(v);
    ec_column_slice slice = { end, end, left, right, 0, 0, 0 };
    bool found = false;
    for (size_t pos = start; pos < end && col < right;) {
        bool tab = ec_doc_char(doc, pos) == '\t';
        int width = tab ? tab_size - col % tab_size : ec__doc_width(doc, pos);
        int next_col = width > INT_MAX - col ? INT_MAX : col + width;
        size_t next = ec_doc_next(doc, pos);
        /* Zero-width marks follow the preceding character across the edges. */
        while (next < end && ec__doc_width(doc, next) == 0) next = ec_doc_next(doc, next);
        if (next_col > left || (!width && col >= left)) {
            if (!found) {
                slice.first = pos;
                slice.first_col = col;
                if (tab && col < left) slice.before = left - col;
                else slice.left = col;
                found = true;
            }
            slice.last = next;
            if (next_col > right) {
                if (tab) slice.after = next_col - right;
                else slice.right = next_col;
            }
        }
        col = next_col;
        pos = next;
    }
    if (!found) slice.first_col = col;
    return slice;
}

bool ec_view_column_cells(const ec_view *v, size_t line, int *left, int *right) {
    size_t first, last;
    if (!ec_view_column_range(v, &first, left, &last, right) || line < first || line > last) return false;
    ec_column_slice slice = ec__slice(v, line, *left, *right);
    *left = slice.left;
    *right = slice.right;
    return true;
}

typedef struct { char *text; size_t len, cap; } ec_column_buffer;

/* Append text, or spaces when text is NULL. Keep a terminator for ec_doc_copy. */
static bool ec__append(ec_column_buffer *buf, const char *text, size_t len) {
    if (len >= SIZE_MAX - buf->len) return false;
    size_t need = buf->len + len + 1;
    if (need > buf->cap) {
        size_t cap = buf->cap > SIZE_MAX / 2 ? SIZE_MAX : buf->cap * 2;
        if (cap < need) cap = need;
        if (cap < 32) cap = 32;
        char *storage = (char *)realloc(buf->text, cap);
        if (!storage) return false;
        buf->text = storage;
        buf->cap = cap;
    }
    if (text) memcpy(buf->text + buf->len, text, len);
    else memset(buf->text + buf->len, ' ', len);
    buf->len += len;
    buf->text[buf->len] = 0;
    return true;
}

static bool ec__copy_row(const ec_view *v, ec_column_buffer *out, ec_column_slice slice) {
    int col = slice.first_col, tab_size = ec__tab_size(v);
    for (size_t pos = slice.first; pos < slice.last;) {
        size_t next = ec_doc_next(v->doc, pos);
        if (ec_doc_char(v->doc, pos) == '\t') {
            int width = tab_size - col % tab_size;
            if (width > INT_MAX - col) width = INT_MAX - col;
            int lo = col < slice.left ? slice.left : col;
            int hi = col + width > slice.right ? slice.right : col + width;
            if (!ec__append(out, NULL, (size_t)(hi - lo))) return false;
            col += width;
        } else {
            size_t offset = out->len;
            if (!ec__append(out, NULL, next - pos)) return false;
            ec_doc_copy(v->doc, pos, next, out->text + offset, next - pos + 1);
            col += ec__doc_width(v->doc, pos);
        }
        pos = next;
    }
    if (col < slice.left) col = slice.left;
    return col >= slice.right || ec__append(out, NULL, (size_t)(slice.right - col));
}

char *ec_view_column_text(ec_view *v, size_t *len) {
    size_t first, last;
    int left, right;
    ec_column_buffer out = { 0 };
    bool ok = ec_view_column_range(v, &first, &left, &last, &right);
    for (size_t line = first; ok && line <= last; line++) {
        if (line > first) ok = ec__append(&out, ec_eol_bytes(v->doc->eol), ec_eol_len(v->doc->eol));
        if (ok) ok = ec__copy_row(v, &out, ec__slice(v, line, left, right));
    }
    if (!ok) { free(out.text); return NULL; }
    *len = out.len;
    return out.text;                              /* terminated, for the caller's convenience */
}

bool ec_view_column_copy(ec_view *v) {
    size_t len;
    char *text;
    if (!v->clip.set) return false;
    text = ec_view_column_text(v, &len);
    if (!text) return false;
    v->clip.set(v->clip.user, text, len);
    free(text);
    return true;
}

static size_t ec__repeat_char(const char *text, size_t len, size_t offset, int *cells) {
    uint32_t cp;
    size_t next = offset + (size_t)ec_utf8_decode(text, len, offset, &cp);
    *cells = ec_char_width(cp);
    /* Copy a base character with its combining marks even at the final cell. */
    while (next < len) {
        size_t bytes = (size_t)ec_utf8_decode(text, len, next, &cp);
        if (ec_char_width(cp) != 0) break;
        next += bytes;
    }
    return next;
}

static bool ec__repeat(const ec_view *v, ec_column_buffer *out, const char *text, size_t len, int col, int end) {
    bool advances = false;
    for (size_t pos = 0; pos < len;) {
        int cells;
        pos = ec__repeat_char(text, len, pos, &cells);
        if (cells) { advances = true; break; }
    }
    if (!advances) return false;

    int tab_size = ec__tab_size(v);
    size_t pos = 0;
    while (col < end) {
        int cells;
        size_t next = ec__repeat_char(text, len, pos, &cells);
        bool tab = text[pos] == '\t';
        if (tab) cells = tab_size - col % tab_size;
        if (cells > end - col) return ec__append(out, NULL, (size_t)(end - col));
        if (!ec__append(out, text + pos, next - pos)) return false;
        col += cells;
        pos = next < len ? next : 0;
    }
    return true;
}

typedef struct {
    size_t offset, old_len, caret;
    ec_column_buffer replacement;
} ec_column_edit;

static bool ec__edit_row(const ec_view *v, ec_column_edit *edit, size_t line, int left, int right,
                         const char *text, size_t len, ec_fill_mode mode) {
    ec_column_buffer *out = &edit->replacement;
    if (mode == EC_FILL_INSERT) {
        edit->offset = ec_doc_line_start(v->doc, line);
        edit->caret = edit->offset + len;
        return ec__append(out, text, len);
    }
    ec_column_slice slice = ec__slice(v, line, left, right);
    edit->offset = slice.first;
    edit->old_len = slice.last - slice.first;
    int before = slice.before;
    if (len && slice.first_col < left && !edit->old_len) before = left - slice.first_col;
    if (!ec__append(out, NULL, (size_t)before)) return false;
    if (mode == EC_FILL_REPEAT) {
        if (!ec__repeat(v, out, text, len, slice.left, slice.right)) return false;
    } else if (!ec__append(out, text, len)) return false;
    edit->caret = edit->offset + out->len;
    return ec__append(out, NULL, (size_t)slice.after);
}

/* Split CR, LF and CRLF. One row is broadcast. A multiline paste must match
 * the rectangle's height, including any explicitly empty rows. */
static size_t ec__row_len(const char *text, size_t len, size_t pos) {
    size_t end = pos;
    while (end < len && text[end] != '\r' && text[end] != '\n') end++;
    return end - pos;
}

static size_t ec__next_row(const char *text, size_t len, size_t end) {
    return end + (text[end] == '\r' && end + 1 < len && text[end + 1] == '\n' ? 2 : 1);
}

static bool ec__edit(ec_view *v, const char *text, size_t len, ec_fill_mode mode, bool keep_caret) {
    ec_doc *doc = v->doc;
    size_t first, last;
    int left, right;
    if (doc->read_only || !text || !ec_utf8_valid(text, len) ||
        !ec_view_column_range(v, &first, &left, &last, &right)) return false;
    size_t active_line = v->column.line;
    int active_col = v->column.col;
    size_t rows = last - first + 1;
    size_t chunk = ec__row_len(text, len, 0), pos = 0;
    bool multiline = chunk != len;
    if (multiline) {
        size_t count = 1, end = chunk;
        while (end < len && count <= rows) {
            size_t next = ec__next_row(text, len, end);
            end = next + ec__row_len(text, len, next);
            count++;
        }
        if (count != rows) return false;
    }
    if (rows > SIZE_MAX / sizeof(ec_column_edit)) return false;
    ec_column_edit *edits = (ec_column_edit *)calloc(rows, sizeof *edits);
    if (!edits) return false;
    bool ok = true, changed = false;
    for (size_t i = 0; i < rows && ok; i++) {
        ok = ec__edit_row(v, &edits[i], first + i, left, right, text + pos, chunk, mode);
        if (multiline && i + 1 < rows) {
            pos = ec__next_row(text, len, pos + chunk);
            chunk = ec__row_len(text, len, pos);
        }
    }
    if (ok) {
        /* Edit bottom-up to keep earlier offsets and leave each line break
         * and marker outside every replacement. */
        ec_doc_begin_step(doc);
        for (size_t i = rows; i > 0 && ok; i--) {
            ec_column_edit *edit = &edits[i - 1];
            if (edit->old_len || edit->replacement.len) {
                uint64_t seq = doc->edit_seq;
                ok = ec_doc_replace(doc, edit->offset, edit->old_len, edit->replacement.text, edit->replacement.len);
                changed |= doc->edit_seq != seq;
            }
        }
        ec_doc_end_step(doc);
        if (ok && keep_caret)
            ec_view_move_to_column(v, active_line, active_col, false);
        else if (ok || changed)
            ec_view_select(v, edits[0].caret, edits[0].caret);
    }
    for (size_t i = 0; i < rows; i++) free(edits[i].replacement.text);
    free(edits);
    return ok;
}

bool ec_view_column_replace(ec_view *v, const char *text, size_t len) {
    return ec__edit(v, text, len, EC_FILL_REPLACE, false);
}

bool ec_view_column_paste(ec_view *v, const char *text, size_t len) {
    return ec__edit(v, text, len, EC_FILL_REPLACE, v->fixed_column_paste);
}

bool ec_view_fill_column(ec_view *v, const char *text, ec_fill_mode mode) {
    if (!text || !*text || strpbrk(text, "\r\n") || mode < EC_FILL_INSERT || mode > EC_FILL_REPEAT) return false;
    return ec__edit(v, text, strlen(text), mode, false);
}
