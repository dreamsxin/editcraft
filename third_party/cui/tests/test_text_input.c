/* A text widget of the app's own on a canvas: it reports where its caret is,
 * the input method is told, and the caret blinks in step with the wakeups.
 *   cui_test_text_input */
#include <cui/cui.h>
#include <cui/cui_render.h>
#include <stdio.h>

static int checks, failed;
#define CHECK(condition) do { checks++; if (!(condition)) { failed++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static cui_rect told;          /* the caret rectangle given to the platform */
static int told_count;

static void text_input_rect(void *user, cui_rect caret) { (void)user; told = caret; told_count++; }

typedef struct { cui_id canvas; bool reports; } widget;

/* the widget: a focusable canvas that says where its caret is while it has the keyboard */
static void build(cui_ctx *ui, void *user) {
    widget *w = user;
    const cui_canvas_opts opts = { .focusable = true, .component_input = true };
    cui_canvas_ex(ui, "editor", CUI_FILL, CUI_FILL, NULL, NULL, 0, &opts);
    w->canvas = cui_last_id(ui);
    if (w->reports && cui_component_has_input(ui, w->canvas)) cui_text_input(ui, (cui_rect){ 40, 60, 1, 18 });
}

static void run(cui_ctx *ui, widget *w, int frames) {
    for (int i = 0; i < frames; i++) {
        cui_begin_frame(ui, 1.0f / 60.0f);
        build(ui, w);
        cui_end_frame(ui);
    }
}

int main(void) {
    cui_sw_renderer *sw = cui_sw_create();
    cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    widget w;
    cui_set_viewport(ui, 300, 200, 1);
    memset(&w, 0, sizeof w);
    cui_set_platform(ui, &(cui_platform_iface){ .set_text_input_rect = text_input_rect });

    run(ui, &w, 2);
    CHECK(!cui_wants_keyboard(ui));                  /* no widget has the keyboard yet */
    cui_request_component_focus(ui, w.canvas);
    run(ui, &w, 2);
    CHECK(cui_component_has_input(ui, w.canvas));
    CHECK(!cui_wants_keyboard(ui) && told_count == 0);   /* focused, but it has not said so */

    w.reports = true;
    run(ui, &w, 2);
    CHECK(cui_wants_keyboard(ui));
    CHECK(told_count >= 1 && told.x == 40 && told.y == 60 && told.w == 1 && told.h == 18);   /* the platform was told where the caret is */

    /* the caret: solid for half a second after it moved, off until 0.74
     * seconds, on again when the 1.06 second period is over */
    cui_caret_moved(ui);
    CHECK(cui_caret_visible(ui));
    run(ui, &w, 20);                                 /* a third of a second */
    CHECK(cui_caret_visible(ui));
    run(ui, &w, 20);                                 /* two thirds of a second: off */
    CHECK(!cui_caret_visible(ui));
    run(ui, &w, 26);                                 /* 1.1 seconds: one period later */
    CHECK(cui_caret_visible(ui));
    run(ui, &w, 30);                                 /* 1.6 seconds: off again */
    CHECK(!cui_caret_visible(ui));
    cui_caret_moved(ui);
    CHECK(cui_caret_visible(ui));                    /* moving it brings it back at once */

    /* a frame without the call: the keyboard is free again */
    w.reports = false;
    run(ui, &w, 2);
    CHECK(!cui_wants_keyboard(ui));

    cui_destroy(ui);
    cui_sw_destroy(sw);
    printf("%d text input checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
