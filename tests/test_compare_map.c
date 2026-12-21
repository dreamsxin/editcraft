#include "test_util.h"
#include "app/compare_map.h"

#include <cui/cui_render.h>
#include <math.h>
#include <stdlib.h>

enum { WIDTH = 160, HEIGHT = 210, MAP_HEIGHT = 170 };

static void begin_map(cui_ctx *ui, const ec_diff_data *data, int *current) {
    cui_begin_frame(ui, 1.0f / 60.0f);
    cui_row(ui, .pad = 12, .width = CUI_FILL) {
        cui_box(ui, .width = CUI_FILL) {}
        ec_compare_map(ui, data, current, MAP_HEIGHT);
    }
}

static cui_rect frame(cui_ctx *ui, const ec_diff_data *data, int *current) {
    begin_map(ui, data, current);
    cui_end_frame(ui);
    return cui_get_rect(ui, cui_make_id(ui, "compare map"));
}

static void click(cui_ctx *ui, const ec_diff_data *data, int *current, cui_vec2 point, int expected) {
    cui_input_mouse_move(ui, point.x, point.y);
    frame(ui, data, current);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
    frame(ui, data, current);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);
    frame(ui, data, current);
    CHECK(*current == expected);
    if (expected >= 0) CHECK(cui_next_wakeup(ui) == 0);
}

static void check_empty_side(cui_ctx *ui, const char *left, const char *right, int expected) {
    ec_diff_data data;
    char error[160];
    CHECK(ec_diff_build(&data, left, right, NULL, error, sizeof error));
    CHECK(data.count == expected);
    int current = -1;
    cui_rect map = frame(ui, &data, &current);
    CHECK(map.w > 0 && map.h == MAP_HEIGHT);
    cui_vec2 center = { map.x + map.w / 2, map.y + map.h / 2 }, point = {0};
    CHECK(!ec_compare_map_point(&data, -1, map, &point));
    CHECK(!ec_compare_map_point(&data, data.count, map, &point));
    CHECK(!ec_compare_map_point(&data, 0, (cui_rect){0}, &point));
    if (expected) {
        CHECK(ec_compare_map_point(&data, 0, map, &point));
        CHECK(point.x == center.x && point.y == center.y);
    }
    click(ui, &data, &current, center, expected ? 0 : -1);
    ec_diff_free(&data);
}

static bool has_color(cui_ctx *ui, const unsigned char *pixels, cui_vec2 point, cui_color token) {
    int x = (int)point.x, y = (int)point.y;
    if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) return false;
    const unsigned char *pixel = pixels + 4 * (y * WIDTH + x);
    cui_color c = cui_color_of(ui, token);
    return abs(pixel[0] - c.r) <= 1 && abs(pixel[1] - c.g) <= 1 && abs(pixel[2] - c.b) <= 1;
}

static void check_changes(cui_ctx *ui, cui_sw_renderer *sw) {
    ec_diff_data data;
    ec_diff_rules rules = { .ignore_blank = true };
    char error[160];
    CHECK(ec_diff_build(&data, "drop\n\nA\nbefore\nB\n", "A\nafter\nB\nadded\n", &rules, error, sizeof error));
    CHECK(data.count == 3);
    if (data.count != 3) { ec_diff_free(&data); return; }
    int current = -1;
    cui_rect map = frame(ui, &data, &current);
    cui_vec2 points[3] = {0};
    /* Eight retained lines in all. The three intervals are [0,1], [3,5], [7,8]. */
    const float fraction[] = { 0.5f / 8, 4.0f / 8, 7.5f / 8 };
    for (int i = 0; i < data.count; i++) {
        CHECK(ec_compare_map_point(&data, i, map, &points[i]));
        CHECK(fabsf(points[i].y - (map.y + 5 + fraction[i] * (map.h - 10))) < 0.001f);
        click(ui, &data, &current, points[i], i);
    }
    click(ui, &data, &current, (cui_vec2){ points[0].x, map.y + 1 }, 0);
    click(ui, &data, &current, (cui_vec2){ points[0].x, map.y + map.h - 1 }, 2);

    /* Closing the dialog can invalidate both the selected index and the diff
     * after canvas submission. The resulting frame must still show all marks. */
    begin_map(ui, &data, &current);
    ec_diff_free(&data);
    current = -1;
    cui_end_frame(ui);
    static unsigned char pixels[HEIGHT * WIDTH * 4];
    cui_sw_render(sw, cui_get_draw_data(ui), pixels, WIDTH, HEIGHT, WIDTH * 4, CUI_SW_RGBA);
    CHECK(has_color(ui, pixels, points[0], CUI_COLOR_DANGER));
    CHECK(has_color(ui, pixels, points[1], CUI_COLOR_WARNING));
    CHECK(has_color(ui, pixels, points[2], CUI_COLOR_SUCCESS));
    CHECK(has_color(ui, pixels, (cui_vec2){map.x + 2, points[2].y}, CUI_COLOR_ACCENT_STRONG));
}

static void check_intervals(cui_ctx *ui) {
    cui_diff_hunk hunks[] = { {0, 8, 0, 8}, {9, 1, 9, 1} };
    ec_diff_data data = { .hunks = hunks, .count = 2, .stats = { .old_lines = 10, .new_lines = 10 } };
    int current = -1;
    cui_rect map = frame(ui, &data, &current);
    float x = map.x + map.w / 2, y = map.y + 5, h = map.h - 10;
    /* The smaller change's midpoint is closer even inside the large one. */
    click(ui, &data, &current, (cui_vec2){ x, y + h * 0.79f }, 0);
    click(ui, &data, &current, (cui_vec2){ x, y + h * 0.88f }, 1);
    click(ui, &data, &current, (cui_vec2){ x, y + h * 0.82f }, 0);
}

static void check_dense(cui_ctx *ui) {
    enum { COUNT = 512 };
    cui_diff_hunk hunks[COUNT];
    ec_diff_data data = { .hunks = hunks, .count = COUNT, .stats = { .old_lines = COUNT * 2, .new_lines = COUNT * 2 } };
    for (int i = 0; i < COUNT; i++) hunks[i] = (cui_diff_hunk){ 2 * i, 1, 2 * i, 1 };
    int current = -1;
    cui_rect map = frame(ui, &data, &current);
    for (int i = 0; i < 24; i++) {
        int index = i < 2 ? i : (int)ec_test_range(COUNT);
        cui_vec2 point = {0};
        CHECK(ec_compare_map_point(&data, index, map, &point));
        click(ui, &data, &current, point, index);
    }
}

int main(void) {
    ec_test_start();
    cui_sw_renderer *sw = cui_sw_create();
    CHECK(sw);
    if (!sw) return TEST_RESULT("compare_map");
    cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    CHECK(ui);
    if (ui) {
        cui_set_viewport(ui, WIDTH, HEIGHT, 1);
        check_empty_side(ui, "", "", 0);
        check_empty_side(ui, "same", "same", 0);
        check_empty_side(ui, "", "added\n", 1);
        check_empty_side(ui, "removed", "", 1);
        check_changes(ui, sw);
        check_intervals(ui);
        check_dense(ui);
        cui_destroy(ui);
    }
    cui_sw_destroy(sw);
    return TEST_RESULT("compare_map");
}
