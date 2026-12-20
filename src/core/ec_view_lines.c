/* ec_view_lines: editing commands that work on lines. Each one rewrites the
 * lines of the selection, or of the whole document, as a single undo step.
 * Pure C99: no CUI, no platform. */
#include "core/ec_view.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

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

static bool ec__map_lines(ec_view *v, ec_view_line_op op, bool all) {
    ec_doc *d = v->doc;
    size_t l1, l2, count, longest = 0, caret_line, kept = 0, new_line;
    int caret_col;
    bool ok = false, reverse = op == EC_LINES_REVERSE;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    char *scratch = NULL;
    uint32_t *hashes = NULL;
    uint16_t *order = NULL;
    if (d->read_only || op < 0 || op > EC_LINES_REVERSE) return false;
    if (!all && ec_view_has_sel(v)) ec_view_sel_lines(v, &l1, &l2);
    else { l1 = 0; l2 = ec_doc_line_count(d) - 1; }
    if (reverse) {
        /* the empty line a final line break leaves is not one of the lines: the text stays ending with a break */
        if (l2 > l1 && ec_doc_line_term(d, l2) == 0 && ec_view_line_len(v, l2) == 0) l2--;
        if (l1 >= l2) return false;
    }
    count = l2 - l1 + 1;
    if (op == EC_LINES_DROP_DUPLICATES && count > 65535) return false;     /* the duplicate search orders the lines by a 16 bit offset */
    caret_line = ec_view_caret_line(v);
    caret_col = ec_view_col(v, v->caret);
    new_line = l1;
    for (size_t l = l1; l <= l2; l++) { size_t len = ec_view_line_len(v, l); if (len > longest) longest = len; }
    if (longest > ((size_t)-1 - 128) / 64) return false;
    if (!ec__reserve(&content, longest + 1)) return false;
    scratch = (char *)malloc(reverse ? longest + 1 : longest * (size_t)ec__tabs(v) + 128);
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
        /* In reverse order only the contents move. In particular a last line
         * without a terminator still needs a separator in its new position. */
        if (!ec__put(&out, scratch, len) || !ec__put_break(v, &out, reverse ? l1 + step : l)) goto done;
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

bool ec_view_map_lines(ec_view *v, ec_view_line_op op) { return ec__map_lines(v, op, false); }
bool ec_view_expand_all_tabs(ec_view *v) { return ec__map_lines(v, EC_LINES_TABS_TO_SPACES, true); }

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
static bool ec__join_lines(ec_view *v, bool spaces) {
    ec_doc *d = v->doc;
    size_t l1, l2, first = 0, start;
    bool ok = false;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    if (d->read_only) return false;
    ec_view_sel_lines(v, &l1, &l2);
    if (l1 == l2) { if (l2 + 1 >= ec_doc_line_count(d)) return false; l2++; }
    start = ec_doc_line_start(d, l1);
    for (size_t l = l1; l <= l2; l++) {
        size_t skip = 0;
        if (!ec__reserve(&content, ec_view_line_len(v, l) + 1)) goto done;
        size_t len = ec__read(v, l, &content);
        if (spaces) {
            if (l != l1) while (skip < len && (content.p[skip] == ' ' || content.p[skip] == '\t')) skip++;
            if (l != l2) while (len > skip && (content.p[len - 1] == ' ' || content.p[len - 1] == '\t')) len--;
            if (out.n && len > skip && !ec__put(&out, " ", 1)) goto done;
        }
        if (!ec__put(&out, content.p + skip, len - skip)) goto done;
        if (l == l1) first = len;
    }
    if (!ec__put_break(v, &out, l2)) goto done;      /* the last of them keeps the line break it had */
    ok = ec__apply(v, start, ec_doc_line_end(d, l2), &out, l1, ec_view_col(v, start + first));
done:
    free(content.p);
    free(out.p);
    return ok;
}

bool ec_view_join_lines(ec_view *v) { return ec__join_lines(v, false); }
bool ec_view_join_lines_spaces(ec_view *v) { return ec__join_lines(v, true); }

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
        if (!ec__reserve(&content, ec_view_line_len(v, l) + 1)) goto done;
        size_t len = ec__read(v, l, &content);
        if (!ec__put(&out, content.p, len)) goto done;
        if (l + 1 < n && !ec__put(&out, ec_eol_bytes(eol), ec_eol_len(eol))) goto done;
    }
    if (n == 1) { d->eol = eol; goto done; }  /* no terminators to rewrite */
    ok = ec__apply(v, 0, d->len, &out, line, (int)col);
    if (ok) ec_doc_record_eol(d, eol);
    else if (ec_doc_line_term(d, 0) && ec_doc_detect_eol(d) == eol) d->eol = eol;
done:
    free(content.p);
    free(out.p);
    return ok;
}

/* ---------------------------------------------------- split / reformat */

static void ec__trim(const char **s, size_t *n) {
    while (*n && ((*s)[0] == ' ' || (*s)[0] == '\t')) { (*s)++; (*n)--; }
    while (*n && ((*s)[*n - 1] == ' ' || (*s)[*n - 1] == '\t')) (*n)--;
}

static void ec__rtrim(const char *s, size_t *n) {
    while (*n && (s[*n - 1] == ' ' || s[*n - 1] == '\t')) (*n)--;
}

/* the content `in` cut into chunks of at most `col` columns: the break goes
 * at the last blank before the limit when there is one (the blank becomes
 * the break and is gone), else right at the limit. The chunks go to `out`
 * with `eol` between them; `count` counts them. */
static bool ec__chunks(const char *in, size_t n, int col, int ts, const char *eol, size_t el, ec_buf *out, size_t *count) {
    size_t i = 0, start = 0, chunks = 0;
    long blank = -1;
    int w = 0;
    if (col < 1) col = 1;
    while (i < n) {
        int cw = ec__adv(in, n, i, w, ts);
        if (w > 0 && w + cw > col) {
            size_t cut, next;
            if (in[i] == ' ' || in[i] == '\t') {       /* this blank is the break: the line filled up to the column */
                cut = i;
                next = i + 1;
            } else if (blank > (long)start) {          /* the last blank before the limit becomes the break */
                cut = (size_t)blank;
                next = (size_t)blank + 1;
            } else {                                   /* no blank in the chunk: a hard break at the limit */
                cut = i;
                next = i;
            }
            if (!ec__put(out, in + start, cut - start) || !ec__put(out, eol, el)) return false;
            chunks++;
            start = next;
            i = next;
            w = 0;
            blank = -1;
            continue;
        }
        if (in[i] == ' ') blank = (long)i;
        w += cw;
        i += ec_utf8_next(in, n, i) - i;
    }
    if (!ec__put(out, in + start, n - start)) return false;   /* the last chunk, even when empty */
    (*count)++;
    return true;
}

/* Replace [line l1 .. line l2) with a buffer's text, the caret going to
 * `caret_line` / `caret_col`. false when that is already the text. */
static bool ec__rewrite_range(ec_view *v, size_t l1, size_t l2, const ec_buf *out, size_t caret_line, int caret_col) {
    ec_doc *d = v->doc;
    size_t start = ec_doc_line_start(d, l1), end = ec_doc_line_end(d, l2);
    char *old = ec_doc_slice(d, start, end);
    bool same = old && out->n == end - start && (out->n == 0 || memcmp(old, out->p, out->n) == 0);
    free(old);
    if (same) return false;
    ec_doc_set_selection(d, v->anchor, v->caret);
    ec_doc_break_undo(d);
    if (!ec_doc_replace(d, start, end - start, out->p, out->n)) return false;
    v->caret = v->anchor = ec_view_pos_at(v, caret_line, caret_col > 0 ? caret_col : 0);
    ec_doc_set_selection(d, v->anchor, v->caret);
    return true;
}

static void ec__caret_shift(const ec_view *v, size_t l1, size_t l2, size_t *caret_line, size_t *caret_col, size_t line, int moved) {
    (void)l1;
    (void)l2;
    if (line == *caret_line && moved) {
        long c = (long)*caret_col + moved;
        *caret_col = c > 0 ? (size_t)c : 0;
    }
}

bool ec_view_split_lines(ec_view *v, int col) {
    ec_doc *d = v->doc;
    size_t l1, l2, count = 0;
    bool ok = false;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    const char *eol = ec_eol_bytes(d->eol);
    size_t el = ec_eol_len(d->eol);
    int ts = ec__tabs(v);
    if (d->read_only || col < 1) return false;
    if (ec_view_has_sel(v)) ec_view_sel_lines(v, &l1, &l2);
    else { l1 = 0; l2 = ec_doc_line_count(d) - 1; }  /* without a selection: the whole document */
    for (size_t l = l1; l <= l2; l++) {
        size_t len = ec__read(v, l, &content);
        if (!ec__chunks(content.p, len, col, ts, eol, el, &out, &count)) goto done;
        if (!ec__put_break(v, &out, l)) goto done;
    }
    ok = ec__rewrite_range(v, l1, l2, &out, l1, 0);
done:
    free(content.p);
    free(out.p);
    return ok;
}

bool ec_view_reformat(ec_view *v, int col) {
    ec_doc *d = v->doc;
    size_t l1, l2;
    bool ok = false, pending = false;
    ec_buf content = { NULL, 0, 0 }, para = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    const char *eol = ec_eol_bytes(d->eol);
    size_t el = ec_eol_len(d->eol);
    int ts = ec__tabs(v);
    if (d->read_only || col < 1) return false;
    if (ec_view_has_sel(v)) ec_view_sel_lines(v, &l1, &l2);
    else { l1 = 0; l2 = ec_doc_line_count(d) - 1; }  /* without a selection: the whole document */
    for (size_t l = l1; l <= l2 + 1; l++) {
        bool blank = true;
        size_t len = 0;
        const char *text = "";
        if (l <= l2) {
            len = ec__read(v, l, &content);
            text = content.p;
            blank = ec__blank(text, len);
        }
        if (pending && (blank || l > l2)) {          /* the paragraph ends here: joined, then split at the column */
            size_t chunks = 0;
            const char *ps = para.p;
            size_t pn = para.n;
            ec__rtrim(ps, &pn);                      /* the trailing blank of its last piece */
            if (!ec__chunks(ps, pn, col, ts, eol, el, &out, &chunks)) goto done;
            if (!ec__put_break(v, &out, l - 1)) goto done;   /* its last line keeps its own break */
            pending = false;
            para.n = 0;
        }
        if (l > l2) break;
        if (blank) {                                  /* a blank line keeps its place between the paragraphs */
            if (!ec__put(&out, text, len) || !ec__put_break(v, &out, l)) goto done;
            continue;
        }
        ec__trim(&text, &len);
        if (pending && !ec__put(&para, " ", 1)) goto done;
        if (!ec__put(&para, text, len)) goto done;
        pending = true;
    }
    ok = ec__rewrite_range(v, l1, l2, &out, l1, 0);
done:
    free(content.p);
    free(para.p);
    free(out.p);
    return ok;
}

/* ----------------------------------------------------- fill selection */

bool ec_view_fill_selection(ec_view *v, const char *prefix) {
    ec_doc *d = v->doc;
    size_t first, last, len, anchor = v->anchor, caret = v->caret;
    bool ok;

    if (d->read_only || !ec_view_has_sel(v) || !prefix || !*prefix || strpbrk(prefix, "\r\n")) return false;
    len = strlen(prefix);
    if (!ec_utf8_valid(prefix, len)) return false;
    ec_view_sel_lines(v, &first, &last);
    if (last - first + 1 > (SIZE_MAX - d->len - 1) / len) return false;

    ec_doc_set_selection(d, anchor, caret);
    ec_doc_break_undo(d);
    if (!ec_doc_marker_count(d)) {
        /* A single replacement avoids repeatedly shifting the line index. */
        size_t start = ec_doc_line_start(d, first), end = ec_doc_line_end(d, last);
        size_t filled_len = end - start + (last - first + 1) * len;
        size_t out = 0;
        char *filled = malloc(filled_len + 1);
        if (!filled) return false;
        for (size_t line = first; line <= last; line++) {
            size_t from = ec_doc_line_start(d, line), to = ec_doc_line_end(d, line);
            memcpy(filled + out, prefix, len);
            out += len;
            ec_doc_copy(d, from, to, filled + out, to - from + 1);
            out += to - from;
            if (from < v->anchor) anchor += len;
            if (from < v->caret) caret += len;
        }
        size_t before = d->len;
        ok = ec_doc_replace(d, start, end - start, filled, filled_len);
        free(filled);
        if (d->len == before) return false;
    } else {
        /* Insert from the bottom so markers follow their original lines and
         * the offsets of the remaining insertions stay valid. */
        ec_doc_begin_step(d);
        for (size_t line = last;; line--) {
            size_t from = ec_doc_line_start(d, line), before = d->len;
            ok = ec_doc_insert(d, from, prefix, len);
            if (d->len != before) {
                if (from < v->anchor) anchor += len;
                if (from < v->caret) caret += len;
            }
            if (!ok || line == first) break;
        }
        ec_doc_end_step(d);
    }
    ec_view_select(v, anchor, caret);
    return ok;
}

/* --------------------------------------------------- comment / align */

bool ec_view_line_comment(ec_view *v, const char *prefix, bool at_indent) {
    ec_doc *d = v->doc;
    size_t l1, l2, caret_line, caret_col;
    size_t plen = prefix ? strlen(prefix) : 0;
    bool ok = false;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    if (d->read_only || !plen) return false;
    ec_view_sel_lines(v, &l1, &l2);
    caret_line = ec_view_caret_line(v);
    caret_col = (size_t)ec_view_col(v, v->caret);
    for (size_t l = l1; l <= l2; l++) {
        size_t len = ec__read(v, l, &content);
        int moved = 0;
        if (!ec__blank(content.p, len)) {            /* blank lines stay as they are */
            size_t at = 0;
            if (at_indent)
                while (at < len && (content.p[at] == ' ' || content.p[at] == '\t')) at++;
            if (!ec__put(&out, content.p, at) || !ec__put(&out, prefix, plen) ||
                !ec__put(&out, content.p + at, len - at) || !ec__put_break(v, &out, l)) goto done;
            moved = (int)plen;
        } else if (!ec__put(&out, content.p, len) || !ec__put_break(v, &out, l)) goto done;
        ec__caret_shift(v, l1, l2, &caret_line, &caret_col, l, moved);
    }
    ok = ec__rewrite_range(v, l1, l2, &out, caret_line, (int)caret_col);
done:
    free(content.p);
    free(out.p);
    return ok;
}

bool ec_view_line_uncomment(ec_view *v, const char *prefix) {
    ec_doc *d = v->doc;
    size_t l1, l2, caret_line, caret_col, plen = prefix ? strlen(prefix) : 0;
    bool ok = false, any = false;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    if (d->read_only || !plen) return false;
    ec_view_sel_lines(v, &l1, &l2);
    caret_line = ec_view_caret_line(v);
    caret_col = (size_t)ec_view_col(v, v->caret);
    for (size_t l = l1; l <= l2; l++) {
        size_t len = ec__read(v, l, &content);
        size_t at = 0, cut = 0, rest;
        int moved = 0;
        while (at < len && (content.p[at] == ' ' || content.p[at] == '\t')) at++;
        if (at + plen <= len && memcmp(content.p + at, prefix, plen) == 0) {
            cut = at + plen;                          /* the prefix, wherever it sits, and one blank after it */
            if (cut < len && content.p[cut] == ' ') cut++;
            rest = len - cut;
            if (!ec__put(&out, content.p, at) || !ec__put(&out, content.p + cut, rest) || !ec__put_break(v, &out, l)) goto done;
            moved = -(int)(plen + (len - cut - rest));
            any = true;
        } else if (!ec__put(&out, content.p, len) || !ec__put_break(v, &out, l)) goto done;
        ec__caret_shift(v, l1, l2, &caret_line, &caret_col, l, moved);
    }
    if (!any) goto done;                              /* nothing to remove: no step */
    ok = ec__rewrite_range(v, l1, l2, &out, caret_line, (int)caret_col);
done:
    free(content.p);
    free(out.p);
    return ok;
}

/* the columns the content takes */
static int ec__span(const char *s, size_t n, int ts) {
    int col = 0;
    for (size_t i = 0; i < n;) {
        col += ec__adv(s, n, i, col, ts);
        i += ec_utf8_next(s, n, i) - i;
    }
    return col;
}

bool ec_view_align(ec_view *v, int mode, int col) {
    ec_doc *d = v->doc;
    size_t l1, l2, caret_line, caret_col, eq_max = 0;
    int ts = ec__tabs(v);
    bool ok = false, any = false;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    char pad[256];
    if (d->read_only) return false;
    if (col < 1) col = 1;
    ec_view_sel_lines(v, &l1, &l2);
    caret_line = ec_view_caret_line(v);
    caret_col = (size_t)ec_view_col(v, v->caret);
    if (mode == EC_ALIGN_EQUAL_SIGNS) {
        for (size_t l = l1; l <= l2; l++) {
            size_t len = ec__read(v, l, &content);
            for (size_t i = 0; i < len; i++)
                if (content.p[i] == '=') {
                    int c = ec__span(content.p, i, ts);
                    if (c > (int)eq_max) eq_max = (size_t)c;
                    break;
                }
        }
        if (eq_max == 0) goto done;                   /* no '=' anywhere: nothing to align */
    }
    for (size_t l = l1; l <= l2; l++) {
        size_t len = ec__read(v, l, &content);
        int moved = 0, span = ec__span(content.p, len, ts);
        if (mode == EC_ALIGN_LEFT) {
            size_t at = 0;
            while (at < len && (content.p[at] == ' ' || content.p[at] == '\t')) at++;
            if (at) { if (!ec__put(&out, content.p + at, len - at)) goto done; moved = -(int)at; any = true; }
            else if (!ec__put(&out, content.p, len)) goto done;
        } else if (mode == EC_ALIGN_EQUAL_SIGNS) {
            size_t at = 0;
            while (at < len && content.p[at] != '=') at++;
            if (at < len) {
                int c = ec__span(content.p, at, ts);
                int padn = (int)eq_max - c;
                if (padn > 0) {
                    if ((size_t)padn > sizeof pad) padn = (int)sizeof pad;
                    memset(pad, ' ', (size_t)padn);
                    if (!ec__put(&out, content.p, at) || !ec__put(&out, pad, (size_t)padn) ||
                        !ec__put(&out, content.p + at, len - at)) goto done;
                    moved = padn;
                    any = true;
                } else if (!ec__put(&out, content.p, len)) goto done;
            } else if (!ec__put(&out, content.p, len)) goto done;
        } else {
            int padn = mode == EC_ALIGN_RIGHT ? col - span : (col - span) / 2;
            if (padn > 0) {
                if ((size_t)padn > sizeof pad) padn = (int)sizeof pad;
                memset(pad, ' ', (size_t)padn);
                if (!ec__put(&out, pad, (size_t)padn) || !ec__put(&out, content.p, len)) goto done;
                moved = padn;
                any = true;
            } else if (!ec__put(&out, content.p, len)) goto done;
        }
        if (!ec__put_break(v, &out, l)) goto done;
        ec__caret_shift(v, l1, l2, &caret_line, &caret_col, l, moved);
    }
    if (!any) goto done;                              /* already aligned: no step */
    ok = ec__rewrite_range(v, l1, l2, &out, caret_line, (int)caret_col);
done:
    free(content.p);
    free(out.p);
    return ok;
}

/* --------------------------------------- duplicates / marked lines */

bool ec_view_duplicate_selection(ec_view *v) {
    ec_doc *d = v->doc;
    size_t a, b, len;
    char *text;
    bool ok;
    ec_view_sel(v, &a, &b);
    if (a == b || d->read_only) return false;
    len = b - a;
    text = (char *)malloc(len + 1);
    if (!text) return false;
    ec_doc_copy(d, a, b, text, len + 1);
    ec_doc_set_selection(d, v->anchor, v->caret);
    ec_doc_break_undo(d);
    ok = ec_doc_insert(d, b, text, len);
    free(text);
    if (!ok) return false;
    v->anchor = b;                                    /* the copy is the selection now */
    v->caret = b + len;
    v->want_col = -1;
    ec_doc_set_selection(d, v->anchor, v->caret);
    return true;
}

bool ec_view_duplicate_char(ec_view *v) {
    ec_doc *d = v->doc;
    size_t line, ls, ps, idx, plen;
    char one[4];
    int n;
    bool ok;
    line = ec_view_caret_line(v);
    if (line == 0 || d->read_only) return false;
    ls = ec_doc_line_start(d, line);
    idx = v->caret - ls;                              /* the position the caret is at, on the line above */
    ps = ec_doc_line_start(d, line - 1);
    plen = ec_view_line_len(v, line - 1);
    if (idx >= plen) return false;
    n = ec_utf8_len((unsigned char)ec_doc_char(d, ps + idx));
    if (n > (int)(plen - idx)) n = (int)(plen - idx);
    for (int k = 0; k < n; k++) one[k] = ec_doc_char(d, ps + idx + k);
    ec_doc_set_selection(d, v->anchor, v->caret);
    ec_doc_break_undo(d);
    ok = ec_doc_insert(d, v->caret, one, (size_t)n);
    if (!ok) return false;
    v->caret = v->anchor = v->caret + (size_t)n;
    v->want_col = -1;
    ec_doc_set_selection(d, v->anchor, v->caret);
    return true;
}

bool ec_view_paste_column(ec_view *v) {
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) return ec_view_paste(v);
    ec_doc *d = v->doc;
    char *text;
    const char *chunk[256];
    size_t chunk_len[256], nchunks = 0, lines = ec_doc_line_count(d), caret_line, start, end;
    int ts = ec__tabs(v), col, caret_col;
    bool ok = false;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    const char *eol = ec_eol_bytes(d->eol);
    size_t el = ec_eol_len(d->eol);
    if (d->read_only || !v->clip.get) return false;
    text = v->clip.get(v->clip.user);
    if (!text || !*text) { free(text); return false; }
    caret_line = ec_view_caret_line(v);
    col = ec_view_col(v, v->caret);
    caret_col = (size_t)col;
    for (const char *p = text; nchunks < 256;) {      /* the clipboard's lines */
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len && p[len - 1] == '\r') len--;
        chunk[nchunks] = p;
        chunk_len[nchunks] = len;
        nchunks++;
        if (!e) break;
        p = e + 1;
    }
    start = ec_doc_line_start(d, caret_line);
    end = caret_line + nchunks <= lines ? ec_doc_line_end(d, caret_line + nchunks - 1) : d->len;
    for (size_t k = 0; k < nchunks; k++) {
        size_t target = caret_line + k;
        if (target < lines) {                         /* an existing line: the chunk lands at the caret's column */
            size_t len = ec__read(v, target, &content), at = 0;
            int w = 0;
            while (at < len) {                        /* the first character whose column reaches the target */
                int cw = ec__adv(content.p, len, at, w, ts);
                if (w >= (int)caret_col) break;
                w += cw;
                at += ec_utf8_next(content.p, len, at) - at;
            }
            if (!ec__put(&out, content.p, at)) goto done;
            if (w < (int)caret_col) {                 /* the line stops short of the column: blanks up to it */
                for (int z = w; z < (int)caret_col; z++) if (!ec__put(&out, " ", 1)) goto done;
            }
            if (!ec__put(&out, chunk[k], chunk_len[k]) || !ec__put(&out, content.p + at, len - at)) goto done;
            if (k + 1 < nchunks) {                    /* the line keeps its own break; at the end of the text the document's */
                if (!ec__put_break(v, &out, target) && !ec__put(&out, eol, el)) goto done;
            }
        } else {                                      /* new lines under the text: blanks to the column, then the chunk */
            if (k > 0 && !ec__put(&out, eol, el)) goto done;
            for (int z = 0; z < (int)caret_col; z++) if (!ec__put(&out, " ", 1)) goto done;
            if (!ec__put(&out, chunk[k], chunk_len[k])) goto done;
        }
    }
    {
        char *old = ec_doc_slice(d, start, end);
        bool same = old && out.n == end - start && memcmp(old, out.p, out.n) == 0;
        free(old);
        if (same) goto done;
        ec_doc_set_selection(d, v->anchor, v->caret);
        ec_doc_break_undo(d);
        if (!ec_doc_replace(d, start, end - start, out.p, out.n)) goto done;
        v->caret = v->anchor = ec_view_pos_at(v, caret_line, col);
        v->want_col = -1;
        ec_doc_set_selection(d, v->anchor, v->caret);
        ok = true;
    }
done:
    free(text);
    free(out.p);
    free(content.p);
    return ok;
}

bool ec_view_delete_lines_where(ec_view *v, bool marked) {
    ec_doc *d = v->doc;
    size_t n = ec_doc_line_count(d), kept = 0;
    bool ok = false;
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    if (d->read_only) return false;
    for (size_t l = 0; l < n; l++) {
        if (ec_doc_marker_has(d, l) != marked) {      /* keep the lines that do not match */
            size_t len = ec__read(v, l, &content);
            if (!ec__put(&out, content.p, len) || !ec__put_break(v, &out, l)) goto done;
            kept++;
        }
    }
    if (kept == n) goto done;                         /* nothing matches the filter: no step */
    /* The document's own ending is kept. A document that ends with a line
     * break has an empty line after it; one that does not ends with a line
     * that has no break. In the second case the last line of the result gets
     * no break either, for the last line may be among those deleted. */
    if (!(n > 1 && ec_doc_line_start(d, n - 1) == d->len)) {
        size_t el = ec_eol_len(d->eol);
        while (out.n >= el && memcmp(out.p + out.n - el, ec_eol_bytes(d->eol), el) == 0) out.n -= el;
    }
    ok = ec__apply(v, 0, d->len, &out, 0, 0);
    if (ok) ec_doc_markers_clear(d);                  /* the kept lines carry no markers by definition */
done:
    free(content.p);
    free(out.p);
    return ok;
}

/* the marked lines in order, each with the line break it had; NULL when no line is marked */
static char *ec__marked_lines(ec_view *v, size_t *len) {
    ec_doc *d = v->doc;
    size_t n = ec_doc_line_count(d);
    ec_buf content = { NULL, 0, 0 }, out = { NULL, 0, 0 };
    for (size_t l = 0; l < n; l++) {
        if (!ec_doc_marker_has(d, l)) continue;
        size_t text = ec__read(v, l, &content);
        if (!ec__put(&out, content.p, text) || !ec__put_break(v, &out, l)) { free(content.p); free(out.p); return NULL; }
    }
    free(content.p);
    *len = out.n;
    return out.p;
}

bool ec_view_copy_marked_lines(ec_view *v) {
    size_t len;
    char *text = ec__marked_lines(v, &len);
    if (!text || !v->clip.set) { free(text); return false; }
    v->clip.set(v->clip.user, text, len);
    free(text);
    return true;
}

bool ec_view_cut_marked_lines(ec_view *v) {
    if (v->doc->read_only) return false;
    return ec_view_copy_marked_lines(v) && ec_view_delete_lines_where(v, true);
}

bool ec_view_mark_duplicates(ec_view *v) {
    ec_doc *d = v->doc;
    size_t n = ec_doc_line_count(d), count = 0;
    uint32_t *hashes;
    uint16_t *order;
    ec_buf content = { NULL, 0, 0 };
    bool ok = false;
    if (d->read_only || n > 65535) return false;
    hashes = (uint32_t *)malloc(n * sizeof *hashes);
    order = (uint16_t *)malloc(n * sizeof *order);
    if (!hashes || !order) goto done;
    for (size_t k = 0; k < n; k++) {
        size_t len = ec__read(v, k, &content);
        hashes[k] = ec__hash(content.p, len);
        order[k] = (uint16_t)k;
    }
    ec__hashes = hashes;
    qsort(order, n, sizeof *order, ec__by_hash);
    for (size_t k = 0; k < n; k++) {                  /* the lines of one hash sit next to each other */
        for (size_t m = k + 1; m < n && hashes[order[m]] == hashes[order[k]]; m++) {
            size_t x = order[k], y = order[m];
            size_t lx = ec_view_line_len(v, x), ly = ec_view_line_len(v, y);
            bool same = lx == ly;
            for (size_t i = 0; same && i < lx; i++)
                same = ec_doc_char(d, ec_doc_line_start(d, x) + i) == ec_doc_char(d, ec_doc_line_start(d, y) + i);
            if (same) {
                ec_doc_marker_set(d, x, true);
                ec_doc_marker_set(d, y, true);
                count++;
                break;
            }
        }
    }
    ok = count > 0;
done:
    free(content.p);
    free(hashes);
    free(order);
    return ok;
}

/* ------------------------------------------------------------- Tools > Sort ---- */

typedef struct ec__sort_line {
    const char *text;          /* the line without its line break */
    size_t len;                /* bytes of the text */
    size_t key, key_len;       /* what is compared: an offset in the line and a length */
    size_t at;                /* where the line was: lines that compare equal keep their order */
} ec__sort_line;

static const ec_sort *ec__sorting;

/* a letter as the other case, for comparing without regard to case */
static uint32_t ec__fold(uint32_t cp) { return cp < 0x10000 ? (uint32_t)towlower((wint_t)cp) : cp; }

/* The text compared when no column selection says otherwise: what comes
 * after the starting column, counted in characters from 1. */
static void ec__sort_key(ec__sort_line *line, int column) {
    const char *s = line->text;
    size_t n = line->len, i = 0;
    while (column > 1 && i < n) {
        i = ec_utf8_next(s, n, i);                    /* where the next character begins */
        column--;
    }
    line->key = i;
    line->key_len = n - i;
}

static bool ec__digit(char c) { return c >= '0' && c <= '9'; }

/* The text, code point by code point; 0 when they are the same. With
 * `numeric`, digits at the same place in both are a number: they compare by
 * value ("b2" before "b10"), and two ways of writing one number by length
 * ("1" before "01"). */
static int ec__sort_text(const char *a, size_t an, const char *b, size_t bn, bool case_sensitive, bool numeric) {
    size_t i = 0, j = 0;
    while (i < an && j < bn) {
        uint32_t x = 0, y = 0;
        int sign;
        if (numeric && ec__digit(a[i]) && ec__digit(b[j])) {
            size_t za = i, zb = j, va, vb;
            while (i < an && a[i] == '0') i++;       /* leading zeros are not part of the value */
            while (j < bn && b[j] == '0') j++;
            va = i;
            vb = j;
            while (i < an && ec__digit(a[i])) i++;
            while (j < bn && ec__digit(b[j])) j++;
            if (i - va != j - vb) return i - va < j - vb ? -1 : 1;    /* more digits that count: the larger number */
            sign = i > va ? memcmp(a + va, b + vb, i - va) : 0;
            if (sign) return sign < 0 ? -1 : 1;
            if (i - za != j - zb) return i - za < j - zb ? -1 : 1;    /* one number: the shorter writing first */
            continue;
        }
        i += (size_t)ec_utf8_decode(a, an, i, &x);
        j += (size_t)ec_utf8_decode(b, bn, j, &y);
        if (!case_sensitive) { x = ec__fold(x); y = ec__fold(y); }
        if (x != y) return x < y ? -1 : 1;
    }
    return i < an ? 1 : j < bn ? -1 : 0;
}

static int ec__sort_cmp(const void *pa, const void *pb) {
    const ec__sort_line *a = (const ec__sort_line *)pa, *b = (const ec__sort_line *)pb;
    const ec_sort *o = ec__sorting;
    int sign = ec__sort_text(a->text + a->key, a->key_len, b->text + b->key, b->key_len, o->case_sensitive, o->numeric);
    if (o->descending) sign = -sign;
    if (!sign) sign = a->at < b->at ? -1 : a->at > b->at ? 1 : 0;   /* lines that compare equal keep their order, either way */
    return sign;
}

/* Tools > Sort. The lines of the selection change places, or those of the
 * document when nothing is selected; with a column selection the lines it
 * spans are ordered by the text inside it. The line breaks stay where they
 * were: only the text of the lines moves. false when there is nothing to do
 * (already in order), the document is read-only, or on failure. */
bool ec_view_sort_lines(ec_view *v, const ec_sort *sort) {
    ec_doc *d = v->doc;
    size_t n = ec_doc_line_count(d), l1, l2, count, i, start, end, size = 0, used = 0, kept;
    size_t first = 0, last = 0;          /* the column selection, when there is one */
    int left = 0, right = 0;
    bool column = ec_view_column_range(v, &first, &left, &last, &right);
    ec__sort_line *lines;
    size_t *breaks;                      /* each line as it is now: where its line break is in the copy of the block, and how long it is */
    char *text, *out;
    ec_sort options;
    bool same, ok;
    if (!sort || d->read_only || n == 0) return false;
    options = *sort;
    if (column) l1 = first, l2 = last;
    else if (ec_view_has_sel(v)) ec_view_sel_lines(v, &l1, &l2);
    else l1 = 0, l2 = n - 1;
    /* a document that ends with a line break has an empty line after it: that one is not sorted */
    if (l2 == n - 1 && l2 > l1 && ec_doc_line_start(d, l2) == ec_doc_line_end(d, l2)) l2--;
    count = l2 - l1 + 1;
    start = ec_doc_line_start(d, l1);
    end = ec_doc_line_end(d, l2);
    lines = (ec__sort_line *)malloc(count * sizeof *lines);
    breaks = (size_t *)malloc(count * 2 * sizeof *breaks);
    text = ec_doc_slice(d, start, end);
    if (!lines || !breaks || !text) { free(lines); free(breaks); free(text); return false; }
    for (i = 0; i < count; i++) {                    /* each line points into the copy of the block */
        size_t a = ec_doc_line_start(d, l1 + i) - start, b = ec_doc_line_end(d, l1 + i) - start, term = (size_t)ec_doc_line_term(d, l1 + i);
        lines[i].text = text + a;
        lines[i].len = b - a - term;
        lines[i].at = i;
        if (column) {                                /* the key is what the selection covers on this line */
            size_t ka = ec_view_pos_at(v, l1 + i, left), kb = ec_view_pos_at(v, l1 + i, right);
            lines[i].key = ka - (start + a);
            lines[i].key_len = kb > ka ? kb - ka : 0;
        } else ec__sort_key(lines + i, options.column);
        breaks[2 * i] = a + lines[i].len;
        breaks[2 * i + 1] = term;
        size += lines[i].len + term + 1;
    }
    ec__sorting = &options;
    qsort(lines, count, sizeof *lines, ec__sort_cmp);
    ec__sorting = NULL;
    out = (char *)malloc(size);
    if (!out) { free(lines); free(breaks); free(text); return false; }
    kept = 0;
    for (i = 0; i < count; i++) {                     /* Remove duplicates: a line whose key is one already kept is left out */
        if (options.unique && kept) {
            ec__sort_line prev = lines[kept - 1], this = lines[i];
            if (ec__sort_text(prev.text + prev.key, prev.key_len, this.text + this.key, this.key_len, options.case_sensitive, false) == 0) continue;
        }
        lines[kept++] = lines[i];
    }
    for (i = 0; i < kept; i++) {
        size_t j = i + 1 < kept ? i : count - 1;     /* the last line takes the line break the block ended with, if any */
        memcpy(out + used, lines[i].text, lines[i].len);
        used += lines[i].len;
        memcpy(out + used, text + breaks[2 * j], breaks[2 * j + 1]);
        used += breaks[2 * j + 1];
    }
    same = used == end - start && (used == 0 || memcmp(out, text, used) == 0);
    free(lines);
    free(breaks);
    free(text);
    if (same) { free(out); return false; }
    ec_doc_set_selection(d, v->anchor, v->caret);
    ec_doc_break_undo(d);
    ok = ec_doc_replace(d, start, end - start, out, used);
    free(out);
    if (!ok) return false;
    v->anchor = v->caret = start;
    v->want_col = -1;
    v->virtual_cells = 0;
    ec_doc_set_selection(d, v->anchor, v->caret);
    return true;
}
