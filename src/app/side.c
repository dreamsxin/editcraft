#include "app/app.h"
#include "app/host.h"

#include <cui/cui_icons.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


enum { SIDE_NONE, SIDE_PATH, SIDE_UP, SIDE_REFRESH, SIDE_LOCATE, SIDE_FIND, SIDE_HIDE };

static void ec_side_entries_free(ec_side *s) {
    for (int i = 0; i < s->count; i++) { free(s->entries[i].name); free(s->entries[i].label); }
    free(s->entries);
    s->entries = NULL;
    s->count = s->cap = 0;
}

void ec_side_init(ec_side *s) {
    ec_row_list_reset(&s->list);
    s->activate = -1;
}

void ec_side_free(ec_side *s) { ec_side_entries_free(s); }

/* the entries a list is made of: a place for one more, or false */
static bool ec_side_entry_room(ec_side *s) {
    if (s->count == s->cap) {
        int cap = s->cap ? s->cap * 2 : 64;
        ec_side_entry *entries = realloc(s->entries, (size_t)cap * sizeof *entries);
        if (!entries) { snprintf(s->note, sizeof s->note, "Some entries could not be listed."); return false; }
        s->entries = entries;
        s->cap = cap;
    }
    return true;
}

static bool ec_side_entry_add(const char *name, bool directory, void *user) {
    ec_side *s = user;
    char *copy;
    size_t len;
    if (!directory && !ec_name_matches(name, s->masks)) return true;
    if (!ec_side_entry_room(s)) return false;
    len = strlen(name) + 1;
    copy = malloc(len);
    if (!copy) { snprintf(s->note, sizeof s->note, "Some entries could not be listed."); return false; }
    memcpy(copy, name, len);
    s->entries[s->count++] = (ec_side_entry){ copy, NULL, directory };
    return true;
}

static int ec_side_compare(const void *left, const void *right) {
    const ec_side_entry *a = left, *b = right;
    if (a->directory != b->directory) return a->directory ? -1 : 1;
    return strcmp(a->name, b->name);
}

static bool ec_side_load(ec_side *s, const char *requested) {
    ec_side incoming = { 0 };
    char *path = ec_host_full_path(requested);
    bool ok = path && strlen(path) < sizeof s->folder;
    if (ok) {
        memcpy(incoming.masks, s->masks, sizeof s->masks);
        ok = ec_host_list(path, ec_side_entry_add, &incoming);
    }
    if (ok) {
        ec_side_entries_free(s);
        s->entries = incoming.entries;
        s->count = incoming.count;
        s->cap = incoming.cap;
        if (s->count > 1) qsort(s->entries, (size_t)s->count, sizeof *s->entries, ec_side_compare);
        snprintf(s->folder, sizeof s->folder, "%s", path);
        snprintf(s->path, sizeof s->path, "%s", path);
        snprintf(s->note, sizeof s->note, "%s", incoming.note);
        s->drives = false;
        ec_row_list_reset(&s->list);
        s->list.selected = s->count ? 0 : -1;
        s->reset_scroll = true;
        s->activate = -1;
    } else {
        ec_side_entries_free(&incoming);
        snprintf(s->note, sizeof s->note, "Cannot open this folder.");
    }
    free(path);
    return ok;
}

static void ec_side_locate(ec_app *a) {
    ec_side *s = &a->side;
    const char *path = a->active >= 0 ? a->docs[a->active].doc.path : NULL;
    char *full = path ? ec_host_full_path(path) : NULL;
    char *parent = full ? ec_path_parent(full) : NULL;
    if (parent && ec_side_load(s, parent)) {
        for (int i = 0; i < s->count; i++) {
            if (strcmp(ec_path_name(full), s->entries[i].name) != 0) continue;
            s->list.selected = i;
            s->list.focus = s->list.scroll = true;
            break;
        }
    } else if (!parent && !s->folder[0]) ec_side_load(s, ".");
    else if (!parent) snprintf(s->note, sizeof s->note, "The active document has no folder.");
    free(parent);
    free(full);
}

static void ec_side_focus(ec_side *s) {
    if (s->count) s->list.focus = s->list.scroll = true;
    else s->focus_path = true;
}

static void ec_side_show_drives(ec_side *s) {
    ec_host_drive drives[EC_HOST_DRIVES_MAX];
    size_t n = ec_host_drives(drives, EC_HOST_DRIVES_MAX);
    ec_side_entries_free(s);
    for (size_t i = 0; i < n; i++) {
        char *name = (char *)malloc(16), *label = drives[i].label[0] ? (char *)malloc(96) : NULL;
        if (!name || (drives[i].label[0] && !label) || !ec_side_entry_room(s)) { free(name); free(label); break; }
        memcpy(name, drives[i].root, 16);            /* "C:\": what taking the entry opens */
        if (label) snprintf(label, 96, "%s  (%s)", drives[i].root, drives[i].label);
        s->entries[s->count++] = (ec_side_entry){ name, label, true };
    }
    s->drives = true;
    ec_row_list_reset(&s->list);
    s->list.selected = s->count ? 0 : -1;
    s->reset_scroll = true;
    s->activate = -1;
    if (s->count) { s->note[0] = 0; ec_side_focus(s); }
    else snprintf(s->note, sizeof s->note, "No disk drive can be opened.");
}

void ec_side_command(ec_app *a, int command) {
    ec_side *s = &a->side;
    if (command == EC_VIEW_GO_DRIVE_LIST) {           /* the drive list replaces the folder's entries; it does not toggle the window */
        s->page = EC_SIDE_DIRECTORY;
        s->show = true;
        ec_side_show_drives(s);
        return;
    }
    if (command == EC_VIEW_GO_CUSTOM_FILTER) {        /* the Directory Window's File type field takes the keyboard, its text selected */
        s->page = EC_SIDE_DIRECTORY;
        s->show = true;
        if (!s->folder[0]) ec_side_locate(a);
        s->focus_filter = true;
        s->filter_generation++;
        return;
    }
    if (command == EC_VIEW_GO_CLIPTEXT_LIST) s->page = EC_SIDE_CLIPTEXT;
    else if (command != EC_VIEW_GO_SIDE_PANEL && command != EC_SEARCH_GO_FUNCTION_LIST) {
        int page = command == EC_VIEW_FUNCTION_LIST ? EC_SIDE_FUNCTIONS :
                   command == EC_VIEW_CLIPTEXT_WINDOW ? EC_SIDE_CLIPTEXT : EC_SIDE_DIRECTORY;
        if (s->show && s->page == page) { s->action = SIDE_HIDE; return; }
        s->page = page;
    } else if (command == EC_SEARCH_GO_FUNCTION_LIST) {
        s->page = EC_SIDE_FUNCTIONS;
    }
    s->show = true;
    if (s->page == EC_SIDE_DIRECTORY && !s->folder[0]) ec_side_locate(a);
    if (command == EC_VIEW_GO_SIDE_PANEL && s->page == EC_SIDE_DIRECTORY) ec_side_focus(s);
    if (s->page == EC_SIDE_CLIPTEXT && (command == EC_VIEW_GO_SIDE_PANEL || command == EC_VIEW_GO_CLIPTEXT_LIST)) {
        ec_cliptext_pending(a);
        ec_cliptext_focus(a);
    }
    if ((command == EC_VIEW_GO_SIDE_PANEL || command == EC_SEARCH_GO_FUNCTION_LIST) && s->page == EC_SIDE_FUNCTIONS)
        ec_functions_focus(a);
}

void ec_side_pending(ec_app *a) {
    ec_side *s = &a->side;
    int action = s->action, activate = s->activate;
    s->action = SIDE_NONE;
    s->activate = -1;
    if (action == SIDE_PATH) {
        if (ec_side_load(s, s->path)) ec_side_focus(s);
    } else if (action == SIDE_UP) {
        char *parent = ec_path_parent(s->folder);
        if (parent && ec_side_load(s, parent)) ec_side_focus(s);
        free(parent);
    } else if (action == SIDE_REFRESH) ec_side_load(s, s->folder);
    else if (action == SIDE_LOCATE) ec_side_locate(a);
    else if (action == SIDE_FIND && s->folder[0]) ec_find_files_open(a, s->folder);
    else if (action == SIDE_HIDE) {
        s->show = false;
        s->list.owner = 0;
        a->functions.list.owner = 0;
        a->cliptext.list.owner = 0;
        a->editor_focus_request = true;
    }
    if (action != SIDE_NONE || !s->show || s->page != EC_SIDE_DIRECTORY || activate < 0 || activate >= s->count) return;
    {
        bool directory = s->entries[activate].directory;
        char *child = s->drives ? strdup(s->entries[activate].name) : ec_path_join(s->folder, s->entries[activate].name);   /* a drive's entry is its root */
        if (!child) return;
        if (directory) {
            if (ec_side_load(s, child)) ec_side_focus(s);
        } else if (ec_app_open(a, child)) {
            s->list.owner = 0;
            a->editor_focus_request = true;
        }
        free(child);
    }
}

bool ec_side_has_input(cui_ctx *ui, const ec_app *a) {
    if (!a->side.show) return false;
    if (a->side.page == EC_SIDE_CLIPTEXT) return ec_row_list_has_input(ui, &a->cliptext.list);
    if (a->side.page == EC_SIDE_FUNCTIONS) return ec_row_list_has_input(ui, &a->functions.list);
    return a->side.page == EC_SIDE_DIRECTORY && ec_row_list_has_input(ui, &a->side.list);
}

cui_id ec_side_filter_id(cui_ctx *ui, const ec_app *a) {
    cui_id id;
    cui_push_id_int(ui, (int)a->side.filter_generation);
    id = cui_make_id(ui, "directory filter");
    cui_pop_id(ui);
    return id;
}

void ec_side_key(ec_app *a, int key) {
    if (a->side.page == EC_SIDE_FUNCTIONS) { ec_functions_key(a, key); return; }
    if (a->side.page == EC_SIDE_CLIPTEXT) { ec_cliptext_key(a, key); return; }
    if (a->side.page != EC_SIDE_DIRECTORY) return;
    ec_side *s = &a->side;
    if (key == CUI_KEY_ENTER) s->activate = s->list.selected;
    else if (key == CUI_KEY_BACKSPACE) s->action = s->drives ? SIDE_REFRESH : SIDE_UP;   /* out of the drive list is back to the folder */
    else if (key == CUI_KEY_ESCAPE) {
        s->list.owner = 0;
        a->editor_focus_request = true;
    } else {
        int row = s->list.selected + (key == CUI_KEY_UP ? -1 : 1);
        if (row >= 0 && row < s->count) {
            s->list.selected = row;
            ec_side_focus(s);
        }
    }
}

static void ec_side_float_title(cui_ctx *ui, cui_rect rect, void *unused) {
    (void)unused;
    cui_draw_text(ui, CUI_FONT_MEDIUM, 12, (cui_vec2){rect.x + 8, rect.y + 7}, CUI_COLOR_FOREGROUND, "Side Panel", -1);
}

/* The floating panel remains in this window so a clip can be dragged from
 * it straight into the editor using the same pointer and document state. */
void ec_side_float(cui_ctx *ui, ec_app *a) {
    ec_side *s = &a->side;
    if (!a->side_floating || !s->show) { s->float_moving = false; return; }
    cui_vec2 viewport = cui_viewport_size(ui), mouse = cui_mouse_pos(ui);
    float height = viewport.y * 0.62f, max_x = viewport.x - EC_SIDE_WIDTH - 2, max_y = viewport.y - height;
    if (!s->float_placed) {
        s->float_x = a->prefs.layout.side_panel == EC_LAYOUT_SIDE_RIGHT ? max_x - 12 : 12;
        s->float_y = 76;
        s->float_placed = true;
    }
    if (s->float_moving && cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
        s->float_x += mouse.x - s->float_mouse.x;
        s->float_y += mouse.y - s->float_mouse.y;
        s->float_mouse = mouse;
    } else s->float_moving = false;
    if (s->float_x > max_x) s->float_x = max_x;
    if (s->float_y > max_y) s->float_y = max_y;
    if (s->float_x < 0) s->float_x = 0;
    if (s->float_y < 0) s->float_y = 0;
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .pad_left = s->float_x, .pad_top = s->float_y) {
        cui_column(ui, .width = CUI_PX(EC_SIDE_WIDTH + 2), .height = CUI_PX(height),
                   .border = 1, .bg = CUI_COLOR_SURFACE_RAISED, .elevation = CUI_ELEVATION_FLOATING, .clip = true) {
            cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                cui_canvas_result title = cui_canvas(ui, "floating side title", CUI_FILL, CUI_PX(28), ec_side_float_title, NULL, 0);
                if (title.pressed && !s->float_moving && cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
                    s->float_moving = true;
                    s->float_mouse = mouse;
                }
                if (title.hovered || s->float_moving) cui_set_cursor(ui, CUI_CURSOR_MOVE);
                if (cui_button(ui, "Dock", .size = CUI_SIZE_SM)) {
                    a->side_floating = false;
                    cui_request_wakeup(ui, 0);
                }
            }
            ec_side_panel(ui, a);
        }
    }
}

void ec_side_panel(cui_ctx *ui, ec_app *a) {
    ec_side *s = &a->side;
    static const char *pages[] = { "Directory", "Cliptext", "Functions" };
    if (!s->show) return;
    cui_column(ui, .width = CUI_PX(EC_SIDE_WIDTH), .height = CUI_FILL, .bg = CUI_COLOR_SURFACE_RAISED, .border = 1, .pad = 8, .gap = 6) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 6) {
            if (cui_segmented(ui, "side pages", pages, 3, &s->page, .size = CUI_SIZE_SM)) {
                if (s->page == EC_SIDE_DIRECTORY && !s->folder[0]) s->action = SIDE_LOCATE;
            }
            if (cui_icon_button(ui, CUI_ICON_X, .tooltip = "Hide Side Panel")) s->action = SIDE_HIDE;
        }
        if (s->page == EC_SIDE_CLIPTEXT) {
            ec_cliptext_panel(ui, a);
        } else if (s->page == EC_SIDE_FUNCTIONS) {
            ec_functions_panel(ui, a);
        } else {
            float height = cui_get_rect(ui, cui_make_id(ui, "directory entries")).h;
            int first, last, path_flags, mask_flags;
            if (s->drives) cui_text(ui, "Disk drives", .color = CUI_COLOR_TEXT_MUTED);   /* Go to Drive List: the entries are the drives until one is taken */
            else cui_row(ui, .gap = 4, .align = CUI_ALIGN_CENTER) {
                if (cui_button(ui, "Up", .size = CUI_SIZE_SM)) s->action = SIDE_UP;
                if (cui_button(ui, "Refresh", .size = CUI_SIZE_SM)) s->action = SIDE_REFRESH;
                if (cui_button(ui, "Locate File", .size = CUI_SIZE_SM)) s->action = SIDE_LOCATE;
                if (cui_button(ui, "Find", .size = CUI_SIZE_SM, .tooltip = "Find in Directory")) s->action = SIDE_FIND;
            }
            path_flags = cui_input(ui, "directory path", s->path, sizeof s->path, .label = "Folder",
                         .size = CUI_SIZE_SM, .autofocus = s->focus_path, .width = CUI_FILL);
            if (path_flags & CUI_SUBMITTED) s->action = SIDE_PATH;
            /* CUI applies autofocus when an input's state is first created: Go to Custom Filter counts, so that the field is a new one then */
            cui_push_id_int(ui, (int)s->filter_generation);
            mask_flags = cui_input(ui, "directory filter", s->masks, sizeof s->masks, .label = "File type",
                         .placeholder = "*.*", .size = CUI_SIZE_SM, .autofocus = s->focus_filter, .select_all = s->focus_filter, .width = CUI_FILL);
            cui_pop_id(ui);
            if (mask_flags & CUI_SUBMITTED) s->action = SIDE_REFRESH;
            if (s->note[0]) cui_text(ui, s->note, .color = CUI_COLOR_TEXT_MUTED);
            else if (!s->count) cui_text(ui, "No matching entries.", .color = CUI_COLOR_TEXT_MUTED);
            if (s->reset_scroll) { cui_scroll_to(ui, "directory entries", 0); s->reset_scroll = false; }
            ec_row_list_scroll(ui, &s->list, "directory entries", height);
            cui_virtual_list_begin(ui, "directory entries", s->count, EC_LIST_ROW, CUI_FILL, &first, &last);
            for (int i = first; i < last; i++) {
                char label[EC_PATH_MAX];
                snprintf(label, sizeof label, "%s%s", s->entries[i].label ? s->entries[i].label : s->entries[i].name,
                         !s->drives && s->entries[i].directory ? "/" : "");
                if (ec_row_list_item(ui, &s->list, i, label, NULL)) s->activate = i;
                if (cui_last_hovered(ui)) cui_tooltip(ui, label);
            }
            cui_virtual_list_end(ui);
            s->focus_path = s->focus_filter = false;
        }
    }
}
