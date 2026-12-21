/* ec_editor: the editor widget. It draws one document's view on a canvas and
 * gives the pointer and the wheel to the view; the keys and the typed text
 * arrive through the app's input hook (ec_editor_key, ec_view_type).
 *
 * Everything is laid out on a fixed grid: a cell is one character wide, a
 * tab is as wide as the cells up to the next tab stop, and a wide character
 * of an East Asian script takes two cells. Text is drawn cell by cell for
 * those, and a run at a time for the rest, so the caret always lands where
 * the text is. */
#include "app/app.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    cui_id wheel;               /* the wheel region: the text area takes the wheel */
    bool dragging;              /* the pointer is down: it selects as it moves */
    bool column_drag, selection_press, selection_left_editor;
    float hover_x, hover_y;
    float press_x, press_y;     /* where the pointer went down, in the canvas */
    size_t select_line, select_row; /* grid hit for a deferred click on a selection */
    int select_cell;
    float last_x, last_y;       /* where it was last frame */
    double click_time;
    int clicks;                 /* 1, 2 (a word) or 3 (a line) */
    size_t seen_caret, seen_anchor;
    int seen_column;
    /* the geometry of the frame being built, in window points */
    int gutter, ruler_h, line_h;
    float fold;                 /* the strip at the left of the gutter, where the fold boxes are while View > Use Code Folding is on */
    float char_w, size;
    int font;                   /* the interface library's font the text, the ruler and the line numbers are drawn in */
    cui_rect text;              /* where the text starts: after the gutter, under the ruler */
    int max_scroll;
    float wheel_lines;          /* fractions of a line a trackpad sends */
    bool ws_tab, ws_space, ws_break;   /* View > White Spaces: the marks to draw */
    /* Edit > Others > Allow Drag & Drop: the pointer went down on the
     * selection, which stays until it has shown whether this is a click or a
     * drag (a column selection only drags to the Cliptext window) */
    bool text_drag;              /* it is a drag: the selection follows the pointer */
    bool drag_text;              /* Allow Drag & Drop is on and it is a stream selection: moving the pointer drags it */
    float drag_x, drag_y;        /* where it went down, in the canvas */
    size_t drop_line, drop_row;  /* where it would be dropped */
    int drop_cell;
    bool drop_inside;            /* ... in the text area */
    uint64_t drop_seq;           /* the document's revision when it went down */
    cui_id wheel_other;          /* the wheel over the other pane of a split window */
} ec_editor_state;

static ec_editor_state st;

enum { EC_SPLIT_BAR = 6, EC_SPLIT_LEAST = 48 };   /* the bar between the panes of a split window; the least height of a pane */
#define EC_SPLIT_EDGE 0.04f                       /* Split: the bar set this near to an edge leaves one pane, not two */

/* The panes of a split window, from the canvas: the upper one, the bar, the
 * lower one. `at` is where the bar is, from the top of the canvas (0 to 1). */
static void ec_split_rects(cui_rect r, float at, cui_rect *upper, cui_rect *bar, cui_rect *lower) {
    float least = (float)EC_SPLIT_LEAST, top = floorf((r.h - (float)EC_SPLIT_BAR) * at);
    if (r.h < 2 * least + (float)EC_SPLIT_BAR) least = fmaxf(0, (r.h - (float)EC_SPLIT_BAR) * 0.5f);
    if (top < least) top = least;
    if (top > r.h - (float)EC_SPLIT_BAR - least) top = r.h - (float)EC_SPLIT_BAR - least;
    *upper = (cui_rect){ r.x, r.y, r.w, top };
    *bar = (cui_rect){ r.x, r.y + top, r.w, (float)EC_SPLIT_BAR };
    *lower = (cui_rect){ r.x, r.y + top + (float)EC_SPLIT_BAR, r.w, r.h - top - (float)EC_SPLIT_BAR };
}

/* the bar while it is placed: it may go right to an edge */
static cui_rect ec_split_bar_being_placed(cui_rect canvas, float at) {
    return (cui_rect){ canvas.x, canvas.y + (canvas.h - (float)EC_SPLIT_BAR) * at, canvas.w, (float)EC_SPLIT_BAR };
}

static void ec_panes_sync(ec_document *doc);
static void ec_panes_switch(ec_document *doc);
static void ec_split_finish(ec_app *a, ec_document *doc);

static int ec_digits(size_t n) {
    int d = 1;
    while (n >= 10) { n /= 10; d++; }
    return d;
}

/* Place the caret on the editor grid, including any virtual space. With word
 * wrap a screen row is a row of a line: the column the pointer is over is
 * counted from where that row begins. */
static int ec_editor_hit(ec_view *v, float x, float y, size_t *line, size_t *row) {
    long screen = (long)((y - st.text.y) / (float)st.line_h);   /* the row on the screen, counted from the top of the view */
    *line = v->top_line;
    *row = v->top_row;
    double col = ((double)x - st.text.x + v->scroll_x) / st.char_w;
    if (screen > 0) ec_view_rows_move(v, *line, *row, screen, line, row);
    return (int)fmin(fmax(col, 0), INT_MAX - 1);
}

static bool ec_editor_in_text(float x, float y) {
    return x >= st.text.x && x < st.text.x + st.text.w && y >= st.text.y && y < st.text.y + st.text.h;
}

static bool ec_editor_stream_cells(const ec_view *v, size_t a, size_t b, size_t start, size_t end,
                                   bool break_selected, int indent, int *left, int *right) {
    if (!break_selected && (a >= end || b <= start)) return false;
    if (a < start) a = start;
    if (a > end) a = end;
    *left = ec_view_col(v, a) - indent;
    *right = ec_view_col(v, b < end ? b : end) - indent;
    if (break_selected && *right < INT_MAX) (*right)++;
    return *left < *right;
}

static bool ec_editor_selection_hit(ec_view *v, float x, float y, size_t *line, size_t *row, int *cell) {
    ec_column_mode mode = ec_view_column_mode(v);
    if (ec_view_word_count(v) > 1) return false;
    if ((mode != EC_COLUMN_SELECTED && !ec_view_has_sel(v)) || !ec_editor_in_text(x, y)) return false;
    *cell = ec_editor_hit(v, x, y, line, row);
    /* Ordinary clicks below EOF still place the caret on the last row. A drag
     * must start on the drawn selection, even when the document is short. */
    long screen = (long)((y - st.text.y) / (float)st.line_h);
    if (screen != ec_view_rows_between(v, v->top_line, v->top_row, *line, *row)) return false;
    int left, right, indent = ec_view_row_indent(v, *line, *row);
    if (mode == EC_COLUMN_SELECTED) {
        if (!ec_view_column_cells(v, *line, &left, &right)) return false;
        left -= indent;
        right -= indent;
    } else {
        size_t a, b, start, end;
        ec_view_sel(v, &a, &b);
        ec_view_row_range(v, *line, *row, &start, &end);
        bool break_selected = *row + 1 == ec_view_row_count(v, *line) &&
                              ec_doc_line_term(v->doc, *line) && a <= end && b >= ec_doc_line_end(v->doc, *line);
        if (!ec_editor_stream_cells(v, a, b, start, end, break_selected, indent, &left, &right)) return false;
    }
    return *cell >= left && *cell < right;
}

static void ec_editor_move_at(ec_view *v, float x, float y, bool extend, bool column, bool start) {
    size_t line, row;
    int cell = ec_editor_hit(v, x, y, &line, &row);
    int indent = ec_view_row_indent(v, line, row);
    if (!column) ec_view_move_to_row(v, line, row, cell, extend);   /* the row shows no more: the caret stays on it */
    else if (start) ec_view_column_start(v, line, indent + cell);
    else ec_view_column_to(v, line, indent + cell);
}

static int ec_editor_scroll_limit(int column) {
    double right = ((double)column + 2) * st.char_w - st.text.w;
    return (int)fmin(fmax(right, 0), INT_MAX);
}

static float ec_snap(cui_ctx *ui, float x) {       /* on a pixel edge, so text does not shimmer */
    float s = cui_dpi_scale(ui);
    return roundf(x * s) / s;
}

/* ------------------------------------------------------------- drawing ---- */
typedef struct {
    ec_app *a;
    uint64_t serial;           /* the document the frame was built for: a dialog of that frame may close it before the painter runs */
    ec_view *v;
    ec_doc *d;
    bool focused;
    bool has_lx;               /* the document is coloured by a syntax */
    ec_lexer lx;
    ec_lex_cache *lex;         /* what the lexer remembers of the document's lines */
    bool brace;                /* the bracket at the caret and its partner were both found */
    size_t brace_from, brace_to;
    const ec_matcher *hl;      /* what Find is looking for: every match of it gets a colour of its own */
    const ec_matcher *hl_word; /* View > Word Highlighting: the word at the caret, or what is selected */
    bool urls;                 /* View > URL Highlighting, in a document syntax highlighting does not colour */
} ec_paint;

static ec_matcher ec__hl;       /* the painter runs after the frame is built: what it points at must outlive this function */
static ec_matcher ec__hl_word;
static char ec__word[256];      /* the text ec__hl_word looks for */

/* View > Word Highlighting: what is selected (a column selection and one with
 * a line break in it are not a word), else the word at the caret. The matcher
 * looks in ec__word, which outlives the frame. */
static const ec_matcher *ec_word_matcher(ec_view *v) {
    size_t a, b, len;
    if (ec_view_has_sel(v)) {
        if (ec_view_column_mode(v) != EC_COLUMN_NONE) return NULL;
        ec_view_sel(v, &a, &b);
    } else if (!ec_view_word_at(v, v->caret, &a, &b)) return NULL;
    len = b - a;
    if (!len || len > sizeof ec__word - 1) return NULL;
    ec_doc_copy(v->doc, a, b, ec__word, sizeof ec__word);
    if (memchr(ec__word, '\r', len) || memchr(ec__word, '\n', len)) return NULL;
    return ec_matcher_init(&ec__hl_word, ec__word, len, true, false, false) ? &ec__hl_word : NULL;
}

/* every match of the matcher in the text [from, to) of a line (its first
 * `cap` - 1 bytes), as many as the arrays hold: what Find highlights, or the
 * word at the caret */
static size_t ec_line_matches(const ec_matcher *m, const ec_doc *d, size_t from, size_t to, char *buf, size_t cap, size_t *pos, size_t *len, size_t array) {
    size_t n = 0, i = 0, p, k, text = to > from ? to - from : 0;
    if (!m || !m->ok) return 0;
    if (text > cap - 1) text = cap - 1;
    ec_doc_copy(d, from, from + text, buf, cap);
    while (n < array && ec_search_text(m, buf, text, i, &p, &k, NULL, NULL, 0)) {
        pos[n] = p;
        len[n] = k;
        n++;
        i = p + k;
        if (i >= text) break;
    }
    return n;
}

/* The colours of the theme stand in for a syntax colour scheme (one of the
 * program's own comes with milestone 2): keywords blue, the second group
 * red, comments muted, strings green, numbers amber. */
static cui_color ec_kind_color(int kind, const ec_type_options *options, cui_color text) {
    if (kind >= 0 && kind < EC_TYPE_SYNTAX_COLOR_COUNT && options->colors[kind].enabled) {
        uint32_t rgb = options->colors[kind].rgb;
        return (cui_color){ (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255 };
    }
    if (kind < 0) return text;            /* plain text */
    if (kind < EC_SYNTAX_GROUPS) {                        /* the keyword groups */
        switch (kind) {
        case 0: return CUI_COLOR_ACCENT;
        case 1: return CUI_COLOR_DANGER;
        case 2: return CUI_COLOR_WARNING;
        case 3: return CUI_COLOR_SUCCESS;
        case 4: return CUI_COLOR_INFO;
        case 5: return CUI_COLOR_ACCENT_STRONG;
        default: return CUI_COLOR_TEXT_SECONDARY;
        }
    }
    switch ((ec_token_kind)kind) {
    case EC_TOKEN_COMMENT: return CUI_COLOR_TEXT_MUTED;
    case EC_TOKEN_STRING: return CUI_COLOR_SUCCESS;
    case EC_TOKEN_NUMBER: return CUI_COLOR_WARNING;
    case EC_TOKEN_NAMESPACE: case EC_TOKEN_MARKUP: return CUI_COLOR_INFO;
    default: return text;
    }
}

uint32_t ec_editor_kind_rgb(cui_ctx *ui, const ec_app *a, const ec_document *doc, int kind) {
    ec_color_pair text = ec_colors_resolve(&a->prefs.colors, cui_get_theme_mode(ui), EC_COLOR_TEXT,
                                           (ec_color_pair){ CUI_COLOR_FOREGROUND, CUI_COLOR_BACKGROUND });
    cui_color c = cui_color_of(ui, ec_kind_color(kind, ec_file_type_options(doc->file_type), text.foreground));
    return (uint32_t)c.r | ((uint32_t)c.g << 8) | ((uint32_t)c.b << 16);
}

/* the kind of token the byte at `rel` of the line is in; -1: plain. `ti`
 * only moves on with `rel`. */
static int ec_kind_at(const ec_token *tok, size_t ntok, size_t *ti, size_t rel) {
    while (*ti < ntok && tok[*ti].pos + tok[*ti].len <= rel) (*ti)++;
    if (*ti < ntok && tok[*ti].pos <= rel) return (int)tok[*ti].kind;
    return -1;
}

/* View > White Spaces: small marks in place of a space, under a tab, and at
 * the end of a line. They are drawn as shapes, not as characters, so that
 * they do not depend on what the font has. */
static void ec_ws_space(cui_ctx *ui, float x, float y) {
    cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x + st.char_w * 0.5f) - 1, y + st.size * 0.78f, 2, 2 }, CUI_CORNERS(1), CUI_COLOR_TEXT_MUTED);
}

static void ec_ws_tab(cui_ctx *ui, float x, float y, float w) {   /* a line as far as the tab stop, with its end marked */
    float mid = y + st.size * 0.55f, x2 = x + w - 3;
    if (x2 > x + 2) cui_draw_rect(ui, (cui_rect){ x + 2, mid, x2 - x - 2, 1 }, CUI_CORNERS(0), CUI_COLOR_TEXT_MUTED);
    ec_ws_space(ui, x2 - st.char_w * 0.5f, y);
}

static void ec_ws_break(cui_ctx *ui, float x, float y) {          /* the line ends here: a short line turning down */
    float ym = y + st.size * 0.72f;
    cui_draw_rect(ui, (cui_rect){ x + 1, ym, 7, 1 }, CUI_CORNERS(0), CUI_COLOR_TEXT_MUTED);
    cui_draw_rect(ui, (cui_rect){ x + 1, ym - 4, 1, 5 }, CUI_CORNERS(0), CUI_COLOR_TEXT_MUTED);
}

typedef struct ec_line_colors {
    const ec_type_options *type;
    cui_color text, active, marked, selected, embedded, url;
    size_t a, b;
    float left, right;                              /* for a rectangle, relative to the window */
    const size_t *urls;       /* View > URL Highlighting: where the URLs of the line begin and how long they are, from its start */
    const size_t *url_len;
    size_t nurl;
    const ec_word_selection *words;
    size_t first_word;
} ec_line_colors;

/* First range intersecting this display row (or a caret on it). */
static size_t ec_first_word(const ec_word_selection *words, size_t start) {
    size_t lo = 0, hi = words->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (words->start[mid] + words->len < start) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static bool ec_char_selected(const ec_line_colors *colors, size_t pos, float x, size_t *index) {
    const ec_word_selection *w = colors->words;
    if (w) {
        while (*index < w->count && w->start[*index] + w->len <= pos) (*index)++;
        return *index < w->count && w->start[*index] <= pos;
    }
    return (pos >= colors->a && pos < colors->b) || (x >= colors->left && x < colors->right);
}

/* is the byte at `rel` of the line in one of its URLs? `k` is the one it can
 * be in: it moves on as `rel` does */
static bool ec_in_url(const ec_line_colors *colors, size_t *k, size_t rel) {
    while (*k < colors->nurl && colors->urls[*k] + colors->url_len[*k] <= rel) (*k)++;
    return *k < colors->nurl && rel >= colors->urls[*k];
}

/* Only the exact embedded script delimiters toggle the script state. The
 * host syntax is also allowed to emit markup tokens of its own. */
static bool ec_script_delimiter(const ec_doc *doc, size_t start, const ec_token *token,
                                const char *delimiter) {
    if (token->kind != EC_TOKEN_MARKUP || !delimiter || strlen(delimiter) != token->len) return false;
    for (size_t i = 0; i < token->len; i++) {
        unsigned char a = (unsigned char)ec_doc_char(doc, start + token->pos + i);
        unsigned char b = (unsigned char)delimiter[i];
        if ('A' <= a && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
        if ('A' <= b && b <= 'Z') b = (unsigned char)(b + ('a' - 'A'));
        if (a != b) return false;
    }
    return true;
}

static void ec_script_background(cui_ctx *ui, const ec_view *v, size_t first, size_t last, int indent,
                                 float x, float y, cui_color color) {
    if (last <= first) return;
    float left = fmaxf(st.text.x, x + (float)(ec_view_col(v, first) - indent) * st.char_w);
    float right = fminf(st.text.x + st.text.w, x + (float)(ec_view_col(v, last) - indent) * st.char_w);
    if (right > left) cui_draw_rect(ui, (cui_rect){ left, y, right - left, (float)st.line_h }, CUI_CORNERS(0), color);
}

/* Draw the bytes [from, to) of a line, which begin at the line's column
 * `col`, at x. The tokens are the line's, told from its start. */
static void ec_draw_line(cui_ctx *ui, const ec_paint *p, size_t line, size_t from, size_t to, int col, float x, float y, const ec_token *tok, size_t ntok,
                         const ec_line_colors *colors, bool in_script) {
    const ec_doc *d = p->d;
    size_t start = ec_doc_line_start(d, line);
    int ts = p->v->tab_size > 0 ? p->v->tab_size : 4;
    size_t ti = 0, boundary = 0, uk = 0, wi = colors->first_word;
    bool embedded = p->has_lx && p->lx.syn->html_embedded && colors->embedded.a;
    char run[512];
    for (size_t i = from; i < to;) {
        uint32_t cp = 0;
        size_t len;
        int w, kind;
        bool url;
        if (embedded) {
            while (boundary < ntok && start + tok[boundary].pos + tok[boundary].len <= i) {
                const char *delimiter = in_script ? p->lx.syn->script_end : p->lx.syn->script_begin;
                if (ec_script_delimiter(d, start, &tok[boundary], delimiter)) in_script = !in_script;
                boundary++;
            }
        }
        bool selected = colors->selected.a && ec_char_selected(colors, i, x, &wi);
        cui_color plain = colors->active.a ? colors->active : colors->marked.a ? colors->marked : colors->text;
        if (embedded && in_script) plain = colors->embedded;
        if (ec_doc_char(d, i) == '\t') {
            w = ts - col % ts;
            col += w;
            if (st.ws_tab && x + (float)w * st.char_w > st.text.x && x < st.text.x + st.text.w) ec_ws_tab(ui, x, y, (float)w * st.char_w);
            x += (float)w * st.char_w;
            i++;
            continue;
        }
        if (ec_doc_char(d, i) == '\f') {              /* a page break takes a cell and shows nothing of itself: the row is drawn as a dashed line */
            col++;
            x += st.char_w;
            i++;
            continue;
        }
        len = (size_t)ec_doc_decode(d, i, &cp);
        w = ec_char_width(cp);
        url = ec_in_url(colors, &uk, i - start);
        if (w == 1 && (unsigned char)ec_doc_char(d, i) >= 0x20 && (unsigned char)ec_doc_char(d, i) < 0x7F) {
            /* a run of one-cell characters that are plain to draw, up to where their colour changes */
            size_t n = 0;
            kind = ec_kind_at(tok, ntok, &ti, i - start);
            while (i < to && n < sizeof run && ec_kind_at(tok, ntok, &ti, i - start) == kind) {
                if (n && colors->selected.a && selected != ec_char_selected(colors, i, x + (float)n * st.char_w, &wi)) break;
                if (n && embedded && boundary < ntok && start + tok[boundary].pos + tok[boundary].len <= i) break;
                if (n && url != ec_in_url(colors, &uk, i - start)) break;
                char c = ec_doc_char(d, i);
                if (c == '\t' || c == '\f' || (unsigned char)c < 0x20 || (unsigned char)c >= 0x7F) break;
                run[n++] = c;
                i++;
            }
            if (x + (float)n * st.char_w > st.text.x && x < st.text.x + st.text.w) {
                cui_draw_text(ui, st.font, st.size, (cui_vec2){ ec_snap(ui, x), y },
                              selected ? colors->selected : url ? colors->url : ec_kind_color(kind, colors->type, plain), run, (int)n);
                if (url && !selected) cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x), y + st.size - 1, (float)n * st.char_w, 1 }, CUI_CORNERS(0), colors->url);
                if (st.ws_space) for (size_t k = 0; k < n; k++) if (run[k] == ' ') ec_ws_space(ui, x + (float)k * st.char_w, y);
            }
            col += (int)n;
            x += (float)n * st.char_w;
            continue;
        }
        if (w > 0) {                              /* a wide character: drawn on its own, in its two cells */
            char one[4];
            for (size_t k = 0; k < len && k < 4; k++) one[k] = ec_doc_char(d, i + k);
            if (x + (float)w * st.char_w > st.text.x && x < st.text.x + st.text.w) {
                cui_draw_text(ui, st.font, st.size, (cui_vec2){ ec_snap(ui, x), y },
                              selected ? colors->selected : url ? colors->url : ec_kind_color(ec_kind_at(tok, ntok, &ti, i - start), colors->type, plain),
                              one, (int)(len < 4 ? len : 4));
                if (url && !selected) cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x), y + st.size - 1, (float)w * st.char_w, 1 }, CUI_CORNERS(0), colors->url);
            }
        }
        col += w;
        x += (float)w * st.char_w;
        i += len;
    }
}

static void ec_paint_pane(cui_ctx *ui, cui_rect r, ec_paint *p, ec_document *doc, const ec_view *v, cui_id wheel);

/* View > Code Folding: how many rows on the screen the block the fold at `line`
 * takes after the row it is on: as far as the block goes among the lines shown
 * (a block folded inside it takes some of them away) */
static long ec_fold_span(const ec_view *v, size_t line, size_t row, int tab) {
    const ec_fold_map *folds = ec_fold_view(v);
    size_t end = ec_fold_end(v->doc, line, tab);
    if (end <= line) return 0;
    if (ec_fold_hidden(folds, v->doc, end)) end = ec_fold_prev(folds, v->doc, end);
    if (end <= line || end >= ec_doc_line_count(v->doc)) return 0;
    return ec_view_rows_between(v, line, row, end, ec_view_row_count(v, end) - 1);
}

/* The painter runs once the frame is built. A dialog of this frame may have
 * closed the document it was built for, or put another in its place: then
 * what was gathered here is of no document, and this frame shows none. */
static void ec_paint_editor(cui_ctx *ui, cui_rect r, void *user) {
    ec_paint *p = (ec_paint *)user;
    ec_document *doc = p->a && p->a->active >= 0 && p->a->active < p->a->count ? &p->a->docs[p->a->active] : NULL;
    ec_paint other;
    cui_rect upper, bar, lower;
    if (!doc || doc->serial != p->serial) {
        cui_draw_rect(ui, (cui_rect){ r.x, r.y, r.w, r.h }, CUI_CORNERS(0), CUI_COLOR_BACKGROUND);
        return;
    }
    if (!doc->split) {
        ec_paint_pane(ui, r, p, doc, &doc->view, st.wheel);
        if (p->a->split_placing.on) {                 /* Split: the bar is being placed, over the one pane there is */
            bar = ec_split_bar_being_placed(r, p->a->split_placing.at);
            cui_draw_rect(ui, bar, CUI_CORNERS(0), CUI_COLOR_ACCENT);
        }
        return;
    }
    /* two panes, each with its view: the one with the keyboard and the caret, and the other */
    ec_split_rects(r, doc->split_at, &upper, &bar, &lower);
    other = *p;
    other.focused = false;
    if (doc->split_active) {
        ec_paint_pane(ui, upper, &other, doc, &doc->other, st.wheel_other);
        ec_paint_pane(ui, lower, p, doc, &doc->view, st.wheel);
    } else {
        ec_paint_pane(ui, upper, p, doc, &doc->view, st.wheel);
        ec_paint_pane(ui, lower, &other, doc, &doc->other, st.wheel_other);
    }
    if (p->a->split_placing.on) bar = ec_split_bar_being_placed(r, p->a->split_placing.at);   /* where it would go */
    cui_draw_rect(ui, bar, CUI_CORNERS(0), p->a->split_placing.on ? CUI_COLOR_ACCENT : CUI_COLOR_BORDER);
}

/* one pane: the view `v` of `doc`, in the rect `r`; the wheel over its text is `wheel`'s */
static void ec_paint_pane(cui_ctx *ui, cui_rect r, ec_paint *p, ec_document *doc, const ec_view *v, cui_id wheel) {
    const ec_doc *d = &doc->doc;
    int tab = v->tab_size > 0 ? v->tab_size : 4;   /* the blocks of View > Code Folding are by the indentation, tabs to the next stop */
    size_t rows, n;
    size_t caret_line, caret_row, sel_a, sel_b;
    size_t line, srow, coloured;                    /* srow is a row of `line`; `coloured`: the line the tokens were made for */
    long caret_off;                                 /* the caret's row, counted from the top of the view */
    st.text = (cui_rect){ r.x + (float)st.gutter, r.y + (float)st.ruler_h, r.w - (float)st.gutter, r.h - (float)st.ruler_h };
    rows = (size_t)(st.text.h / (float)st.line_h) + 1, n = ec_doc_line_count(d);
    caret_line = ec_view_caret_line(v), caret_row = ec_view_caret_row(v);
    line = v->top_line, srow = v->top_row, coloured = n;
    caret_off = 0;
    bool sel = ec_view_has_sel(v);
    const ec_word_selection *words = ec_view_word_count(v) > 1 ? &v->words : NULL;
    size_t col_first, col_last;
    int col_left, col_right;
    bool column = ec_view_column_range(v, &col_first, &col_left, &col_last, &col_right);
    float size = st.size, ty = ((float)st.line_h - size) * 0.5f, x0 = st.text.x - (float)v->scroll_x;   /* x0: the left of column 0 of a row */
    const ec_colors *palette = &p->a->prefs.colors;
    cui_theme_mode theme = cui_get_theme_mode(ui);
    const ec_type_options *options = ec_file_type_options(doc->file_type);
    bool show_markers;
    const int *markers = ec_file_type_column_markers(doc->file_type, &show_markers);   /* what Document > Column Marker set, when it did */
    ec_color_pair text = ec_colors_resolve(palette, theme, EC_COLOR_TEXT, (ec_color_pair){ CUI_COLOR_FOREGROUND, CUI_COLOR_BACKGROUND });
    ec_color_pair numbers = ec_colors_resolve(palette, theme, EC_COLOR_LINE_NUMBER, (ec_color_pair){ CUI_TRANSPARENT, CUI_COLOR_SURFACE_MUTED });
    ec_color_pair ruler = ec_colors_resolve(palette, theme, EC_COLOR_RULER, (ec_color_pair){ CUI_COLOR_BORDER_STRONG, CUI_COLOR_SURFACE_MUTED });
    ec_color_pair active = ec_colors_resolve(palette, theme, EC_COLOR_ACTIVE_LINE, (ec_color_pair){ CUI_TRANSPARENT, CUI_COLOR_SURFACE_MUTED });
    ec_color_pair selection = ec_colors_resolve(palette, theme, EC_COLOR_TEXT_SELECTION, (ec_color_pair){ CUI_TRANSPARENT, CUI_COLOR_ACCENT_SUBTLE });
    ec_color_pair marked = ec_colors_resolve(palette, theme, EC_COLOR_MARKED_LINE, (ec_color_pair){ CUI_TRANSPARENT, CUI_TRANSPARENT });
    ec_color_pair script = ec_colors_resolve(palette, theme, EC_COLOR_EMBEDDED_SCRIPT, (ec_color_pair){ CUI_TRANSPARENT, CUI_TRANSPARENT });
    ec_color_pair indicator = ec_colors_resolve(palette, theme, EC_COLOR_CURSOR_INDICATOR, (ec_color_pair){ CUI_COLOR_DANGER, CUI_TRANSPARENT });
    char buf[64];
    ec_token tok[128];
    size_t ntok = 0, match[128], match_len[128], nmatch = 0;   /* what Find is looking for, on the line being drawn */
    size_t wmatch[128], wmatch_len[128], nwmatch = 0;          /* View > Word Highlighting: the word at the caret */
    size_t url[32], url_len[32];                               /* View > URL Highlighting: the URLs of the line, from its start */
    size_t nurl = 0;
    bool colored = false, script_at_start = false;
    ec_view_sel(v, &sel_a, &sel_b);
    if (line >= n) line = n ? n - 1 : 0;
    if (srow >= ec_view_row_count(v, line)) srow = 0;           /* the top line has fewer rows than it did */
    caret_off = ec_view_rows_between(v, line, srow, caret_line, caret_row);
    cui_wheel_region(ui, wheel, st.text);          /* the text area is where the wheel scrolls (and zooms) */
    cui_draw_rect(ui, (cui_rect){ r.x, r.y, r.w, r.h }, CUI_CORNERS(0), text.background);
    if (st.gutter > 0) {                          /* the line numbers, and the line beside them */
        cui_draw_rect(ui, (cui_rect){ r.x, r.y, (float)st.gutter, r.h }, CUI_CORNERS(0), numbers.background);
        cui_draw_rect(ui, (cui_rect){ ec_snap(ui, r.x + (float)st.gutter) - 1, r.y, 1, r.h }, CUI_CORNERS(0), CUI_COLOR_BORDER_SUBTLE);
    }
    if (p->a->show_ruler) {                       /* a tick at every tab stop, longer every five */
        int ts = v->tab_size > 0 ? v->tab_size : 4;
        float x0r = st.text.x;
        cui_draw_rect(ui, (cui_rect){ st.text.x, r.y, st.text.w, (float)st.line_h }, CUI_CORNERS(0), ruler.background);
        cui_draw_rect(ui, (cui_rect){ st.text.x, r.y + (float)st.line_h - 1, st.text.w, 1 }, CUI_CORNERS(0), CUI_COLOR_BORDER_SUBTLE);
        double tab_width = (double)ts * st.char_w;
        int first_tick = (int)fmin(v->scroll_x / tab_width, INT_MAX - 1);
        for (int k = first_tick; k < INT_MAX; k++) {
            float x = ec_snap(ui, x0r + (float)(k * tab_width - v->scroll_x));
            if (x > st.text.x + st.text.w) break;
            if (x >= st.text.x) cui_draw_rect(ui, (cui_rect){ x, r.y + (k % 5 ? 10.0f : 6.0f), 1, (float)st.line_h - (k % 5 ? 10.0f : 6.0f) - 1 }, CUI_CORNERS(0), ruler.foreground);
        }
    }
    if (show_markers) {
        for (int i = 0; i < EC_TYPE_MARKER_MAX; i++) {
            if (markers[i] <= 0) continue;
            float x = ec_snap(ui, x0 + (float)(markers[i] - 1) * st.char_w);
            if (x >= st.text.x && x < st.text.x + st.text.w)
                cui_draw_rect(ui, (cui_rect){ x, st.text.y, 1, st.text.h }, CUI_CORNERS(0), CUI_COLOR_BORDER_STRONG);
        }
    }
    if (p->focused && st.gutter > 0 && caret_off >= 0) {     /* a mark in the gutter beside the caret's row: under the fold boxes, which may be on that row */
        float y = st.text.y + (float)caret_off * (float)st.line_h;
        cui_draw_rect(ui, (cui_rect){ r.x, y, 3, (float)st.line_h }, CUI_CORNERS(0), CUI_COLOR_ACCENT);
    }
    if (p->a->show_cursor_indicator && p->focused) {        /* View > Cursor Indicator: in the pane with the keyboard, where the caret's column is in the ruler and its row beside the line numbers */
        float cx = st.text.x + (float)((double)ec_view_caret_x(v) * st.char_w - v->scroll_x);
        cx = fmaxf(st.text.x + 5, fminf(cx, st.text.x + st.text.w - 5));   /* at the edge when the caret is scrolled out of view */
        cui_push_clip(ui, r);
        if (p->a->show_ruler) {
            cui_vec2 tip[3] = { { cx - 4, r.y + 2 }, { cx + 4, r.y + 2 }, { cx, r.y + (float)st.line_h - 3 } };
            cui_draw_polygon(ui, tip, 3, indicator.foreground);
        }
        if (p->a->show_line_numbers && st.gutter > 0 && caret_off >= 0 && (size_t)caret_off < rows) {
            float y = st.text.y + (float)caret_off * (float)st.line_h, edge = ec_snap(ui, r.x + (float)st.gutter) - 2;
            cui_vec2 mark[3] = { { edge - 7, y + 2 }, { edge - 7, y + (float)st.line_h - 2 }, { edge - 1, y + (float)st.line_h * 0.5f } };
            cui_draw_polygon(ui, mark, 3, indicator.foreground);
        }
        cui_pop_clip(ui);
    }
    /* the rows on the screen, from the one the view is scrolled to: with word
     * wrap a line takes several of them, and only its first shows its number */
    for (size_t screen = 0; screen < rows && line < n; screen++) {
        size_t ls = ec_doc_line_start(d, line), le = ls + ec_view_line_len(v, line), lt = ec_doc_line_end(d, line);
        size_t rs, re, next_line, next_row;
        int indent;
        float y = st.text.y + (float)screen * (float)st.line_h;
        bool last;
        ec_view_row_range(v, line, srow, &rs, &re);
        indent = ec_view_row_indent(v, line, srow);
        last = srow + 1 >= ec_view_row_count(v, line);
        if (line != coloured) {                   /* the line as its syntax sees it, once for all its rows; a long line is coloured as far as this goes */
            ec_lex_state state;
            char line_buf[2048], hbuf[1024];
            size_t line_n = le - ls;
            ntok = nmatch = nwmatch = nurl = 0;
            colored = script_at_start = false;
            if (p->has_lx) {
                if (line_n > sizeof line_buf - 1) line_n = sizeof line_buf - 1;
                if (ec_lex_state_at(&p->lx, d, p->lex, line, &state)) {
                    ec_doc_copy(d, ls, le, line_buf, sizeof line_buf);
                    script_at_start = p->lx.syn->html_embedded && state.script;
                    ec_syntax_line(&p->lx, line_buf, line_n, &state, tok, 128, &ntok);
                    colored = true;
                }
            }
            nmatch = ec_line_matches(p->hl, d, ls, le, hbuf, sizeof hbuf, match, match_len, 128);   /* every match of what Find is looking for */
            nwmatch = words ? 0 : ec_line_matches(p->hl_word, d, ls, le, hbuf, sizeof hbuf, wmatch, wmatch_len, 128);
            if (p->urls) {
                char ubuf[4096];
                size_t utext = le - ls > sizeof ubuf - 1 ? sizeof ubuf - 1 : le - ls, from = 0, at, length;
                ec_doc_copy(d, ls, ls + utext, ubuf, sizeof ubuf);
                while (nurl < 32 && ec_search_url(ubuf, utext, from, &at, &length)) {
                    url[nurl] = at;
                    url_len[nurl] = length;
                    nurl++;
                    from = at + length;
                    if (from >= utext) break;
                }
            }
            coloured = line;
        }
        bool caret_on = line == caret_line && srow == caret_row && !sel && !column;
        bool marked_line = ec_doc_marker_has(d, line);
        bool fold_head = st.fold > 0 && srow == 0 && ec_fold_point(d, line, tab);   /* View > Code Folding: the line begins a block */
        bool fold_closed = fold_head && ec_doc_fold_has(d, line);
        if (marked_line && marked.background.a)
            cui_draw_rect(ui, (cui_rect){ st.text.x, y, st.text.w, (float)st.line_h }, CUI_CORNERS(0), marked.background);
        if (fold_closed)                           /* the block under it is folded away: the line stands for all of it */
            cui_draw_rect(ui, (cui_rect){ st.text.x, y, st.text.w, (float)st.line_h }, CUI_CORNERS(0), CUI_COLOR_ACCENT_SUBTLE);
        if (caret_on)
            cui_draw_rect(ui, (cui_rect){ st.text.x, y, st.text.w, (float)st.line_h }, CUI_CORNERS(0), active.background);
        if (colored && p->lx.syn->html_embedded && script.background.a) {
            bool inside = script_at_start;
            size_t start = ls;
            for (size_t i = 0; i < ntok; i++) {
                const char *delimiter = inside ? p->lx.syn->script_end : p->lx.syn->script_begin;
                if (!ec_script_delimiter(d, ls, &tok[i], delimiter)) continue;
                if (inside) {
                    size_t end = ls + tok[i].pos;
                    ec_script_background(ui, v, start > rs ? start : rs, end < re ? end : re, indent, x0, y, script.background);
                }
                start = ls + tok[i].pos + tok[i].len;
                inside = !inside;
            }
            if (inside) ec_script_background(ui, v, start > rs ? start : rs, re, indent, x0, y, script.background);
        }
        if (st.gutter > 0 && srow == 0) {
            if (fold_head) {                        /* View > Code Folding: the box of the block the line begins: a bar when it is open, a cross when folded */
                float bx = r.x + (st.fold - 9.0f) * 0.5f, by = y + ((float)st.line_h - 9.0f) * 0.5f, cx = ec_snap(ui, r.x + st.fold * 0.5f);
                if (!fold_closed) {
                    long span = ec_fold_span(v, line, srow, tab);
                    if (span > 0) cui_draw_rect(ui, (cui_rect){ cx, by + 9.0f, 1, (float)span * (float)st.line_h }, CUI_CORNERS(0), CUI_COLOR_BORDER);
                }
                cui_draw_rect_border(ui, (cui_rect){ bx, by, 9, 9 }, CUI_CORNERS(2), fold_closed ? CUI_COLOR_ACCENT : CUI_COLOR_SURFACE_RAISED,
                                     fold_closed ? CUI_COLOR_ACCENT : CUI_COLOR_TEXT_MUTED, 1);
                cui_draw_rect(ui, (cui_rect){ bx + 2, by + 4, 5, 1 }, CUI_CORNERS(0), fold_closed ? CUI_COLOR_FOREGROUND : CUI_COLOR_TEXT_MUTED);
                if (fold_closed) cui_draw_rect(ui, (cui_rect){ bx + 4, by + 2, 1, 5 }, CUI_CORNERS(0), CUI_COLOR_FOREGROUND);
            } else if (ec_doc_marker_has(d, line))   /* a marker on this line: the bookmark in the gutter */
                cui_draw_rect(ui, (cui_rect){ r.x + 5, y + ((float)st.line_h - 10.0f) * 0.5f, 9, 10 },
                              CUI_CORNERS(3), CUI_COLOR_ACCENT);
            if (p->a->show_line_numbers) {
                int len = snprintf(buf, sizeof buf, "%lu", (unsigned long)(line + 1));
                float w = cui_measure_text(ui, st.font, size, buf, len).width;
                cui_draw_text(ui, st.font, size, (cui_vec2){ ec_snap(ui, r.x + (float)st.gutter - 12 - w), y + ty },
                              numbers.foreground.a ? numbers.foreground :
                              line == caret_line ? text.foreground : CUI_COLOR_TEXT_MUTED, buf, len);
            }
        }
        ec_line_colors colors = { options, text.foreground, caret_on ? active.foreground : CUI_TRANSPARENT,
                                  marked_line ? marked.foreground : CUI_TRANSPARENT, selection.foreground,
                                  script.foreground, CUI_COLOR_INFO, sel_a, sel_b, 0, 0, url, url_len, nurl, words, words ? ec_first_word(words, rs) : 0 };
        int left, right;
        if (column && ec_view_column_cells(v, line, &left, &right)) {
            float x1 = fmaxf(st.text.x, x0 + (float)(left - indent) * st.char_w);
            float x2 = fminf(st.text.x + st.text.w, x0 + (float)(right - indent) * st.char_w);
            colors.a = colors.b = 0;
            colors.left = x1;
            colors.right = x2;
            if (x2 > x1) cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x1), y, ec_snap(ui, x2) - ec_snap(ui, x1), (float)st.line_h }, CUI_CORNERS(0), selection.background);
        } else if (words) {
            for (size_t k = colors.first_word; k < words->count && words->start[k] <= re; k++) {
                size_t a = words->start[k], b = a + words->len;
                if (a == b) {
                    if (k == words->primary || (a == re && !last)) continue;
                    float x = x0 + (float)(ec_view_col(v, a) - indent) * st.char_w;
                    if (x >= st.text.x && x < st.text.x + st.text.w)
                        cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x), y, 1.5f, (float)st.line_h }, CUI_CORNERS(0), CUI_COLOR_ACCENT);
                } else if (ec_editor_stream_cells(v, a, b, rs, re, false, indent, &left, &right)) {
                    float x1 = fmaxf(st.text.x, x0 + (float)left * st.char_w);
                    float x2 = fminf(st.text.x + st.text.w, x0 + (float)right * st.char_w);
                    if (x2 > x1) cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x1), y, ec_snap(ui, x2) - ec_snap(ui, x1), (float)st.line_h }, CUI_CORNERS(0), selection.background);
                }
            }
        } else if (sel && ec_editor_stream_cells(v, sel_a, sel_b, rs, re,
                                                last && le < lt && sel_a <= le && sel_b >= lt,
                                                indent, &left, &right)) {
            float x1 = x0 + (float)left * st.char_w;
            float x2 = x0 + (float)right * st.char_w;
            if (x1 < st.text.x) x1 = st.text.x;
            if (x2 > st.text.x + st.text.w) x2 = st.text.x + st.text.w;
            if (x2 > x1) cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x1), y, ec_snap(ui, x2) - ec_snap(ui, x1), (float)st.line_h }, CUI_CORNERS(0), selection.background);
        }
        if (p->a->show_indent_guide) {                /* View > Indent Guide: a line where every level of indentation begins, up to the text */
            int ts = v->tab_size > 0 ? v->tab_size : 4, cells = indent;
            for (size_t q = rs; srow == 0 && q < re; q++) {   /* the first row: as far as the blanks at the start of the line go */
                if (ec_doc_char(d, q) == ' ') cells++;
                else if (ec_doc_char(d, q) == '\t') cells += ts - cells % ts;
                else break;
            }
            for (int k = 0; k < cells; k += ts) {
                float xg = ec_snap(ui, x0 + (float)k * st.char_w);
                if (xg >= st.text.x && xg < st.text.x + st.text.w) cui_draw_rect(ui, (cui_rect){ xg, y, 1, (float)st.line_h }, CUI_CORNERS(0), CUI_COLOR_BORDER);
            }
        }
        for (size_t k = 0; k < nwmatch; k++) {      /* View > Word Highlighting: under the text, so that it stays readable */
            size_t a = ls + wmatch[k], b = a + wmatch_len[k];
            if (a < re && b > rs) {
                float x1 = x0 + (float)(ec_view_col(v, a > rs ? a : rs) - indent) * st.char_w;
                float x2 = x0 + (float)(ec_view_col(v, b < re ? b : re) - indent) * st.char_w;
                if (x2 > st.text.x && x1 < st.text.x + st.text.w && x2 > x1)
                    cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x1), y, ec_snap(ui, x2) - ec_snap(ui, x1), (float)st.line_h }, CUI_CORNERS(2), CUI_COLOR_HOVER);
            }
        }
        {                                           /* Edit > Insert > Page Break: the row with the page break is a dashed line */
            const char *run;
            bool page_break = false;
            if (ec_doc_view(d, rs, re, &run)) page_break = memchr(run, '\f', re - rs) != NULL;
            else for (size_t q = rs; q < re; q++) if (ec_doc_char(d, q) == '\f') { page_break = true; break; }
            if (page_break) {
                float ym = y + (float)st.line_h * 0.5f;
                for (float xd = st.text.x; xd < st.text.x + st.text.w; xd += 8)
                    cui_draw_rect(ui, (cui_rect){ ec_snap(ui, xd), ym, fminf(4, st.text.x + st.text.w - xd), 1 }, CUI_CORNERS(0), CUI_COLOR_BORDER_STRONG);
            }
        }
        /* a row is drawn from the left of the text area: where its first character is on its line only says which cells of the line it shows */
        ec_draw_line(ui, p, line, rs, re, indent, x0, y + ty, colored ? tok : NULL, colored ? ntok : 0, &colors, script_at_start);
        if (st.ws_break && last && lt < d->len) {  /* the line ends with a break: a mark after its last cell */
            float xb = x0 + (float)(ec_view_col(v, le) - indent) * st.char_w;
            if (xb >= st.text.x && xb + 8 <= st.text.x + st.text.w) ec_ws_break(ui, xb, y + ty);
        }
        for (size_t k = 0; k < nmatch; k++) {      /* the part of each match that is on this row */
            size_t a = ls + match[k], b = a + match_len[k];
            if (a < re && b > rs) {
                float x1 = x0 + (float)(ec_view_col(v, a > rs ? a : rs) - indent) * st.char_w;
                float x2 = x0 + (float)(ec_view_col(v, b < re ? b : re) - indent) * st.char_w;
                if (x2 > st.text.x && x1 < st.text.x + st.text.w && x2 > x1)
                    cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x1), y, ec_snap(ui, x2) - ec_snap(ui, x1), (float)st.line_h }, CUI_CORNERS(2), CUI_COLOR_ACCENT_SUBTLE);
            }
        }
        if (p->brace) {                            /* a frame around each of the pair, on the row that shows it */
            const size_t ends[2] = { p->brace_from, p->brace_to };
            for (int k = 0; k < 2; k++) {
                if (ends[k] >= rs && ends[k] < re)
                    cui_draw_rect_border(ui, (cui_rect){ ec_snap(ui, x0 + (float)(ec_view_col(v, ends[k]) - indent) * st.char_w), y,
                                                         st.char_w, (float)st.line_h }, CUI_CORNERS(3), CUI_COLOR_ACCENT_SUBTLE, CUI_COLOR_ACCENT, 1);
            }
        }
        next_line = line;
        next_row = srow;
        ec_view_rows_move(v, line, srow, 1, &next_line, &next_row);
        if (next_line == line && next_row == srow) break;   /* the last row of the document */
        line = next_line;
        srow = next_row;
    }
    if (p->focused && cui_caret_visible(ui) && caret_off >= 0 && (size_t)caret_off < rows) {
        float x = x0 + (float)ec_view_caret_x(v) * st.char_w;
        float y = st.text.y + (float)caret_off * (float)st.line_h;
        cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x) - 0.75f, y, 1.5f, (float)st.line_h }, CUI_CORNERS(0.75f), CUI_COLOR_FOREGROUND);
    }
    if (st.selection_press && st.text_drag && st.drop_inside) {   /* Allow Drag & Drop: where the dragged selection would land */
        long row = ec_view_rows_between(v, v->top_line, v->top_row, st.drop_line, st.drop_row);
        float x = x0 + (float)(ec_view_row_indent(v, st.drop_line, st.drop_row) + st.drop_cell) * st.char_w;
        if (row >= 0 && (size_t)row < rows && x >= st.text.x - 1 && x <= st.text.x + st.text.w)
            cui_draw_rect(ui, (cui_rect){ ec_snap(ui, x) - 1, st.text.y + (float)row * (float)st.line_h, 2, (float)st.line_h }, CUI_CORNERS(0), CUI_COLOR_ACCENT);
    }
}

/* --------------------------------------------------------------- input ---- */
bool ec_editor_handles(int mods, int key) {
    int plain = mods & ~CUI_MOD_SHIFT;
    if (plain == 0) {
        switch (key) {
        case CUI_KEY_LEFT: case CUI_KEY_RIGHT: case CUI_KEY_UP: case CUI_KEY_DOWN:
        case CUI_KEY_HOME: case CUI_KEY_END: case CUI_KEY_PAGE_UP: case CUI_KEY_PAGE_DOWN:
        case CUI_KEY_BACKSPACE: case CUI_KEY_DELETE: case CUI_KEY_ENTER: case CUI_KEY_TAB: case CUI_KEY_INSERT:
            return true;
        default: return false;                    /* the letters, the digits and the signs come as text */
        }
    }
    return plain == CUI_MOD_CTRL && (key == CUI_KEY_LEFT || key == CUI_KEY_RIGHT || key == CUI_KEY_HOME || key == CUI_KEY_END);
}

bool ec_editor_key(ec_view *v, int mods, int key) {
    bool shift = (mods & CUI_MOD_SHIFT) != 0;
    int plain = mods & ~CUI_MOD_SHIFT;
    ec_column_mode mode = ec_view_column_mode(v);
    if (mode == EC_COLUMN_TRACK && plain == 0) {
        size_t line = v->column.line;
        int col = v->column.col;
        switch (key) {
        case CUI_KEY_LEFT: ec_view_column_to(v, line, col - 1); return true;
        case CUI_KEY_RIGHT: ec_view_column_to(v, line, col + 1); return true;
        case CUI_KEY_UP: ec_view_column_to(v, line ? line - 1 : 0, col); return true;
        case CUI_KEY_DOWN: ec_view_column_to(v, line + 1, col); return true;
        case CUI_KEY_ENTER: ec_view_column_finish(v); return true;
        default: break;
        }
    }
    if (plain == 0 && (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) &&
        (key == CUI_KEY_ENTER || key == CUI_KEY_TAB)) return true;
    if (plain == 0) {
        switch (key) {
        case CUI_KEY_LEFT: ec_view_left(v, shift); return true;
        case CUI_KEY_RIGHT: ec_view_right(v, shift); return true;
        case CUI_KEY_UP: ec_view_up(v, shift); return true;
        case CUI_KEY_DOWN: ec_view_down(v, shift); return true;
        case CUI_KEY_HOME: ec_view_home(v, shift); return true;
        case CUI_KEY_END: ec_view_end(v, shift); return true;
        case CUI_KEY_PAGE_UP: ec_view_page_up(v, shift); return true;
        case CUI_KEY_PAGE_DOWN: ec_view_page_down(v, shift); return true;
        case CUI_KEY_BACKSPACE: ec_view_backspace(v); return true;
        case CUI_KEY_DELETE: ec_view_delete(v); return true;
        case CUI_KEY_ENTER: ec_view_newline(v); return true;
        case CUI_KEY_TAB:
            if (ec_view_clip_step(v, shift)) return true;
            if (shift) ec_view_indent(v, -1);     /* Shift+Tab takes a level of indentation away */
            else ec_view_tab(v);
            return true;
        case CUI_KEY_INSERT: v->overtype = !v->overtype; return true;   /* Insert: write over the text */
        default: return false;
        }
    }
    if (plain == CUI_MOD_CTRL) {
        switch (key) {
        case CUI_KEY_LEFT: ec_view_word_left(v, shift); return true;
        case CUI_KEY_RIGHT: ec_view_word_right(v, shift); return true;
        case CUI_KEY_HOME: ec_view_doc_home(v, shift); return true;
        case CUI_KEY_END: ec_view_doc_end(v, shift); return true;
        default: return false;
        }
    }
    return false;
}

/* --------------------------------------------------------------- frame ---- */
static void ec_editor_menu(cui_ctx *ui, ec_app *a);

static void ec_editor_click(ec_view *v, bool extend_number, double now, float x, float y,
                            size_t line, size_t row, int cell, bool shift) {
    if (now - st.click_time < 0.4 && fabsf(x - st.press_x) < 4 && fabsf(y - st.press_y) < 4) st.clicks++;
    else st.clicks = 1;
    st.click_time = now;
    st.press_x = x;
    st.press_y = y;
    ec_view_move_to_row(v, line, row, cell, shift);
    if (st.clicks >= 3) ec_view_select_line(v);
    else if (st.clicks == 2 && !(extend_number && ec_view_select_number(v))) ec_view_select_word(v);
}

/* View > Code Folding: the fold box the point is on, and the line whose block it folds. The point is in the strip at
 * the left of the pane `pane`, on the first row of a line that begins a block. */
static bool ec_fold_box(const ec_view *v, float x, float y, cui_rect pane, size_t *line) {
    size_t row;
    long screen;
    if (st.fold <= 0 || x < pane.x || x >= pane.x + st.fold || y < st.text.y || y >= st.text.y + st.text.h) return false;
    screen = (long)((y - st.text.y) / (float)st.line_h);
    ec_view_rows_move(v, v->top_line, v->top_row, screen, line, &row);
    if (ec_view_rows_between(v, v->top_line, v->top_row, *line, row) != screen) return false;   /* below the last line */
    return row == 0 && ec_fold_point(v->doc, *line, v->tab_size > 0 ? v->tab_size : 4);
}

void ec_editor(cui_ctx *ui, ec_app *a) {
    ec_document *doc = &a->docs[a->active];
    ec_view *v = &doc->view;
    ec_doc *d = &doc->doc;
    ec_paint data;
    cui_id id = cui_make_id(ui, "editor");
    cui_rect r = cui_get_rect(ui, id), canvas, upper, bar, lower;
    cui_text_metrics m = cui_measure_text(ui, a->editor_font, a->font_size, "M", 1);
    cui_canvas_result res;
    cui_vec2 wheel;
    bool focused, shift, has_wheel;
    ec_view *wheeled;
    size_t n = ec_doc_line_count(d);

    a->editor_id = id;
    st.wheel = cui_make_id(ui, "editor wheel");
    st.wheel_other = cui_make_id(ui, "editor wheel other pane");
    if (r.w <= 0 || r.h <= 0) { cui_vec2 s = cui_viewport_size(ui); r = (cui_rect){ 0, 0, s.x, s.y }; }
    canvas = r;                                      /* the whole editor; in a split window the pane with the keyboard is a part of it */

    /* the grid */
    st.size = a->font_size;
    st.font = a->editor_font;
    st.char_w = m.width;
    st.line_h = (int)(m.height * (float)(a->prefs.line_spacing / 100.0) + 0.5f);
    int digits = ec_digits(n);
    if (digits < a->prefs.layout.line_number_min_digits) digits = a->prefs.layout.line_number_min_digits;
    /* the strip at the left of the gutter holds the bookmarks, and the fold boxes (View > Code Folding) */
    st.fold = a->folding ? 12.0f : 0.0f;
    st.gutter = a->show_line_numbers ? (int)((float)(digits + 2) * st.char_w + 12) : (int)st.fold;
    st.ruler_h = a->show_ruler ? st.line_h : 0;
    st.ws_tab = a->show_ws_tabs;
    st.ws_space = a->show_ws_spaces;
    st.ws_break = a->show_ws_break;
    v->m.line_h = st.line_h;
    v->m.char_w = (int)ceilf(st.char_w);
    /* how far the text goes sideways: the longest row in view (and a little more) */
    {
        int widest = 0;
        size_t last = n < v->top_line + 200 ? n : v->top_line + 200;
        for (size_t l = v->top_line; l < last; l++) {
            size_t rows = ec_view_row_count(v, l), k, rs, re;
            int left, right;
            bool column = ec_view_column_range(v, &rs, &left, &re, &right) && left < right;   /* a column selection counts from where each row begins */
            for (k = 0; k < rows; k++) {
                int indent = ec_view_row_indent(v, l, k), w = indent + ec_view_row_width(v, l, k);
                if (column && l >= rs && l <= re && right - indent > w) w = right - indent;
                if (w > widest) widest = w;
            }
        }
        st.max_scroll = ec_editor_scroll_limit(widest);
        int column = ec_view_caret_x(v);
        ec_column_mode mode = ec_view_column_mode(v);
        if (mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) {
            /* the other corner of the rectangle, on the row it is drawn */
            int other = v->column.origin_col - ec_view_row_indent(v, v->column.origin_line, ec_view_row_at(v, v->column.origin_line, v->column.origin_col));
            if (other > column) column = other;
        }
        int caret_limit = ec_editor_scroll_limit(column);
        if (caret_limit > st.max_scroll) st.max_scroll = caret_limit;
    }

    /* the wheel: lines up and down, sideways with Shift or with a trackpad; Ctrl zooms when told to.
       In a split window it is the pane it is over that scrolls */
    wheeled = v;
    has_wheel = cui_wheel_take(ui, st.wheel, &wheel);
    if (!has_wheel && doc->split && cui_wheel_take(ui, st.wheel_other, &wheel)) { has_wheel = true; wheeled = &doc->other; }
    if (has_wheel) {
        if (a->zoom_ctrl_wheel && (cui_key_mods(ui) & CUI_MOD_CTRL)) {
            float size = a->font_size * powf(1.15f, wheel.y);
            if (size < 6) size = 6;
            if (size > 72) size = 72;
            a->font_size = roundf(size);
        } else {
            st.wheel_lines -= wheel.y;   /* CUI positive is up; document lines increase down. */
            if (cui_key_mods(ui) & CUI_MOD_SHIFT) wheeled->scroll_x += (int)(-wheel.y * 3 * st.char_w);
            wheeled->scroll_x += (int)(-wheel.x * 3 * st.char_w);
            if (fabsf(st.wheel_lines) >= 1) { ec_view_scroll_lines(wheeled, (int)st.wheel_lines); st.wheel_lines -= (float)(int)st.wheel_lines; }
        }
    }
    if (v->scroll_x > st.max_scroll) v->scroll_x = st.max_scroll;
    if (v->scroll_x < 0) v->scroll_x = 0;
    if (v->wrap == EC_WRAP_WINDOW && !ec_view_virtual_cells(v)) v->scroll_x = 0;   /* every row is as wide as the window: nothing to scroll to */
    /* View > Code Folding: the folds hide lines here; the caret is never on one of them, and the top line is one that is shown */
    ec_view_folding(v, a->folding);
    ec_folding_reveal(v);
    ec_view_top_shown(v);
    if (doc->split) {                                /* the other pane keeps a place of its own, inside the same limits */
        ec_view *o = &doc->other;
        if (o->scroll_x > st.max_scroll) o->scroll_x = st.max_scroll;
        if (o->scroll_x < 0) o->scroll_x = 0;
        if (o->wrap == EC_WRAP_WINDOW && !ec_view_virtual_cells(o)) o->scroll_x = 0;
        ec_view_folding(o, a->folding);
        ec_folding_reveal(o);
        ec_view_top_shown(o);
    }

    /* what the painter needs: it runs when the frame is laid out, on a copy of this */
    focused = cui_component_has_input(ui, id);
    shift = (cui_key_mods(ui) & CUI_MOD_SHIFT) != 0;
    data.a = a;
    data.serial = doc->serial;
    data.v = v;
    data.d = d;
    data.focused = focused;
    data.lex = &doc->lex;
    data.has_lx = ec_app_lexer(a, doc, &data.lx);
    data.brace = false;
    if (a->show_brace)                           /* found here, where the document can still be read at leisure: the painter runs on a copy */
        data.brace = ec_view_find_bracket(v, data.has_lx ? &data.lx : NULL, &doc->lex, &data.brace_from, &data.brace_to, 64u << 10);
    data.hl = ec_find_matcher(a, doc, &ec__hl) ? &ec__hl : NULL;
    data.hl_word = a->show_word ? ec_word_matcher(v) : NULL;
    data.urls = a->show_url && !data.has_lx;      /* as in EditPlus: not in a document that syntax highlighting colours */
    res = cui_canvas_ex(ui, "editor", CUI_FILL, CUI_FILL, ec_paint_editor, &data, sizeof data,
                        &(cui_canvas_opts){ .focusable = true, .component_input = true });

    float pointer_x = canvas.x + res.mouse.x, pointer_y = canvas.y + res.mouse.y;
    bool down = cui_mouse_down(ui, CUI_MOUSE_LEFT);

    /* Window > Splitter > Split: the bar follows the pointer until it is set */
    if (a->split_placing.on && !a->menu_open && !a->dialog_open) {
        bool moved = pointer_x != st.hover_x || pointer_y != st.hover_y;
        st.hover_x = pointer_x, st.hover_y = pointer_y;
        if (moved && pointer_y >= canvas.y && pointer_y <= canvas.y + canvas.h) a->split_placing.at = (pointer_y - canvas.y) / canvas.h;
        if (res.hovered) cui_set_cursor(ui, CUI_CURSOR_RESIZE_NS);
        if (a->split_placing.dragging ? !down : cui_mouse_clicked(ui, CUI_MOUSE_LEFT) || cui_mouse_clicked(ui, CUI_MOUSE_RIGHT))
            ec_split_finish(a, doc);                 /* let go where it was dragged, or clicked where it was moved to */
        return;                                      /* nothing else comes to the text while the bar is placed */
    }
    bool on_bar = false;
    if (doc->split) {
        ec_split_rects(canvas, doc->split_at, &upper, &bar, &lower);
        cui_rect other = doc->split_active ? upper : lower;   /* the pane without the keyboard */
        bool in_other = res.mouse.x >= other.x - canvas.x && res.mouse.x < other.x - canvas.x + other.w &&
                        res.mouse.y >= other.y - canvas.y && res.mouse.y < other.y - canvas.y + other.h;
        on_bar = res.hovered && res.mouse.y >= bar.y - canvas.y - 2 && res.mouse.y < bar.y - canvas.y + bar.h + 2;
        if (on_bar && res.pressed && !(cui_key_mods(ui) & (CUI_MOD_CTRL | CUI_MOD_ALT | CUI_MOD_SHIFT))) {
            a->split_placing.on = true;              /* the bar is dragged from where it is: placed where it is let go */
            a->split_placing.dragging = true;
            a->split_placing.at = (pointer_y - canvas.y - bar.h * 0.5f) / canvas.h;
            return;
        }
        if (in_other && (res.pressed || cui_mouse_clicked(ui, CUI_MOUSE_RIGHT))) ec_panes_switch(doc);   /* a click in the other pane: its view is the live one from here on */
    }

    /* the pane with the keyboard: its text area, and the view's idea of the window */
    r = doc->split ? (doc->split_active ? lower : upper) : canvas;
    st.text = (cui_rect){ r.x + (float)st.gutter, r.y + (float)st.ruler_h, r.w - (float)st.gutter, r.h - (float)st.ruler_h };
    v->m.view_h = (int)st.text.h;
    v->m.view_w = (int)st.text.w;
    if (st.char_w > 0) v->wrap_cells = (int)fmin(st.text.w / st.char_w, INT_MAX);   /* a row wrapped at the window edge is as wide as the text area */
    if (v->top_line < n && v->top_row >= ec_view_row_count(v, v->top_line)) v->top_row = 0;   /* the top line has fewer rows than it did */
    if (doc->split) ec_panes_sync(doc);
    ec_cliptext *clips = &a->cliptext;
    if (clips->drag_kind == EC_CLIP_DRAG_ITEM && !down && cui_last_hovered(ui) &&
        ec_cliptext_drag_active(ui, a) && ec_editor_in_text(pointer_x, pointer_y)) {
        size_t line, row;
        int cell = ec_editor_hit(v, pointer_x, pointer_y, &line, &row);
        ec_cliptext_drop(a, doc->serial, doc->doc.edit_seq, line, row, cell);
        cui_request_wakeup(ui, 0);
    }
    bool pointer_moved = pointer_x != st.hover_x || pointer_y != st.hover_y;
    ec_column_mode mode = ec_view_column_mode(v);
    int mods = cui_key_mods(ui);
    if (st.selection_press && cui_mouse_clicked(ui, CUI_MOUSE_LEFT)) st.selection_press = st.text_drag = false;   /* down and up in one frame: nothing is decided, and the selection stays */
    if (st.selection_press) {
        if (!res.hovered) st.selection_left_editor = true;
        if (down) {
            float dx = res.mouse.x - st.drag_x, dy = res.mouse.y - st.drag_y;
            if (!st.text_drag && st.drag_text && dx * dx + dy * dy >= 25) { st.text_drag = true; st.drop_inside = false; }
            if (st.text_drag) {                    /* where it would be dropped: the painter draws a caret there */
                st.drop_inside = ec_editor_in_text(pointer_x, pointer_y);
                if (st.drop_inside) {
                    size_t line, row;
                    int cell = ec_editor_hit(v, pointer_x, pointer_y, &line, &row);
                    st.drop_line = line;
                    st.drop_row = row;
                    st.drop_cell = cell;
                }
                cui_set_cursor(ui, CUI_CURSOR_MOVE);
            }
        } else {
            bool same = d->edit_seq == st.drop_seq && cui_window_focused(ui) && !cui_key_pressed(ui, CUI_KEY_ESCAPE);
            if (st.text_drag) {                    /* the selection is dropped where the pointer is, in this document; over the Cliptext window that list takes it */
                if (same && st.drop_inside) {
                    size_t pos = ec_view_row_pos(v, st.drop_line, st.drop_row, st.drop_cell);
                    bool copy = (cui_key_mods(ui) & CUI_MOD_CTRL) != 0;
                    if (ec_view_drop_selection(v, pos, copy))
                        ec_app_statusf(a, copy ? "Copied the selection to line %lu." : "Moved the selection to line %lu.", (unsigned long)(ec_view_caret_line(v) + 1));
                }
                st.clicks = 0;
            } else if (!st.selection_left_editor && same && ec_view_has_sel(v)) {
                /* a click on the selection that was not a drag: as any click, the caret goes where it was. A
                 * drag that may not move the text makes a new selection from where it went down, as it did before */
                ec_editor_click(v, a->extend_number, cui_time(ui), st.drag_x, st.drag_y, st.select_line, st.select_row, st.select_cell, false);
                if (clips->drag_kind == EC_CLIP_DRAG_SELECTION && ec_cliptext_drag_active(ui, a)) ec_editor_move_at(v, pointer_x, pointer_y, true, false, false);
            } else st.clicks = 0;
            st.selection_press = st.text_drag = false;
            cui_request_wakeup(ui, 0);
        }
    } else if (res.pressed && !st.dragging) {
        bool clip_page = a->side.show && a->side.page == EC_SIDE_CLIPTEXT;
        /* Alt+drag starts at the pointer. Alt+C previews on hover and accepts a click. */
        if (mods & CUI_MOD_ALT) {
            ec_editor_move_at(v, pointer_x, pointer_y, false, true, true);
            st.dragging = st.column_drag = true;
            st.clicks = 0;
        } else if (mode == EC_COLUMN_TRACK) {
            ec_editor_move_at(v, pointer_x, pointer_y, false, true, false);
            ec_view_column_finish(v);
            st.dragging = st.column_drag = true;
            st.clicks = 0;
        } else if (mods == 0 && !v->sticky_select && cui_mouse_clicked(ui, CUI_MOUSE_LEFT) && (a->allow_drag_drop || clip_page) &&
                   ec_editor_selection_hit(v, pointer_x, pointer_y, &st.select_line, &st.select_row, &st.select_cell) &&
                   (!clip_page || ec_cliptext_selection_arm(ui, a))) {
            /* the press is on the selection: it stays until the pointer has said whether this is a click or a drag */
            st.selection_press = true;
            st.selection_left_editor = st.text_drag = false;
            st.drag_text = a->allow_drag_drop && mode == EC_COLUMN_NONE;   /* a column selection only goes to the Cliptext window */
            st.drag_x = res.mouse.x;
            st.drag_y = res.mouse.y;
            st.drop_seq = d->edit_seq;
            if (!focused) cui_request_component_focus(ui, id);
        } else if (ec_fold_box(v, pointer_x, pointer_y, r, &st.select_line)) {   /* the fold box in the gutter: the block folds or unfolds, and the caret stays */
            ec_folding_toggle(a, st.select_line);
            st.clicks = 0;
            if (!focused) cui_request_component_focus(ui, id);
        } else {
            size_t line, row;
            int cell = ec_editor_hit(v, pointer_x, pointer_y, &line, &row);
            st.dragging = true;
            st.column_drag = false;
            ec_editor_click(v, a->extend_number, cui_time(ui), res.mouse.x, res.mouse.y, line, row, cell, shift);
            if (st.clicks == 2 && (mods & CUI_MOD_CTRL)) {   /* Ctrl+double-click: the URL under the pointer opens (Go to URL) */
                size_t from, to;
                if (ec_doc_url_at(&doc->doc, v->caret, &from, &to)) {
                    char *url = ec_doc_slice(&doc->doc, from, to);
                    if (url) ec_app_open_url(a, url, to - from);
                    free(url);
                }
            }
        }
        st.last_x = res.mouse.x;
        st.last_y = res.mouse.y;
        if (!focused) cui_request_component_focus(ui, id);
    } else if (st.dragging) {
        if (res.mouse.x != st.last_x || res.mouse.y != st.last_y) {
            st.last_x = res.mouse.x;
            st.last_y = res.mouse.y;
            if (st.column_drag || cui_mouse_down(ui, CUI_MOUSE_LEFT))
                ec_editor_move_at(v, pointer_x, pointer_y, true, st.column_drag, false);
        }
    } else if (mode == EC_COLUMN_TRACK && res.hovered && pointer_moved) {
        ec_editor_move_at(v, pointer_x, pointer_y, false, true, false);
    }
    if (st.dragging && !cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
        if (st.column_drag && ec_view_column_mode(v) == EC_COLUMN_TRACK) ec_view_column_finish(v);
        st.dragging = st.column_drag = false;
        if (a->copy_on_mouse_select)                   /* Edit > Clipboard > Copy on Mouse Select: what the pointer selected is on the clipboard */
            ec_view_copy(v);                           /* nothing is selected: nothing is copied */
    }
    st.hover_x = pointer_x;
    st.hover_y = pointer_y;

    /* The caret can cross cells without changing its byte offset. Its place is
     * told from the start of its row. */
    int column = ec_view_caret_x(v);
    if (doc->synced_scroll) {
        doc->synced_scroll = false;
        if (v->caret == doc->synced_caret && v->anchor == doc->synced_anchor) {
            st.seen_caret = v->caret;
            st.seen_anchor = v->anchor;
            st.seen_column = column;
        }
    }
    if (v->caret != st.seen_caret || v->anchor != st.seen_anchor || column != st.seen_column) {
        bool moved = v->caret != st.seen_caret || column != st.seen_column;
        st.seen_caret = v->caret;
        st.seen_anchor = v->anchor;
        st.seen_column = column;
        if (moved) cui_caret_moved(ui);
        int previous_scroll = v->scroll_x;
        ec_view_ensure_visible(v);
        mode = ec_view_column_mode(v);
        if (ec_view_virtual_cells(v) || mode == EC_COLUMN_TRACK || mode == EC_COLUMN_SELECTED) {
            int virtual_limit = ec_editor_scroll_limit(column);
            if (virtual_limit > st.max_scroll) st.max_scroll = virtual_limit;
            /* Use the actual grid width for the caret drawn beyond the line. */
            double x = (double)column * st.char_w;
            v->scroll_x = previous_scroll;
            if (x < previous_scroll) v->scroll_x = (int)x;
            else if (x - previous_scroll > st.text.w - st.char_w)
                v->scroll_x = (int)fmin(ceil(x - st.text.w + st.char_w), st.max_scroll);
        }
        if (v->scroll_x > st.max_scroll) v->scroll_x = st.max_scroll;
    }

    if (focused) {
        long caret_off = ec_view_rows_between(v, v->top_line, v->top_row, ec_view_caret_line(v), ec_view_caret_row(v));   /* the caret's row, counted from the top of the view */
        float x = st.text.x + (float)((double)ec_view_caret_x(v) * st.char_w - v->scroll_x);
        float y = st.text.y + (float)caret_off * (float)st.line_h;
        cui_rect anchor = { x, y, 1, (float)st.line_h };
        /* A scroll can hide the caret. Keep the reported position within the
         * editor, never at a wrapped unsigned row coordinate. */
        if (st.text.w > 1 && st.text.h > 1) {
            anchor.x = fmaxf(st.text.x, fminf(x, st.text.x + st.text.w - 1));
            anchor.y = fmaxf(st.text.y, fminf(y, st.text.y + st.text.h - anchor.h));
            cui_text_input(ui, anchor);
            a->inspect.ime_anchor = anchor;
            a->inspect.has_ime_anchor = true;
        }
    }
    if (on_bar) cui_set_cursor(ui, CUI_CURSOR_RESIZE_NS);   /* the bar between the panes can be dragged */
    else if (res.hovered) cui_set_cursor(ui, CUI_CURSOR_TEXT);

    /* the right click opens the editor's menu, over the caret or the selection;
     * with Edit > Clipboard > Paste on Right Click it pastes where it is
     * instead (Shift+right click still opens the menu) */
    if (cui_mouse_clicked(ui, CUI_MOUSE_RIGHT) && res.hovered && !focused) cui_request_component_focus(ui, id);
    if (a->paste_on_right_click && cui_mouse_clicked(ui, CUI_MOUSE_RIGHT) && res.hovered && !(cui_key_mods(ui) & CUI_MOD_SHIFT)) {
        mode = ec_view_column_mode(v);
        if (mode != EC_COLUMN_TRACK && mode != EC_COLUMN_SELECTED) {
            size_t line, row, from, to, pos;
            int cell = ec_editor_hit(v, pointer_x, pointer_y, &line, &row);
            pos = ec_view_row_pos(v, line, row, cell);
            ec_view_sel(v, &from, &to);
            if (pos > from && pos < to) ec_view_select(v, to, to);   /* on the selection: the caret goes to its end, and the selection is not replaced */
            else ec_view_move_to_row(v, line, row, cell, false);
        }
        ec_app_post_command(EC_EDIT_PASTE);
    } else cui_context_menu(ui, "editor-menu") {
        a->menu_open = true;
        ec_editor_menu(ui, a);
    }
}

/* the commands of the editor's menu; the same ones as in the Edit menu */
static void ec_editor_menu(cui_ctx *ui, ec_app *a) {
    ec_document *d = &a->docs[a->active];
    ec_view *v = &d->view;
    size_t first, last;
    int left, right;
    bool sel = ec_view_has_sel(v) || ec_view_column_range(v, &first, &left, &last, &right);
    bool ro = d->doc.read_only;
    bool line = !a->copy_on_selection_only;          /* with nothing selected, Cut and Copy take the current line */
    if (cui_menu_item(ui, "Undo", .shortcut = "Ctrl+Z", .disabled = ro || !ec_doc_can_undo(&d->doc))) ec_app_post_command(EC_EDIT_UNDO);
    if (cui_menu_item(ui, "Redo", .shortcut = "Ctrl+Y", .disabled = ro || !ec_doc_can_redo(&d->doc))) ec_app_post_command(EC_EDIT_REDO);
    cui_menu_separator(ui);
    if (cui_menu_item(ui, "Cut", .shortcut = "Ctrl+X", .disabled = ro || !(sel || line))) ec_app_post_command(EC_EDIT_CUT);
    if (cui_menu_item(ui, "Copy", .shortcut = "Ctrl+C", .disabled = !(sel || line))) ec_app_post_command(EC_EDIT_COPY);
    if (cui_menu_item(ui, "Paste", .shortcut = "Ctrl+V", .disabled = ro)) ec_app_post_command(EC_EDIT_PASTE);
    if (cui_menu_item(ui, "Delete", .shortcut = "Delete", .disabled = ro)) ec_app_post_command(EC_EDIT_DELETE);
    cui_menu_separator(ui);
    if (cui_menu_item(ui, "Select All", .shortcut = "Ctrl+A")) ec_app_post_command(EC_EDIT_SELECT_ALL);
}

/* ------------------------------------------------- Window > Splitter ---- */

static ec_document *ec_pane_document(ec_app *a) { return a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL; }

/* The other pane's view is let go: the window is one pane again, and the view
 * that had the keyboard is the one that stays. */
void ec_split_end(ec_document *doc) {
    if (!doc->split) return;
    ec_view_clip_cancel(&doc->other);
    ec_view_rows_free(&doc->other);
    memset(&doc->other, 0, sizeof doc->other);
    doc->split = doc->split_active = false;
}

/* The other pane's view takes the live one's settings: Tab/Indent, word wrap
 * and virtual space are the document's, whichever pane they are changed in.
 * And it stays inside the text, which the other pane may have shortened. */
static void ec_panes_sync(ec_document *doc) {
    ec_view *v = &doc->view, *o = &doc->other;
    size_t n = ec_doc_line_count(&doc->doc);
    o->allow_virtual_space = v->allow_virtual_space;
    o->fixed_column_paste = v->fixed_column_paste;
    o->indent_on_paste = v->indent_on_paste;
    o->tab_size = v->tab_size;
    o->use_tabs = v->use_tabs;
    o->auto_indent = v->auto_indent;
    o->indent_open = v->indent_open;
    o->indent_close = v->indent_close;
    o->end_statement = v->end_statement;
    o->wrap_last = v->wrap_last;
    o->wrap_save = v->wrap_save;
    o->wrap_col = v->wrap_col;
    if (o->wrap != v->wrap) ec_view_set_wrap(o, v->wrap);
    o->m = v->m;
    o->wrap_cells = v->wrap_cells;
    if (o->caret > doc->doc.len) o->caret = doc->doc.len;
    if (o->anchor > doc->doc.len) o->anchor = doc->doc.len;
    if (o->virtual_pos > doc->doc.len) o->virtual_pos = o->caret, o->virtual_cells = 0;
    if (o->top_line >= n) { o->top_line = n ? n - 1 : 0; o->top_row = 0; }
    else if (o->top_row >= ec_view_row_count(o, o->top_line)) o->top_row = 0;
}

/* Next Pane, Previous Pane: the two views change places. `doc->view` is the
 * live one, whichever pane it is in; the panes themselves do not move. */
static void ec_panes_switch(ec_document *doc) {
    ec_view moved = doc->view;
    doc->view = doc->other;
    doc->other = moved;
    doc->view.doc = &doc->doc;                       /* the views moved, not the document */
    doc->other.doc = &doc->doc;
    doc->split_active = !doc->split_active;
}

/* The bar is set where it was placed: two panes from here, or one when it was
 * put at an edge. */
static void ec_split_finish(ec_app *a, ec_document *doc) {
    float at = a->split_placing.at;
    a->split_placing.on = a->split_placing.dragging = false;
    if (at < EC_SPLIT_EDGE || at > 1 - EC_SPLIT_EDGE) {
        if (doc->split) { ec_split_end(doc); ec_app_statusf(a, "The bar is at the edge: the window is one pane again."); }
        else ec_app_statusf(a, "The bar is at the edge: the window is not split.");
        return;
    }
    if (!doc->split) {                               /* the other pane begins where this one is */
        ec_view_start(a, &doc->other, &doc->doc);
        doc->other.caret = doc->other.anchor = doc->view.caret;
        doc->other.top_line = doc->view.top_line;
        doc->other.top_row = doc->view.top_row;
        doc->other.scroll_x = doc->view.scroll_x;
        doc->split = true;
        doc->split_active = false;
    }
    doc->split_at = at;
    ec_panes_sync(doc);
    ec_app_statusf(a, "Split: two panes, each where it is scrolled to. F6 and Shift+F6 go from one to the other; Window > Splitter > Split moves the bar.");
}

void ec_split_command(ec_app *a) {
    ec_document *doc = ec_pane_document(a);
    if (!doc) return;
    if (a->split_placing.on) { ec_split_finish(a, doc); return; }
    if (doc->hex) { ec_app_statusf(a, "The document is shown as its bytes. Edit > Hex Viewer shows its text, which can be split."); return; }
    a->split_placing.on = true;                      /* the bar is shown where it is, or in the middle, and follows the pointer */
    a->split_placing.dragging = false;
    a->split_placing.at = doc->split ? doc->split_at : 0.5f;
    a->editor_focus_request = true;                  /* chosen from a menu: its keys are the bar's */
    ec_app_statusf(a, "Split: move the bar with the pointer or the Up and Down keys. A click or Enter sets it there; Esc leaves the window as it was. At the top or bottom edge there is one pane.");
}

/* the keys while the bar is placed: Up, Down, Enter and Esc */
void ec_split_key(ec_app *a, int key, int mods) {
    ec_document *doc = ec_pane_document(a);
    float step = (mods & CUI_MOD_SHIFT) ? 0.005f : 0.04f;
    if (!doc) { a->split_placing.on = false; return; }
    if (key == CUI_KEY_ESCAPE) {
        a->split_placing.on = a->split_placing.dragging = false;
        ec_app_statusf(a, "The window is left as it was.");
    } else if (key == CUI_KEY_ENTER) ec_split_finish(a, doc);
    else {
        a->split_placing.at += key == CUI_KEY_UP ? -step : step;
        if (a->split_placing.at < 0) a->split_placing.at = 0;
        if (a->split_placing.at > 1) a->split_placing.at = 1;
    }
}

/* Next Pane and Previous Pane: with two panes they are the same move. */
bool ec_split_next(ec_app *a) {
    ec_document *doc = ec_pane_document(a);
    if (!doc) return false;
    if (!doc->split) { ec_app_statusf(a, "The window is not split: Window > Splitter > Split divides it into two panes."); return false; }
    if (!a->split_placing.on) {
        ec_panes_switch(doc);
        ec_view_ensure_visible(&doc->view);
    }
    ec_app_statusf(a, "%s pane.", doc->split_active ? "The lower" : "The upper");
    return true;
}
