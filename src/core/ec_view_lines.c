/* ec_view_lines: editing commands that work on lines. Each one rewrites the
 * lines of the selection, or of the whole document, as a single undo step.
 * Pure C99: no CUI, no platform. */
#include "core/ec_view.h"

#include <stdlib.h>
#include <string.h>

/* a growing buffer */
typedef struct { char *p; size_t n, cap; } ec_buf;

static bool ec__reserve(ec_buf *b, size_t extra) {
    if (b->n + extra <= b->cap) return true;
    size_t cap = b->cap ? b->cap : 256;
    while (cap < b->n + extra) cap *= 2;
    char *p = (char *)realloc(b->p, cap);
    if (!p) return false;
    b->p = p;
    b->cap = cap;
    return true;
}

static bool ec__put(ec_buf *b, const char *s, size_t n) {
    if (!ec__reserve(b, n)) return false;
    if (n) memcpy(b->p + b->n, s, n);
    b->n += n;
    return true;
}

static int ec__tabs(const ec_view *v) { return v->tab_size > 0 && v->tab_size <= 64 ? v->tab_size : 4; }

static int ec__width(const ec_doc *d, size_t i) {
    uint32_t cp = 0;
    ec_doc_decode(d, i, &cp);
    return ec_char_width(cp);
}

/* the columns a character takes on from column col: a tab goes to the next stop */
static int ec__adv(const char *s, size_t len, size_t i, int col, int ts) {
    uint32_t cp = 0;
    if (s[i] == '\t') return ts - col % ts;
    ec_utf8_decode(s, len, i, &cp);
    return ec_char_width(cp);
}

static bool ec__blank(const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) if (s[i] != ' ' && s[i] != '\t') return false;
    return true;
}

/* the content of a line, in `s` (grown to fit); its length */
static size_t ec__read(const ec_view *v, size_t line, ec_buf *s) {
    size_t len = ec_view_line_len(v, line), start = ec_doc_line_start(v->doc, line);
    if (!ec__reserve(s, len + 1)) return 0;
    ec_doc_copy(v->doc, start, start + len, s->p, len + 1);
    return len;
}

/* the line break of line l as it is in the document (the last line may have none) */
static bool ec__put_break(ec_view *v, ec_buf *out, size_t l) {
    ec_doc *d = v->doc;
    size_t end = ec_doc_line_end(d, l), term = (size_t)ec_doc_line_term(d, l);
    if (!term) return true;
    if (!ec__reserve(out, term + 1)) return false;
    ec_doc_copy(d, end - term, end, out->p + out->n, term + 1);
    out->n += term;
    return true;
}

/* Rewrite the content `in` (n bytes) of one line into `out`, for the
 * operations that change each line on its own. `out` has room for n * tab_size
 * bytes and more. Returns the new length. */
static size_t ec__rewrite(const ec_view *v, ec_view_line_op op, const char *in, size_t n, char *out) {
    int ts = ec__tabs(v), col = 0;
    size_t o = 0, i = 0;
    switch (op) {
    case EC_LINES_TRIM_TRAILING:
        while (n > 0 && (in[n - 1] == ' ' || in[n - 1] == '\t')) n--;
        memcpy(out, in, n);
        return n;
    case EC_LINES_TABS_TO_SPACES:
    case EC_LINES_LEADING_TABS_TO_SPACES:
        for (; i < n;) {
            size_t len = in[i] == '\t' ? 1 : ec_utf8_next(in, n, i) - i;
            int w = ec__adv(in, n, i, col, ts);
            if (in[i] == '\t') { memset(out + o, ' ', (size_t)w); o += (size_t)w; }
            else { memcpy(out + o, in + i, len); o += len; }
            col += w;
            i += len;
            if (op == EC_LINES_LEADING_TABS_TO_SPACES && i < n && in[i] != ' ' && in[i] != '\t') break;
        }
        memcpy(out + o, in + i, n - i);
        return o + (n - i);
    case EC_LINES_SPACES_TO_TABS:
    case EC_LINES_LEADING_SPACES_TO_TABS:
        while (i < n) {
            if (in[i] == ' ') {            /* the blanks from one tab stop to the next become one tab; the rest stay */
                int c0 = col, spaces = 0;
                while (i < n && in[i] == ' ') { i++; spaces++; }
                col += spaces;
                while (spaces >= ts - c0 % ts) { int w = ts - c0 % ts; out[o++] = '\t'; c0 += w; spaces -= w; }
                memset(out + o, ' ', (size_t)spaces);
                o += (size_t)spaces;
            } else {
                size_t len = ec_utf8_next(in, n, i) - i;
                int w = ec__adv(in, n, i, col, ts);
                memcpy(out + o, in + i, len);
                o += len;
                col += w;
                i += len;
            }
            if (op == EC_LINES_LEADING_SPACES_TO_TABS && i < n && in[i] != ' ' && in[i] != '\t') break;
        }
        memcpy(out + o, in + i, n - i);
        return o + (n - i);
    case EC_LINES_STRIP_LEADING:
        while (n > 0 && (in[0] == ' ' || in[0] == '\t')) { in++; n--; }
        memcpy(out, in, n);
        return n;
    default:                              /* the operations that drop lines keep the others as they are */
        (void)ts;
        memcpy(out, in, n);
        return n;
    }
}

static uint32_t ec__hash(const char *s, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 16777619u; }
    return h;
}

/* order offsets by the hash they point to */
static const uint32_t *ec__hashes;
static int ec__by_hash(const void *a, const void *b) {
    uint32_t x = ec__hashes[*(const uint16_t *)a], y = ec__hashes[*(const uint16_t *)b];
    return x < y ? -1 : x > y ? 1 : 0;
}

/* Replace [start, end) with a buffer's text and put the caret on the same
 * line and column. false when that is already the text, or on failure. */
static bool ec__apply(ec_view *v, size_t start, size_t end, const ec_buf *out, size_t line, int col) {
    ec_doc *d = v->doc;
    char *old = ec_doc_slice(d, start, end);
    bool same = old && out->n == end - start && (out->n == 0 || memcmp(old, out->p, out->n) == 0);
    free(old);
    if (same) return false;
    ec_doc_set_selection(d, v->anchor, v->caret);
    ec_doc_break_undo(d);
    if (!ec_doc_replace(d, start, end - start, out->p, out->n)) return false;
    v->caret = v->anchor = ec_view_pos_at(v, line, col > 0 ? col : 0);
    ec_doc_set_selection(d, v->anchor, v->caret);
    return true;
}

bool ec_view_map_lines(ec_view *v, ec_view_line_op op) {
    ec_doc *d = v->doc;
    size_t l1, l2, count, longest = 0, caret_line, kept = 0, new_line;
    int caret_col;
    bool ok = false, reverse = op == EC_LINES_REVERSE;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    char *scratch = NULL;
    uint32_t *hashes = NULL;
    uint16_t *order = NULL;
    if (d->read_only || op < 0 || op > EC_LINES_REVERSE) return false;
    if (ec_view_has_sel(v)) ec_view_sel_lines(v, &l1, &l2);
    else { l1 = 0; l2 = ec_doc_line_count(d) - 1; }                 /* without a selection: the whole document */
    if (reverse) {
        /* the empty line a final line break leaves is not one of the lines: the text stays ending with a break */
        if (l2 > l1 && ec_doc_line_term(d, l2) == 0 && ec_view_line_len(v, l2) == 0) l2--;
        if (l1 >= l2) return false;
    }
    count = l2 - l1 + 1;
    if (count > 65535) return false;                 /* the duplicate search orders the lines by a 16 bit offset */
    caret_line = ec_view_caret_line(v);
    caret_col = ec_view_col(v, v->caret);
    new_line = l1;
    for (size_t l = l1; l <= l2; l++) { size_t len = ec_view_line_len(v, l); if (len > longest) longest = len; }
    if (longest > ((size_t)-1 - 128) / 64) return false;
    scratch = (char *)malloc(longest * (size_t)ec__tabs(v) + 128);   /* room for any rewrite of any of these lines */
    if (!scratch) goto done;
    if (op == EC_LINES_DROP_DUPLICATES) {            /* lines of one hash are made to sit next to each other */
        hashes = (uint32_t *)malloc(count * sizeof *hashes);
        order = (uint16_t *)malloc(count * sizeof *order);
        if (!hashes || !order) goto done;
        for (size_t k = 0; k < count; k++) {
            size_t len = ec__read(v, l1 + k, &content);
            hashes[k] = ec__hash(content.p, len);
            order[k] = (uint16_t)k;
        }
        ec__hashes = hashes;
        qsort(order, count, sizeof *order, ec__by_hash);
    }
    for (size_t step = 0; step < count; step++) {
        size_t k = reverse ? count - 1 - step : step;                /* k counts from the first line */
        size_t l = l1 + k, len = ec__read(v, l, &content);
        bool drop = false;
        if (l == caret_line) new_line = l1 + kept;                    /* where the caret's line lands, or the line that takes its place */
        if (op == EC_LINES_DROP_BLANK && ec__blank(content.p, len)) drop = true;
        if (op == EC_LINES_DROP_DUPLICATES) {
            size_t at = 0;
            while (at < count && order[at] != k) at++;
            for (int dir = 0; dir < 2 && !drop; dir++) {              /* the lines of the same hash, on each side of it */
                for (size_t m = at; !drop; ) {
                    if (dir ? m + 1 >= count : m == 0) break;
                    m = dir ? m + 1 : m - 1;
                    if (hashes[order[m]] != hashes[k]) break;
                    if (order[m] >= k) continue;                       /* only a line before it makes it a duplicate */
                    size_t other = l1 + order[m], first = ec_doc_line_start(d, other);
                    drop = ec_view_line_len(v, other) == len;
                    for (size_t i = 0; drop && i < len; i++) drop = ec_doc_char(d, first + i) == content.p[i];
                }
            }
        }
        if (drop) continue;
        len = ec__rewrite(v, op, content.p, len, scratch);
        if (!ec__put(&out, scratch, len) || !ec__put_break(v, &out, l)) goto done;
        kept++;
    }
    if (new_line >= l1 + kept) new_line = l1 + kept - 1;              /* its line was dropped and nothing came after it */
    ok = ec__apply(v, ec_doc_line_start(d, l1), ec_doc_line_end(d, l2), &out, new_line, caret_col);
done:
    free(content.p);
    free(out.p);
    free(scratch);
    free(hashes);
    free(order);
    return ok;
}

/* one level of indentation: a tab, or blanks up to the next tab stop */
static size_t ec__unit(const ec_view *v, char *unit) {
    int ts = ec__tabs(v);
    if (v->use_tabs) { unit[0] = '\t'; return 1; }
    memset(unit, ' ', (size_t)ts);
    return (size_t)ts;
}

bool ec_view_indent(ec_view *v, int levels) {
    ec_doc *d = v->doc;
    size_t l1, l2, a, b, caret_line, line_a, line_b, ulen;
    int ts = ec__tabs(v), caret_col, col_a, col_b;
    int shift_caret = 0, shift_a = 0, shift_b = 0;    /* how far the text moved on each line the caret or a selection end is on */
    bool ok = false;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    char unit[64];
    if (d->read_only || levels == 0) return false;
    ec_view_sel_lines(v, &l1, &l2);
    ec_view_sel(v, &a, &b);
    ulen = ec__unit(v, unit);
    caret_line = ec_view_caret_line(v);
    line_a = ec_doc_line_of(d, a);
    line_b = ec_doc_line_of(d, b);
    caret_col = ec_view_col(v, v->caret);
    col_a = ec_view_col(v, a);
    col_b = ec_view_col(v, b);
    for (size_t l = l1; l <= l2; l++) {
        size_t len = ec__read(v, l, &content);
        const char *in = content.p;
        int moved = 0, col = 0;
        if (levels > 0) {                            /* blank lines stay as they are */
            for (int k = 0; len && k < levels; k++) if (!ec__put(&out, unit, ulen)) goto done;
            moved = len ? levels * ts : 0;
        } else {
            for (int k = 0; k < -levels; k++) {      /* a level is a tab, or blanks up to the next tab stop */
                if (len && in[0] == '\t') { int w = ts - col % ts; in++; len--; col += w; moved += w; continue; }
                if (!len || in[0] != ' ') break;
                for (int c = 0; len && in[0] == ' '; c++) { in++; len--; col++; moved++; if (col % ts == 0) break; }
            }
            moved = -moved;                          /* the text that is left starts further to the left */
        }
        if (l == caret_line) shift_caret = moved;
        if (l == line_a) shift_a = moved;
        if (l == line_b) shift_b = moved;
        if (!ec__put(&out, in, len) || !ec__put_break(v, &out, l)) goto done;
    }
    ok = ec__apply(v, ec_doc_line_start(d, l1), ec_doc_line_end(d, l2), &out, caret_line, caret_col + shift_caret);
    if (ok && a != b) {                              /* a selection still covers the same text */
        v->anchor = ec_view_pos_at(v, line_a, col_a + shift_a);
        v->caret = ec_view_pos_at(v, line_b, col_b + shift_b);
        ec_doc_set_selection(d, v->anchor, v->caret);
    }
done:
    free(content.p);
    free(out.p);
    return ok;
}

/* the lines of the selection become one line; without a selection, the
 * caret's line and the one below it. The caret goes where they were joined. */
bool ec_view_join_lines(ec_view *v) {
    ec_doc *d = v->doc;
    size_t l1, l2, first = 0, start;
    bool ok = false;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    if (d->read_only) return false;
    ec_view_sel_lines(v, &l1, &l2);
    if (l1 == l2) { if (l2 + 1 >= ec_doc_line_count(d)) return false; l2++; }
    start = ec_doc_line_start(d, l1);
    for (size_t l = l1; l <= l2; l++) {
        size_t len = ec__read(v, l, &content);
        if (!ec__put(&out, content.p, len)) goto done;
        if (l == l1) first = len;
    }
    if (!ec__put_break(v, &out, l2)) goto done;      /* the last of them keeps the line break it had */
    ok = ec__apply(v, start, ec_doc_line_end(d, l2), &out, l1, ec_view_col(v, start + first));
done:
    free(content.p);
    free(out.p);
    return ok;
}

/* every line break of the document becomes the given kind; new lines take it too */
bool ec_view_set_eol(ec_view *v, ec_eol eol) {
    ec_doc *d = v->doc;
    size_t n, line, col;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    bool ok = false;
    if (d->read_only || eol < 0 || eol > EC_EOL_CR) return false;
    n = ec_doc_line_count(d);
    line = ec_view_caret_line(v);
    col = (size_t)ec_view_col(v, v->caret);
    for (size_t l = 0; l < n; l++) {
        size_t len = ec__read(v, l, &content);                            /* read first: it may grow the buffer */
        if (!ec__put(&out, content.p, len)) goto done;
        if (l + 1 < n && !ec__put(&out, ec_eol_bytes(eol), ec_eol_len(eol))) goto done;
    }
    ok = ec__apply(v, 0, d->len, &out, line, (int)col);
    d->eol = eol;
done:
    free(content.p);
    free(out.p);
    return ok;
}
