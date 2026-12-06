/* EditCraft: the program. It brings the application (ec_app) together with a
 * window of the interface library and the services of the platform.
 *
 *   editcraft [--inspect-file PATH [--inspect-text]] [--] [file ...]
 *
 * The documents of the last session are opened first, as EditPlus does with
 * its "Reload working files on startup"; the files of the command line follow. */
#include "app/app.h"
#include "app/host.h"

#include <cui/cui.h>
#include <cui/cui_app.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The window and its dialogs, which the interface library does not draw. */
static bool pick_file(ec_app *a, bool saving, char *path, size_t cap) {
    (void)a;
    return cui_app_file_dialog(NULL, &(cui_file_dialog_opts){
        .kind = saving ? CUI_FILE_SAVE : CUI_FILE_OPEN,
        .title = saving ? "Save As" : "Open",
        .filter_name = "Text files",
        .filter = "txt;log;md;c;h;cpp;hpp;py;js;html;css;json;ini;xml;ctl",
        .default_name = saving ? "Untitled.txt" : NULL,
    }, path, cap);
}

static void set_title(ec_app *a, const char *title) {
    (void)a;
    cui_app_set_title(NULL, title);
}

static void quit(ec_app *a) {
    (void)a;
    cui_app_quit(NULL);
}

static cui_app *the_window;        /* the full screen works on the window's native handle, reached through it */

/* View > Full Screen: the window covers its monitor, or is back where it was */
static void full_screen(ec_app *a, bool on) {
    (void)a;
    ec_host_full_screen(cui_app_native_window(the_window), on);
}

/* The window's close button: the documents are asked about as File > Exit does */
static bool close_requested(void *user) { return ec_app_close_requested(user); }

int main(int argc, char **argv) {
    ec_app a;
    char **args;
    cui_app *app;
    cui_window_placement *placement;
    char *config;
    const char *inspect_path = NULL;
    bool inspect_text = false;
    int first_file = 1;

    ec_host_init();
    args = ec_host_args(argc, argv);
    if (args) {
        for (; args[first_file] && args[first_file][0] == '-'; first_file++) {
            const char *arg = args[first_file];
            if (strcmp(arg, "--") == 0) { first_file++; break; }
            if (strcmp(arg, "--inspect-file") == 0 && !inspect_path && args[first_file + 1] && args[first_file + 1][0] != '-') {
                inspect_path = args[++first_file];
            } else if (strcmp(arg, "--inspect-text") == 0) inspect_text = true;
            else {
                fputs("Usage: editcraft [--inspect-file PATH [--inspect-text]] [--] [file ...]\n", stderr);
                return 2;
            }
        }
    }
    if (inspect_text && !inspect_path) { fputs("--inspect-text requires --inspect-file.\n", stderr); return 2; }
    config = ec_host_config_dir(args && args[0] ? args[0] : NULL);
    ec_app_init(&a, config);
    free(config);
    if (inspect_path && !ec_inspect_start(&a.inspect, inspect_path, inspect_text)) {
        fputs("Cannot create inspection snapshot. Choose a new file in an existing directory.\n", stderr);
        ec_app_free(&a);
        return 2;
    }
    {                                           /* the syntax files: the user's, then the ones that come with the program */
        char *exe = ec_host_exe_dir();
        ec_file_types_init(a.config_dir, exe);
        free(exe);
    }
    a.pick_file = pick_file;
    a.set_title = set_title;
    a.quit = quit;
    a.full_screen = full_screen;

    /* the documents of the last session, then the files asked for */
    ec_session_load(&a);
    if (args) {
        for (int i = first_file; args[i]; i++) if (args[i][0]) ec_app_open(&a, args[i]);
    }
    if (a.count == 0 && a.prefs.create_document) ec_app_new(&a);

    placement = a.placement.width > 0 && a.placement.height > 0 ? &a.placement : NULL;   /* where the window was */
    app = cui_app_create(&(cui_app_desc){
        .title = "EditCraft", .width = 1100, .height = 720, .min_width = 520, .min_height = 320, .placement = placement,
    });
    if (!app) {
        fprintf(stderr, "EditCraft: the window could not be opened.\n");
        ec_app_free(&a);
        return 1;
    }
    the_window = app;
    cui_app_set_close_callback(app, close_requested, &a);   /* unsaved documents are asked about before the window goes */
    a.font_fallback = ec_host_font(cui_app_ui(app));   /* a font for the scripts the built-in ones lack */
    ec_app_font_restore(&a, cui_app_ui(app));           /* the font the last start was left with, if it was not the built-in one */

    while (cui_app_frame(app)) {
        /* CUI presents the previous frame before returning. */
        if (a.inspect.pending) ec_inspect_flush(&a);
        ec_app_frame(cui_app_ui(app), &a);
    }

    cui_app_placement(app, &a.placement);        /* for the next start */
    ec_session_save(&a);
    cui_app_destroy(app);
    ec_app_free(&a);
    return 0;
}
