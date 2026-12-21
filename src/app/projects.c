/* Project commands operate on local documents. The INI is committed before
 * switching the live project, loading files or changing the user tool group. */
#include "app/app.h"
#include "app/projects.h"

#include <stdlib.h>
#include <string.h>

static bool absolute_path(const char *s) {
#ifdef _WIN32
    if (*s == '\\' || (*s && s[1] == ':')) return true;
#endif
    return *s == '/';
}

/* Expand %NAME% and ${NAME} once. Unknown names fail closed instead of
 * accidentally pointing at a different file relative to the working directory. */
static char *expand_path(const char *path) {
    char out[EC_PATH_MAX];
    size_t len = 0;
    for (const char *p = path; *p;) {
        const char *begin = NULL, *end = NULL;
        if (*p == '%') { begin = p + 1; end = strchr(begin, '%'); }
        if (*p == '$' && p[1] == '{') { begin = p + 2; end = strchr(begin, '}'); }
        if (end && end > begin && (size_t)(end - begin) < 128) {
            char name[128];
            memcpy(name, begin, (size_t)(end - begin));
            name[end - begin] = 0;
            const char *value = getenv(name);
            if (!value || strlen(value) >= sizeof out - len) return NULL;
            memcpy(out + len, value, strlen(value));
            len += strlen(value);
            p = end + 1;
        } else {
            if (len == sizeof out - 1) return NULL;
            out[len++] = *p++;
        }
    }
    out[len] = 0;
    return ec_path_join("", out);
}

static char *resolved(const char *parent, const char *path) {
    char *expanded = expand_path(path);
    if (!expanded) return NULL;
    char *joined = absolute_path(expanded) ? expanded : ec_path_join(parent, expanded);
    if (joined != expanded) free(expanded);
    if (!joined) return NULL;
    char *full = ec_host_full_path(joined);
    if (!full) return joined;                    /* a not-yet-created path on POSIX */
    free(joined);
    return full;
}

static char *base_directory(const ec_project_book *book, const ec_project *project) {
    char *parent = ec_path_parent(book->path);
    if (!parent || !project->base[0]) return parent;
    char *dir = resolved(parent, project->base);
    free(parent);
    return dir;
}

const ec_project *ec_projects_active(const ec_app *a) {
    const ec_project_book *book = &a->projects.book;
    return book->active >= 0 && book->active < book->count ? &book->projects[book->active] : NULL;
}

char *ec_projects_directory(const ec_app *a) {
    const ec_project *p = ec_projects_active(a);
    return p ? base_directory(&a->projects.book, p) : NULL;
}

static int item_index(const ec_project *project, const char *base, const char *path, bool dir) {
    for (int i = 0; i < project->count; i++) {
        const ec_project_item *item = &project->items[i];
        if (item->dir != dir) continue;
        char *full = resolved(base, item->path);
        bool same = full && ec_host_filechange_same_path(full, path);
        free(full);
        if (same) return i;
    }
    return -1;
}

bool ec_projects_add_path(const ec_project_book *book, ec_project *project, const char *path, bool dir) {
    if (!path || !*path) return false;
    char *base = base_directory(book, project);
    char *full = ec_host_full_path(path);
    if (!full && absolute_path(path)) full = ec_path_join("", path);
    bool ok = false;
    if (base && full && item_index(project, base, full, dir) < 0) {
        const char *stored = full;
        size_t n = strlen(base);
        if (project->base[0] && n && !strncmp(base, full, n)) {
            if (full[n] == '/' || full[n] == '\\') stored = full + n + 1;
            else if (base[n - 1] == '/' || base[n - 1] == '\\') stored = full + n;
            else if (!full[n] && dir) stored = ".";
        }
        ok = ec_project_item_add(project, stored, dir);
    }
    free(full);
    free(base);
    return ok;
}

/* The default book counts towards the twenty registered INI files. */
static int registered(const ec_projects *p, const char *path) {
    for (int i = 0; i < p->count; i++) if (ec_host_filechange_same_path(p->ini[i], path)) return i;
    return -1;
}

bool ec_projects_register(ec_projects *p, const char *path) {
    if (!path || !*path || strlen(path) >= EC_PATH_MAX || strpbrk(path, "\t\r\n")) return false;
    if (registered(p, path) >= 0) return true;
    if (p->count == EC_PROJECT_INIS) return false;
    char *copy = ec_path_join("", path);
    if (!copy) return false;
    p->ini[p->count++] = copy;
    return true;
}

static bool switch_ini(ec_app *a, const char *path, bool create, bool initial, char *error, size_t cap) {
    ec_projects *p = &a->projects;
    ec_project_book next = { 0 };
    if (!path || !*path || strlen(path) >= EC_PATH_MAX || strpbrk(path, "\r\n\t")) {
        snprintf(error, cap, "Choose a valid project INI path.");
        return false;
    }
    char *full = ec_host_full_path(path);
    if (!full) {
        char *cwd = ec_host_full_path(".");
        if (absolute_path(path) || cwd) full = ec_path_join(absolute_path(path) ? "" : cwd, path);
        free(cwd);
    }
    if (!full) { snprintf(error, cap, "Cannot resolve the project INI path."); return false; }
    bool ok = false;
    if (p->count == EC_PROJECT_INIS && registered(p, full) < 0) {
        snprintf(error, cap, "At most 20 project INI files can be registered.");
    } else if (ec_project_book_load(&next, full, create, error, cap)) {
        if (create && !initial && !ec_host_exists(full) && !ec_project_book_save(&next, error, cap)) {
            ec_project_book_free(&next);
        } else if (ec_projects_register(p, full)) {
            ec_project_book_free(&p->book);
            p->book = next;
            ok = true;
        } else {
            ec_project_book_free(&next);
            snprintf(error, cap, "Could not register the project INI file.");
        }
    }
    free(full);
    return ok;
}

void ec_projects_init(ec_app *a) {
    if (!a->config_dir) return;
    char *path = ec_path_join(a->config_dir, "project_u.ini");
    ec_projects *p = &a->projects;
    if (!switch_ini(a, path, true, true, p->error, sizeof p->error)) {
        ec_projects_register(p, path);
        ec_app_statusf(a, "%s", p->error);
    }
    free(path);
}

void ec_projects_free(ec_projects *p) {
    ec_project_edit_free(&p->edit);
    ec_project_book_free(&p->book);
    for (int i = 0; i < p->count; i++) free(p->ini[i]);
    free(p->closing);
    memset(p, 0, sizeof *p);
}

static bool local_file(const ec_document *d) { return d->doc.path && !d->remote; }

static int opened(const ec_app *a, const char *path) {
    for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        if (local_file(d) && ec_host_filechange_same_path(d->doc.path, path)) return i;
    }
    return -1;
}

typedef struct project_load {
    ec_app *a;
    const char *dir;
    int opened, existing, missing;
} project_load;

static void load_path(project_load *load, const char *path) {
    int index = opened(load->a, path);
    if (index >= 0) {
        ec_app_activate(load->a, index);
        load->existing++;
    } else if (ec_host_filechange_probe(path, false).presence == EC_FILECHANGE_PRESENT && ec_app_open(load->a, path)) load->opened++;
    else load->missing++;
}

static bool load_entry(const char *name, bool dir, void *user) {
    project_load *load = user;
    if (!dir) {
        char *path = ec_path_join(load->dir, name);
        if (path) load_path(load, path);
        else load->missing++;
        free(path);
    }
    return true;
}

void ec_projects_open_item(ec_app *a, const ec_project_book *book, int project, int item) {
    if (project < 0 || project >= book->count) return;
    const ec_project *pr = &book->projects[project];
    if (item < -1 || item >= pr->count) return;
    project_load load = { .a = a };
    char *base = base_directory(book, pr);
    if (!base) { ec_app_statusf(a, "Cannot resolve the project base directory."); return; }
    for (int i = item < 0 ? 0 : item; i < (item < 0 ? pr->count : item + 1); i++) {
        char *path = resolved(base, pr->items[i].path);
        if (!path) load.missing++;
        else if (pr->items[i].dir) {
            load.dir = path;
            if (!ec_host_list(path, load_entry, &load)) load.missing++;
        } else load_path(&load, path);
        free(path);
    }
    free(base);
    ec_app_statusf(a, "Project: %d opened, %d already open, %d unavailable. %s", load.opened, load.existing, load.missing, pr->name);
    a->editor_focus_request = true;
}

static void activate(ec_app *a, bool load) {
    const ec_project *pr = ec_projects_active(a);
    if (!pr) return;
    ec_app_statusf(a, "Project: %s", pr->name);
    if (pr->tool_group >= 0) ec_user_tools_select(a, pr->tool_group);
    ec_tags_project(a, pr->tag_category);
    if (load || pr->auto_load) ec_projects_open_item(a, &a->projects.book, a->projects.book.active, -1);
}

static bool publish(ec_app *a, ec_project_book *draft, char *error, size_t cap) {
    for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        if (local_file(d) && d->doc.modified && ec_host_filechange_same_path(draft->path, d->doc.path)) {
            snprintf(error, cap, "The project INI has unsaved changes in an editor tab.");
            return false;
        }
    }
    if (a->config_dir && !ec_host_exists(a->config_dir)) ec_host_make_dir(a->config_dir);
    if (!ec_project_book_save(draft, error, cap)) return false;
    ec_project_book_free(&a->projects.book);
    a->projects.book = *draft;
    *draft = (ec_project_book){ 0 };
    return true;
}

bool ec_projects_commit(ec_app *a, ec_project_book *draft, char *error, size_t cap) {
    if (!publish(a, draft, error, cap)) return false;
    activate(a, false);
    return true;
}

static bool select_project(ec_app *a, int index, char *error, size_t cap) {
    ec_project_book *book = &a->projects.book;
    if (index < 0 || index >= book->count) return false;
    if (index != book->active) {
        ec_project_book draft = { 0 };
        if (!ec_project_book_clone(&draft, book)) { snprintf(error, cap, "Out of memory."); return false; }
        draft.active = index;
        if (!publish(a, &draft, error, cap)) { ec_project_book_free(&draft); return false; }
    }
    activate(a, false);
    return true;
}

bool ec_projects_start(ec_app *a, const char *ini, const char *name, bool load) {
    ec_projects *p = &a->projects;
    if (ini && !(p->book.count && !strcmp(ini, p->book.path)) &&
        !switch_ini(a, ini, false, false, p->error, sizeof p->error)) {
        ec_app_statusf(a, "%s", p->error);
        return false;
    }
    if (!p->book.count) return false;
    if (name) {
        int i = 0;
        while (i < p->book.count && strcmp(name, p->book.projects[i].name)) i++;
        if (i == p->book.count) { ec_app_statusf(a, "Project not found: %s", name); return false; }
        p->book.active = i;
    }
    if (load || name) activate(a, load);
    else {
        const ec_project *pr = ec_projects_active(a);
        if (pr && pr->tool_group >= 0) ec_user_tools_select(a, pr->tool_group);
        if (pr) ec_tags_project(a, pr->tag_category);
    }
    return true;
}

static bool membership(ec_app *a, int cmd) {
    ec_project_book draft = { 0 };
    if (!ec_project_book_clone(&draft, &a->projects.book)) return false;
    ec_project *pr = &draft.projects[draft.active];
    int changed = 0;
    bool all = cmd == EC_PROJECT_ADD_ALL;
    char error[256] = "Could not update the project.";
    for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        if ((!all && i != a->active) || !local_file(d)) continue;
        if (cmd == EC_PROJECT_REMOVE) {
            char *base = base_directory(&draft, pr);
            int k = base ? item_index(pr, base, d->doc.path, false) : -1;
            free(base);
            if (k >= 0) {
                pr->count--;
                memmove(pr->items + k, pr->items + k + 1, (size_t)(pr->count - k) * sizeof *pr->items);
                changed++;
            }
        } else if (ec_projects_add_path(&draft, pr, d->doc.path, false)) changed++;
    }
    bool ok = changed && publish(a, &draft, error, sizeof error);
    ec_project_book_free(&draft);
    if (!changed) ec_app_statusf(a, cmd == EC_PROJECT_REMOVE ? "No explicit project entry for this file." : "No new local files to add. Check duplicates and the project limit.");
    else if (!ok) ec_app_statusf(a, "%s", error);
    else ec_app_statusf(a, "%s: %d file(s).", ec_command_info(cmd)->label, changed);
    return ok;
}

bool ec_projects_closing(const ec_app *a, uint64_t serial) {
    for (int i = 0; i < a->projects.closing_count; i++) if (a->projects.closing[i] == serial) return true;
    return false;
}

static bool close_project(ec_app *a) {
    ec_projects *p = &a->projects;
    const ec_project *pr = ec_projects_active(a);
    char *base = ec_projects_directory(a);
    if (!base || !pr) { free(base); return false; }
    free(p->closing);
    p->closing_count = 0;
    p->closing = calloc((size_t)a->count, sizeof *p->closing);
    if (p->closing) for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        if (!local_file(d)) continue;
        char *full = ec_host_full_path(d->doc.path);
        const char *path = full ? full : d->doc.path;
        char *folder = ec_path_parent(path);
        if (item_index(pr, base, path, false) >= 0 || (folder && item_index(pr, base, folder, true) >= 0))
            p->closing[p->closing_count++] = d->serial;
        free(folder);
        free(full);
    }
    free(base);
    if (!p->closing_count) { ec_app_statusf(a, "No project documents are open."); return false; }
    ec_app_close_project(a);
    return true;
}

bool ec_projects_command(ec_app *a, int cmd) {
    ec_projects *p = &a->projects;
    ec_project_book *book = &p->book;
    if (p->edit.open || p->open || a->ask != EC_ASK_NONE) return false;
    if (!book->count && cmd != EC_PROJECT_INI_FILE) {
        ec_app_statusf(a, "Choose a valid EditCraft file with Project INI File.");
        return false;
    }
    switch (cmd) {
    case EC_PROJECT_EDIT: ec_project_edit_open(a); return true;
    case EC_PROJECT_ADD: case EC_PROJECT_ADD_ALL: case EC_PROJECT_REMOVE: return membership(a, cmd);
    case EC_PROJECT_LOAD: ec_projects_open_item(a, book, book->active, -1); return true;
    case EC_PROJECT_CLOSE: return close_project(a);
    case EC_PROJECT_NEXT: case EC_PROJECT_PREV: {
        int at = (book->active + (cmd == EC_PROJECT_NEXT ? 1 : book->count - 1)) % book->count;
        if (select_project(a, at, p->error, sizeof p->error)) return true;
        ec_app_statusf(a, "%s", p->error);
        return false;
    }
    case EC_PROJECT_FILE:
        if (!book->projects[book->active].count) { ec_app_statusf(a, "This project has no files."); return false; }
        break;
    default: break;
    }
    p->dialog = cmd;
    p->generation++;
    p->error[0] = 0;
    p->row = cmd == EC_PROJECT_SELECT ? book->active : 0;
    p->reveal = true;
    snprintf(p->value, sizeof p->value, "%s", cmd == EC_PROJECT_INI_DESCRIPTION ? book->description : book->path);
    p->open = true;
    return true;
}

enum { PROJECT_CHOOSE = 1, PROJECT_BROWSE, PROJECT_FORGET };

void ec_projects_pending(ec_app *a) {
    ec_projects *p = &a->projects;
    ec_project_edit_pending(a);
    if (p->select_pending) {
        int index = p->select_pending - 1;
        p->select_pending = 0;
        if (!p->open && !p->edit.open && a->ask == EC_ASK_NONE && !select_project(a, index, p->error, sizeof p->error))
            ec_app_statusf(a, "%s", p->error);
    }
    int action = p->pending;
    p->pending = 0;
    if (!action || !p->open) return;
    if (action == PROJECT_FORGET) {
        int at = p->row;
        if (at > 0 && at < p->count && !ec_host_filechange_same_path(p->ini[at], p->book.path)) {
            free(p->ini[at]);
            p->count--;
            memmove(p->ini + at, p->ini + at + 1, (size_t)(p->count - at) * sizeof *p->ini);
            snprintf(p->value, sizeof p->value, "%s", p->book.path);
            p->generation++;
        }
        return;
    }
    if (action == PROJECT_BROWSE) {
        char path[EC_PATH_MAX] = "";
        if (a->pick_project && a->pick_project(a, path, sizeof path)) {
            snprintf(p->value, sizeof p->value, "%s", path);
            p->error[0] = 0;
            p->generation++;
        }
        return;
    }
    p->error[0] = 0;
    if (p->dialog == EC_PROJECT_SELECT) {
        if (!select_project(a, p->row, p->error, sizeof p->error)) return;
    } else if (p->dialog == EC_PROJECT_FILE) {
        ec_projects_open_item(a, &p->book, p->book.active, p->row);
    } else if (p->dialog == EC_PROJECT_INI_FILE) {
        if (!switch_ini(a, p->value, true, false, p->error, sizeof p->error)) return;
        activate(a, false);
    } else {
        ec_project_book draft = { 0 };
        if (!ec_project_book_clone(&draft, &p->book)) { snprintf(p->error, sizeof p->error, "Out of memory."); return; }
        snprintf(draft.description, sizeof draft.description, "%s", p->value);
        if (!publish(a, &draft, p->error, sizeof p->error)) { ec_project_book_free(&draft); return; }
        ec_app_statusf(a, "Project INI description saved.");
    }
    p->open = false;
    a->editor_focus_request = true;
}

void ec_projects_dialog(cui_ctx *ui, ec_app *a) {
    ec_projects *p = &a->projects;
    if (p->edit.open) ec_project_edit_dialog(ui, a);
    if (!p->open) return;
    const ec_project *pr = ec_projects_active(a);
    bool ini = p->dialog == EC_PROJECT_INI_FILE, description = p->dialog == EC_PROJECT_INI_DESCRIPTION;
    bool files = p->dialog == EC_PROJECT_FILE, submit = false;
    const char *title = ec_command_info(p->dialog)->label;
    a->dialog_open = true;
    cui_dialog(ui, title, &p->open, .width = 520) {
        cui_push_id_int(ui, (int)p->generation);
        if (ini || description) {
            int flags = cui_input(ui, "project value", p->value, description ? sizeof p->book.description : sizeof p->value,
                                  .label = ini ? "Project INI file" : "Description", .width = CUI_FILL,
                                  .autofocus = true, .select_all = true, .error = p->error[0] ? p->error : NULL);
            if (flags & CUI_CHANGED) p->error[0] = 0;
            submit = (flags & CUI_SUBMITTED) != 0;
            if (ini) {
                cui_label(ui, "Enter a new path to create a project INI or choose an existing file.");
                if (p->book.description[0]) cui_label(ui, p->book.description);
                cui_scroll_begin(ui, &(cui_scroll_opts){ .id = "project INIs", .width = CUI_FILL, .height = { CUI_SIZE_FIXED, 150 } });
                for (int i = 0; i < p->count; i++) {
                    cui_push_id_int(ui, i);
                    if (cui_list_item(ui, ec_path_name(p->ini[i]), .subtitle = p->ini[i], .selected = !strcmp(p->value, p->ini[i]))) {
                        snprintf(p->value, sizeof p->value, "%s", p->ini[i]);
                        p->error[0] = 0;
                    }
                    cui_pop_id(ui);
                }
                cui_scroll_end(ui);
            }
        } else if (pr) {
            int count = files ? pr->count : p->book.count, first, last;
            int move = cui_key_pressed(ui, CUI_KEY_UP) ? -1 : cui_key_pressed(ui, CUI_KEY_DOWN) ? 1 : 0;
            if (cui_key_pressed(ui, CUI_KEY_HOME)) move = -p->row;
            if (cui_key_pressed(ui, CUI_KEY_END)) move = count - p->row - 1;
            if (move && p->row + move >= 0 && p->row + move < count) {
                p->row += move;
                p->reveal = true;
            }
            if (p->reveal) {
                cui_scroll_to(ui, "project choices", (float)p->row * 38 - 100);
                p->reveal = false;
            }
            submit = cui_key_pressed(ui, CUI_KEY_ENTER);
            if (p->error[0]) cui_label(ui, p->error);
            cui_virtual_list_begin(ui, "project choices", count, 38, (cui_size){ CUI_SIZE_FIXED, 240 }, &first, &last);
            for (int i = first < 0 ? 0 : first; i < count && i < last; i++) {
                const char *name = files ? pr->items[i].path : p->book.projects[i].name;
                cui_push_id_int(ui, i);
                if (cui_list_item(ui, name, .selected = p->row == i,
                                  .trailing = files && pr->items[i].dir ? "Directory" : NULL) && !submit && !move) p->row = i;
                if (cui_last_hovered(ui)) cui_tooltip(ui, name);
                cui_pop_id(ui);
            }
            cui_virtual_list_end(ui);
        }
        cui_dialog_footer(ui) {
            if (ini) {
                if (cui_button(ui, "Browse...", .disabled = !a->pick_project)) p->pending = PROJECT_BROWSE;
                int at = -1;
                for (int i = 1; i < p->count; i++) if (!strcmp(p->ini[i], p->value)) at = i;
                if (cui_button(ui, "Forget", .disabled = at < 0 || !strcmp(p->value, p->book.path),
                               .tooltip = "Remove this registration, not the file")) {
                    p->row = at;
                    p->pending = PROJECT_FORGET;
                }
            }
            if (cui_button(ui, "Cancel")) p->open = false;
            if (cui_button(ui, files ? "Open" : "OK", .variant = CUI_BUTTON_PRIMARY, .disabled = ini && !p->value[0])) submit = true;
        }
        cui_pop_id(ui);
    }
    if (submit && p->open) p->pending = PROJECT_CHOOSE;
    if (p->pending) cui_request_wakeup(ui, 0);
}
