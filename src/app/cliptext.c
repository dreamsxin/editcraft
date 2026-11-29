#include "app/app.h"
#include "app/host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CLIP_NONE, CLIP_LOAD, CLIP_BROWSE, CLIP_EDIT, CLIP_INSERT, CLIP_INSERT_NEW };

static bool ec_cliptext_load(ec_cliptext *clips, const char *path) {
    if (!path || !*path || strlen(path) >= sizeof clips->path) return false;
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

void ec_cliptext_pending(ec_app *a) {
    ec_cliptext *clips = &a->cliptext;
    int action = clips->action;
    clips->action = CLIP_NONE;
    if (!a->side.show || a->side.page != EC_SIDE_CLIPTEXT) return;
    if (!clips->initialized) {
        char *exe = ec_host_exe_dir();
        char *path = exe ? ec_path_join(exe, "assets/cliptext/examples.ctl") : NULL;
        if (!ec_cliptext_load(clips, path) && !clips->error[0])
            snprintf(clips->error, sizeof clips->error, "Could not load the example library.");
        free(path);
        free(exe);
        clips->initialized = true;
    }
    switch (action) {
    case CLIP_LOAD: {
        char *path = ec_host_full_path(clips->path);
        if (path) ec_cliptext_load(clips, path);
        else snprintf(clips->error, sizeof clips->error, "Could not resolve the library path.");
        free(path);
        break;
    }
    case CLIP_BROWSE: {
        char path[EC_PATH_MAX] = "";
        if (a->pick_file && a->pick_file(a, false, path, sizeof path) && path[0]) ec_cliptext_load(clips, path);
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
        if (tab < 0 || !ec_view_insert_clip(&a->docs[tab].view, clips->library.entries[row].body)) {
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
