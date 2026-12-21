#include "compare_map.h"

#include <math.h>

typedef struct map_mark {
    float begin, end;
    cui_color color;
    bool selected;
} map_mark;

typedef struct map_paint {
    map_mark *marks;
    int count;
} map_paint;

static int map_count(const ec_diff_data *data) {
    if (!data || !data->hunks || (data->stats.old_lines == 0 && data->stats.new_lines == 0)) return 0;
    return data->count;
}

/* Each retained line on either side contributes one unit. In particular a
 * pure insertion/deletion has extent even when the other file is empty. */
static map_mark map_location(const ec_diff_data *data, int index) {
    const cui_diff_hunk *h = &data->hunks[index];
    float total = (float)(data->stats.old_lines + data->stats.new_lines);
    int start = h->old_start + h->new_start;
    cui_color color = !h->old_count ? CUI_COLOR_SUCCESS : !h->new_count ? CUI_COLOR_DANGER : CUI_COLOR_WARNING;
    return (map_mark){ (float)start / total, (float)(start + h->old_count + h->new_count) / total, color, false };
}

/* Leave space for the selection outline at the very first and last lines. */
static cui_rect map_track(cui_rect map) {
    float pad = fminf(5, map.h * 0.25f);
    return (cui_rect){ map.x, map.y + pad, map.w, map.h - 2 * pad };
}

static float map_center(cui_rect track, map_mark mark) {
    return track.y + (mark.begin + mark.end) * 0.5f * track.h;
}

bool ec_compare_map_point(const ec_diff_data *data, int index, cui_rect map, cui_vec2 *point) {
    if (!point || map.w <= 0 || map.h <= 0 || index < 0 || index >= map_count(data)) return false;
    point->x = map.x + map.w * 0.5f;
    point->y = map_center(map_track(map), map_location(data, index));
    return true;
}

/* Keep picking precise even when the minimum paint thickness makes changes
 * overlap on screen. At equal distances prefer the earlier change. */
static int map_nearest(const map_paint *p, float position) {
    for (int i = 0; i < p->count; i++) {
        const map_mark *m = &p->marks[i];
        if (position > m->end) continue;
        if (position >= m->begin || i == 0) return i;
        return position - p->marks[i - 1].end <= m->begin - position ? i - 1 : i;
    }
    return p->count - 1;
}

static void paint_map(cui_ctx *ui, cui_rect rect, void *user) {
    const map_paint *p = user;
    cui_rect track = map_track(rect), selected = {0};
    cui_color color = CUI_TRANSPARENT;
    cui_draw_rect_border(ui, rect, CUI_CORNERS(4), CUI_COLOR_SURFACE_MUTED, CUI_COLOR_BORDER, 1);
    float last = -1;
    for (int i = 0; i < p->count; i++) {
        map_mark m = p->marks[i];
        float h = fmaxf(3, (m.end - m.begin) * track.h);
        cui_rect bar = { track.x + 5, map_center(track, m) - h * 0.5f, track.w - 10, h };
        if (m.selected) { selected = bar; color = m.color; continue; }
        /* Coalesce subpixel clusters only in the paint pass. */
        if (h == 3 && floorf(bar.y) == last) continue;
        last = floorf(bar.y);
        cui_draw_rect(ui, bar, CUI_CORNERS(1), m.color);
    }
    if (selected.h > 0) {
        cui_rect outline = { selected.x - 4, selected.y - 3, selected.w + 8, selected.h + 6 };
        cui_draw_rect_border(ui, outline, CUI_CORNERS(3), CUI_TRANSPARENT, CUI_COLOR_ACCENT_STRONG, 2);
        cui_draw_rect(ui, selected, CUI_CORNERS(1), color);
    }
}

void ec_compare_map(cui_ctx *ui, const ec_diff_data *data, int *current, float height) {
    /* The dialog may free its diff before end_frame. The canvas copies p;
     * the only memory it references is owned by this frame. */
    map_paint p = { .count = map_count(data) };
    if (p.count > 0) {
        p.marks = cui_frame_alloc(ui, (size_t)p.count * sizeof *p.marks);
        if (!p.marks) p.count = 0;
        for (int i = 0; i < p.count; i++) p.marks[i] = map_location(data, i);
    }
    cui_canvas_result r = cui_canvas(ui, "compare map", CUI_PX(22), CUI_PX(height), paint_map, &p, sizeof p);
    if (!current || p.count <= 0) return;
    if (r.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
    if (r.clicked && r.rect.h > 0) {
        cui_rect track = map_track((cui_rect){ .h = r.rect.h }); /* canvas-local mouse */
        *current = map_nearest(&p, (r.mouse.y - track.y) / track.h);
        cui_request_wakeup(ui, 0); /* the adjacent viewer has already been submitted */
    }
    if (*current >= 0 && *current < p.count) p.marks[*current].selected = true;
}
