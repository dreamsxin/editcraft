/* ec_app: the application. Its state (the open documents, what is shown,
 * the recent files), the commands, and the one function that builds a frame.
 *
 * A frame (ec_app_frame) does three things, in this order:
 *   1. it runs what the input hook queued since the last frame, in order:
 *      commands, keys for the editor, text typed;
 *   2. it gives the keyboard back to the editor when nothing else has it;
 *   3. it builds the interface: menu bar, toolbar, editor, tabs, status bar,
 *      and the dialogs that are open.
 * Commands never run inside the input hook: one may open a file dialog,
 * which waits for the user, and nothing of the interface may be touched there. */
#ifndef EC_APP_H
#define EC_APP_H

#include "app/commands.h"
#include "core/ec_doc.h"
#include "core/ec_view.h"

#include <cui/cui.h>
#include <cui/cui_app.h>        /* cui_window_placement: where the window was */

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EC_RECENT_MAX 32
#define EC_PATH_MAX 1024

typedef struct ec_document {
    ec_doc doc;
    ec_view view;
} ec_document;

/* A question the interface is asking: may the changes of a document be
 * thrown away? The scope says what is being closed. */
typedef enum ec_ask { EC_ASK_NONE = 0, EC_ASK_CLOSE, EC_ASK_CLOSE_ALL, EC_ASK_CLOSE_OTHERS, EC_ASK_EXIT } ec_ask;

typedef struct ec_app {
    ec_document *docs;
    int count, cap;
    int active;                /* the document shown; -1 when there is none */
    int last_active;           /* the one shown before, for Window > Last Visited */
    int untitled_no;

    /* what is shown, and how */
    bool show_toolbar, show_status_bar, show_tabs, show_line_numbers, show_ruler, zoom_ctrl_wheel;
    float font_size;           /* of the editor, in points */

    /* the state of the interface as of the frame being built (or the last one) */
    bool menu_open;            /* a menu is showing: the keys are its own */
    bool editor_focused;       /* the editor has the keyboard */
    bool field_focused;        /* a text field of the interface has it */
    bool dialog_open;
    bool about_open;
    cui_id editor_id;
    char status[200];          /* the message at the left of the status bar */
    bool status_sticky;        /* a message stays until the next one */

    /* a question waiting for its answer */
    int ask, ask_doc, ask_target, keep, discard;

    /* the recent files, most recent first, each with where the caret was
     * when it was closed: opening it again puts the caret back */
    char *recent[EC_RECENT_MAX];
    int recent_count;
    size_t recent_anchor[EC_RECENT_MAX], recent_caret[EC_RECENT_MAX], recent_top[EC_RECENT_MAX];

    char *config_dir;          /* where the session and the settings go */
    cui_window_placement placement;
    bool hook_set;             /* the input hook is installed */

    /* the host: the window and the dialogs that are not drawn by the interface library */
    bool (*pick_file)(struct ec_app *a, bool saving, char *path, size_t cap);
    void (*set_title)(struct ec_app *a, const char *title);
    void (*quit)(struct ec_app *a);
} ec_app;

void ec_app_init(ec_app *a, const char *config_dir);
void ec_app_free(ec_app *a);

/* Registers the input hook (once) and builds one frame. */
void ec_app_frame(cui_ctx *ui, ec_app *a);

/* Documents */
int ec_app_new(ec_app *a);                        /* a new untitled document, shown; its index */
bool ec_app_open(ec_app *a, const char *path);    /* opens a file, or shows it when it is open already */
bool ec_app_open_text(ec_app *a, const char *path, const char *text, size_t len);   /* a document from text in memory */
void ec_app_activate(ec_app *a, int index);
void ec_app_move_tab(ec_app *a, int from, int to);   /* a tab changes place in the row */
void ec_app_close_tab(ec_app *a, int index);      /* closes a tab, asking about its changes when it has any */
void ec_app_answer(ec_app *a, int answer);        /* the answer to that question: 1 save the changes, 2 throw them away, 3 close nothing */
bool ec_app_save(ec_app *a, int index);           /* saves; asks for a name when the document has none */
void ec_app_set_recent(ec_app *a, const char *path);

/* Runs a command on the active document. false when it cannot (yet) run. */
bool ec_app_run(ec_app *a, int cmd);
void ec_app_statusf(ec_app *a, const char *format, ...);
void ec_app_quit(ec_app *a);                      /* closes the window, through the host */

/* The parts of the frame. */
void ec_menu_bar(cui_ctx *ui, ec_app *a);
void ec_toolbar(cui_ctx *ui, ec_app *a);
void ec_doc_tabs(cui_ctx *ui, ec_app *a);
void ec_status_bar(cui_ctx *ui, ec_app *a);
void ec_editor(cui_ctx *ui, ec_app *a);
/* A key pressed while the editor has the keyboard: true when the editor takes it. */
bool ec_editor_handles(int mods, int key);
bool ec_editor_key(ec_view *v, int mods, int key);

/* The session: the open files, where the caret was, the window, the recent
 * files (ec_session.c). */
bool ec_session_load(ec_app *a);
bool ec_session_save(ec_app *a);

#ifdef __cplusplus
}
#endif
#endif
