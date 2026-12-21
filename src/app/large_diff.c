/* A streaming line diff. Hashes only steer alignment: the only way to leave
 * a pair out of a hunk is to verify both entire lines, including EOL policy. */
#include "app/large_diff.h"

#include <stdlib.h>
#include <string.h>

enum { LOOKAHEAD = 16, WINDOW = LOOKAHEAD + 1, STEP_BYTES = 256 * 1024, STEP_WORK = 4096 };

typedef struct large_line {
    size_t start, length;
    uint32_t hash;
    int term;
} large_line;

typedef struct large_side {
    large_line window[WINDOW];
    int row, ready; /* absolute rows: [row,ready) is fully scanned */
    size_t partial; /* bytes hashed in row ready */
} large_side;

struct ec_large_state {
    large_side side[2];
    size_t checked; /* bytes verified in the current pair */
    bool ignore_eol;
};

void ec_large_free(ec_large_diff *job) {
    if (!job) return;
    free(job->state);
    ec_diff_free(&job->data);
    *job = (ec_large_diff){0};
}

static void fail(ec_large_diff *job, const char *error) {
    ec_large_free(job);
    job->done = true;
    job->error = error;
}

void ec_large_start(ec_large_diff *job, const ec_doc *left, const ec_doc *right, bool ignore_eol) {
    const ec_doc *docs[] = {left, right};
    ec_diff_data *data = &job->data;
    for (int i = 0; i < 2; i++) {
        const ec_doc *doc = docs[i];
        if (!doc) { fail(job, "Two documents are required."); return; }
        if (doc->len > EC_LARGE_BYTES) { fail(job, "A document exceeds 16 MiB."); return; }
        size_t n = ec_doc_line_count(doc);
        if (!n && doc->len) { fail(job, "The document has no line index."); return; }
        if (n && ec_doc_line_start(doc, n - 1) == doc->len) n--; /* also empty text */
        if (n > EC_LARGE_LINES) { fail(job, "A document exceeds 250,000 lines."); return; }
        data->lines[i] = (int)n;
    }
    int a = data->lines[0], b = data->lines[1];
    data->stats.old_lines = a;
    data->stats.new_lines = b;
    /* Every two hunks have at least one verified pair between them. Reserve
     * once so a late step never has to copy an increasingly large array. */
    size_t cap = (size_t)(a < b ? a : b) + 1;
    data->hunks = malloc(cap * sizeof *data->hunks);
    job->state = calloc(1, sizeof *job->state);
    if (!data->hunks || !job->state) { fail(job, "Not enough memory to compare the texts."); return; }
    job->state->ignore_eol = ignore_eol;
}

/* Keep reads contiguous even if either gap is in the middle of a line. */
static size_t contiguous(const ec_doc *doc, size_t pos, size_t n) {
    return pos < doc->gap_pos && doc->gap_pos - pos < n ? doc->gap_pos - pos : n;
}

/* Scan even rows that can never match (including the tail of a longer
 * document): NUL anywhere invalidates the whole result. */
static bool scan_line(ec_large_diff *job, large_side *side, const ec_doc *doc, size_t *budget) {
    size_t row = (size_t)side->ready;
    large_line *line = &side->window[row % WINDOW];
    if (!side->partial) {
        size_t end = ec_doc_line_end(doc, row);
        int term = ec_doc_line_term(doc, row);
        if (term == 1 && ec_doc_char(doc, end - 1) == '\r') job->data.bare_cr = true;
        line->start = ec_doc_line_start(doc, row);
        line->length = end - line->start - (size_t)term;
        line->term = job->state->ignore_eol ? 0 : term; /* standalone CR == LF */
        line->hash = 2166136261u;
    }
    size_t pos = line->start + side->partial;
    size_t n = line->length - side->partial;
    if (n > *budget) n = *budget;
    n = contiguous(doc, pos, n);
    if (n) {
        const char *p;
        if (!ec_doc_view(doc, pos, pos + n, &p)) return false;
        uint32_t h = line->hash;
        for (size_t i = 0; i < n; i++) {
            if (!p[i]) return false;
            h = (h ^ (unsigned char)p[i]) * 16777619u;
        }
        line->hash = h;
        side->partial += n;
        *budget -= n;
    }
    if (side->partial == line->length) {
        side->ready++;
        side->partial = 0;
    }
    return true;
}

static const large_line *at(const large_side *side, int offset) {
    return &side->window[(side->row + offset) % WINDOW];
}

static bool candidate(const large_line *a, const large_line *b) {
    return a->length == b->length && a->term == b->term && a->hash == b->hash;
}

static void change(ec_large_diff *job, int removed, int added) {
    ec_diff_data *data = &job->data;
    large_side *a = &job->state->side[0], *b = &job->state->side[1];
    cui_diff_hunk *h = data->count ? &data->hunks[data->count - 1] : NULL;
    if (!h || h->old_start + h->old_count != a->row || h->new_start + h->new_count != b->row) {
        h = &data->hunks[data->count++];
        *h = (cui_diff_hunk){a->row, 0, b->row, 0};
    }
    h->old_count += removed;
    h->new_count += added;
    data->stats.hunks = data->count;
    data->stats.removed += removed;
    data->stats.added += added;
    data->stats.approximate = true;
    a->row += removed;
    b->row += added;
}

/* A short insertion/deletion can restore alignment. Don't skip over a
 * nearer diagonal match. The chosen anchor is verified on the next pass. */
static void resync(ec_large_diff *job) {
    const large_side *a = &job->state->side[0], *b = &job->state->side[1];
    for (int i = 1; i <= LOOKAHEAD; i++) {
        bool old = a->row + i < a->ready, next = b->row + i < b->ready;
        if (!old && !next) break;
        if (old && candidate(at(a, i), at(b, 0))) { change(job, i, 0); return; }
        if (next && candidate(at(a, 0), at(b, i))) { change(job, 0, i); return; }
        if (old && next && candidate(at(a, i), at(b, i))) break;
    }
    change(job, 1, 1);
}

static void compare_pair(ec_large_diff *job, const ec_doc *left, const ec_doc *right, size_t *budget) {
    struct ec_large_state *s = job->state;
    large_side *a = &s->side[0], *b = &s->side[1];
    const large_line *x = at(a, 0), *y = at(b, 0);
    if (!candidate(x, y)) { resync(job); return; }
    if (s->checked < x->length) {
        size_t p = x->start + s->checked, q = y->start + s->checked;
        size_t n = x->length - s->checked;
        if (n > *budget / 2) n = *budget / 2;
        n = contiguous(left, p, contiguous(right, q, n));
        const char *u, *v;
        if (!ec_doc_view(left, p, p + n, &u) || !ec_doc_view(right, q, q + n, &v)) {
            fail(job, "Could not read the comparison texts.");
            return;
        }
        *budget -= n * 2;
        if (memcmp(u, v, n)) { /* hash collision */
            s->checked = 0;
            change(job, 1, 1);
            return;
        }
        s->checked += n;
        if (s->checked < x->length) return;
    }
    s->checked = 0;
    a->row++;
    b->row++;
}

void ec_large_step(ec_large_diff *job, const ec_doc *left, const ec_doc *right) {
    struct ec_large_state *s = job->state;
    if (!s || job->done) return;
    const ec_doc *docs[] = {left, right};
    size_t budget = STEP_BYTES;
    for (int work = 0; work < STEP_WORK && budget >= 2; work++) {
        int i;
        for (i = 0; i < 2; i++) {
            large_side *side = &s->side[i];
            if (side->ready < job->data.lines[i] && side->ready - side->row < WINDOW) {
                if (!scan_line(job, side, docs[i], &budget)) { fail(job, "Cannot compare text containing NUL."); return; }
                break;
            }
        }
        if (i < 2) continue;
        int a = s->side[0].ready - s->side[0].row, b = s->side[1].ready - s->side[1].row;
        if (!a && !b) {
            job->done = true;
            job->progress = 1.0f;
            return;
        }
        if (!a || !b) change(job, a, b);
        else compare_pair(job, left, right, &budget);
        if (job->error) return;
    }
    /* First pass: bytes scanned. Second pass: bytes accounted for by a
     * change or verified equal, including partially compared long lines. */
    size_t done = 2 * s->checked;
    for (int i = 0; i < 2; i++) {
        const large_side *side = &s->side[i];
        done += ec_doc_line_start(docs[i], (size_t)side->ready) + side->partial;
        done += ec_doc_line_start(docs[i], (size_t)side->row);
    }
    job->progress = (float)done / (float)(2 * (left->len + right->len));
    if (job->progress >= 1.0f) job->progress = 0.99999994f;
}
