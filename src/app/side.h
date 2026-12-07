#ifndef EC_SIDE_H
#define EC_SIDE_H

#include "app/workspace.h"

typedef struct ec_side_entry {
    char *name;
    bool directory;
} ec_side_entry;

#define EC_SIDE_WIDTH 280

enum { EC_SIDE_DIRECTORY, EC_SIDE_CLIPTEXT, EC_SIDE_FUNCTIONS };

typedef struct ec_side {
    ec_side_entry *entries;
    int count, cap;
    ec_row_list list;
    bool show, focus_path, reset_scroll;
    int page;
    int action, activate;
    float float_x, float_y;
    cui_vec2 float_mouse;
    bool float_placed, float_moving;
    char folder[EC_PATH_MAX], path[EC_PATH_MAX], masks[128], note[100];
} ec_side;

struct ec_app;
void ec_side_init(ec_side *s);
void ec_side_free(ec_side *s);
void ec_side_command(struct ec_app *a, int command);
void ec_side_panel(cui_ctx *ui, struct ec_app *a);
void ec_side_float(cui_ctx *ui, struct ec_app *a);
void ec_side_pending(struct ec_app *a);
void ec_side_key(struct ec_app *a, int key);
bool ec_side_has_input(cui_ctx *ui, const struct ec_app *a);

#endif
