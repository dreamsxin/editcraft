/* ec_winlist: Window > Window List (winlist.c). */
#ifndef EC_WINLIST_H
#define EC_WINLIST_H

#include <stdbool.h>
#include <stdint.h>

/* What the buttons of the dialog ask for. All of it is done at the start of
 * the next frame: Activate, Save and Close with the dialog gone (a question
 * about changes or a file dialog may follow), Up, Down and Sort with it still
 * showing, as they only move tabs. */
enum { EC_WINLIST_NONE = 0, EC_WINLIST_ACTIVATE, EC_WINLIST_SAVE, EC_WINLIST_CLOSE, EC_WINLIST_UP, EC_WINLIST_DOWN, EC_WINLIST_SORT };

typedef struct ec_winlist {
    bool open;                  /* the dialog is showing */
    uint64_t cursor, anchor;    /* the document the keyboard is on, and where a range of picks begins: their serials */
    uint64_t *picked;           /* the documents picked, by serial */
    int picked_count, picked_cap;
    int action;                 /* what a button asked for (EC_WINLIST_*) */
    bool mouse_was_down;        /* tells a click on a row from the keyboard activating it */
    unsigned generation;        /* counts the openings: the controls of the dialog are new each time */
} ec_winlist;

struct ec_app;
typedef struct cui_ctx cui_ctx;

void ec_winlist_free(ec_winlist *w);
/* Whether the document at `index` is among those picked: the scope of a close asked from the dialog. */
bool ec_winlist_picked(const struct ec_app *a, int index);
/* Window > Window List: the document shown is the one the keyboard is on, and the one picked */
void ec_winlist_open(struct ec_app *a);
/* The start of a frame: what a button asked for, with the dialog gone */
void ec_winlist_pending(struct ec_app *a);
void ec_winlist_dialog(cui_ctx *ui, struct ec_app *a);     /* the dialog, when it is open */

#endif
