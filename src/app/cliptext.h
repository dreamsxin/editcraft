#ifndef EC_APP_CLIPTEXT_H
#define EC_APP_CLIPTEXT_H

#include "app/workspace.h"
#include "core/ec_cliptext.h"

#define EC_CLIPTEXT_MAX_LIBRARIES 32

typedef struct ec_cliptext {
    ec_clip_library library;
    ec_row_list list;
    cui_id library_selector;
    char path[EC_PATH_MAX], loaded_path[EC_PATH_MAX], error[120];
    char libraries[EC_CLIPTEXT_MAX_LIBRARIES][EC_PATH_MAX];
    char restore_path[EC_PATH_MAX];
    int count, active, switch_to, action;
    bool initialized, reset_scroll;
} ec_cliptext;

bool ec_cliptext_register(ec_cliptext *clips, const char *path);
void ec_cliptext_pending(struct ec_app *a);
void ec_cliptext_panel(cui_ctx *ui, struct ec_app *a);
void ec_cliptext_focus(struct ec_app *a);
void ec_cliptext_key(struct ec_app *a, int key);

#endif
