/* An input that asks for select_all has its whole text selected on the frame
 * it takes the keyboard: typing replaces the text. One that asks for autofocus
 * alone keeps its text, with the caret in front of it.
 *   cui_test_text_select_all */
#include <cui/cui.h>
#include <cui/cui_render.h>
#include <stdio.h>
#include <string.h>

static int checks, failed;
#define CHECK(condition) do { checks++; if (!(condition)) { failed++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static char text[32];
static bool select_all;        /* which of the two inputs is built */

static void build(cui_ctx *ui) {
    if (select_all) cui_input(ui, "field", text, sizeof text, .autofocus = true, .select_all = true);
    else cui_input(ui, "field", text, sizeof text, .autofocus = true);
}

static void run(cui_ctx *ui, int frames) {
    for (int i = 0; i < frames; i++) {
        cui_begin_frame(ui, 1.0f / 60.0f);
        build(ui);
        cui_end_frame(ui);
    }
}

/* one input of the given kind, with "1" in it; returns what typing made of it */
static const char *typed(const char *typed_text) {
    cui_sw_renderer *sw = cui_sw_create();
    cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    cui_set_viewport(ui, 300, 200, 1);
    strcpy(text, "1");
    run(ui, 2);
    CHECK(cui_wants_keyboard(ui));
    cui_input_text(ui, typed_text);
    run(ui, 2);
    cui_destroy(ui);
    cui_sw_destroy(sw);
    return text;
}

int main(void) {
    select_all = true;
    CHECK(strcmp(typed("3"), "3") == 0);            /* in place of the "1" */
    select_all = false;
    CHECK(strcmp(typed("3"), "31") == 0);           /* in front of it: as without the option */

    printf("%d text select all checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
