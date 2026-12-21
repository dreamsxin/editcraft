/* ec_window: Window > Others (Always on Top, Minimize as Tray Icon, Scroll Sync,
 * Next Document Row and Prev Document Row), File > Others (Lock Files,
 * Properties) and Edit > Clipboard > Undo/Redo to Last Save (window.c). */
#ifndef EC_WINDOW_H
#define EC_WINDOW_H

#include "app/layout.h"

#include <stdbool.h>
#include <stdint.h>

/* The document tabs as they were laid out last (layout.c tells, each frame). */
typedef struct ec_tab_rows {
    int count;                                   /* how many rows; 0 when they are not laid out in rows now */
    int ends[EC_LAYOUT_TAB_ROWS_MAX];            /* the exclusive end of each row, as an index among the documents */
    int page_start, page_end;                    /* of the last row: the part that is on the page shown */
} ec_tab_rows;

/* Where the document shown was scrolled to when it was last looked at (Scroll Sync). */
typedef struct ec_scroll_seen { uint64_t serial; size_t line, row; int x; bool lower; } ec_scroll_seen;

struct ec_app;
struct ec_document;

/* Whether one of these commands can run now, and whether one that is a setting is on. */
bool ec_window_can_run(struct ec_app *a, int cmd);
bool ec_window_is_on(const struct ec_app *a, int cmd);
/* Runs one of them. False when it is none of them, or when it could not be done. */
bool ec_window_command(struct ec_app *a, int cmd);
/* Check the host at frame start; synchronize scroll after wheel and caret movement. */
void ec_window_pending(struct ec_app *a);
void ec_window_scroll(struct ec_app *a);
/* Once the window exists: what was asked of it (Always on Top, as the session has it). */
void ec_window_start(struct ec_app *a);
/* The tabs as this frame laid them out. */
void ec_window_tabs_laid_out(struct ec_app *a, int rows, const int *ends, int page_start, int page_end);

/* File > Others > Lock Files. The document's file is held while Lock Files is
 * on and the file is one of the disk's. */
bool ec_lock_take(struct ec_app *a, struct ec_document *d);
void ec_lock_release(struct ec_document *d);
/* The locks of every document are let go. */
void ec_window_free(struct ec_app *a);

#endif
