/* EditCraft: the program. It brings the application (ec_app) together with a
 * window of the interface library and the services of the platform.
 *
 *   editcraft [--inspect-file PATH [--inspect-text]] [-pi INI] [-pr NAME | -pl NAME] [--] [file ...]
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
    char common[EC_FILE_TYPE_MAX * EC_FILE_TYPE_EXTS_MAX];
    size_t length = saving ? 0 : ec_file_types_common_filter(common, sizeof common);
    size_t pattern = 0;
    char *end = common;
    if (length && length < sizeof common) {
        for (char *ext = common; *ext;) {
            char *separator = strchr(ext, ';');
            size_t n = separator ? (size_t)(separator - ext) : strlen(ext);
            if (pattern + n + 3 >= 390) break;       /* CUI's native wildcard list is bounded */
            pattern += n + 3;
            end = ext + n;
            ext = separator ? separator + 1 : end;
        }
        *end = 0;
    }
    return cui_app_file_dialog(NULL, &(cui_file_dialog_opts){
        .kind = saving ? CUI_FILE_SAVE : CUI_FILE_OPEN,
        .title = saving ? "Save As" : "Open",
        .filter_name = saving ? "Text files" : pattern ? "Common Files" : NULL,
        .filter = saving ? "txt;log;md;c;h;cpp;hpp;py;js;html;css;json;ini;xml;ctl" : pattern ? common : NULL,
        .default_name = saving ? "Untitled.txt" : NULL,
    }, path, cap);
}

static bool pick_project(ec_app *a, char *path, size_t cap) {
    (void)a;
    return cui_app_file_dialog(NULL, &(cui_file_dialog_opts){
        .kind = CUI_FILE_OPEN, .title = "Project INI File", .filter_name = "Project files", .filter = "ini",
    }, path, cap);
}

static bool pick_workspace(ec_app *a, bool saving, char *path, size_t cap) {
    (void)a;
    return cui_app_file_dialog(NULL, &(cui_file_dialog_opts){
        .kind = saving ? CUI_FILE_SAVE : CUI_FILE_OPEN,
        .title = saving ? "Export Workspace" : "Import Workspace",
        .filter_name = "Workspace files",
        .filter = "ini",
        .default_name = saving ? "Workspace.ini" : NULL,
    }, path, cap);
}

static bool pick_folder(ec_app *a, char *path, size_t cap) {
    (void)a;
    return cui_app_file_dialog(NULL, &(cui_file_dialog_opts){
        .kind = CUI_FILE_FOLDER, .title = "Select Directory",
    }, path, cap);
}

/* Tools > Record > Export / Import Recording */
static bool pick_recording(ec_app *a, bool saving, char *path, size_t cap) {
    (void)a;
    return cui_app_file_dialog(NULL, &(cui_file_dialog_opts){
        .kind = saving ? CUI_FILE_SAVE : CUI_FILE_OPEN,
        .title = saving ? "Export Recording" : "Import Recording",
        .filter_name = "Keystroke recordings",
        .filter = "mac",
        .default_name = saving ? "Recording.mac" : NULL,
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

/* Window > Others > Always on Top */
static bool stay_on_top(ec_app *a, bool on) {
    (void)a;
    return ec_host_stay_on_top(cui_app_native_window(the_window), on);
}

/* Window > Others > Minimize as Tray Icon: whether the window is minimized now, and the tray itself */
static bool window_minimized(ec_app *a) {
    (void)a;
    return cui_app_window_state(the_window) == CUI_WINDOW_MINIMIZED;
}

static bool window_tray(ec_app *a, bool on) {
    (void)a;
    return ec_host_tray(cui_app_native_window(the_window), on);
}

/* File > Others > Properties: the system's property sheet of the file. It
 * runs a loop of its own: the input state is as stale as after a file dialog. */
static bool file_properties(ec_app *a, const char *path) {
    bool shown = ec_host_file_properties(cui_app_native_window(the_window), path);
    (void)a;
    cui_ctx *ui = cui_app_ui(the_window);
    cui_input_focus(ui, false);
    cui_input_focus(ui, true);
    cui_input_mouse_leave(ui);
    cui_request_redraw(ui);
    return shown;
}

/* The window's close button: the documents are asked about as File > Exit does */
static bool close_requested(void *user) { return ec_app_close_requested(user); }

/* Search > Go to URL and Ctrl+double-click: the system's browser or mail program */
static void open_url(ec_app *a, const char *url) {
    (void)a;
    ec_host_open_url(url);
}

/* View in Browser: the browser the Tools page names, else the system's own */
static void open_in_browser(ec_app *a, const char *program, const char *url) {
    (void)a;
    ec_host_run_program(program, url);
}

/* Printer Setup (the Print page, the Print dialog): the system's own dialog */
static bool print_setup(ec_app *a) {
    (void)a;
    return ec_host_print_setup(cui_app_native_window(the_window));
}

int main(int argc, char **argv) {
    ec_app a;
    char **args;
    cui_app *app;
    cui_window_placement *placement;
    char *exe, *program, *config;
    const char *inspect_path = NULL;
    const char *project_ini = NULL, *project_name = NULL;
    bool load_project = false;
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
            else if (!strcmp(arg, "-pi") && args[first_file + 1] && !project_ini) project_ini = args[++first_file];
            else if ((!strcmp(arg, "-pr") || !strcmp(arg, "-pl")) && args[first_file + 1] && !project_name) {
                load_project = !strcmp(arg, "-pl");
                project_name = args[++first_file];
            } else {
                fputs("Usage: editcraft [--inspect-file PATH [--inspect-text]] [-pi INI] [-pr NAME | -pl NAME] [--] [file ...]\n", stderr);
                return 2;
            }
        }
    }
    if (inspect_text && !inspect_path) { fputs("--inspect-text requires --inspect-file.\n", stderr); return 2; }
    exe = ec_host_exe_dir();
    /* The host locates portable config by stripping the program's name. Use
     * the executable directory when known, including when launched from PATH. */
    program = exe && *exe && strcmp(exe, ".") != 0 ? ec_path_join(exe, "editcraft") : NULL;
    config = ec_host_config_dir(program ? program : (args && args[0] ? args[0] : NULL));
    free(program);
    ec_app_init(&a, config);
#ifdef _WIN32
    a.preferences.associate_in_explorer = ec_file_types_apply_explorer;
#endif
    free(config);
    if (inspect_path && !ec_inspect_start(&a.inspect, inspect_path, inspect_text)) {
        fputs("Cannot create inspection snapshot. Choose a new file in an existing directory.\n", stderr);
        ec_app_free(&a);
        free(exe);
        return 2;
    }
    ec_file_types_init_paths(a.config_dir, ec_directories_syntax(&a.directories), exe);
    free(exe);
    a.pick_file = pick_file;
    a.pick_workspace = pick_workspace;
    a.pick_project = pick_project;
    a.pick_folder = pick_folder;
    a.pick_recording = pick_recording;
    a.set_title = set_title;
    a.quit = quit;
    a.full_screen = full_screen;
    a.open_url = open_url;
    a.open_in_browser = open_in_browser;
    a.print_setup = print_setup;

    /* the documents of the last session, then the files asked for */
    ec_session_load(&a);
    if ((project_ini || project_name) && !ec_projects_start(&a, project_ini, project_name, load_project)) {
        fprintf(stderr, "Could not select project: %s\n", a.status);
        ec_app_free(&a);
        return 2;
    }
    if (args) {
        for (int i = first_file; args[i]; i++) if (args[i][0]) ec_app_open(&a, args[i]);
    }
    if (a.count == 0 && a.prefs.create_document) ec_app_new(&a);
    const char *directory_error = ec_directories_startup_error(&a.directories);
    if (directory_error) ec_app_statusf(&a, "%s", directory_error);

    placement = a.placement.width > 0 && a.placement.height > 0 ? &a.placement : NULL;   /* where the window was */
    app = cui_app_create(&(cui_app_desc){
        .theme = a.prefs.colors.dark ? CUI_THEME_DARK : CUI_THEME_LIGHT,
        .follow_system_theme = a.prefs.colors.follow_system,
        .title = "EditCraft", .width = 1100, .height = 720, .min_width = 520, .min_height = 320, .placement = placement,
    });
    if (!app) {
        fprintf(stderr, "EditCraft: the window could not be opened.\n");
        ec_app_free(&a);
        return 1;
    }
    the_window = app;
    if (!strcmp(cui_app_backend(app), "win32")) {
        if (ec_host_can_stay_on_top()) a.stay_on_top = stay_on_top;
        if (ec_host_can_tray()) {
            a.window_minimized = window_minimized;
            a.window_tray = window_tray;
        }
        a.file_properties = file_properties;
    }
    cui_app_set_close_callback(app, close_requested, &a);   /* unsaved documents are asked about before the window goes */
    a.font_fallback = ec_host_font(cui_app_ui(app));   /* a font for the scripts the built-in ones lack */
    ec_app_font_restore(&a, cui_app_ui(app));           /* the font the last start was left with, if it was not the built-in one */
    ec_window_start(&a);                                /* what the session asks of the window: Always on Top */

    while (cui_app_frame(app)) {
        /* CUI presents the previous frame before returning. */
        if (a.inspect.pending) ec_inspect_flush(&a);
        ec_app_frame(cui_app_ui(app), &a);
    }

    cui_app_placement(app, &a.placement);        /* for the next start */
    ec_host_tray(NULL, false);                   /* the window ends in the tray: its icon goes with it, the window is not shown again */
    ec_session_save(&a);
    cui_image_destroy(cui_app_ui(app), a.wordmark);
    cui_app_destroy(app);
    ec_app_free(&a);
    return 0;
}
