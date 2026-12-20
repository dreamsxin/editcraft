/* Project > Edit Projects. The selection in the draft becomes active on OK. */
#ifndef EC_PROJECT_EDIT_H
#define EC_PROJECT_EDIT_H

#include "app/project_store.h"

struct ec_app;
typedef struct cui_ctx cui_ctx;

typedef struct ec_project_edit {
    bool open;
    ec_project_book draft;
    int item, action, naming;
    bool reveal_project, reveal_item;
    unsigned generation, fields;
    char name[128], error[256];
} ec_project_edit;

void ec_project_edit_open(struct ec_app *a);
void ec_project_edit_pending(struct ec_app *a);
void ec_project_edit_dialog(cui_ctx *ui, struct ec_app *a);
void ec_project_edit_free(ec_project_edit *edit);

#endif
