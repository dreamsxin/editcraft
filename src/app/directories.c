#include "app/app.h"
#include "app/host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Leave room for the longest path the session builds below the INI directory. */
#define EC_INI_DIR_MAX (EC_PATH_MAX - sizeof "/recover/session.ini.tmp")
#define EC_DIRECTORIES_FILE "directories.ini"

enum { EC_DIR_IDLE, EC_DIR_BROWSE_INI, EC_DIR_BROWSE_SYNTAX, EC_DIR_SAVE };

static bool ec_directory_text(const char *path, size_t cap) {
    size_t n = strlen(path);
    return n < cap && !strpbrk(path, "\r\n\t") && ec_utf8_valid(path, n);
}

static bool ec_directory_absolute(const char *path) {
#ifdef _WIN32
    size_t n = strlen(path);
    return n >= 3 && ((path[1] == ':' && (path[2] == '/' || path[2] == '\\')) ||
                      (strchr("/\\", path[0]) && strchr("/\\", path[1])));
#else
    return path[0] == '/';
#endif
}

static bool ec_first_entry(const char *name, bool directory, void *user) {
    (void)name;
    (void)directory;
    (void)user;
    return false;
}

static bool ec_directory_readable(const char *path) {
    return ec_host_list(path, ec_first_entry, NULL);
}

static char *ec_directory_line(char **next, const char *prefix) {
    size_t n = strlen(prefix);
    if (strncmp(*next, prefix, n) != 0) return NULL;
    char *value = *next + n;
    char *end = strchr(value, '\n');
    if (!end) return NULL;
    *next = end + 1;
    if (end > value && end[-1] == '\r') end--;
    *end = 0;
    return value;
}

static bool ec_directories_read(ec_directories *d, const char *path) {
    char data[2 * EC_PATH_MAX + 48];
    ec_host_stamp stamp;
    if (!ec_host_file_stamp(path, &stamp)) return !ec_host_exists(path);
    if (stamp.size >= sizeof data) return false;
    FILE *file = ec_host_open_read(path);
    if (!file) return false;
    size_t n = fread(data, 1, sizeof data, file);
    bool ok = n < sizeof data && !ferror(file) && !memchr(data, 0, n);
    fclose(file);
    if (!ok) return false;
    data[n] = 0;
    char *next = data;
    char *section = ec_directory_line(&next, "[directories]");
    char *ini = section && !*section ? ec_directory_line(&next, "ini=") : NULL;
    char *syntax = ini ? ec_directory_line(&next, "syntax=") : NULL;
    if (!syntax || *next || !ec_directory_text(ini, EC_INI_DIR_MAX) || !ec_directory_text(syntax, EC_PATH_MAX) ||
        (*ini && !ec_directory_absolute(ini)) || (*syntax && !ec_directory_absolute(syntax))) return false;
    snprintf(d->saved_ini, sizeof d->saved_ini, "%s", ini);
    snprintf(d->saved_syntax, sizeof d->saved_syntax, "%s", syntax);
    return true;
}

void ec_directories_init(ec_directories *d, const char *base) {
    memset(d, 0, sizeof *d);
    if (base && *base) {
        char *full = ec_host_full_path(base);
        const char *root = full ? full : base;
        if (ec_directory_text(root, EC_INI_DIR_MAX)) snprintf(d->base, sizeof d->base, "%s", root);
        free(full);
    }
    if (d->base[0]) {
        char *path = ec_path_join(d->base, EC_DIRECTORIES_FILE);
        if (!path || !ec_directories_read(d, path))
            d->startup_error = "Could not read directories.ini. Check Tools > Set Directories.";
        free(path);
    }
    const char *ini = d->base;
    if (d->saved_ini[0]) {
        if (ec_directory_readable(d->saved_ini)) ini = d->saved_ini;
        else d->startup_error = "Could not open the saved INI file directory. EditCraft used its default.";
    }
    snprintf(d->active_ini, sizeof d->active_ini, "%s", ini);
    if (d->saved_syntax[0] && ec_directory_readable(d->saved_syntax)) {
        snprintf(d->active_syntax, sizeof d->active_syntax, "%s", d->saved_syntax);
    } else {
        if (d->saved_syntax[0]) {
            d->startup_error = d->startup_error ? "Could not open the saved directories. EditCraft used its defaults."
                                               : "Could not open the saved Syntax directory. EditCraft used its default.";
        }
        char *syntax = *ini ? ec_path_join(ini, "syntax") : NULL;
        if (syntax) snprintf(d->active_syntax, sizeof d->active_syntax, "%s", syntax);
        free(syntax);
    }
}

const char *ec_directories_config(const ec_directories *d) {
    return d->active_ini[0] ? d->active_ini : NULL;
}

const char *ec_directories_syntax(const ec_directories *d) {
    return d->active_syntax[0] ? d->active_syntax : NULL;
}

const char *ec_directories_startup_error(const ec_directories *d) { return d->startup_error; }

char *ec_directories_find_asset(const char *syntax_dir, const char *name) {
    if (!syntax_dir || !*syntax_dir) return NULL;
    char *my_files = ec_path_join(syntax_dir, "MyFiles");
    const char *folders[] = { my_files, syntax_dir };
    char *path = NULL;
    for (size_t i = 0; i < sizeof folders / sizeof folders[0]; i++) {
        if (!folders[i]) continue;
        path = ec_path_join(folders[i], name);
        ec_host_stamp stamp;
        if (path && ec_host_file_stamp(path, &stamp)) {
            FILE *file = ec_host_open_read(path);
            if (file) { fclose(file); break; }
        }
        free(path);
        path = NULL;
    }
    free(my_files);
    return path;
}

static bool ec_directory_resolve(const char *draft, char *out, size_t cap) {
    out[0] = 0;
    if (!*draft) return true;
    char *full = ec_directory_text(draft, EC_PATH_MAX) ? ec_host_full_path(draft) : NULL;
    bool ok = full && ec_directory_text(full, cap) && ec_directory_absolute(full) && ec_directory_readable(full);
    if (ok) snprintf(out, cap, "%s", full);
    free(full);
    return ok;
}

/* Publishing and removing a private, exclusive test file checks that the
 * new INI directory can store settings without touching any existing file. */
static bool ec_directory_writable(const char *dir) {
    char *probe = ec_path_join(dir, ".editcraft-directory-check");
    char *temp = ec_path_join(dir, ".editcraft-directory-check.tmp");
    bool ok = probe && temp && ec_host_publish(probe, temp, "", 0, false) && ec_host_remove(probe);
    free(temp);
    free(probe);
    return ok;
}

static void ec_directories_save(ec_app *a) {
    ec_directories *d = &a->directories;
    char ini[EC_PATH_MAX], syntax[EC_PATH_MAX];
    if (!ec_directory_resolve(d->ini, ini, EC_INI_DIR_MAX)) {
        d->error = "Choose an existing INI file directory with a supported path.";
        return;
    }
    if (!ec_directory_resolve(d->syntax, syntax, sizeof syntax)) {
        d->error = "Choose an existing Syntax directory with a supported path.";
        return;
    }
    bool ini_changed = strcmp(ini, d->saved_ini) != 0;
    if (!ini_changed && strcmp(syntax, d->saved_syntax) == 0 && !d->startup_error) {
        d->open = false;
        return;
    }
    if (ini_changed && *ini && !ec_directory_writable(ini)) {
        d->error = "Could not write to the INI file directory.";
        return;
    }
    if (!d->base[0] || !ec_host_make_dir(d->base)) {
        d->error = "Could not open the default settings directory to save your choices.";
        return;
    }
    char *path = ec_path_join(d->base, EC_DIRECTORIES_FILE);
    char *temp = ec_path_join(d->base, EC_DIRECTORIES_FILE ".tmp");
    char data[2 * EC_PATH_MAX + 48];
    int n = snprintf(data, sizeof data, "[directories]\nini=%s\nsyntax=%s\n", ini, syntax);
    bool saved = path && temp && n >= 0 && (size_t)n < sizeof data && ec_host_publish(path, temp, data, (size_t)n, true);
    free(temp);
    free(path);
    if (!saved) {
        d->error = "Could not save directories.ini in the default settings directory.";
        return;
    }
    snprintf(d->saved_ini, sizeof d->saved_ini, "%s", ini);
    snprintf(d->saved_syntax, sizeof d->saved_syntax, "%s", syntax);
    d->startup_error = NULL;
    d->open = false;
    ec_app_statusf(a, "Directories saved. Restart EditCraft to use them.");
}

void ec_directories_open(ec_app *a) {
    ec_directories *d = &a->directories;
    snprintf(d->ini, sizeof d->ini, "%s", d->saved_ini);
    snprintf(d->syntax, sizeof d->syntax, "%s", d->saved_syntax);
    d->action = EC_DIR_IDLE;
    d->error = d->startup_error;
    d->generation++;
    d->open = true;
}

void ec_directories_pending(ec_app *a) {
    ec_directories *d = &a->directories;
    int action = d->action;
    d->action = EC_DIR_IDLE;
    if (!d->open || action == EC_DIR_IDLE) return;
    if (action == EC_DIR_SAVE) {
        ec_directories_save(a);
    } else if (a->pick_folder) {
        char path[EC_PATH_MAX] = "";
        if (a->pick_folder(a, path, sizeof path) && path[0]) {
            char *draft = action == EC_DIR_BROWSE_INI ? d->ini : d->syntax;
            snprintf(draft, EC_PATH_MAX, "%s", path);
            d->error = NULL;
        }
    }
}

void ec_directories_dialog(cui_ctx *ui, ec_app *a) {
    ec_directories *d = &a->directories;
    if (!d->open) return;
    a->dialog_open = true;
    cui_dialog(ui, "Set Directories", &d->open, .width = 580,
               .description = "Leave either field empty to use its default. Changes take effect after restart.") {
        cui_push_id_int(ui, (int)d->generation);
        int flags = 0;
        cui_text(ui, "INI file directory");
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
            flags |= cui_input(ui, "INI file directory", d->ini, sizeof d->ini, .width = CUI_FILL,
                               .placeholder = d->base[0] ? d->base : "Default settings directory",
                               .autofocus = true, .select_all = true);
            if (cui_button(ui, "Browse INI...", .disabled = !a->pick_folder)) d->action = EC_DIR_BROWSE_INI;
        }
        cui_text(ui, "Syntax directory");
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
            flags |= cui_input(ui, "Syntax directory", d->syntax, sizeof d->syntax, .width = CUI_FILL,
                               .placeholder = "syntax subdirectory of the INI file directory");
            if (cui_button(ui, "Browse Syntax...", .disabled = !a->pick_folder)) d->action = EC_DIR_BROWSE_SYNTAX;
        }
        if (flags & CUI_CHANGED) d->error = NULL;
        if (d->error) cui_text(ui, d->error, .color = CUI_COLOR_DANGER);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) d->open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY) || (flags & CUI_SUBMITTED)) d->action = EC_DIR_SAVE;
        }
        cui_pop_id(ui);
    }
    if (d->open && d->action != EC_DIR_IDLE) cui_request_wakeup(ui, 0);
}
