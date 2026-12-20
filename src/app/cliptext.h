#ifndef EC_APP_CLIPTEXT_H
#define EC_APP_CLIPTEXT_H

#include "app/workspace.h"
#include "app/host.h"
#include "core/ec_cliptext.h"

#define EC_CLIPTEXT_MAX_LIBRARIES 32
#define EC_CLIPTEXT_TITLE_MAX 256
#define EC_CLIPTEXT_BODY_MAX 8192

enum { EC_CLIP_DRAG_NONE, EC_CLIP_DRAG_ITEM, EC_CLIP_DRAG_SELECTION };

typedef struct ec_cliptext {
    ec_clip_library library;
    ec_row_list list;
    cui_id library_selector;
    char path[EC_PATH_MAX], loaded_path[EC_PATH_MAX], error[120];
    char libraries[EC_CLIPTEXT_MAX_LIBRARIES][EC_PATH_MAX];
    char restore_path[EC_PATH_MAX];
    int count, active, switch_to, action;
    bool initialized, reset_scroll, sorted, has_stamp;
    ec_host_stamp stamp;
    int dialog, edit_row, menu_row;
    unsigned dialog_id;
    char *title, *body;
    size_t title_cap, body_cap;
    int drag_kind, drag_row, move_to;
    bool dragging, drag_released;
    cui_vec2 drag_start;
    uint64_t drag_serial, drag_edit_seq;
    size_t drag_first, drag_last;
    int drag_left, drag_right;
    uint64_t drop_serial, drop_edit_seq;
    size_t drop_line, drop_row;
    int drop_cell;
} ec_cliptext;

bool ec_cliptext_register(ec_cliptext *clips, const char *path);
void ec_cliptext_free(ec_cliptext *clips);
/* Restore the active library on first use, even when the side panel is hidden. */
const ec_clip_library *ec_cliptext_current(ec_cliptext *clips);
void ec_cliptext_pending(struct ec_app *a);
void ec_cliptext_panel(cui_ctx *ui, struct ec_app *a);
void ec_cliptext_dialogs(cui_ctx *ui, struct ec_app *a);
void ec_cliptext_focus(struct ec_app *a);
void ec_cliptext_key(struct ec_app *a, int key);
bool ec_cliptext_drag_active(cui_ctx *ui, const struct ec_app *a);
bool ec_cliptext_selection_arm(cui_ctx *ui, struct ec_app *a);
bool ec_cliptext_selection_current(const struct ec_app *a);
void ec_cliptext_drop(struct ec_app *a, uint64_t serial, uint64_t edit_seq, size_t line, size_t row, int cell);

#endif
