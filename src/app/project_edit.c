/* Project > Edit Projects. All changes, including selection, belong to a
 * private book until the frame that successfully commits it. */
#include "app/app.h"
#include "app/projects.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PE_ADD = 1, PE_COPY, PE_RENAME };
enum { PE_FILE = 1, PE_DIR, PE_BASE, PE_OPEN, PE_COMMIT };

static void select_project(ec_project_edit *e, int index) {
    e->draft.active = index;
    e->item = e->draft.projects[index].count ? 0 : -1;
    e->fields++;                    /* discard the previous input's caret and undo history */
    e->reveal_item = true;
    e->error[0] = 0;
}

void ec_project_edit_free(ec_project_edit *e) {
    ec_project_book_free(&e->draft);
    e->action = e->naming = 0;
    e->open = false;
}

void ec_project_edit_open(ec_app *a) {
    ec_project_edit *e = &a->projects.edit;
    const ec_project_book *book = &a->projects.book;
    if (e->open) return;
    if (book->active < 0 || book->active >= book->count || !ec_project_book_clone(&e->draft, book)) {
        ec_app_statusf(a, "Could not open Edit Projects.");
        return;
    }
    e->generation++;
    select_project(e, book->active);
    e->reveal_project = true;
    e->open = true;
}

void ec_project_edit_pending(ec_app *a) {
    ec_project_edit *e = &a->projects.edit;
    ec_project_book *b = &e->draft;
    int action = e->action;
    if (!action || !e->open) return;
    e->action = 0;
    e->error[0] = 0;
    if (action == PE_COMMIT) {
        if (ec_projects_commit(a, b, e->error, sizeof e->error)) ec_project_edit_free(e);
    } else if (action == PE_OPEN) {
        ec_projects_open_item(a, b, b->active, e->item);
    } else {
        ec_project *p = &b->projects[b->active];
        char path[EC_PATH_MAX] = { 0 };
        bool picked = action == PE_FILE ? a->pick_file && a->pick_file(a, false, path, sizeof path)
                                        : a->pick_folder && a->pick_folder(a, path, sizeof path);
        if (!picked || !*path) return;
        if (action == PE_BASE) {
            snprintf(p->base, sizeof p->base, "%s", path);
            e->fields++;
        } else if (ec_projects_add_path(b, p, path, action == PE_DIR)) {
            e->item = p->count - 1;
            e->reveal_item = true;
        } else snprintf(e->error, sizeof e->error, "Cannot add this path. Check for a duplicate or an invalid path.");
    }
}

/* Match the book's ASCII case folding for duplicate names. */
static int compare_text(const char *a, const char *b) {
    for (;;) {
        int x = (unsigned char)*a++, y = (unsigned char)*b++;
        if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
        if (x != y || !x) return x - y;
    }
}

static void accept_name(ec_project_edit *e) {
    ec_project_book *b = &e->draft;
    bool renaming = e->naming == PE_RENAME;
    if (!e->name[strspn(e->name, " \t")]) {
        snprintf(e->error, sizeof e->error, "Enter a project name.");
        return;
    }
    for (int i = 0; i < b->count; i++) {
        if (renaming && i == b->active) continue;
        if (!compare_text(e->name, b->projects[i].name)) {
            snprintf(e->error, sizeof e->error, "This project name is already in use.");
            return;
        }
    }
    if (renaming) {
        ec_project *p = &b->projects[b->active];
        snprintf(p->name, sizeof p->name, "%s", e->name);
    } else {
        if (!ec_project_book_add(b, e->name, e->naming == PE_COPY ? b->active : -1)) {
            snprintf(e->error, sizeof e->error, "Could not add this project.");
            return;
        }
        select_project(e, b->count - 1);
    }
    e->reveal_project = true;
    e->error[0] = 0;
    e->naming = 0;
}

static void name_form(cui_ctx *ui, ec_project_edit *e) {
    int flags;
    cui_text(ui, e->naming == PE_ADD ? "Add Project" : e->naming == PE_COPY ? "Copy Project" : "Rename");
    cui_push_id_int(ui, (int)e->fields);
    flags = cui_input(ui, "project name", e->name, sizeof e->name, .label = "Project name",
                      .width = CUI_FILL, .autofocus = true, .select_all = true);
    cui_pop_id(ui);
    if (e->error[0]) cui_text(ui, e->error, .color = CUI_COLOR_DANGER);
    cui_dialog_footer(ui) {
        if (cui_button(ui, "Cancel##name")) { e->naming = 0; e->error[0] = 0; }
        if (cui_button(ui, "OK##name", .variant = CUI_BUTTON_PRIMARY) || (flags & CUI_SUBMITTED)) accept_name(e);
    }
}

static void project_buttons(cui_ctx *ui, ec_project_edit *e) {
    ec_project_book *b = &e->draft;
    int at = b->active, to = at;
    bool full = b->count >= EC_PROJECTS_MAX;
    cui_row(ui, .width = CUI_FILL, .wrap = true, .gap = 4) {
        if (cui_button(ui, "Add Project", .size = CUI_SIZE_SM, .disabled = full)) e->naming = PE_ADD;
        if (cui_button(ui, "Copy Project", .size = CUI_SIZE_SM, .disabled = full)) e->naming = PE_COPY;
        if (cui_button(ui, "Rename", .size = CUI_SIZE_SM)) e->naming = PE_RENAME;
    }
    cui_row(ui, .width = CUI_FILL, .wrap = true, .gap = 4) {
        if (cui_button(ui, "Remove##project", .size = CUI_SIZE_SM, .disabled = at == 0)) {
            ec_project *p = &b->projects[at];
            free(p->items);
            b->count--;
            memmove(p, p + 1, (size_t)(b->count - at) * sizeof *p);
            select_project(e, at < b->count ? at : at - 1);
            e->reveal_project = true;
        }
        if (cui_button(ui, "Up##project", .size = CUI_SIZE_SM, .disabled = at <= 1)) to--;
        if (cui_button(ui, "Down##project", .size = CUI_SIZE_SM, .disabled = at == 0 || at + 1 >= b->count)) to++;
    }
    if (to != at) {
        ec_project tmp = b->projects[at];
        b->projects[at] = b->projects[to];
        b->projects[to] = tmp;
        b->active = to;
        e->reveal_project = true;
    }
    if (e->naming) {
        e->fields++;
        e->error[0] = 0;
        snprintf(e->name, sizeof e->name, "%s", e->naming == PE_ADD ? "" : b->projects[b->active].name);
    }
}

static int compare_items(const void *left, const void *right) {
    const ec_project_item *a = left, *b = right;
    int cmp = compare_text(a->path, b->path);
    return cmp ? cmp : strcmp(a->path, b->path);
}

static void item_buttons(cui_ctx *ui, ec_app *a, ec_project_edit *e, ec_project *p) {
    int at = e->item, to = at;
    bool full = p->count >= EC_PROJECT_ITEMS_MAX;
    cui_row(ui, .width = CUI_FILL, .wrap = true, .gap = 4) {
        if (cui_button(ui, "Add File", .size = CUI_SIZE_SM, .disabled = full || !a->pick_file)) e->action = PE_FILE;
        if (cui_button(ui, "Add Dir", .size = CUI_SIZE_SM, .disabled = full || !a->pick_folder)) e->action = PE_DIR;
        if (cui_button(ui, "Open", .size = CUI_SIZE_SM, .disabled = at < 0)) e->action = PE_OPEN;
        if (cui_button(ui, "Sort", .size = CUI_SIZE_SM, .disabled = p->count < 2)) {
            ec_project_item selected = p->items[at];
            qsort(p->items, (size_t)p->count, sizeof *p->items, compare_items);
            for (int i = 0; i < p->count; i++) if (!strcmp(p->items[i].path, selected.path)) e->item = i;
            e->reveal_item = true;
        }
    }
    cui_row(ui, .width = CUI_FILL, .wrap = true, .gap = 4) {
        if (cui_button(ui, "Remove##item", .size = CUI_SIZE_SM, .disabled = at < 0)) {
            p->count--;
            memmove(p->items + at, p->items + at + 1, (size_t)(p->count - at) * sizeof *p->items);
            if (at == p->count) e->item--;
            e->reveal_item = true;
        }
        if (cui_button(ui, "Up##item", .size = CUI_SIZE_SM, .disabled = at <= 0)) to--;
        if (cui_button(ui, "Down##item", .size = CUI_SIZE_SM, .disabled = at < 0 || at + 1 >= p->count)) to++;
    }
    if (to != at) {
        ec_project_item tmp = p->items[at];
        p->items[at] = p->items[to];
        p->items[to] = tmp;
        e->item = to;
        e->reveal_item = true;
    }
}

/* Two independent scrolling lists. Only centre a selection after a change;
 * scrolling away from it by hand must still be possible. */
static void project_list(cui_ctx *ui, ec_project_edit *e, bool files, float height) {
    ec_project_book *b = &e->draft;
    ec_project *p = &b->projects[b->active];
    const char *id = files ? "project items" : "projects";
    int first, last, count = files ? p->count : b->count;
    const float row = 38;
    bool *reveal = files ? &e->reveal_item : &e->reveal_project;
    if (*reveal) {
        int at = files ? e->item : b->active;
        cui_scroll_to(ui, id, ((float)at + 0.5f) * row - height * 0.5f);
        *reveal = false;
    }
    cui_text(ui, files ? "Files and directories" : "Projects", .font = CUI_FONT_MEDIUM);
    cui_column(ui, .width = CUI_FILL, .border = 1, .radius = 6, .pad = 2) {
        if (!count) {
            cui_column(ui, .height = CUI_PX(height), .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
                cui_text(ui, "No files or directories", .color = CUI_COLOR_TEXT_MUTED);
            }
        } else {
            cui_virtual_list_begin(ui, id, count, row, CUI_PX(height), &first, &last);
            cui_push_id(ui, id);
            for (int i = first; i < last; i++) {
                const char *name = files ? p->items[i].path : b->projects[i].name;
                const char *icon = files ? (p->items[i].dir ? CUI_ICON_FOLDER : CUI_ICON_FILE) : NULL;
                if (cui_list_item(ui, name, .icon = icon, .selected = i == (files ? e->item : b->active))) {
                    if (files) e->item = i;
                    else if (i != b->active) select_project(e, i);
                }
                if (cui_last_hovered(ui)) cui_tooltip(ui, name);
            }
            cui_pop_id(ui);
            cui_virtual_list_end(ui);
        }
    }
}

static void project_options(cui_ctx *ui, ec_app *a, ec_project_edit *e, bool narrow) {
    ec_project *p = &e->draft.projects[e->draft.active];
    const char *groups[EC_TOOL_GROUPS + 1] = { "(None)" };
    const char *categories[EC_TAG_CATEGORIES + 2] = { "(None)" };
    int group = p->tool_group + 1, category = 0, count = 1;
    for (int i = 0; i < EC_TOOL_GROUPS; i++) groups[i + 1] = ec_user_tools_group_name(a, i);
    if (a->tags.config) {
        for (int i = 0; i < a->tags.config->count; i++) {
            const char *name = a->tags.config->categories[i].name;
            if (!strcmp(name, p->tag_category)) category = count;
            categories[count++] = name;
        }
    }
    /* A project can reference a category from another installation. */
    if (*p->tag_category && !category) {
        category = count;
        categories[count++] = p->tag_category;
    }
    cui_box(ui, .dir = narrow ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .gap = 10) {
        cui_row(ui, .width = CUI_FILL, .gap = 4, .align = CUI_ALIGN_END) {
            cui_push_id_int(ui, (int)e->fields);
            cui_input(ui, "project base", p->base, sizeof p->base, .label = "Base directory", .width = CUI_FILL);
            cui_pop_id(ui);
            if (cui_button(ui, "Browse", .disabled = !a->pick_folder)) e->action = PE_BASE;
        }
        if (cui_select(ui, "project tools", groups, EC_TOOL_GROUPS + 1, &group,
                       .label = "User tools", .width = narrow ? CUI_FILL : CUI_PX(180))) p->tool_group = group - 1;
        if (cui_select(ui, "project tags", categories, count, &category,
                       .label = "Ctags", .width = narrow ? CUI_FILL : CUI_PX(180)))
            snprintf(p->tag_category, sizeof p->tag_category, "%s", category ? categories[category] : "");
    }
    cui_checkbox(ui, "Show project name on the title bar", &p->show_title);
    cui_checkbox(ui, "Load files when project is selected", &p->auto_load);
}

void ec_project_edit_dialog(cui_ctx *ui, ec_app *a) {
    ec_project_edit *e = &a->projects.edit;
    bool was_naming = e->naming != 0;
    if (!e->open) return;
    a->dialog_open = true;
    cui_dialog(ui, "Edit Projects", &e->open, .width = 780) {
        cui_push_id_int(ui, (int)e->generation);
        if (e->naming) name_form(ui, e);
        else {
            cui_vec2 size = cui_viewport_size(ui);
            bool narrow = size.x < 760;
            float body = fmaxf(72, fminf(484, size.y - 220) - (e->error[0] ? 54 : 0));
            float height = narrow ? 114 : fmaxf(114, body - 270);
            cui_scroll(ui, .id = "project form", .width = CUI_FILL, .height = CUI_PX(body), .gap = 10, .pad = 4) {
                cui_box(ui, .dir = narrow ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
                    cui_column(ui, .width = CUI_FILL, .gap = 6) {
                        project_list(ui, e, false, height);
                        project_buttons(ui, e);
                    }
                    cui_column(ui, .width = CUI_FILL, .gap = 6) {
                        project_list(ui, e, true, height);
                        item_buttons(ui, a, e, &e->draft.projects[e->draft.active]);
                    }
                }
                project_options(ui, a, e, narrow);
            }
            if (e->error[0]) cui_text(ui, e->error, .color = CUI_COLOR_DANGER);
            cui_dialog_footer(ui) {
                if (cui_button(ui, "Cancel")) e->open = false;
                if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) e->action = PE_COMMIT;
            }
        }
        cui_pop_id(ui);
    }
    if (!e->open) ec_project_edit_free(e);
    if (!e->open || e->action || was_naming != (e->naming != 0) || e->reveal_item || e->reveal_project)
        cui_request_wakeup(ui, 0);
}
