#include "app/compare_preview.h"
#include "app/compare_map.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* Only the visible rows are materialized. The dialog may discard both source
 * documents and the diff between canvas submission and the paint callback. */
enum { CONTEXT_LINES = 2, ROW_HEIGHT = 20, WINDOW_BYTES = 192 };

typedef struct preview_cell {
    int number; /* one-based, zero for the missing half of a change */
    size_t begin, length;
    char text[3 * (WINDOW_BYTES + 4)], eol[5]; /* a tab becomes a visible arrow */
    bool earlier, later;
} preview_cell;

typedef struct preview_row {
    preview_cell cell[2];
    bool changed;
} preview_row;

typedef struct preview_page {
    preview_row *rows;
    int count;
    cui_id wheel;
} preview_page;

static int lesser(int a, int b) { return a < b ? a : b; }
static int greater(int a, int b) { return a > b ? a : b; }

/* The adjacent hunks bound the equal runs: never present another change as
 * context. The synthetic final line after a terminator isn't in data->lines. */
static void read_cell(preview_cell *cell, const ec_doc *doc, int line) {
    size_t index = (size_t)line;
    int term = ec_doc_line_term(doc, index);
    cell->number = line + 1;
    cell->begin = ec_doc_line_start(doc, index);
    cell->length = ec_doc_line_end(doc, index) - (size_t)term - cell->begin;
    const char *name = term == 2 ? "CRLF" : !term ? "EOF" :
                       ec_doc_char(doc, cell->begin + cell->length) == '\r' ? "CR" : "LF";
    memcpy(cell->eol, name, strlen(name) + 1);
}

static size_t read_rows(preview_page *page, const ec_doc *left, const ec_doc *right,
                        const cui_diff_hunk *h, int first, int block, bool changed) {
    size_t longest = 0;
    for (int i = 0; i < page->count; i++) {
        preview_row *row = &page->rows[i];
        int at = first + i; /* negative above the block */
        row->changed = changed && at >= 0 && at < block;
        for (int side = 0; side < 2; side++) {
            int start = side ? h->new_start : h->old_start;
            int count = side ? h->new_count : h->old_count;
            if (at >= count && at < block) continue;
            int line = start + at - (at >= block ? block - count : 0);
            preview_cell *cell = &row->cell[side];
            read_cell(cell, side ? right : left, line);
            if (cell->length > longest) longest = cell->length;
        }
    }
    return longest;
}

/* Search just the first clipped replacement pair on this page. A contiguous
 * chunk can be compared in place; at most one chunk per side spans the gap. */
static void locate_change(cui_ctx *ui, ec_compare_preview *s, const preview_page *page,
                          const ec_doc *left, const ec_doc *right, size_t span) {
    enum { CHUNK = 4096, BUDGET = 256 * 1024 };
    if (s->located) return;
    s->located = true;
    for (int i = 0; i < page->count; i++) {
        const preview_row *row = &page->rows[i];
        const preview_cell *a = &row->cell[0], *b = &row->cell[1];
        if (!row->changed || !a->number || !b->number || (a->length <= span && b->length <= span)) continue;
        size_t limit = a->length < b->length ? a->length : b->length;
        size_t end = s->matched + BUDGET;
        while (s->matched < limit && s->matched < end) {
            char ax[CHUNK + 1], bx[CHUNK + 1];
            const char *x = ax, *y = bx;
            size_t n = limit - s->matched;
            if (n > CHUNK) n = CHUNK;
            size_t pa = a->begin + s->matched, pb = b->begin + s->matched;
            if (!ec_doc_view(left, pa, pa + n, &x)) ec_doc_copy(left, pa, pa + n, ax, sizeof ax);
            if (!ec_doc_view(right, pb, pb + n, &y)) ec_doc_copy(right, pb, pb + n, bx, sizeof bx);
            if (memcmp(x, y, n)) {
                size_t j = 0;
                while (j < n && x[j] == y[j]) j++;
                s->matched += j;
                break;
            }
            s->matched += n;
        }
        if (s->matched == end && end < limit) {
            s->located = false;
            cui_request_wakeup(ui, 0);
        } else if (s->matched + 4 > span) { /* Keep the line start if the changed character already fits. */
            s->offset = s->matched - span / 2;
        }
        break;
    }
}

/* Move both ends back to scalar boundaries. Adjacent windows overlap, so a
 * character that straddles the right edge always appears on the next page. */
static void excerpt(preview_cell *cell, const ec_doc *doc, size_t offset, size_t span) {
    if (!cell->number) return;
    size_t last = cell->length > span ? cell->length - span : 0;
    size_t start = offset < last ? offset : last;
    size_t stop = start + span;
    cell->earlier = start > 0;
    cell->later = stop < cell->length;
    if (start) start = ec_doc_prev(doc, cell->begin + start + 1) - cell->begin;
    if (cell->later) stop = ec_doc_prev(doc, cell->begin + stop + 1) - cell->begin;
    else stop = cell->length;
    char raw[WINDOW_BYTES + 4], *out = cell->text;
    ec_doc_copy(doc, cell->begin + start, cell->begin + stop, raw, sizeof raw);
    for (size_t i = 0; i < stop - start; i++) {
        if (raw[i] == '\t') {
            memcpy(out, "→", 3);
            out += 3;
        } else *out++ = raw[i];
    }
    *out = 0;
}

static void paint_cell(cui_ctx *ui, cui_rect r, const preview_row *row, int side) {
    const preview_cell *cell = &row->cell[side];
    cui_color muted = CUI_COLOR_TEXT_SECONDARY;
    float y = r.y + 2;
    if (!cell->number) {
        cui_draw_rect(ui, r, CUI_CORNERS(0), CUI_COLOR_SURFACE_MUTED);
        cui_draw_text(ui, CUI_FONT_MONO, 12, (cui_vec2){r.x + 36, y}, muted, "-", 1);
        return;
    }
    if (row->changed) {
        cui_color mark = row->cell[1 - side].number ? CUI_COLOR_WARNING : side ? CUI_COLOR_SUCCESS : CUI_COLOR_DANGER;
        cui_draw_rect(ui, r, CUI_CORNERS(0), cui_alpha(cui_color_of(ui, mark), 0.16f));
        cui_draw_rect(ui, (cui_rect){r.x, r.y, 3, r.h}, CUI_CORNERS(0), mark);
    }
    char number[16];
    snprintf(number, sizeof number, "%6d", cell->number);
    cui_draw_text(ui, CUI_FONT_MONO, 11, (cui_vec2){r.x + 6, y + 1}, muted, number, -1);
    cui_draw_text(ui, CUI_FONT_MONO, 11, (cui_vec2){r.x + r.w - 34, y + 1}, muted, cell->eol, -1);
    if (cell->earlier) cui_draw_text(ui, CUI_FONT_BODY, 12, (cui_vec2){r.x + 50, y}, muted, "…", -1);
    if (cell->later) cui_draw_text(ui, CUI_FONT_BODY, 12, (cui_vec2){r.x + r.w - 50, y}, muted, "…", -1);
    cui_push_clip(ui, (cui_rect){r.x + 64, r.y, r.w - 116, r.h});
    cui_draw_text(ui, CUI_FONT_MONO, 12, (cui_vec2){r.x + 64, y}, CUI_COLOR_FOREGROUND, cell->text, -1);
    cui_pop_clip(ui);
}

static void paint_page(cui_ctx *ui, cui_rect rect, void *user) {
    const preview_page *page = user;
    cui_wheel_region(ui, page->wheel, rect);
    cui_draw_rect(ui, rect, CUI_CORNERS(3), CUI_COLOR_SURFACE);
    cui_push_clip(ui, rect);
    if (!page->count) {
        cui_draw_text(ui, CUI_FONT_BODY, 12, (cui_vec2){rect.x + 10, rect.y + 4}, CUI_COLOR_TEXT_SECONDARY,
                      "Both files are empty.", -1);
    } else {
        float w = rect.w * 0.5f;
        for (int i = 0; i < page->count; i++) {
            cui_rect r = {rect.x, rect.y + 1 + (float)i * ROW_HEIGHT, w, ROW_HEIGHT};
            paint_cell(ui, r, &page->rows[i], 0);
            r.x += w;
            paint_cell(ui, r, &page->rows[i], 1);
        }
        cui_draw_rect(ui, (cui_rect){rect.x + w, rect.y, 1, rect.h}, CUI_CORNERS(0), CUI_COLOR_BORDER);
    }
    cui_pop_clip(ui);
    cui_draw_rect_border(ui, rect, CUI_CORNERS(3), CUI_TRANSPARENT, CUI_COLOR_BORDER, 1);
}

static void page_controls(cui_ctx *ui, ec_compare_preview *s, cui_id wheel, int visible, int total) {
    int last = greater(0, total - visible);
    int first = lesser(s->first, last);
    cui_vec2 delta;
    if (cui_wheel_take(ui, wheel, &delta) && delta.y != 0)
        first = lesser(last, greater(0, first + (delta.y > 0 ? -1 : 1)));
    if (cui_button(ui, "Page Up", .size = CUI_SIZE_SM, .disabled = first == 0)) first = greater(0, first - visible);
    if (last > visible * 4) {
        float pos = (float)first;
        if (cui_slider(ui, "##preview rows", &pos, 0, (float)last, .step = 1, .width = CUI_PX(60))) first = (int)pos;
    }
    if (cui_button(ui, "Page Down", .size = CUI_SIZE_SM, .disabled = first == last)) first = lesser(last, first + visible);
    if (s->first != first) {
        *s = (ec_compare_preview){ .selection = s->selection, .first = first };
        cui_request_wakeup(ui, 0);
    }
}

static void excerpt_controls(cui_ctx *ui, ec_compare_preview *s, size_t span, size_t longest) {
    size_t last = longest > span ? longest - span : 0;
    size_t step = span - 3;
    if (s->offset > last) s->offset = last;
    size_t offset = s->offset;
    if (cui_button(ui, "Earlier", .size = CUI_SIZE_SM, .disabled = !offset, .tooltip = "Previous line excerpt"))
        offset = offset > step ? offset - step : 0;
    if (last > step * 4) {
        float pos = (float)offset;
        if (cui_slider(ui, "##preview bytes", &pos, 0, (float)last, .step = 1, .width = CUI_PX(60))) offset = (size_t)pos;
    }
    if (cui_button(ui, "Later", .size = CUI_SIZE_SM, .disabled = offset == last, .tooltip = "Next line excerpt"))
        offset = offset + step < last ? offset + step : last;
    if (s->offset != offset) {
        s->offset = offset;
        s->located = true; /* never override a manual jump with a pending seek */
        cui_request_wakeup(ui, 0);
    }
}

void ec_compare_preview_draw(cui_ctx *ui, ec_compare_preview *state, const ec_doc *left, const ec_doc *right,
                             const ec_diff_data *data, int *current, float height) {
    if (data->count && (*current < 0 || *current >= data->count)) *current = 0;
    int selection = data->count ? *current + 1 : 0;
    if (state->selection != selection) *state = (ec_compare_preview){ .selection = selection };
    float controls = cui_theme_get(ui)->control_sm;
    float body = fmaxf(1, height - controls - 4);
    int visible = greater(1, (int)((body - 2) / ROW_HEIGHT));
    cui_diff_hunk h = {0, data->lines[0], 0, data->lines[1]};
    int before = 0, after = 0;
    if (selection) {
        h = data->hunks[*current];
        int prev = 0, next = data->lines[0];
        if (*current > 0) {
            const cui_diff_hunk *p = &data->hunks[*current - 1];
            prev = p->old_start + p->old_count;
        }
        if (selection < data->count) next = data->hunks[selection].old_start;
        /* Use spare space for nearby matching lines, without crossing a hunk. */
        int spare = greater(0, visible - greater(h.old_count, h.new_count));
        int lead = greater(CONTEXT_LINES, spare / 2);
        before = lesser(lesser(lead, (visible - 1) / 2), h.old_start - prev);
        after = lesser(greater(CONTEXT_LINES, spare - before), next - h.old_start - h.old_count);
    }
    int block = greater(h.old_count, h.new_count), total = before + block + after;
    preview_page page = { .count = lesser(total, visible), .wheel = cui_make_id(ui, "preview wheel") };
    float width = cui_get_rect(ui, cui_make_id(ui, "compare preview")).w;
    if (width <= 0) width = cui_viewport_size(ui).x - 120;
    float advance = cui_measure_text(ui, CUI_FONT_MONO, 12, "M", 1).width;
    size_t span = (size_t)lesser(WINDOW_BYTES, greater(6, (int)((width * 0.5f - 116) / fmaxf(1, advance)) - 3));
    if (page.count) page.rows = cui_frame_alloc(ui, (size_t)page.count * sizeof *page.rows);
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(height), .gap = 6) {
        cui_column(ui, .width = CUI_FILL, .height = CUI_PX(height), .gap = 4) {
            cui_row(ui, .width = CUI_FILL, .height = CUI_PX(controls), .align = CUI_ALIGN_CENTER, .gap = 4) {
                page_controls(ui, state, page.wheel, visible, total);
                size_t longest = 0;
                if (page.rows) {
                    longest = read_rows(&page, left, right, &h, state->first - before, block, selection != 0);
                    locate_change(ui, state, &page, left, right, span);
                }
                char status[96];
                const char *result = selection ? "" : "No differences.  ";
                if (!state->located && page.rows) snprintf(status, sizeof status, "Excerpt: locating change...");
                else if (longest > span) {
                    if (state->offset > longest - span) state->offset = longest - span;
                    snprintf(status, sizeof status, "%sExcerpt +%zu B", result, state->offset);
                } else if (total) snprintf(status, sizeof status, "%sRows %d-%d / %d", result, state->first + 1,
                                           state->first + page.count, total);
                else snprintf(status, sizeof status, "%s", result);
                cui_text(ui, status, .size = 12, .width = CUI_FILL, .align = CUI_TEXT_CENTER, .nowrap = true);
                excerpt_controls(ui, state, span, longest);
            }
            if (page.count && !page.rows) {
                cui_text(ui, "Not enough memory for this preview.", .color = CUI_COLOR_DANGER);
            } else {
                for (int i = 0; i < page.count; i++) {
                    excerpt(&page.rows[i].cell[0], left, state->offset, span);
                    excerpt(&page.rows[i].cell[1], right, state->offset, span);
                }
                cui_canvas(ui, "compare preview", CUI_FILL, CUI_PX(body), paint_page, &page, sizeof page);
            }
        }
        ec_compare_map(ui, data, current, height);
    }
}
