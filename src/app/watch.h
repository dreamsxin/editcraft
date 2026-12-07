/* ec_watch: Document > Log File Watch and Document > Monitor Clipboard
 * (watch.c). */
#ifndef EC_WATCH_H
#define EC_WATCH_H

#include <cui/cui.h>

#include <stdbool.h>

struct ec_app;
struct ec_document;

typedef struct ec_watch {
    bool monitor_clipboard;         /* Document > Monitor Clipboard: what the clipboard changes to goes at the end of the document shown */
    char *clip_seen;                /* the text of the clipboard as it was last looked at; NULL when there was none, or the monitor is off */
    double file_time, clip_time;    /* when the files and the clipboard were looked at last (cui_time) */
} ec_watch;

/* Document > Log File Watch: on or off for one document. A document without a file cannot be watched. */
void ec_log_watch_toggle(struct ec_app *a, struct ec_document *d);

/* Document > Monitor Clipboard: on or off, for the whole program. What is in the clipboard when it is turned on is not put anywhere. */
void ec_clipboard_monitor_toggle(cui_ctx *ui, struct ec_app *a);

/* Takes down what the document's file is now, so that a change made by the program itself (a save) is not taken for one made elsewhere. */
void ec_document_stamp(struct ec_document *d);

/* The start of a frame, after the commands: looks at the files that are watched and at the clipboard, each as often as its turn comes. */
void ec_app_watch(cui_ctx *ui, struct ec_app *a);

void ec_watch_free(struct ec_app *a);

#endif
