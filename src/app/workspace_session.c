/* File > Others: save the list of named files and their positions, merge
 * such a list into the tabs, or replace the tabs from the startup session. */
#include "app/app.h"
#include "app/workspace_session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ec_workspace_reload_tab {
    uint64_t serial, revision;
    int choice;
} ec_workspace_reload_tab;

struct ec_workspace_reload {
    ec_workspace_snapshot snapshot;
    int count, active, last_active;
    int answer;
    ec_workspace_reload_tab *tabs;
};

static bool ec_same_path(const char *a, const char *b) {
#ifdef _WIN32
    return _stricmp(a, b) == 0;
#else
    return strcmp(a, b) == 0;
#endif
}

/* The stored byte offsets may refer to an earlier version of the text. */
static size_t ec_position(const ec_doc *doc, size_t pos) {
    if (pos >= doc->len) return doc->len;
    while (pos && ((unsigned char)ec_doc_char(doc, pos) & 0xC0) == 0x80) pos--;
    if (pos && ec_doc_char(doc, pos) == '\n' && ec_doc_char(doc, pos - 1) == '\r') pos--;
    return pos;
}

static void ec_workspace_place(ec_document *d, const ec_workspace_entry *entry) {
    ec_view *v = &d->view;
    size_t lines = ec_doc_line_count(&d->doc);
    ec_view_select(v, ec_position(&d->doc, entry->anchor), ec_position(&d->doc, entry->caret));
    v->top_line = entry->top < lines ? entry->top : lines - 1;
    v->top_row = 0;
}

static bool ec_absolute_path(const char *path) {
    return path[0] == '/'
#ifdef _WIN32
        || path[0] == '\\' || (path[0] && path[1] == ':')
#endif
        ;
}

static char *ec_import_path(const char *folder, const char *path) {
    if (ec_absolute_path(path)) return ec_host_full_path(path);
    char *joined = ec_path_join(folder, path);
    char *full = joined ? ec_host_full_path(joined) : NULL;
    free(joined);
    return full;
}

static int ec_workspace_open_index(ec_app *a, const char *path) {
    for (int i = 0; i < a->count; i++) {
        const char *existing = a->docs[i].doc.path;
        if (!existing) continue;
        if (ec_same_path(existing, path)) return i;
        char *full = ec_host_full_path(existing);
        bool same = full && ec_same_path(full, path);
        free(full);
        if (same) return i;
    }
    return -1;
}

static bool ec_import_workspace(ec_app *a, const char *path) {
    ec_workspace_snapshot snapshot = { 0 };
    char *full = ec_host_full_path(path);
    char *folder = full ? ec_path_parent(full) : NULL;
    ec_host_stamp stamp;
    int active = -1, imported = 0, skipped = 0;
    bool ok = folder && ec_host_file_stamp(full, &stamp) && ec_workspace_snapshot_read(&snapshot, full, false);
    free(full);
    if (!ok) {
        free(folder);
        ec_app_statusf(a, "Could not read a workspace from the selected INI file.");
        return false;
    }
    for (int i = 0; i < snapshot.count; i++) {
        const ec_workspace_entry *entry = &snapshot.files[i];
        if (!entry->path || !*entry->path) continue;
        char *file = ec_import_path(folder, entry->path);
        int index = file ? ec_workspace_open_index(a, file) : -1;
        if (index < 0 && file && ec_host_file_stamp(file, &stamp) && ec_app_open(a, file)) index = a->active;
        free(file);
        if (index < 0) { skipped++; continue; }
        ec_workspace_place(&a->docs[index], entry);
        if (i == snapshot.active) active = index;
        imported++;
    }
    free(folder);
    ec_workspace_snapshot_free(&snapshot);
    ec_app_activate(a, active);
    if (skipped) ec_app_statusf(a, "Imported %d workspace file(s). Skipped %d unavailable file(s).", imported, skipped);
    else ec_app_statusf(a, "Imported %d workspace file(s).", imported);
    return true;
}

/* The renderer uses the same Save / Don't save / Cancel modal as Close.
 * Each answer is recorded at the end of its frame. Saving and changing tabs
 * wait until frame start, and all tabs remain open until the reload succeeds. */
void ec_workspace_session_free(ec_app *a) {
    struct ec_workspace_reload *reload = a->workspace_session.reload;
    if (!reload) return;
    ec_workspace_snapshot_free(&reload->snapshot);
    free(reload->tabs);
    free(reload);
    a->workspace_session.reload = NULL;
    if (a->ask == EC_ASK_RELOAD_WORKSPACE) {
        a->ask = EC_ASK_NONE;
        a->ask_doc = -1;
    }
}

void ec_workspace_session_answer(ec_app *a, int answer) {
    if (a->workspace_session.reload && a->ask == EC_ASK_RELOAD_WORKSPACE && answer >= 1 && answer <= 3)
        a->workspace_session.reload->answer = answer;
}

static void ec_workspace_reload_cancel(ec_app *a) {
    struct ec_workspace_reload *reload = a->workspace_session.reload;
    if (reload->active < a->count) a->active = reload->active;
    if (reload->last_active < a->count) a->last_active = reload->last_active;
    ec_workspace_session_free(a);
}

static bool ec_begin_workspace_reload(ec_app *a) {
    ec_host_stamp stamp;
    char *path = a->config_dir ? ec_path_join(a->config_dir, "session.ini") : NULL;
    struct ec_workspace_reload *reload = calloc(1, sizeof *reload);
    bool ok = reload && path && ec_host_file_stamp(path, &stamp) && ec_workspace_snapshot_read(&reload->snapshot, path, true);
    free(path);
    if (!ok) {
        free(reload);
        ec_app_statusf(a, "Could not read the last saved workspace.");
        return false;
    }
    a->workspace_session.reload = reload;
    reload->count = a->count;
    reload->active = a->active;
    reload->last_active = a->last_active;
    if (reload->count) {
        reload->tabs = calloc((size_t)reload->count, sizeof *reload->tabs);
        if (!reload->tabs) {
            ec_workspace_session_free(a);
            ec_app_statusf(a, "Out of memory.");
            return false;
        }
        for (int i = 0; i < reload->count; i++) reload->tabs[i].serial = a->docs[i].serial;
    }
    return true;
}

static bool ec_replace_from_snapshot(ec_app *a, const ec_workspace_snapshot *snapshot) {
    ec_doc *docs = snapshot->count ? calloc((size_t)snapshot->count, sizeof *docs) : NULL;
    const ec_workspace_entry *positions[EC_WORKSPACE_FILES];
    int count = 0, initialized = 0, active = -1;
    bool ok = false;
    if (snapshot->count && !docs) { ec_app_statusf(a, "Out of memory."); return false; }
    for (int i = 0; i < snapshot->count; i++) {
        ec_host_stamp stamp;
        char error[120] = "The file is unavailable.";
        const ec_workspace_entry *entry = &snapshot->files[i];
        if (!entry->path || !*entry->path) continue;
        char *path = ec_host_full_path(entry->path);
        int duplicate = -1;
        for (int j = 0; path && j < count; j++) {
            if (ec_same_path(path, docs[j].path)) { duplicate = j; break; }
        }
        if (duplicate >= 0) {
            free(path);
            if (i == snapshot->active) active = duplicate;
            continue;
        }
        ec_doc_init(&docs[count]);
        initialized++;
        bool loaded = path && ec_host_file_stamp(path, &stamp) && ec_app_load_file(&docs[count], path, (ec_enc)-1, error, sizeof error);
        free(path);
        if (!loaded) {
            ec_app_statusf(a, "Could not reload %s. %s", ec_path_name(entry->path), *error ? error : "Out of memory.");
            goto done;
        }
        if (i == snapshot->active) active = count;
        positions[count++] = entry;
    }
    if (ec_remote_save_pending(a, NULL)) goto done;
    if (!ec_app_replace_workspace(a, docs, count)) {
        ec_app_statusf(a, "Could not make room for the saved workspace.");
        goto done;
    }
    initialized = 0;                               /* the app now owns the documents */
    for (int i = 0; i < count; i++) ec_workspace_place(&a->docs[i], positions[i]);
    if (count) ec_app_activate(a, active >= 0 ? active : 0);
    else if (a->prefs.create_document) ec_app_new(a);
    ec_app_statusf(a, "Reloaded %d workspace file(s).", count);
    ok = true;
done:
    for (int i = 0; i < initialized; i++) ec_doc_free(&docs[i]);
    free(docs);
    return ok;
}

void ec_workspace_session_pending(ec_app *a) {
    struct ec_workspace_reload *reload = a->workspace_session.reload;
    if (!reload) return;
    bool same_tabs = a->count == reload->count;
    for (int i = 0; same_tabs && i < a->count; i++) same_tabs = a->docs[i].serial == reload->tabs[i].serial;
    if (!same_tabs) {
        ec_workspace_reload_cancel(a);
        ec_app_statusf(a, "Workspace reload cancelled because the open tabs changed.");
        return;
    }
    if (a->ask == EC_ASK_RELOAD_WORKSPACE) {
        int answer = reload->answer, index = a->ask_doc;
        if (!answer) return;
        if (answer == 3 || index < 0 || index >= a->count) {
            ec_workspace_reload_cancel(a);
            ec_app_statusf(a, "Workspace reload cancelled.");
            return;
        }
        reload->tabs[index].choice = answer;
        reload->answer = 0;
        a->ask = EC_ASK_NONE;
        a->ask_doc = -1;
    }
    for (int i = 0; i < a->count; i++) {
        ec_workspace_reload_tab *tab = &reload->tabs[i];
        ec_filechanges_preserve_missing(a, i);
        if (a->docs[i].doc.modified && (!tab->choice || tab->revision != a->docs[i].doc.edit_seq)) {
            tab->revision = a->docs[i].doc.edit_seq;
            a->ask = EC_ASK_RELOAD_WORKSPACE;
            a->ask_doc = a->active = i;
            return;
        }
    }
    for (int i = 0; i < a->count; i++) {
        if (reload->tabs[i].choice == 1 && a->docs[i].doc.modified && !ec_app_save(a, i)) {
            ec_workspace_reload_cancel(a);
            return;
        }
    }
    if (ec_replace_from_snapshot(a, &reload->snapshot)) ec_workspace_session_free(a);
    else ec_workspace_reload_cancel(a);
}

bool ec_workspace_session_command(ec_app *a, int cmd) {
    if (a->ask != EC_ASK_NONE || a->workspace_session.reload) return false;
    if (cmd == EC_FILE_RELOAD_WORKSPACE) return ec_begin_workspace_reload(a);
    bool saving = cmd == EC_FILE_EXPORT_WORKSPACE;
    if (!saving && cmd != EC_FILE_IMPORT_WORKSPACE) return false;
    char path[EC_PATH_MAX] = "";
    bool (*pick)(ec_app *, bool, char *, size_t) = a->pick_workspace ? a->pick_workspace : a->pick_file;
    if (!pick || !pick(a, saving, path, sizeof path) || !path[0]) return false;
    if (!saving) return ec_import_workspace(a, path);
    bool ok = ec_workspace_snapshot_write(a, path);
    ec_app_statusf(a, "%s", ok ? "Workspace exported." : "Could not export the workspace to the selected INI file.");
    return ok;
}
