/* ec_fold: see the header. */
#include "core/ec_fold.h"
#include "core/ec_view.h"

#include <limits.h>
#include <stdlib.h>

int ec_fold_indent(const ec_doc *d, size_t line, int tab) {
    size_t i = ec_doc_line_start(d, line), end = ec_doc_line_end(d, line) - (size_t)ec_doc_line_term(d, line);
    int col = 0;
    tab = tab > 0 ? tab : 4;
    while (i < end) {
        char c = ec_doc_char(d, i);
        if (c == ' ') col++;
        else if (c == '\t') col += tab - col % tab;
        else break;
        if (col > INT_MAX - tab) return INT_MAX - tab;
        i++;
    }
    return col;
}

bool ec_fold_blank(const ec_doc *d, size_t line) {
    size_t i = ec_doc_line_start(d, line), end = ec_doc_line_end(d, line) - (size_t)ec_doc_line_term(d, line);
    for (; i < end; i++) {
        char c = ec_doc_char(d, i);
        if (c != ' ' && c != '\t') return false;
    }
    return true;
}

bool ec_fold_point(const ec_doc *d, size_t line, int tab) {
    size_t n = ec_doc_line_count(d), i;
    int ind;
    if (line + 1 >= n || ec_fold_blank(d, line)) return false;
    ind = ec_fold_indent(d, line, tab);
    for (i = line + 1; i < n; i++)
        if (!ec_fold_blank(d, i)) return ec_fold_indent(d, i, tab) > ind;
    return false;
}

size_t ec_fold_end(const ec_doc *d, size_t line, int tab) {
    size_t n = ec_doc_line_count(d), i, last = line, stop = n;
    int ind;
    if (line >= n || ec_fold_blank(d, line)) return line;
    ind = ec_fold_indent(d, line, tab);
    for (i = line + 1; i < n; i++) {
        if (ec_fold_blank(d, i)) continue;              /* blank lines may be followed by more of the block */
        if (ec_fold_indent(d, i, tab) <= ind) { stop = i; break; }
        last = i;
    }
    /* the blank lines after the last line of the block belong to it too: up to the line the walk stopped at */
    return last == line ? line : stop - 1;
}

size_t ec_fold_parent(const ec_doc *d, size_t line, int tab) {
    size_t n = ec_doc_line_count(d), ref = line, p;
    int ind;
    if (line >= n) return EC_FOLD_NONE;
    while (ref > 0 && ec_fold_blank(d, ref)) ref--;    /* a blank line is where the line before it that is not blank is */
    ind = ec_fold_indent(d, ref, tab);
    for (p = ref; p > 0;) {
        p--;
        if (ec_fold_blank(d, p)) continue;
        /* what is between this line and the one asked about is more indented than it, or blank: its block holds that line */
        if (ec_fold_indent(d, p, tab) < ind) return p;
    }
    return EC_FOLD_NONE;
}

void ec_fold_reveal(ec_doc *d, size_t line, int tab) {
    for (;;) {
        size_t p = ec_fold_parent(d, line, tab);
        if (p == EC_FOLD_NONE) break;
        ec_doc_fold_set(d, p, false);
        line = p;
    }
}

/* ------------------------------------------------------------- the map ---- */

void ec_fold_map_free(ec_fold_map *m) {
    free(m->shown);
    m->shown = NULL;
    m->n = m->cap = 0;
    m->valid = false;
}

static bool ec__shown_push(ec_fold_map *m, size_t line) {
    if (m->n == m->cap) {
        size_t cap = m->cap ? m->cap * 2 : 256, *bigger;
        if (cap > SIZE_MAX / sizeof *bigger) return false;
        bigger = (size_t *)realloc(m->shown, cap * sizeof *bigger);
        if (!bigger) return false;
        m->shown = bigger;
        m->cap = cap;
    }
    m->shown[m->n++] = line;
    return true;
}

bool ec_fold_map_sync(ec_fold_map *m, const ec_doc *d) {
    size_t n = ec_doc_line_count(d), line;
    bool hiding = false;
    size_t last = 0;
    if (m->valid && m->seq == d->edit_seq && m->folds == d->fold_seq) return true;
    m->valid = false;
    m->n = 0;
    if (m->use && d->nfold) {
        for (line = 0; line < n; line++) {
            if (hiding && line <= last) continue;      /* in a block that is collapsed */
            if (ec_doc_fold_has(d, line) && ec_fold_point(d, line, m->tab)) {
                last = ec_fold_end(d, line, m->tab);
                hiding = true;
            }
            if (!ec__shown_push(m, line)) {             /* said to the caller: every line is shown until there is room */
                free(m->shown);
                m->shown = NULL;
                m->cap = 0;
                return false;
            }
        }
    } else m->n = n;                                    /* every line is shown: there is no list to make */
    if (m->n == n) {                                    /* nothing is hidden: the lines are their own list, and an old one is let go */
        free(m->shown);
        m->shown = NULL;
        m->cap = 0;
    }
    m->seq = d->edit_seq;
    m->folds = d->fold_seq;
    m->valid = true;
    return true;
}

/* the first place in the list whose line is `line` or comes after it */
static size_t ec__place(const ec_fold_map *m, size_t line) {
    size_t lo = 0, hi = m->n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (m->shown[mid] < line) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

bool ec_fold_hidden(const ec_fold_map *m, const ec_doc *d, size_t line) {
    size_t at;
    (void)d;
    if (!m->shown) return false;
    at = ec__place(m, line);
    return !(at < m->n && m->shown[at] == line);
}

size_t ec_fold_next(const ec_fold_map *m, const ec_doc *d, size_t line) {
    size_t n = ec_doc_line_count(d), at;
    if (!m->shown) return line + 1 < n ? line + 1 : n;
    at = line < SIZE_MAX ? ec__place(m, line + 1) : m->n;
    return at < m->n ? m->shown[at] : n;
}

size_t ec_fold_prev(const ec_fold_map *m, const ec_doc *d, size_t line) {
    size_t n = ec_doc_line_count(d), at;
    if (!m->shown) return line > 0 ? line - 1 : n;
    at = ec__place(m, line);
    return at > 0 ? m->shown[at - 1] : n;
}

size_t ec_fold_index(const ec_fold_map *m, const ec_doc *d, size_t line) {
    (void)d;
    return m->shown ? ec__place(m, line) : line;
}

size_t ec_fold_count(const ec_fold_map *m, const ec_doc *d) {
    return m->shown ? m->n : ec_doc_line_count(d);
}

size_t ec_fold_line_at(const ec_fold_map *m, const ec_doc *d, size_t index) {
    if (m->shown) return index < m->n ? m->shown[index] : ec_doc_line_count(d);
    return index < ec_doc_line_count(d) ? index : ec_doc_line_count(d);
}

const ec_fold_map *ec_fold_view(const ec_view *v) {
    ec_fold_map *m = (ec_fold_map *)&v->folds;          /* a cache: it is filled in on the way, nothing else of the view changes */
    int tab = v->tab_size > 0 ? v->tab_size : 4;
    if (m->tab != tab) { m->tab = tab; m->valid = false; }
    ec_fold_map_sync(m, v->doc);                        /* out of room for it: nothing is hidden, as the map then says */
    return m;
}
