/* EditCraft: the program. It brings the application (ec_app) together with a
 * window of the interface library and the services of the platform.
 *
 *   editcraft [file ...]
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
        .filter = "txt;log;md;c;h;cpp;hpp;py;js;html;css;json;ini;xml",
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

int main(int argc, char **argv) {
    ec_app a;
    char **args;
    cui_app *app;
    cui_window_placement *placement;
    int files = 0;

    ec_host_init();
    args = ec_host_args(argc, argv);
    ec_app_init(&a, ec_host_config_dir(args && args[0] ? args[0] : NULL));
    {                                           /* the syntax files: the user's, then the ones that come with the program */
        char *exe = ec_host_exe_dir();
        ec_file_types_init(a.config_dir, exe);
        free(exe);
    }
    a.pick_file = pick_file;
    a.set_title = set_title;
    a.quit = quit;

    /* the documents of the last session, then the files asked for */
    if (args) {
        for (int i = 1; args[i]; i++) if (args[i][0] && args[i][0] != '-') files++;
    }
    if (!ec_session_load(&a) && files == 0) ec_app_new(&a);   /* nothing to show: an empty document */
    if (args) {
        for (int i = 1; args[i]; i++) if (args[i][0] && args[i][0] != '-') ec_app_open(&a, args[i]);
    }
    if (a.count == 0) ec_app_new(&a);

    placement = a.placement.width > 0 && a.placement.height > 0 ? &a.placement : NULL;   /* where the window was */
    app = cui_app_create(&(cui_app_desc){
        .title = "EditCraft", .width = 1100, .height = 720, .min_width = 520, .min_height = 320, .placement = placement,
    });
    if (!app) {
        fprintf(stderr, "EditCraft: the window could not be opened.\n");
        ec_app_free(&a);
        return 1;
    }
    ec_host_font(cui_app_ui(app));               /* a font for the scripts the built-in ones lack */

    while (cui_app_frame(app)) ec_app_frame(cui_app_ui(app), &a);

    cui_app_placement(app, &a.placement);        /* for the next start */
    ec_session_save(&a);
    cui_app_destroy(app);
    ec_app_free(&a);
    return 0;
}
