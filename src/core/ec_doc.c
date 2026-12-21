/* ec_doc: a gap buffer of UTF-8 text with a line index and an undo stack.
 * Pure C99, no CUI, no platform. See ec_doc.h. */
#include "core/ec_doc.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ undo */
/* One record per step: at `pos`, `del` was replaced by `ins`. Records
 * [0, pos) can be undone and [pos, count) redone. Consecutive edits in the
 * same group merge into one record, which is what makes a typed word undo
 * as a unit. */

/* The history-limit test overrides the production budget. */
#ifndef EC_UNDO_MAX_BYTES
#define EC_UNDO_MAX_BYTES ((size_t)64 << 20)
#endif

typedef struct {
    size_t pos;
    char *ins, *del;
    size_t ins_len, del_len;
    int group;
    int step;               /* edits made inside one ec_doc_begin_step share this number, and are undone and redone together */
    ec_sel before, after;  /* the selection when the step began and when it was over */
    bool has_after;
    ec_eol old_eol, new_eol;       /* only unequal for a format conversion */
} ec_undo_rec;

struct ec_undo {
    ec_undo_rec *recs;
    int cap, count, pos;
    int group;
    int step;               /* the step being made */
    bool compound;          /* inside ec_doc_begin_step .. ec_doc_end_step */
    size_t bytes;
    bool saved_valid;       /* position zero is a real point only after a load/save */
    int saved_pos;          /* boundary between records, in the same coordinates as pos */
    ec_enc saved_enc;
    ec_eol saved_eol;
    bool has_conversions;   /* only format conversions can change EOL during replay */
};

static char *ec__dupn(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n) memcpy(p, s, n);
    p[n] = 0;
    return p;
}

static void ec__undo_free(ec_undo *u) {
    if (!u) return;
    for (int i = 0; i < u->count; i++) {
        free(u->recs[i].ins);
        free(u->recs[i].del);
    }
    free(u->recs);
    free(u);
}

/* takes ownership of `del` (the text removed, or NULL) on every path */
static bool ec__undo_push(ec_doc *d, size_t pos, const char *ins, size_t n, char *del, size_t dl) {
    ec_undo *u = d->undo;
    /* A branch starting AT the save keeps it. Only points beyond the
     * fork belong to the redo records being discarded. */
    if (u->saved_valid && u->saved_pos > u->pos) u->saved_valid = false;
    for (int i = u->pos; i < u->count; i++) {
        free(u->recs[i].ins);
        free(u->recs[i].del);
        u->bytes -= u->recs[i].ins_len + u->recs[i].del_len;
    }
    u->count = u->pos;
    if (u->pos > 0 && !u->compound) {
        ec_undo_rec *r = &u->recs[u->pos - 1];
        if (r->group == u->group) {
            /* typing: the new text follows the text of the last step */
            if (dl == 0 && r->pos + r->ins_len == pos) {
                char *ni = (char *)realloc(r->ins, r->ins_len + n + 1);
                if (ni) {
                    r->ins = ni;
                    if (n) memcpy(ni + r->ins_len, ins, n);
                    ni[r->ins_len + n] = 0;
                    r->ins_len += n;
                    u->bytes += n;
                    return true;
                }
            }
            /* Delete key: more text removed right after the last step */
            if (n == 0 && dl > 0 && r->pos + r->ins_len == pos) {
                char *nd = (char *)realloc(r->del, r->del_len + dl + 1);
                if (nd) {
                    r->del = nd;
                    memcpy(nd + r->del_len, del, dl);
                    nd[r->del_len + dl] = 0;
                    r->del_len += dl;
                    u->bytes += dl;
                    free(del);
                    return true;
                }
            }
            /* Backspace on a deletion: the deleted range grows to the left */
            if (n == 0 && dl > 0 && r->ins_len == 0 && pos + dl == r->pos) {
                char *nd = (char *)malloc(dl + r->del_len + 1);
                if (nd) {
                    memcpy(nd, del, dl);
                    memcpy(nd + dl, r->del, r->del_len);
                    nd[dl + r->del_len] = 0;
                    free(r->del);
                    r->del = nd;
                    r->del_len += dl;
                    r->pos = pos;
                    u->bytes += dl;
                    free(del);
                    return true;
                }
            }
            /* Backspacing over fresh typing is a separate deletion. Adding
             * those bytes to r->del would restore them at the save point. */
        }
    }
    if (u->count == u->cap) {
        int cap = u->cap ? u->cap * 2 : 64;
        ec_undo_rec *nr = (ec_undo_rec *)realloc(u->recs, (size_t)cap * sizeof *nr);
        if (!nr) { free(del); return false; }
        u->recs = nr;
        u->cap = cap;
    }
    char *ci = ec__dupn(ins, n);
    if (!ci) { free(del); return false; }
    ec_undo_rec *r = &u->recs[u->count++];
    u->pos = u->count;
    r->pos = pos;
    r->ins = ci;
    r->ins_len = n;
    r->del = del;
    r->del_len = del ? dl : 0;
    r->group = u->group;
    r->step = u->compound ? u->step : ++u->step;
    r->before = d->step_sel;         /* what a merged step began with is kept by its first record */
    r->after = d->step_sel;
    r->has_after = false;
    r->old_eol = r->new_eol = d->eol;
    u->bytes += n + r->del_len;
    return true;
}

/* A merged edit can also exceed the budget. Dropping exactly saved_pos
 * records leaves the saved state at the new beginning, not beyond it. */
static void ec__undo_trim(ec_undo *u) {
    int drop = 0;
    while (u->bytes > EC_UNDO_MAX_BYTES && drop < u->count - 1) {
        ec_undo_rec *old = &u->recs[drop++];
        u->bytes -= old->ins_len + old->del_len;
        free(old->ins);
        free(old->del);
    }
    if (!drop) return;
    u->count -= drop;
    u->pos -= drop;
    memmove(u->recs, u->recs + drop, (size_t)u->count * sizeof *u->recs);
    if (u->saved_valid) {
        if (u->saved_pos < drop) u->saved_valid = false;
        else u->saved_pos -= drop;
    }
}

/* ---------------------------------------------------------------- lines */

static bool ec__lines_reserve(ec_doc *d, size_t need) {
    if (need <= d->line_cap) return true;
    size_t cap = d->line_cap ? d->line_cap : 256;
    while (cap < need) cap *= 2;
    size_t *p = (size_t *)realloc(d->lines, cap * sizeof *p);
    if (!p) return false;
    d->lines = p;
    d->line_cap = cap;
    return true;
}

/* the first line that starts at or after pos */
static size_t ec__lower(const ec_doc *d, size_t pos) {
    size_t lo = 0, hi = d->nlines;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (d->lines[mid] < pos) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

/* the first line that starts after pos */
static size_t ec__upper(const ec_doc *d, size_t pos) {
    size_t lo = 0, hi = d->nlines;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (d->lines[mid] <= pos) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static void ec__rebuild_lines(ec_doc *d) {
    d->nlines = 0;
    if (!ec__lines_reserve(d, 2)) return;
    d->lines[d->nlines++] = 0;
    for (size_t i = 0; i < d->len;) {
        char c = ec_doc_char(d, i);
        if (c == '\r' && i + 1 < d->len && ec_doc_char(d, i + 1) == '\n') i++;
        if ((c == '\r' || c == '\n') && ec__lines_reserve(d, d->nlines + 1)) d->lines[d->nlines++] = i + 1;
        i++;
    }
}

/* ----------------------------------------------------------------- text */

static void ec__move_gap(ec_doc *d, size_t pos) {
    if (pos == d->gap_pos) return;
    if (pos < d->gap_pos) {
        memmove(d->buf + pos + d->gap_len, d->buf + pos, d->gap_pos - pos);
    } else {
        memmove(d->buf + d->gap_pos, d->buf + d->gap_pos + d->gap_len, pos - d->gap_pos);
    }
    d->gap_pos = pos;
}

/* make room for `extra` more bytes before the gap; keeps a quarter of the
 * buffer free so typing does not reallocate on every character */
static bool ec__reserve(ec_doc *d, size_t extra) {
    if (d->gap_len >= extra) return true;
    size_t need = d->len + extra;
    size_t cap = d->cap ? d->cap : 4096;
    while (cap - cap / 4 < need) {
        if (cap > ((size_t)1 << 62)) return false;
        cap *= 2;
    }
    char *nb = (char *)malloc(cap);
    if (!nb) return false;
    size_t gl = cap - d->len;
    if (d->buf) {
        if (d->gap_pos) memcpy(nb, d->buf, d->gap_pos);
        if (d->len > d->gap_pos) memcpy(nb + d->gap_pos + gl, d->buf + d->gap_pos + d->gap_len, d->len - d->gap_pos);
        free(d->buf);
    }
    d->buf = nb;
    d->cap = cap;
    d->gap_len = gl;
    return true;
}

/* the text as it will be once [pos, b) has been replaced by text: the byte
 * at x. Called before the edit, while the old text is still in place. */
static char ec__new_char(const ec_doc *d, size_t pos, size_t b, const char *text, size_t n, size_t x) {
    if (x < pos) return ec_doc_char(d, x);
    if (x < pos + n) return text[x - pos];
    return ec_doc_char(d, b + (x - pos - n));
}

/* The line starts of the edited text, over the only window an edit can
 * change: from the byte before it (a CR there may pair with a new LF, or
 * lose the LF it had) to the end of the new text (a line may start right
 * there, or stop doing so). Everything before the window still starts where
 * it did, and everything after it only moves. Called before the edit; writes
 * the starts to `out` when it is not NULL and returns how many there are. */
static size_t ec__scan_starts(const ec_doc *d, size_t pos, size_t b, const char *text, size_t n, size_t ls, size_t *out) {
    size_t end_of_new = pos + n, i = pos ? pos - 1 : 0, count = 0;
    while (i < end_of_new) {
        char c = ec__new_char(d, pos, b, text, n, i);
        size_t end;
        if (c == '\r') end = ec__new_char(d, pos, b, text, n, i + 1) == '\n' ? i + 2 : i + 1;
        else if (c == '\n') end = i + 1;
        else { i++; continue; }
        if (end > ls && end <= end_of_new) {     /* the line that starts at ls keeps its start */
            if (out) out[count] = end;
            count++;
        }
        i = end;
    }
    return count;
}

/* the one place text changes: [pos, pos + del_len) becomes text[0 .. n).
 * `record` adds an undo step, or merges into the last one. Nothing in the
 * document moves until every allocation has succeeded. */
static bool ec__apply(ec_doc *d, size_t pos, size_t del_len, const char *text, size_t n, bool record) {
    if (pos > d->len) return false;
    if (del_len > d->len - pos) del_len = d->len - pos;
    if (n == 0 && del_len == 0) return true;
    if (!text) text = "";
    size_t b = pos + del_len;

    /* plan the line index while the old text is still in place. The lines
     * before the one the byte ahead of the edit is on keep their starts
     * (offset 0 always starts a line), the scan finds the starts of the
     * window, and the lines that start at or after b + 1 only move by the
     * change in length. */
    size_t p = d->nlines ? (pos ? ec__upper(d, pos - 1) : 1) : 0;
    size_t ls = p ? d->lines[p - 1] : 0;
    size_t t0 = d->nlines ? ec__lower(d, b + 1) : 0;
    size_t nstarts = d->nlines ? ec__scan_starts(d, pos, b, text, n, ls, NULL) : 0;
    size_t first = d->nlines ? (pos ? ec__upper(d, pos) - 1 : 0) : 0;   /* the line holding pos */
    /* Replay visits sizes the buffers have already held. Reserving only
     * the net growth and scanning straight into the line index lets a
     * multi-step return to the save run without intermediate allocations. */
    if (!ec__lines_reserve(d, p + nstarts + d->nlines - t0) || !ec__reserve(d, n > del_len ? n - del_len : 0)) return false;
    ec__move_gap(d, pos);
    if (record) {
        char *del = NULL;
        if (!d->undo) d->undo = (ec_undo *)calloc(1, sizeof(ec_undo));
        if (!d->undo) return false;
        if (!d->undo->count && d->modified) ec_doc_invalidate_saved(d);  /* already dirty before the first edit */
        if (del_len) {
            del = ec__dupn(d->buf + pos + d->gap_len, del_len);   /* right of the gap: contiguous */
            if (!del) return false;
        }
        if (!ec__undo_push(d, pos, text, n, del, del_len)) return false;
        ec__undo_trim(d->undo);
    }

    /* markers are byte offsets (the start of the line they were set on).
     * Before the edit: one before it stays; one inside the replaced text
     * moves to its start; one after it shifts by the change in length.
     * The offsets are turned back into line numbers by the API. */
    if (d->nmarkers) {
        ptrdiff_t diff = (ptrdiff_t)n - (ptrdiff_t)del_len;
        for (size_t k = 0; k < d->nmarkers; k++) {
            size_t o = d->markers[k];
            d->markers[k] = o < pos ? o : (o < b ? pos : (size_t)((ptrdiff_t)o + diff));
        }
    }
    if (d->nfold) {                                    /* the folds sit on lines as the markers do */
        ptrdiff_t diff = (ptrdiff_t)n - (ptrdiff_t)del_len;
        for (size_t k = 0; k < d->nfold; k++) {
            size_t o = d->folds[k];
            d->folds[k] = o < pos ? o : (o < b ? pos : (size_t)((ptrdiff_t)o + diff));
        }
    }

    /* Move the old tail out of the way, then scan while the old text is
     * still available. The scan reads text only, not the line index. */
    size_t dst = p + nstarts, tc = d->nlines - t0;
    ptrdiff_t diff = (ptrdiff_t)n - (ptrdiff_t)del_len;
    if (dst != t0 && tc) memmove(d->lines + dst, d->lines + t0, tc * sizeof *d->lines);
    for (size_t i = 0; i < tc; i++) d->lines[dst + i] = (size_t)((ptrdiff_t)d->lines[dst + i] + diff);
    if (nstarts) ec__scan_starts(d, pos, b, text, n, ls, d->lines + p);

    d->gap_len += del_len;          /* the deleted bytes become part of the gap */
    if (n) memcpy(d->buf + d->gap_pos, text, n);
    d->gap_pos += n;
    d->gap_len -= n;
    d->len = d->len + n - del_len;
    if (d->nlines) d->nlines = dst + tc;
    else ec__rebuild_lines(d);
    d->modified = true;
    d->edit_seq++;
    d->edit_line = first;             /* the lines before it are as they were */
    return true;
}

/* ------------------------------------------------------------- lifetime */

void ec_doc_init(ec_doc *d) {
    memset(d, 0, sizeof *d);
    d->eol = EC_EOL_CRLF;
    d->enc = EC_ENC_UTF8;
    ec__rebuild_lines(d);
}

void ec_doc_clear(ec_doc *d) {
    ec__undo_free(d->undo);
    d->undo = NULL;
    d->len = d->gap_pos = 0;
    d->gap_len = d->cap;
    d->modified = false;
    d->nmarkers = 0;                 /* the text is gone; the markers on it go too */
    d->nfold = 0;                    /* and the folds */
    ec__rebuild_lines(d);
    d->edit_seq++;                   /* nothing of the old text is left anywhere */
    d->edit_line = 0;
}

void ec_doc_free(ec_doc *d) {
    ec__undo_free(d->undo);
    free(d->buf);
    free(d->lines);
    free(d->markers);
    free(d->folds);
    free(d->path);
    free(d->name);
    memset(d, 0, sizeof *d);
}

bool ec_doc_set_text(ec_doc *d, const char *text, size_t len) {
    ec_doc_clear(d);
    if (!ec__apply(d, 0, 0, text, len, false)) return false;
    d->modified = false;
    return true;
}

bool ec_doc_set_path(ec_doc *d, const char *path) {
    char *np = NULL, *nn = NULL;
    if (path) {
        size_t n = strlen(path);
        const char *base = path, *s;
        for (s = path; *s; s++) if (*s == '/' || *s == '\\') base = s + 1;
        np = ec__dupn(path, n);
        nn = ec__dupn(base, strlen(base));
        if (!np || !nn) { free(np); free(nn); return false; }
    }
    free(d->path);
    free(d->name);
    d->path = np;
    d->name = nn;
    if (path) d->untitled_no = 0;
    return true;
}

/* --------------------------------------------------------------- editing */

bool ec_doc_insert(ec_doc *d, size_t pos, const char *text, size_t len) {
    if (d->read_only) return false;
    return ec__apply(d, pos, 0, text, len, true);
}

bool ec_doc_delete(ec_doc *d, size_t pos, size_t len) {
    if (d->read_only) return false;
    return ec__apply(d, pos, len, "", 0, true);
}

bool ec_doc_replace(ec_doc *d, size_t pos, size_t old_len, const char *text, size_t len) {
    if (d->read_only) return false;
    return ec__apply(d, pos, old_len, text, len, true);
}

/* The step being recorded is over: it ends with the selection as last
 * reported. The next edit starts a step that begins with it. */
void ec_doc_break_undo(ec_doc *d) {
    if (d->undo && d->undo->pos > 0) {
        ec_undo_rec *r = &d->undo->recs[d->undo->pos - 1];
        r->after = d->sel;
        r->has_after = true;
    }
    if (d->undo) d->undo->group++;
    d->step_sel = d->sel;
}

void ec_doc_record_eol(ec_doc *d, ec_eol eol) {
    if (d->undo && d->undo->pos > 0) {
        ec_undo_rec *r = &d->undo->recs[d->undo->pos - 1];
        r->new_eol = eol;
        if (r->old_eol != eol) d->undo->has_conversions = true;
        ec_doc_break_undo(d);
    }
    d->eol = eol;
}

void ec_doc_set_selection(ec_doc *d, size_t anchor, size_t caret) {
    d->sel.anchor = anchor;
    d->sel.caret = caret;
    d->sel_valid = true;
}

bool ec_doc_can_undo(const ec_doc *d) { return d->undo && d->undo->pos > 0; }
bool ec_doc_can_redo(const ec_doc *d) { return d->undo && d->undo->pos < d->undo->count; }

void ec_doc_begin_step(ec_doc *d) {
    if (!d->undo) d->undo = (ec_undo *)calloc(1, sizeof(ec_undo));
    if (!d->undo) return;
    d->undo->compound = true;
    d->undo->step++;
    d->undo->group++;                  /* nothing merges with what came before the step */
}

void ec_doc_end_step(ec_doc *d) {
    if (!d->undo) return;
    d->undo->compound = false;
    d->undo->group++;                  /* nor with what comes after it */
}

/* The edits of the step the record at `at` belongs to, undone from the last
 * one back. The selection put back is the one the step began with. */
static bool ec__undo_step(ec_doc *d, ec_undo *u, ec_sel *sel) {
    int step = u->recs[u->pos - 1].step;
    ec_undo_rec *first = &u->recs[u->pos - 1];
    while (u->pos > 0 && u->recs[u->pos - 1].step == step) {
        ec_undo_rec *r = &u->recs[u->pos - 1];
        if (!r->has_after) {           /* undone while still the last step: it ended where the selection is now */
            r->after = d->sel;
            r->has_after = true;
        }
        if (!ec__apply(d, r->pos, r->ins_len, r->del, r->del_len, false)) break;
        if (r->old_eol != r->new_eol) d->eol = r->old_eol;
        first = r;
        u->pos--;
    }
    if (sel) {
        *sel = first->before;
        if (!d->sel_valid) sel->anchor = sel->caret = first->pos + first->del_len;   /* after the restored text */
    }
    return true;
}

/* ... and redone from the first one on. The selection put back is the one
 * the step ended with. */
static bool ec__redo_step(ec_doc *d, ec_undo *u, ec_sel *sel) {
    int step = u->recs[u->pos].step;
    ec_undo_rec *last = &u->recs[u->pos];
    while (u->pos < u->count && u->recs[u->pos].step == step) {
        ec_undo_rec *r = &u->recs[u->pos];
        if (!ec__apply(d, r->pos, r->del_len, r->ins, r->ins_len, false)) break;
        if (r->old_eol != r->new_eol) d->eol = r->new_eol;
        last = r;
        u->pos++;
    }
    if (sel) {
        *sel = last->has_after ? last->after : last->before;
        if (!d->sel_valid || !last->has_after) sel->anchor = sel->caret = last->pos + last->ins_len;   /* after the text again */
    }
    return true;
}

bool ec_doc_undo(ec_doc *d, ec_sel *sel) {
    ec_undo *u = d->undo;
    if (!u || u->pos == 0) return false;
    if (!ec__undo_step(d, u, sel)) return false;
    u->group++;                      /* whatever comes next is a step of its own */
    /* ... one that begins with the selection just put back. The selection as last reported is where the caret stood
     * before the undo, past the end of the text once the step is gone: a step beginning there would send the caret
     * there when it is undone in its turn. */
    d->step_sel = sel ? *sel : d->sel;
    return true;
}

bool ec_doc_redo(ec_doc *d, ec_sel *sel) {
    ec_undo *u = d->undo;
    if (!u || u->pos >= u->count) return false;
    if (!ec__redo_step(d, u, sel)) return false;
    u->group++;
    d->step_sel = sel ? *sel : d->sel;
    return true;
}

void ec_doc_mark_saved(ec_doc *d) {
    d->modified = false;
    if (!d->undo) d->undo = (ec_undo *)calloc(1, sizeof(ec_undo));
    ec_undo *u = d->undo;
    if (!u) return;
    ec_doc_break_undo(d);       /* typing must not merge across the point */
    if (u->compound) u->step++;  /* the boundary must also be reachable by whole steps */
    u->saved_pos = u->pos;
    u->saved_enc = d->enc;
    u->saved_eol = d->eol;
    u->saved_valid = true;
}

void ec_doc_invalidate_saved(ec_doc *d) {
    if (d->undo) d->undo->saved_valid = false;
}

/* Check before moving. Encoding is outside history. A recorded conversion
 * can restore EOL, but a change of the default alone cannot be undone. */
static bool ec__saved_reachable(const ec_doc *d) {
    const ec_undo *u = d->undo;
    if (!u || !u->saved_valid || d->read_only || u->compound || d->enc != u->saved_enc) return false;
    if (d->modified && !u->count) return false;
    ec_eol eol = d->eol;
    if (u->has_conversions) {
        bool redo = u->pos < u->saved_pos;
        for (int i = u->pos; i != u->saved_pos; i += redo ? 1 : -1) {
            const ec_undo_rec *r = &u->recs[redo ? i : i - 1];
            if (r->old_eol == r->new_eol) continue;
            if (eol != (redo ? r->old_eol : r->new_eol)) return false;
            eol = redo ? r->new_eol : r->old_eol;
        }
    }
    return eol == u->saved_eol;
}

bool ec_doc_can_to_saved(const ec_doc *d) {
    return ec__saved_reachable(d) && (d->modified || d->undo->pos != d->undo->saved_pos);
}

ec_saved ec_doc_to_saved(ec_doc *d, ec_sel *sel) {
    if (!ec__saved_reachable(d)) return EC_SAVED_GONE;
    ec_undo *u = d->undo;
    ec_sel here = d->sel;
    bool redo = u->pos < u->saved_pos;
    ec_saved result = EC_SAVED_ALREADY;
    while (u->pos != u->saved_pos) {
        int before = u->pos;
        bool ok = redo ? ec_doc_redo(d, &here) : ec_doc_undo(d, &here);
        if (!ok || u->pos == before) return EC_SAVED_GONE;
        result = redo ? EC_SAVED_REDONE : EC_SAVED_UNDONE;
    }
    if (result != EC_SAVED_ALREADY && sel) *sel = here;
    d->modified = false;
    return result;
}

/* ---------------------------------------------------------------- reading */

char ec_doc_char(const ec_doc *d, size_t pos) {
    if (pos >= d->len) return 0;
    return d->buf[pos < d->gap_pos ? pos : pos + d->gap_len];
}

bool ec_doc_view(const ec_doc *d, size_t a, size_t b, const char **out) {
    if (a > d->len) a = d->len;
    if (b > d->len) b = d->len;
    if (b < a) b = a;
    if (a < d->gap_pos && d->gap_pos < b) return false;   /* the gap is inside the range */
    *out = d->buf + (a >= d->gap_pos ? a + d->gap_len : a);
    return true;
}

size_t ec_doc_copy(const ec_doc *d, size_t a, size_t b, char *dst, size_t cap) {
    if (a > d->len) a = d->len;
    if (b > d->len) b = d->len;
    if (b < a) b = a;
    size_t total = b - a, done = 0;
    if (cap == 0) return total;
    const char *p;
    if (ec_doc_view(d, a, b, &p)) {
        done = total < cap ? total : cap - 1;
        if (done) memcpy(dst, p, done);
    } else {
        size_t first = d->gap_pos - a, second = b - d->gap_pos;
        if (first > cap - 1) first = cap - 1;
        if (first) { memcpy(dst, d->buf + a, first); done = first; }
        if (done == d->gap_pos - a && done < cap - 1) {
            size_t s = second < cap - 1 - done ? second : cap - 1 - done;
            if (s) { memcpy(dst + done, d->buf + d->gap_pos + d->gap_len, s); done += s; }
        }
    }
        dst[done] = 0;
        return total;
}

char *ec_doc_slice(const ec_doc *d, size_t a, size_t b) {
    if (a > d->len) a = d->len;
    if (b > d->len) b = d->len;
    if (b < a) b = a;
    char *p = (char *)malloc(b - a + 1);
    if (!p) return NULL;
    ec_doc_copy(d, a, b, p, b - a + 1);
    return p;
}

/* ------------------------------------------------------------- UTF-8 */

int ec_utf8_len(unsigned char lead) {
    if (lead < 0x80) return 1;
    if ((lead & 0xE0) == 0xC0) return 2;
    if ((lead & 0xF0) == 0xE0) return 3;
    if ((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

size_t ec_utf8_next(const char *s, size_t len, size_t pos) {
    if (pos >= len) return len;
    int n = ec_utf8_len((unsigned char)s[pos]), i = 1;
    while (i < n && pos + (size_t)i < len && (((unsigned char)s[pos + (size_t)i]) & 0xC0) == 0x80) i++;
    return pos + (size_t)i;
}

size_t ec_utf8_prev(const char *s, size_t pos) {
    if (pos == 0) return 0;
    size_t p = pos - 1;
    while (p > 0 && (((unsigned char)s[p]) & 0xC0) == 0x80) p--;
    return p;
}

int ec_utf8_decode(const char *s, size_t len, size_t pos, uint32_t *cp) {
    if (pos >= len) { if (cp) *cp = 0; return 0; }
    size_t end = ec_utf8_next(s, len, pos);
    const unsigned char *p = (const unsigned char *)s + pos;
    uint32_t v;
    switch (end - pos) {
    case 2: v = ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F); break;
    case 3: v = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F); break;
    case 4:
        v = ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
            ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
        break;
    default: v = p[0]; break;
    }
    if (cp) *cp = v;
    return (int)(end - pos);
}

int ec_utf8_encode(char out[4], uint32_t cp) {
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* Columns a character takes on a fixed grid. The wide ranges are those of the
 * Unicode East Asian Width tables (W and F), to the extent that matters for
 * laying text out; a combining mark takes none. */
int ec_char_width(uint32_t cp) {
    static const uint32_t zero[][2] = {
        { 0x0300, 0x036F }, { 0x0483, 0x0489 }, { 0x0591, 0x05BD }, { 0x0610, 0x061A }, { 0x064B, 0x065F },
        { 0x0670, 0x0670 }, { 0x06D6, 0x06DC }, { 0x0900, 0x0903 }, { 0x093A, 0x093A }, { 0x093C, 0x093C },
        { 0x0941, 0x0948 }, { 0x094D, 0x094D }, { 0x0951, 0x0957 }, { 0x0962, 0x0963 }, { 0x0981, 0x0983 },
        { 0x0E31, 0x0E31 }, { 0x0E34, 0x0E3A }, { 0x0E47, 0x0E4E }, { 0x1AB0, 0x1AFF }, { 0x1DC0, 0x1DFF },
        { 0x200B, 0x200F }, { 0x202A, 0x202E }, { 0x2060, 0x2064 }, { 0x20D0, 0x20F0 }, { 0xFE00, 0xFE0F },
        { 0xFE20, 0xFE2F }, { 0xFEFF, 0xFEFF },
    };
    static const uint32_t wide[][2] = {
        { 0x1100, 0x115F }, { 0x231A, 0x231B }, { 0x2329, 0x232A }, { 0x23E9, 0x23EC }, { 0x23F0, 0x23F0 },
        { 0x23F3, 0x23F3 }, { 0x25FD, 0x25FE }, { 0x2614, 0x2615 }, { 0x2648, 0x2653 }, { 0x267F, 0x267F },
        { 0x2693, 0x2693 }, { 0x26A1, 0x26A1 }, { 0x26AA, 0x26AB }, { 0x26BD, 0x26BE }, { 0x26C4, 0x26C5 },
        { 0x26CE, 0x26CE }, { 0x26D4, 0x26D4 }, { 0x26EA, 0x26EA }, { 0x26F2, 0x26F3 }, { 0x26F5, 0x26F5 },
        { 0x26FA, 0x26FA }, { 0x26FD, 0x26FD }, { 0x2705, 0x2705 }, { 0x270A, 0x270B }, { 0x2728, 0x2728 },
        { 0x274C, 0x274C }, { 0x274E, 0x274E }, { 0x2753, 0x2755 }, { 0x2757, 0x2757 }, { 0x2795, 0x2797 },
        { 0x27B0, 0x27B0 }, { 0x27BF, 0x27BF }, { 0x2B1B, 0x2B1C }, { 0x2B50, 0x2B50 }, { 0x2B55, 0x2B55 },
        { 0x2E80, 0x303E }, { 0x3041, 0x33FF }, { 0x3400, 0x4DBF }, { 0x4E00, 0x9FFF }, { 0xA000, 0xA4CF },
        { 0xA960, 0xA97F }, { 0xAC00, 0xD7A3 }, { 0xF900, 0xFAFF }, { 0xFE10, 0xFE19 }, { 0xFE30, 0xFE6F },
        { 0xFF00, 0xFF60 }, { 0xFFE0, 0xFFE6 }, { 0x16FE0, 0x16FE4 }, { 0x17000, 0x187F7 }, { 0x18800, 0x18CD5 },
        { 0x1B000, 0x1B2FB }, { 0x1F004, 0x1F004 }, { 0x1F0CF, 0x1F0CF }, { 0x1F18E, 0x1F18E }, { 0x1F191, 0x1F19A },
        { 0x1F200, 0x1F320 }, { 0x1F32D, 0x1F335 }, { 0x1F337, 0x1F37C }, { 0x1F37E, 0x1F393 }, { 0x1F3A0, 0x1F3CA },
        { 0x1F3CF, 0x1F3D3 }, { 0x1F3E0, 0x1F3F0 }, { 0x1F3F4, 0x1F3F4 }, { 0x1F3F8, 0x1F43E }, { 0x1F440, 0x1F440 },
        { 0x1F442, 0x1F4FC }, { 0x1F4FF, 0x1F53D }, { 0x1F54B, 0x1F54E }, { 0x1F550, 0x1F567 }, { 0x1F57A, 0x1F57A },
        { 0x1F595, 0x1F596 }, { 0x1F5A4, 0x1F5A4 }, { 0x1F5FB, 0x1F64F }, { 0x1F680, 0x1F6C5 }, { 0x1F6CC, 0x1F6CC },
        { 0x1F6D0, 0x1F6D2 }, { 0x1F6D5, 0x1F6D7 }, { 0x1F6EB, 0x1F6EC }, { 0x1F6F4, 0x1F6FC }, { 0x1F7E0, 0x1F7EB },
        { 0x1F90C, 0x1F93A }, { 0x1F93C, 0x1F945 }, { 0x1F947, 0x1F978 }, { 0x1F97A, 0x1F9CB }, { 0x1F9CD, 0x1F9FF },
        { 0x1FA70, 0x1FAF6 }, { 0x20000, 0x2FFFD }, { 0x30000, 0x3FFFD },
    };
    for (size_t i = 0; i < sizeof zero / sizeof zero[0]; i++) if (cp >= zero[i][0] && cp <= zero[i][1]) return 0;
    for (size_t i = 0; i < sizeof wide / sizeof wide[0]; i++) if (cp >= wide[i][0] && cp <= wide[i][1]) return 2;
    return 1;
}

bool ec_utf8_valid(const char *s, size_t len) {
    size_t i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        int n;
        uint32_t v;
        if (c < 0x80) { i++; continue; }
        if ((c & 0xE0) == 0xC0) { n = 2; v = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { n = 3; v = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { n = 4; v = c & 0x07; }
        else return false;
        if (i + (size_t)n > len) return false;
        for (int k = 1; k < n; k++) {
            if (((unsigned char)s[i + (size_t)k] & 0xC0) != 0x80) return false;
            v = (v << 6) | ((unsigned char)s[i + (size_t)k] & 0x3F);
        }
        /* overlong forms, surrogates and anything beyond U+10FFFF are not characters */
        if ((n == 2 && v < 0x80) || (n == 3 && v < 0x800) || (n == 4 && v < 0x10000)) return false;
        if (v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return false;
        i += (size_t)n;
    }
    return true;
}

/* One step is one character, and a CR LF pair counts as one. */
size_t ec_doc_next(const ec_doc *d, size_t pos) {
    if (pos >= d->len) return d->len;
    if (ec_doc_char(d, pos) == '\r' && pos + 1 < d->len && ec_doc_char(d, pos + 1) == '\n') return pos + 2;
    int n = ec_utf8_len((unsigned char)ec_doc_char(d, pos)), i = 1;
    while (i < n && pos + (size_t)i < d->len && (((unsigned char)ec_doc_char(d, pos + (size_t)i)) & 0xC0) == 0x80) i++;
    return pos + (size_t)i;
}

size_t ec_doc_prev(const ec_doc *d, size_t pos) {
    if (pos == 0) return 0;
    if (pos > d->len) pos = d->len;
    if (pos >= 2 && ec_doc_char(d, pos - 1) == '\n' && ec_doc_char(d, pos - 2) == '\r') return pos - 2;
    size_t p = pos - 1;
    while (p > 0 && (((unsigned char)ec_doc_char(d, p)) & 0xC0) == 0x80) p--;
    return p;
}

int ec_doc_decode(const ec_doc *d, size_t pos, uint32_t *cp) {
    char tmp[4];
    size_t end = ec_doc_next(d, pos);
    int n = (int)(end - pos);
    for (int i = 0; i < n && i < 4; i++) tmp[i] = ec_doc_char(d, pos + (size_t)i);
    return ec_utf8_decode(tmp, (size_t)n, 0, cp);
}

/* ---------------------------------------------------------------- EOL */

const char *ec_eol_name(ec_eol eol) {
    switch (eol) {
    case EC_EOL_LF: return "UNIX";
    case EC_EOL_CR: return "Mac";
    default: return "PC";
    }
}

size_t ec_eol_len(ec_eol eol) { return eol == EC_EOL_CRLF ? 2 : 1; }

const char *ec_eol_bytes(ec_eol eol) {
    switch (eol) {
    case EC_EOL_LF: return "\n";
    case EC_EOL_CR: return "\r";
    default: return "\r\n";
    }
}

ec_eol ec_eol_at(const char *s, size_t len, size_t pos, int *term_len) {
    if (term_len) *term_len = 0;
    if (pos >= len) return (ec_eol)-1;
    if (s[pos] == '\r') {
        if (pos + 1 < len && s[pos + 1] == '\n') {
            if (term_len) *term_len = 2;
            return EC_EOL_CRLF;
        }
        if (term_len) *term_len = 1;
        return EC_EOL_CR;
    }
    if (s[pos] == '\n') {
        if (term_len) *term_len = 1;
        return EC_EOL_LF;
    }
    return (ec_eol)-1;
}

/* ---------------------------------------------------------------- lines */

size_t ec_doc_line_count(const ec_doc *d) { return d->nlines; }

size_t ec_doc_line_start(const ec_doc *d, size_t line) {
    if (line >= d->nlines) return d->len;
    return d->lines[line];
}

size_t ec_doc_line_end(const ec_doc *d, size_t line) {
    if (line + 1 >= d->nlines) return d->len;
    return d->lines[line + 1];
}

size_t ec_doc_line_of(const ec_doc *d, size_t pos) {
    if (d->nlines == 0) return 0;
    if (pos >= d->len) return d->nlines - 1;
    return ec__upper(d, pos) - 1;   /* the line before the first one that starts after pos */
}

int ec_doc_line_term(const ec_doc *d, size_t line) {
    if (line + 1 >= d->nlines) return 0;   /* the last line has no terminator */
    size_t end = ec_doc_line_end(d, line);
    char c = ec_doc_char(d, end - 1);
    if (c == '\n') return (end - 2 >= d->lines[line] && ec_doc_char(d, end - 2) == '\r') ? 2 : 1;
    if (c == '\r') return 1;
    return 0;
}

ec_eol ec_doc_detect_eol(const ec_doc *d) {
    for (size_t i = 0; i < d->len; i++) {
        char c = ec_doc_char(d, i);
        if (c == '\r') return (i + 1 < d->len && ec_doc_char(d, i + 1) == '\n') ? EC_EOL_CRLF : EC_EOL_CR;
        if (c == '\n') return EC_EOL_LF;
    }
    return (ec_eol)-1;
}

/* ------------------------------------------------------------- markers */
/* A marker is the byte offset of the start of the line it was set on. It
 * follows that line through edits; the API turns offsets into line numbers. */

/* the line a marker's offset is on now */
static size_t ec__marker_line(const ec_doc *d, size_t offset) {
    size_t n = d->nlines;
    if (n == 0) return 0;
    if (offset == 0) return 0;
    if (offset >= d->len) return n - 1;
    return ec__upper(d, offset) - 1;                 /* the line before the first one that starts after the offset */
}

/* the first marker offset at or after `offset` */
static size_t ec__marker_at_offset(const ec_doc *d, size_t offset) {
    size_t lo = 0, hi = d->nmarkers;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (d->markers[mid] < offset) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static bool ec__markers_reserve(ec_doc *d, size_t need) {
    if (need <= d->marker_cap) return true;
    size_t cap = d->marker_cap ? d->marker_cap * 2 : 16;
    while (cap < need) cap *= 2;
    size_t *p = (size_t *)realloc(d->markers, cap * sizeof *p);
    if (!p) return false;
    d->markers = p;
    d->marker_cap = cap;
    return true;
}

bool ec_doc_marker_toggle(ec_doc *d, size_t line) {
    size_t off = ec_doc_line_start(d, line), at = ec__marker_at_offset(d, off);
    if (at < d->nmarkers && d->markers[at] == off) {
        memmove(d->markers + at, d->markers + at + 1, (d->nmarkers - at - 1) * sizeof *d->markers);
        d->nmarkers--;
        return false;
    }
    if (!ec__markers_reserve(d, d->nmarkers + 1)) return false;
    memmove(d->markers + at + 1, d->markers + at, (d->nmarkers - at) * sizeof *d->markers);
    d->markers[at] = off;
    d->nmarkers++;
    return true;
}

void ec_doc_marker_set(ec_doc *d, size_t line, bool on) {
    if (on) { if (!ec_doc_marker_has(d, line)) ec_doc_marker_toggle(d, line); }
    else { if (ec_doc_marker_has(d, line)) ec_doc_marker_toggle(d, line); }
}

void ec_doc_markers_clear(ec_doc *d) { d->nmarkers = 0; }

void ec_doc_markers_invert(ec_doc *d, size_t line_count) {
    size_t *inv = NULL, n = 0;
    if (line_count == 0) { d->nmarkers = 0; return; }
    inv = (size_t *)malloc(line_count * sizeof *inv);
    if (!inv) return;
    for (size_t l = 0; l < line_count; l++) {
        size_t off = ec_doc_line_start(d, l);
        size_t at = ec__marker_at_offset(d, off);
        if (!(at < d->nmarkers && d->markers[at] == off)) inv[n++] = off;
    }
    free(d->markers);
    d->markers = inv;
    d->marker_cap = line_count;
    d->nmarkers = n;
}

bool ec_doc_marker_has(const ec_doc *d, size_t line) {
    size_t off = ec_doc_line_start(d, line);
    size_t at = ec__marker_at_offset(d, off);
    while (at < d->nmarkers && d->markers[at] < ec_doc_line_end(d, line)) {
        if (d->markers[at] >= off) return true;      /* a marker whose line drifted onto this one counts too */
        at++;
    }
    return false;
}

bool ec_doc_marker_next(const ec_doc *d, size_t from, size_t *line) {
    for (size_t k = 0; k < d->nmarkers; k++) {
        size_t l = ec__marker_line(d, d->markers[k]);
        if (l > from) { if (line) *line = l; return true; }
    }
    return false;
}

bool ec_doc_marker_prev(const ec_doc *d, size_t from, size_t *line) {
    for (size_t k = d->nmarkers; k > 0; k--) {
        size_t l = ec__marker_line(d, d->markers[k - 1]);
        if (l < from) { if (line) *line = l; return true; }
    }
    return false;
}

size_t ec_doc_marker_count(const ec_doc *d) { return d->nmarkers; }

size_t ec_doc_markers_get(const ec_doc *d, size_t *out, size_t cap) {
    size_t n = 0;
    for (size_t k = 0; k < d->nmarkers && n < cap; k++) {
        size_t l = ec__marker_line(d, d->markers[k]);
        size_t at = 0;                                /* keep the list of lines sorted and without doubles */
        while (at < n && out[at] < l) at++;
        if (at < n && out[at] == l) continue;
        memmove(out + at + 1, out + at, (n - at) * sizeof *out);
        out[at] = l;
        n++;
    }
    return n;
}

/* ------------------------------------------------------------- folds */

/* the first fold offset at or after `offset` */
static size_t ec__fold_at_offset(const ec_doc *d, size_t offset) {
    size_t lo = 0, hi = d->nfold;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (d->folds[mid] < offset) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static bool ec__folds_reserve(ec_doc *d, size_t need) {
    if (need <= d->fold_cap) return true;
    size_t cap = d->fold_cap ? d->fold_cap * 2 : 16;
    while (cap < need) cap *= 2;
    size_t *p = (size_t *)realloc(d->folds, cap * sizeof *p);
    if (!p) return false;
    d->folds = p;
    d->fold_cap = cap;
    return true;
}

bool ec_doc_fold_set(ec_doc *d, size_t line, bool on) {
    size_t off = ec_doc_line_start(d, line), at = ec__fold_at_offset(d, off);
    if ((at < d->nfold && d->folds[at] == off) == on) return true;
    if (!on) {
        memmove(d->folds + at, d->folds + at + 1, (d->nfold - at - 1) * sizeof *d->folds);
        d->nfold--;
    } else {
        if (!ec__folds_reserve(d, d->nfold + 1)) return false;
        memmove(d->folds + at + 1, d->folds + at, (d->nfold - at) * sizeof *d->folds);
        d->folds[at] = off;
        d->nfold++;
    }
    d->fold_seq++;
    return true;
}

bool ec_doc_fold_toggle(ec_doc *d, size_t line) {
    size_t off = ec_doc_line_start(d, line), at = ec__fold_at_offset(d, off);
    if (at < d->nfold && d->folds[at] == off) { ec_doc_fold_set(d, line, false); return false; }
    return ec_doc_fold_set(d, line, true);
}

void ec_doc_folds_clear(ec_doc *d) {
    if (!d->nfold) return;
    d->nfold = 0;
    d->fold_seq++;
}

bool ec_doc_fold_has(const ec_doc *d, size_t line) {
    size_t at = ec__fold_at_offset(d, ec_doc_line_start(d, line));
    return at < d->nfold && d->folds[at] < ec_doc_line_end(d, line);   /* a fold whose line drifted onto this one counts too */
}

size_t ec_doc_fold_count(const ec_doc *d) { return d->nfold; }

size_t ec_doc_folds_get(const ec_doc *d, size_t *out, size_t cap) {
    size_t n = 0;
    for (size_t k = 0; k < d->nfold && n < cap; k++) {
        size_t l = ec__marker_line(d, d->folds[k]);
        size_t at = 0;                                /* keep the list of lines sorted and without doubles */
        while (at < n && out[at] < l) at++;
        if (at < n && out[at] == l) continue;
        memmove(out + at + 1, out + at, (n - at) * sizeof *out);
        out[at] = l;
        n++;
    }
    return n;
}
