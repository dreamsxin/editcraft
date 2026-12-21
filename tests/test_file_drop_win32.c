/* Exercise the native file-drop path without showing a window or using
 * global input. Dispatch between frames, just as Explorer does. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include "app/app.h"
#include "test_util.h"

static bool drop(HWND hwnd, const char *first, const char *second) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, first, -1, NULL, 0);
    int m = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, second, -1, NULL, 0);
    if (!n || !m) return false;
    HGLOBAL mem = GlobalAlloc(GHND, sizeof(DROPFILES) + (size_t)(n + m + 1) * sizeof(WCHAR));
    DROPFILES *data = mem ? GlobalLock(mem) : NULL;
    if (!data) { if (mem) GlobalFree(mem); return false; }
    data->pFiles = sizeof *data;
    data->fWide = TRUE;
    data->pt = (POINT){ 120, 180 };
    WCHAR *paths = (WCHAR *)(data + 1);
    MultiByteToWideChar(CP_UTF8, 0, first, -1, paths, n);
    MultiByteToWideChar(CP_UTF8, 0, second, -1, paths + n, m);
    GlobalUnlock(mem);
    if (PostMessageW(hwnd, WM_DROPFILES, (WPARAM)mem, 0)) return true;  /* receiver calls DragFinish */
    GlobalFree(mem);
    return false;
}

int main(void) {
    static ec_app app;
    ec_test_start();
    ec_host_init();
    cui_app *window = cui_app_create(&(cui_app_desc){ .hidden = true, .renderer = CUI_RENDERER_SOFTWARE });
    if (!window) return 1;
    if (strcmp(cui_app_backend(window), "win32")) { cui_app_destroy(window); return 77; }
    HWND hwnd = (HWND)cui_app_native_window(window);
    CHECK(!IsWindowVisible(hwnd) && (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_ACCEPTFILES));
    char *dir = ec_host_private_temp_dir();
    char *first = dir ? ec_path_join(dir, "first file.txt") : NULL;
    char *second = dir ? ec_path_join(dir, "第二份 文件.txt") : NULL;
    char *temp = dir ? ec_path_join(dir, "staging") : NULL;
    bool ready = first && second && temp && ec_host_publish(first, temp, "one", strlen("one"), false) &&
                 ec_host_publish(second, temp, "two", strlen("two"), false);
    CHECK(ready);
    if (ready) {
        ec_app_init(&app, dir);
        ec_file_types_init(NULL, NULL);
        cui_ctx *ui = cui_app_ui(window);
        for (int i = 0; i < 4; i++) {
            if (i == 1) CHECK(drop(hwnd, first, second));
            if (!cui_app_frame(window)) { CHECK(false); break; }
            CHECK(cui_dropped_file_count(ui) == (i == 1 ? 2 : 0));
            ec_app_frame(ui, &app);
            cui_request_wakeup(ui, 0);
        }
        CHECK(app.count == 2 && app.active == 1);
        if (app.count == 2) {
            CHECK_STR(app.docs[0].doc.path, first);
            CHECK_STR(app.docs[1].doc.path, second);
            char *text = ec_doc_slice(&app.docs[1].doc, 0, app.docs[1].doc.len);
            CHECK_STR(text, "two");
            free(text);
        }
        CHECK(!IsWindowVisible(hwnd));
    }
    cui_app_destroy(window);
    if (ready) ec_app_free(&app);
    if (first) ec_host_remove(first);
    if (second) ec_host_remove(second);
    if (dir) CHECK(ec_host_remove_dir(dir));
    free(first); free(second); free(temp); free(dir);
    return TEST_RESULT("file_drop_win32");
}
