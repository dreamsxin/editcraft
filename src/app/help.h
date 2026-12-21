/* The Help dialogs and their selection state. */
#ifndef EC_HELP_H
#define EC_HELP_H

#include <cui/cui.h>
#include <stdbool.h>

struct ec_app;

typedef struct ec_help {
    bool open, open_issue_tracker;
    int command, topic, mods;
    cui_key key;                      /* selected key, or NONE to list the whole modifier set */
    unsigned generation;
    /* Context Help intercepts the gesture before it can reach a widget. */
    bool picking, pick_down, pick_click, pick_cancel;
    cui_vec2 pick_at;
    int prompt, context_menu, context_command;
} ec_help;

bool ec_help_input(cui_ctx *ui, const cui_input_event *ev, struct ec_app *a);

void ec_help_open(struct ec_app *a, int command);
void ec_help_pending(struct ec_app *a);
void ec_help_dialog(cui_ctx *ui, struct ec_app *a);

#endif
