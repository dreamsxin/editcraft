/* The app is asked before its window closes: a callback that says no keeps the
 * window open (the app has something to ask first, and closes the window itself
 * with cui_app_quit); one that says yes, or no callback, closes it as before.
 *   cui_test_close_request
 * Windows only: the close request is a message posted to the window. Elsewhere
 * there is nothing to post, and the test says so. */
#ifdef _WIN32
#include <windows.h>
#include <cui/cui.h>
#include <cui/cui_app.h>
#include <stdio.h>

static int checks, failed;
#define CHECK(condition) do { checks++; if (!(condition)) { failed++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static int calls;
static bool answer;
static bool close_requested(void *user) { (void)user; calls++; return answer; }

static bool step(cui_app *app) {                   /* one frame of an empty window */
    if (!cui_app_frame(app)) return false;
    cui_ctx *ui = cui_app_ui(app);
    cui_column(ui, .pad = 16) { cui_text(ui, "close request test"); }
    cui_request_wakeup(ui, 0.05f);                 /* cui_app_frame waits for input when nothing is asked for */
    return true;
}

/* the window's close request, then up to `frames` frames: false once the loop has ended */
static bool goes_on(cui_app *app, int frames) {
    HWND w = (HWND)cui_app_native_window(app);
    CHECK(w != NULL);
    PostMessageW(w, WM_CLOSE, 0, 0);
    for (int i = 0; i < frames; i++) if (!step(app)) return false;
    return true;
}

static cui_app *open(void) {
    return cui_app_create(&(cui_app_desc){ .title = "close request", .hidden = true, .renderer = CUI_RENDERER_SOFTWARE });
}

int main(void) {
    cui_app *app = open();
    CHECK(app != NULL && step(app));
    cui_app_set_close_callback(app, close_requested, NULL);
    answer = false;
    CHECK(goes_on(app, 3) && calls == 1);          /* said no: the window stays */
    CHECK(step(app));
    answer = true;
    CHECK(!goes_on(app, 3) && calls == 2);         /* said yes: the loop ends */
    cui_app_destroy(app);

    app = open();                                   /* as before there was a callback */
    CHECK(app != NULL && step(app) && !goes_on(app, 3));
    cui_app_destroy(app);

    printf("%d close request checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
#else
#include <stdio.h>
int main(void) { printf("close request checks: skipped here (the close request is posted on Windows)\n"); return 0; }
#endif
