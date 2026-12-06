#include "app/app.h"
#include "app/host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CLIP_NONE, CLIP_LOAD, CLIP_BROWSE, CLIP_EDIT, CLIP_INSERT, CLIP_INSERT_NEW, CLIP_SWITCH, CLIP_REMOVE };

enum { CLIP_EXAMPLES = -1 };

/* Registered paths are persisted as single lines in session.ini. */
static bool ec_cliptext_path_valid(const char *path) {
    if (!path || !*path || strlen(path) >= EC_PATH_MAX || strpbrk(path, "\r\n")) return false;
#ifdef _WIN32
    return path[0] == '/' || path[0] == '\\' || (path[1] == ':' && (path[2] == '/' || path[2] == '\\'));
#else
    return path[0] == '/';
#endif
}

static int ec_cliptext_find(const ec_cliptext *clips, const char *path) {
    for (int i = 0; i < clips->count; i++) {
        if (strcmp(clips->libraries[i], path) == 0) return i;
    }
    return -1;
}

bool ec_cliptext_register(ec_cliptext *clips, const char *path) {
    if (!ec_cliptext_path_valid(path)) return false;
    if (ec_cliptext_find(clips, path) >= 0) return true;
    if (clips->count == EC_CLIPTEXT_MAX_LIBRARIES) return false;
    snprintf(clips->libraries[clips->count++], EC_PATH_MAX, "%s", path);
    return true;
}

static char *ec_cliptext_examples(void) {
    char *exe = ec_host_exe_dir();
    char *path = exe ? ec_path_join(exe, "assets/cliptext/examples.ctl") : NULL;
    char *full = path ? ec_host_full_path(path) : NULL;
    free(path);
    free(exe);
    return full;
}

static bool ec_cliptext_load(ec_cliptext *clips, const char *path) {
    if (!ec_cliptext_path_valid(path)) {
        snprintf(clips->error, sizeof clips->error, "Could not resolve the library path.");
        return false;
    }
    ec_doc doc;
    char error[96];
    ec_doc_init(&doc);
    bool ok = ec_doc_load(&doc, path, error, sizeof error);
    if (ok) {
        char *text = ec_doc_slice(&doc, 0, doc.len);
        ok = text && ec_clip_library_parse(&clips->library, text, doc.len);
        free(text);
        if (!ok) snprintf(error, sizeof error, "Expected a .ctl library starting with #TITLE=.");
    }
    ec_doc_free(&doc);
    if (!ok) {
        snprintf(clips->error, sizeof clips->error, "%s", error);
        return false;
    }
    snprintf(clips->path, sizeof clips->path, "%s", path);
    snprintf(clips->loaded_path, sizeof clips->loaded_path, "%s", path);
    ec_row_list_reset(&clips->list);
    if (clips->library.count) clips->list.selected = 0;
    clips->reset_scroll = true;
    clips->error[0] = 0;
    return true;
}

static bool ec_cliptext_switch(ec_cliptext *clips, int index) {
    if (index < CLIP_EXAMPLES || index >= clips->count) return false;
    char *examples = index == CLIP_EXAMPLES ? ec_cliptext_examples() : NULL;
    const char *path = index == CLIP_EXAMPLES ? examples : clips->libraries[index];
    bool loaded = ec_cliptext_load(clips, path);
    free(examples);
    if (loaded) clips->active = clips->switch_to = index;
    return loaded;
}

static void ec_cliptext_open_library(ec_cliptext *clips, const char *path) {
    char *full = *path ? ec_host_full_path(path) : NULL;
    if (!ec_cliptext_path_valid(full)) {
        snprintf(clips->error, sizeof clips->error, "Could not resolve the library path.");
        free(full);
        return;
    }
    int index = ec_cliptext_find(clips, full);
    char *examples = ec_cliptext_examples();
    if (examples && strcmp(examples, full) == 0) {
        ec_cliptext_switch(clips, CLIP_EXAMPLES);
    } else if (index >= 0) {
        ec_cliptext_switch(clips, index);
    } else if (clips->count == EC_CLIPTEXT_MAX_LIBRARIES) {
        snprintf(clips->error, sizeof clips->error, "Remove a library before adding another.");
    } else if (ec_cliptext_load(clips, full) && ec_cliptext_register(clips, full)) {
        clips->active = clips->switch_to = clips->count - 1;
    }
    free(examples);
    free(full);
}

void ec_cliptext_pending(ec_app *a) {
    ec_cliptext *clips = &a->cliptext;
    int action = clips->action;
    clips->action = CLIP_NONE;
    if (!a->side.show || a->side.page != EC_SIDE_CLIPTEXT) return;
    if (!clips->initialized) {
        clips->active = clips->switch_to = CLIP_EXAMPLES;
        int saved = ec_cliptext_find(clips, clips->restore_path);
        if (!ec_cliptext_switch(clips, saved) && saved != CLIP_EXAMPLES) {
            ec_cliptext_switch(clips, CLIP_EXAMPLES);
            if (clips->library.title)
                snprintf(clips->error, sizeof clips->error, "Could not restore the previous library.");
        }
        clips->initialized = true;
    }
    switch (action) {
    case CLIP_LOAD:
        ec_cliptext_open_library(clips, clips->path);
        break;
    case CLIP_BROWSE: {
        char path[EC_PATH_MAX] = "";
        if (a->pick_file && a->pick_file(a, false, path, sizeof path) && path[0]) ec_cliptext_open_library(clips, path);
        break;
    }
    case CLIP_SWITCH:
        ec_cliptext_switch(clips, clips->switch_to);
        break;
    case CLIP_REMOVE: {
        int index = clips->switch_to;
        if (index < 0 || index >= clips->count) break;
        if (index == clips->active && !ec_cliptext_switch(clips, CLIP_EXAMPLES)) {
            ec_clip_library_free(&clips->library);
            ec_row_list_reset(&clips->list);
            clips->active = CLIP_EXAMPLES;
            clips->path[0] = clips->loaded_path[0] = 0;
        }
        memmove(&clips->libraries[index], &clips->libraries[index + 1],
                (size_t)(clips->count - index - 1) * sizeof clips->libraries[0]);
        clips->count--;
        if (clips->active > index) clips->active--;
        clips->switch_to = clips->active;
        if (clips->library.title) clips->error[0] = 0;
        break;
    }
    case CLIP_EDIT:
        if (clips->loaded_path[0] && ec_app_open(a, clips->loaded_path)) {
            clips->list.owner = 0;
            a->editor_focus_request = true;
        }
        break;
    case CLIP_INSERT: case CLIP_INSERT_NEW: {
        int row = clips->list.selected;
        if (row < 0 || (size_t)row >= clips->library.count) break;
        int tab = action == CLIP_INSERT_NEW ? ec_app_new(a) : a->active;
        if (tab < 0 || !ec_view_insert_clip(&a->docs[tab].view, clips->library.entries[row].body, ec_app_datetime(a, EC_DT_DATE))) {   /* ^@: the Date command's format */
            ec_app_statusf(a, "Cannot insert this clip. Use a writable document and a regular selection.");
            break;
        }
        clips->list.owner = 0;
        a->editor_focus_request = true;
        break;
    }
    default: break;
    }
}

void ec_cliptext_focus(ec_app *a) {
    if (a->cliptext.list.selected >= 0) a->cliptext.list.focus = a->cliptext.list.scroll = true;
}

void ec_cliptext_key(ec_app *a, int key) {
    ec_cliptext *clips = &a->cliptext;
    if (key == CUI_KEY_ENTER) clips->action = CLIP_INSERT;
    else if (key == CUI_KEY_ESCAPE) {
        clips->list.owner = 0;
        a->editor_focus_request = true;
    } else if (key == CUI_KEY_UP || key == CUI_KEY_DOWN) {
        int row = clips->list.selected + (key == CUI_KEY_UP ? -1 : 1);
        if (row >= 0 && (size_t)row < clips->library.count) {
            clips->list.selected = row;
            ec_cliptext_focus(a);
        }
    }
}

void ec_cliptext_panel(cui_ctx *ui, ec_app *a) {
    ec_cliptext *clips = &a->cliptext;
    if (cui_input(ui, "cliptext library path", clips->path, sizeof clips->path,
                  .label = "Library file", .size = CUI_SIZE_SM, .width = CUI_FILL) & CUI_SUBMITTED)
        clips->action = CLIP_LOAD;
    cui_row(ui, .gap = 4) {
        if (cui_button(ui, "Browse", .size = CUI_SIZE_SM)) clips->action = CLIP_BROWSE;
        if (cui_button(ui, "Reload", .size = CUI_SIZE_SM, .disabled = !clips->path[0])) clips->action = CLIP_LOAD;
        if (cui_button(ui, "Edit", .size = CUI_SIZE_SM, .disabled = !clips->loaded_path[0])) clips->action = CLIP_EDIT;
    }
    cui_row(ui, .gap = 4, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        const char *names[EC_CLIPTEXT_MAX_LIBRARIES + 1] = { "Examples" };
        for (int i = 0; i < clips->count; i++) names[i + 1] = ec_path_name(clips->libraries[i]);
        int selection = clips->initialized ? clips->switch_to + 1 : 0;
        clips->library_selector = cui_make_id(ui, "cliptext library");
        if (cui_select(ui, "cliptext library", names, clips->count + 1, &selection, .width = CUI_FILL)) {
            clips->switch_to = selection - 1;
            clips->action = CLIP_SWITCH;
        }
        if (cui_button(ui, "Remove", .size = CUI_SIZE_SM, .disabled = !clips->initialized || clips->switch_to < 0))
            clips->action = CLIP_REMOVE;
        if (cui_last_hovered(ui)) cui_tooltip(ui, "Remove this library from the list");
    }
    if (clips->error[0]) cui_text(ui, clips->error, .color = CUI_COLOR_DANGER);
    if (clips->library.title) cui_text(ui, clips->library.title);
    int first, last;
    float height = cui_get_rect(ui, cui_make_id(ui, "cliptext entries")).h;
    if (clips->reset_scroll) { cui_scroll_to(ui, "cliptext entries", 0); clips->reset_scroll = false; }
    ec_row_list_scroll(ui, &clips->list, "cliptext entries", height);
    cui_virtual_list_begin(ui, "cliptext entries", (int)clips->library.count, EC_LIST_ROW, CUI_FILL, &first, &last);
    for (int i = first; i < last; i++) {
        if (ec_row_list_item(ui, &clips->list, i, clips->library.entries[i].name, NULL)) clips->action = CLIP_INSERT;
        if (cui_last_hovered(ui)) cui_tooltip(ui, clips->library.entries[i].body);
    }
    cui_virtual_list_end(ui);
    bool selected = clips->list.selected >= 0;
    cui_row(ui, .gap = 4) {
        if (cui_button(ui, "Insert", .size = CUI_SIZE_SM, .disabled = !selected || a->active < 0 ||
                       a->docs[a->active].doc.read_only)) clips->action = CLIP_INSERT;
        if (cui_button(ui, "Insert as New", .size = CUI_SIZE_SM, .disabled = !selected)) clips->action = CLIP_INSERT_NEW;
    }
}
