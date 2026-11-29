#ifndef EC_APP_CLIPTEXT_H
#define EC_APP_CLIPTEXT_H

#include "app/workspace.h"
#include "core/ec_cliptext.h"

typedef struct ec_cliptext {
    ec_clip_library library;
    ec_row_list list;
    char path[EC_PATH_MAX], loaded_path[EC_PATH_MAX], error[120];
    int action;
    bool initialized, reset_scroll;
} ec_cliptext;

void ec_cliptext_pending(struct ec_app *a);
void ec_cliptext_panel(cui_ctx *ui, struct ec_app *a);
void ec_cliptext_focus(struct ec_app *a);
void ec_cliptext_key(struct ec_app *a, int key);

#endif
