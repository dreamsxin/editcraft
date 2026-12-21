/* ec_suggest: see the header. */
#include "app/app.h"
#include "app/acp.h"
#include "app/suggest.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* as the core takes a word to be (Select Word) */
static bool ec__word_char(unsigned char c) {
    return c >= 0x80 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/* the words are collected in a set: each is kept once */
typedef struct ec_word_set {
    char **slots;
    size_t cap, count;
} ec_word_set;

static size_t ec__hash(const char *s, size_t n) {
    size_t h = (size_t)1469598103934665603ull;
    for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= (size_t)1099511628211ull; }
    return h;
}

static bool ec__set_add(ec_word_set *set, const char *word, size_t n) {
    size_t i;
    if (n >= 255) return true;                        /* longer than the part before the caret can be: not a suggestion */
    if ((set->count + 1) * 2 > set->cap) {            /* half full at most: a larger table, and the words put in again */
        size_t cap = set->cap ? set->cap * 2 : 256;
        char **slots = (char **)calloc(cap, sizeof *slots);
        if (!slots) return false;
        for (i = 0; i < set->cap; i++) {
            char *w = set->slots[i];
            if (!w) continue;
            size_t j = ec__hash(w, strlen(w)) & (cap - 1);
            while (slots[j]) j = (j + 1) & (cap - 1);
            slots[j] = w;
        }
        free(set->slots);
        set->slots = slots;
        set->cap = cap;
    }
    i = ec__hash(word, n) & (set->cap - 1);
    while (set->slots[i]) {
        if (strlen(set->slots[i]) == n && memcmp(set->slots[i], word, n) == 0) return true;   /* there already */
        i = (i + 1) & (set->cap - 1);
    }
    set->slots[i] = (char *)malloc(n + 1);
    if (!set->slots[i]) return false;
    memcpy(set->slots[i], word, n);
    set->slots[i][n] = 0;
    set->count++;
    return true;
}

static bool ec__collect(const char *word, size_t n, void *user) { return ec__set_add((ec_word_set *)user, word, n); }

static void ec__set_free(ec_word_set *set) {
    for (size_t i = 0; i < set->cap; i++) free(set->slots[i]);
    free(set->slots);
    set->slots = NULL;
    set->cap = set->count = 0;
}

/* the order of the alphabet, not of case; equal without case: as written */
static int ec__compare(const void *left, const void *right) {
    const char *a = *(const char *const *)left, *b = *(const char *const *)right;
    for (; *a && *b; a++, b++) {
        unsigned char x = (unsigned char)tolower((unsigned char)*a), y = (unsigned char)tolower((unsigned char)*b);
        if (x != y) return x < y ? -1 : 1;
    }
    if (*a == *b) return 0;
    return *a ? 1 : -1;
}

/* does `word` begin with the part before the caret, whatever the case? */
static bool ec__begins(const char *word, const char *prefix, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (!word[i] || tolower((unsigned char)word[i]) != tolower((unsigned char)prefix[i])) return false;
    return true;
}

/* Ordinary suggestions omit the word itself. A matching clip title, however,
 * still has a body to insert, so put complete title matches first. */
static void ec__filter(ec_suggest *s) {
    size_t n = strlen(s->prefix);
    s->shown_count = 0;
    for (int pass = s->bodies ? 0 : 2; pass < 4; pass++)
        for (int i = 0; i < s->count; i++) {
            const char *w = s->words[i];
            if (!ec__begins(w, s->prefix, n)) continue;
            bool same_case = memcmp(w, s->prefix, n) == 0;
            if (!s->bodies && !w[n] && same_case) continue;
            int rank = (s->bodies && !w[n] ? 0 : 2) + (same_case ? 0 : 1);
            if (rank == pass) s->shown[s->shown_count++] = i;
        }
    s->selected = 0;
    s->hover_armed = false;                           /* what was typed chose the first row: the pointer chooses again when it moves */
}

void ec_suggest_close(ec_app *a) {
    ec_suggest *s = &a->suggest;
    for (int i = 0; i < s->count; i++) {
        free(s->words[i]);
        if (s->bodies) free(s->bodies[i]);
    }
    free(s->bodies);
    s->bodies = NULL;
    free(s->words);
    free(s->shown);
    s->words = NULL;
    s->shown = NULL;
    s->count = s->shown_count = s->selected = 0;
    s->open = s->take = s->placed = s->held = false;
    s->mouse_seen = s->hover_armed = false;
}

void ec_suggest_free(ec_app *a) { ec_suggest_close(a); }

/* every word of the document shown, or of every open file */
static bool ec__collect_source(ec_app *a, ec_word_set *set) {
    int from = a->suggest.source ? 0 : a->active, to = a->suggest.source ? a->count : a->active + 1;
    for (int i = from; i < to; i++) {
        char *text = ec_doc_slice(&a->docs[i].doc, 0, a->docs[i].doc.len);
        if (!text) return false;
        ec_search_each_word(text, strlen(text), ec__collect, set);
        free(text);
    }
    return true;
}

void ec_suggest_command(ec_app *a, int source) {
    ec_suggest *s = &a->suggest;
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    ec_word_set set = { 0 };
    size_t word_a, word_b, caret, n, k;
    char *part;
    if (!d) return;
    if (d->doc.read_only) { ec_app_statusf(a, "The document can only be read."); return; }
    ec_suggest_close(a);
    caret = d->view.caret;
    ec_view_select(&d->view, caret, caret);          /* what was selected is let go: a suggestion is about the word before the caret, and typing one must not replace a selection */
    s->start = caret;                                 /* nothing before the caret: every word is offered, and goes in there */
    if (ec_view_word_at(&d->view, caret, &word_a, &word_b) && word_a <= caret) s->start = word_a;
    n = caret - s->start;
    if (n >= sizeof s->prefix) { ec_app_statusf(a, "The word before the caret is too long to be completed."); return; }
    part = ec_doc_slice(&d->doc, s->start, caret);
    if (!part) { ec_app_statusf(a, "Out of memory."); return; }
    memcpy(s->prefix, part, n);
    s->prefix[n] = 0;
    free(part);
    s->source = source;
    bool tags_only = source == EC_SUGGEST_TAGS;
    if (!tags_only && !ec__collect_source(a, &set)) { ec__set_free(&set); ec_app_statusf(a, "Out of memory."); return; }
    if ((tags_only || (a->tags.config && a->tags.config->include)) && !ec_tags_words(a, ec__collect, &set, !tags_only)) {
        ec__set_free(&set);
        return;
    }
    s->words = (char **)malloc((set.count ? set.count : 1) * sizeof *s->words);
    s->shown = (int *)malloc((set.count ? set.count : 1) * sizeof *s->shown);
    if (!s->words || !s->shown) {
        free(s->words);
        free(s->shown);
        s->words = NULL;
        s->shown = NULL;
        ec__set_free(&set);
        ec_app_statusf(a, "Out of memory.");
        return;
    }
    for (k = 0, n = 0; n < set.cap; n++)              /* the table hands its words to the list */
        if (set.slots[n]) s->words[k++] = set.slots[n];
    free(set.slots);
    s->count = (int)k;
    qsort(s->words, k, sizeof *s->words, ec__compare);
    s->serial = d->serial;
    ec__filter(s);
    if (!s->shown_count) {
        if (tags_only) ec_app_statusf(a, "No matching symbol in the current tag category.");
        else if (s->prefix[0]) ec_app_statusf(a, "No word in %s begins with \"%s\".", s->source ? "the open files" : "the document", s->prefix);
        else ec_app_statusf(a, "%s has no word to suggest.", s->source ? "The open files" : "The document");
        ec_suggest_close(a);
        return;
    }
    s->open = true;
    a->editor_focus_request = true;                   /* chosen from a menu: the editor takes the keyboard back, for the list is its own */
    if (s->prefix[0])
        ec_app_statusf(a, "%d word%s with \"%s\".  Up and Down choose one, Enter or Tab takes it, Esc closes the list.",
                       s->shown_count, s->shown_count == 1 ? " begins" : "s begin", s->prefix);
    else
        ec_app_statusf(a, "%d word%s.  Up and Down choose one, Enter or Tab puts it in, Esc closes the list.", s->shown_count, s->shown_count == 1 ? "" : "s");
}

/* A title can contain spaces. If the user already typed "Markdown li",
 * match the whole phrase, not just the last word. A blank prefix offers all
 * titles. Never take a suffix of a longer word for a match. */
static bool ec__clip_prefix(ec_suggest *s, const ec_view *v, const ec_clip_library *library) {
    size_t caret = v->caret, start = ec_doc_line_start(v->doc, ec_view_caret_line(v));
    char part[sizeof s->prefix];
    if (caret - start >= sizeof part) start = caret - (sizeof part - 1);
    ec_doc_copy(v->doc, start, caret, part, sizeof part);
    size_t word = caret;
    while (word > start && ec__word_char((unsigned char)part[word - start - 1])) word--;
    if (word == start && word && ec__word_char((unsigned char)ec_doc_char(v->doc, word - 1))) return false;
    s->start = word;
    for (size_t pos = start; pos < word; pos++) {
        if (pos && ec__word_char((unsigned char)part[pos - start]) &&
            ec__word_char((unsigned char)ec_doc_char(v->doc, pos - 1))) continue;
        for (size_t i = 0; i < library->count; i++) {
            if (ec__begins(library->entries[i].name, part + (pos - start), caret - pos)) {
                s->start = pos;
                break;
            }
        }
        if (s->start == pos) break;
    }
    memcpy(s->prefix, part + (s->start - start), caret - s->start + 1);
    return true;
}

bool ec_suggest_clips(ec_app *a, const ec_clip_library *library) {
    ec_suggest *s = &a->suggest;
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    ec_suggest_close(a);
    if (!d || !library || !library->count) {
        ec_app_statusf(a, "The current Cliptext library has no clips to suggest.");
        return false;
    }
    if (!ec__clip_prefix(s, &d->view, library)) {
        ec_app_statusf(a, "The word before the caret is too long to be completed.");
        return false;
    }
    /* Keep a snapshot: a change of library must not invalidate an open list. */
    s->words = calloc(library->count, sizeof *s->words);
    s->bodies = calloc(library->count, sizeof *s->bodies);
    s->shown = calloc(library->count, sizeof *s->shown);
    if (!s->words || !s->bodies || !s->shown) goto oom;
    for (size_t i = 0; i < library->count; i++) {
        s->words[i] = strdup(library->entries[i].name);
        s->bodies[i] = strdup(library->entries[i].body);
        s->count++;
        if (!s->words[i] || !s->bodies[i]) goto oom;
    }
    s->source = 2;
    s->serial = d->serial;
    ec__filter(s);
    if (!s->shown_count) {
        ec_app_statusf(a, "No clip title begins with \"%s\".", s->prefix);
        ec_suggest_close(a);
        return false;
    }
    s->open = true;
    a->editor_focus_request = true;
    ec_app_statusf(a, "%d clip%s.  Up and Down choose one, Enter or Tab inserts it, Esc closes the list.",
                   s->shown_count, s->shown_count == 1 ? "" : "s");
    return true;

oom:
    ec_suggest_close(a);
    ec_app_statusf(a, "Out of memory.");
    return false;
}

/* the word chosen replaces the part of the word before the caret */
static void ec__take(ec_app *a) {
    ec_suggest *s = &a->suggest;
    ec_document *d = a->active >= 0 && a->active < a->count && a->docs[a->active].serial == s->serial ? &a->docs[a->active] : NULL;
    const char *word = d && s->selected >= 0 && s->selected < s->shown_count ? s->words[s->shown[s->selected]] : NULL;
    if (!word) { ec_suggest_close(a); return; }
    if (s->bodies) {
        char part[sizeof s->prefix];
        size_t n = ec_doc_copy(&d->doc, s->start, d->view.caret, part, sizeof part);
        if (n < sizeof part && ec__begins(word, part, n) &&
            ec_acp_apply(a, d, s->start, s->bodies[s->shown[s->selected]]))
            ec_app_statusf(a, "Inserted clip \"%s\".", word);
        else ec_app_statusf(a, "Could not insert the selected clip.");
    } else {
        ec_view_select(&d->view, s->start, d->view.caret);   /* the part of the word before the caret: nothing is selected when there is none */
        ec_view_type(&d->view, word, strlen(word));
        ec_view_ensure_visible(&d->view);
        ec_app_statusf(a, "\"%s\" put in for \"%s\".", word, s->prefix);
    }
    ec_suggest_close(a);
    a->editor_focus_request = true;
}

bool ec_suggest_key(ec_app *a, int key) {
    ec_suggest *s = &a->suggest;
    if (!s->open) return false;
    if (key == CUI_KEY_DOWN) { s->selected = (s->selected + 1) % s->shown_count; s->hover_armed = false; }
    else if (key == CUI_KEY_UP) { s->selected = (s->selected + s->shown_count - 1) % s->shown_count; s->hover_armed = false; }
    else if (key == CUI_KEY_ENTER || key == CUI_KEY_TAB) ec__take(a);
    else if (key == CUI_KEY_ESCAPE) ec_suggest_close(a);
    else return false;
    return true;
}

void ec_suggest_frame(ec_app *a) {
    ec_suggest *s = &a->suggest;
    ec_document *d;
    size_t caret, n;
    char *part;
    if (!s->open) return;
    if (s->take) {                                   /* a row was clicked while the frame before was drawn: taken now, before anything is built */
        s->take = false;
        ec__take(a);
        return;
    }
    d = a->active >= 0 && a->active < a->count && a->docs[a->active].serial == s->serial ? &a->docs[a->active] : NULL;
    /* something else has the keyboard now (not while the pointer is held on the list: what was clicked is taken first) */
    if (!d || (!a->editor_focused && !a->editor_focus_request && !s->held)) { ec_suggest_close(a); return; }
    caret = d->view.caret;
    if (caret < s->start || caret - s->start >= sizeof s->prefix) { ec_suggest_close(a); return; }
    for (size_t i = s->start; i < caret; i++) {
        unsigned char c = (unsigned char)ec_doc_char(&d->doc, i);
        /* Spaces and punctuation can still be part of a clip title. */
        if (s->bodies ? c < ' ' : !ec__word_char(c)) { ec_suggest_close(a); return; }
    }
    part = ec_doc_slice(&d->doc, s->start, caret);
    if (!part) { ec_suggest_close(a); return; }
    n = strlen(part);
    if (n != strlen(s->prefix) || memcmp(part, s->prefix, n) != 0) {
        memcpy(s->prefix, part, n);
        s->prefix[n] = 0;
        ec__filter(s);
        if (!s->shown_count) {
            free(part);
            ec_app_statusf(a, s->bodies ? "No clip title begins with \"%s\"." : "No word begins with \"%s\".", s->prefix);
            ec_suggest_close(a);
            return;
        }
    }
    free(part);
}

/* what the list shows, kept until the frame is drawn */
typedef struct ec_suggest_paint {
    ec_app *a;
    const char **words;         /* of the rows that show */
    int rows, chosen;           /* `chosen`: which of them has the background; -1 for none */
    float row_h;
} ec_suggest_paint;

/* The list: the words in the editor's font, and a background behind the chosen
 * row alone (a pointer on another row shows nothing there: that row is chosen
 * when the pointer moves onto it, ec_suggest_panel). */
static void ec__paint_suggest(cui_ctx *ui, cui_rect rect, void *user) {
    ec_suggest_paint *p = (ec_suggest_paint *)user;
    float y = rect.y;
    for (int i = 0; i < p->rows; i++) {
        if (i == p->chosen) cui_draw_rect(ui, (cui_rect){ rect.x, y, rect.w, p->row_h }, CUI_CORNERS(6), CUI_COLOR_HOVER);
        cui_draw_text(ui, p->a->editor_font, p->a->font_size, (cui_vec2){ rect.x + 11, y + (p->row_h - p->a->font_size) * 0.5f },
                      CUI_COLOR_FOREGROUND, p->words[i], -1);
        y += p->row_h + (float)EC_SUGGEST_GAP;
    }
}

void ec_suggest_panel(cui_ctx *ui, ec_app *a) {
    ec_suggest *s = &a->suggest;
    cui_vec2 viewport, mouse;
    cui_rect anchor;
    ec_suggest_paint paint;
    cui_canvas_result res;
    const char **words;
    float row_h = cui_measure_text(ui, a->editor_font, a->font_size, "M", 1).height + 8, width = 96, height, x, y;
    int rows, first, last;
    if (!s->open || s->shown_count <= 0) return;
    viewport = cui_viewport_size(ui);
    rows = s->shown_count < EC_SUGGEST_VISIBLE ? s->shown_count : EC_SUGGEST_VISIBLE;
    first = s->selected - 3;                          /* the chosen row is not at the edge of the list */
    if (first < 0) first = 0;
    if (first > s->shown_count - rows) first = s->shown_count - rows;
    last = first + rows;
    for (int i = first; i < last; i++) {              /* as wide as the widest word that shows */
        float w = cui_measure_text(ui, a->editor_font, a->font_size, s->words[s->shown[i]], -1).width + 28;
        if (w > width) width = w;
    }
    if (width > viewport.x - 16) width = viewport.x - 16;
    height = (float)rows * (row_h + (float)EC_SUGGEST_GAP) - (float)EC_SUGGEST_GAP + 10;   /* the rows, the padding and the border of the panel */
    if (!s->placed) {                                 /* where the list shows is fixed when it first shows: the caret's row goes on moving as the part grows */
        if (!a->inspect.has_ime_anchor) return;       /* not drawn until the editor, which has the keyboard, says where the caret is */
        anchor = a->inspect.ime_anchor;
        x = anchor.x;
        if (x + width > viewport.x - 8) x = viewport.x - 8 - width;
        if (x < 8) x = 8;
        y = anchor.y + anchor.h + 2;                  /* under the caret's row; above it when the list would leave the window */
        if (y + height > viewport.y - 8) y = anchor.y - height - 2;
        if (y < 8) y = 8;
        s->x = x;
        s->y = y;
        s->placed = true;
    }
    x = s->x;
    y = s->y;
    mouse = cui_mouse_pos(ui);
    if (!s->mouse_seen) { s->mouse_seen = true; s->mouse_x = mouse.x; s->mouse_y = mouse.y; }   /* where the pointer was when the list came: that chooses nothing */
    if (mouse.x != s->mouse_x || mouse.y != s->mouse_y) { s->hover_armed = true; s->mouse_x = mouse.x; s->mouse_y = mouse.y; }
    if (cui_mouse_down(ui, CUI_MOUSE_LEFT) && !(mouse.x >= x && mouse.x < x + width && mouse.y >= y && mouse.y < y + height))
        ec_suggest_close(a);                          /* a press anywhere else leaves the list */
    if (!s->open) return;
    words = (const char **)cui_frame_alloc(ui, (size_t)rows * sizeof *words);
    if (!words) return;
    for (int i = 0; i < rows; i++) words[i] = cui_frame_strdup(ui, s->words[s->shown[first + i]]);
    memset(&res, 0, sizeof res);
    memset(&paint, 0, sizeof paint);
    paint.a = a;
    paint.words = words;
    paint.rows = rows;
    paint.chosen = s->selected - first;
    paint.row_h = row_h;
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .pad_left = x, .pad_top = y) {
        cui_column(ui, .width = CUI_PX(width), .height = CUI_PX(height), .border = 1, .bg = CUI_COLOR_SURFACE_RAISED,
                       .elevation = CUI_ELEVATION_FLOATING, .clip = true, .pad = 4) {
            res = cui_canvas(ui, "suggestions", CUI_FILL, CUI_FILL, ec__paint_suggest, &paint, sizeof paint);
        }
    }
    s->held = res.pressed || (s->held && cui_mouse_down(ui, CUI_MOUSE_LEFT));
    if (res.rect.h <= 0) return;
    {
        float h = (res.rect.h - (float)(rows - 1) * EC_SUGGEST_GAP) / (float)rows;   /* the rows as they were laid out */
        int row = -1;
        if (res.mouse.x >= 0 && res.mouse.x < res.rect.w && res.mouse.y >= 0 && res.mouse.y < res.rect.h) {
            row = (int)((res.mouse.y + (float)EC_SUGGEST_GAP * 0.5f) / (h + (float)EC_SUGGEST_GAP));
            if (row < 0 || row >= rows) row = -1;
        }
        if (row >= 0 && (s->hover_armed || res.clicked)) s->selected = first + row;   /* the pointer chooses a row as the keys do */
        if (row >= 0 && res.clicked) s->take = true;    /* put in when the next frame begins, not while this one is drawn */
    }
}
