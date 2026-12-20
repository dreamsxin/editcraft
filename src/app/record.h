/* record.h: Tools > Record. Record Keystrokes takes down the keys and the text
 * that come in while it is on, as the input hook sees them: what the editor
 * takes, and what a dialog or a field of the interface takes. A character key
 * pressed on its own is not written down: what it types comes as text, and
 * that is recorded. The mouse is not: no click, no caret placed with it, no
 * menu chosen with it. Playback feeds the keys and the text in again through
 * the same entry points, a key at a time and the text of a run at once, so
 * that what a key opens is there for what comes after it.
 *
 * Export and Import keep a recording in a text file (*.mac): one line for each
 * key and each text, keys written as shortcuts are ("key Ctrl+Home"), text with
 * backslash escapes. It can be read and kept with the work. EditPlus' own
 * recording files are not in this format, and cannot be read. */
#ifndef EC_RECORD_H
#define EC_RECORD_H

#include <cui/cui.h>

#include <stdbool.h>
#include <stdio.h>

struct ec_app;
struct cui_ctx;

enum { EC_REC_KEY, EC_REC_TEXT };
enum { EC_RECORD_EVENTS_MAX = 65536, EC_RECORD_TEXT_MAX = 1 << 20 };   /* when one of these is reached the recording ends */
enum { EC_RECORD_TIMES_MAX = 9999 };                                   /* Playback Multiple: the repeat count */

typedef struct ec_rec_event {
    unsigned char kind;
    int key, mods;               /* a key pressed: EC_REC_KEY, with the modifiers it was pressed with */
    char *text;                  /* typed text: EC_REC_TEXT */
} ec_rec_event;

typedef struct ec_record {
    bool on;                     /* Record Keystrokes is taking them down */
    ec_rec_event *event;
    size_t n, cap, bytes;        /* bytes: the typed text altogether */
    bool playing;
    size_t at;                   /* the next one to feed in */
    int left;                    /* playbacks still to come, the one going on among them */
    bool to_end;                 /* Playback Multiple: "Stop at the end of file" */
    unsigned wait;               /* frames to let pass before the next one goes in, or before the playback is judged over */
    unsigned long passes;        /* playbacks that ended */
    bool injecting, took;        /* the events of the playback are going in; the hook took the last key */
    bool ask;                    /* the Playback Multiple dialog */
    char times[8];
    bool until_end;
    char error[96];
    bool view;                   /* the View Recording dialog */
    bool export_asked;           /* its Export button: the file dialog opens when the next frame begins */
    unsigned generation;         /* counts the openings of the dialogs: their controls are new each time */
} ec_record;

/* from the input hook, for every key and text event, with what the hook
 * answered: what is recorded while Record Keystrokes is on; an event of the
 * user's own that comes while a playback goes on stops it */
void ec_record_take(struct ec_app *a, const cui_input_event *ev, bool took);
void ec_record_toggle(struct ec_app *a);                         /* Tools > Record Keystrokes: begins, or ends */
void ec_record_play(struct ec_app *a, int times, bool to_end);   /* Playback Recording: once; Playback Multiple: as asked */
void ec_record_stop(struct ec_app *a, const char *why);
/* the start of a frame, after what the dialogs decided is done: the next keys
 * of a playback go in (through the hook, into the queue), and what the View
 * Recording dialog asked for is done */
void ec_record_pending(struct ec_app *a, cui_ctx *ui);
void ec_record_export(struct ec_app *a);
void ec_record_import(struct ec_app *a);
void ec_record_ask_open(struct ec_app *a);                       /* the Playback Multiple dialog */
void ec_record_view_open(struct ec_app *a);                      /* the View Recording dialog */
bool ec_record_dialog_open(const struct ec_app *a);
void ec_record_dialog(cui_ctx *ui, struct ec_app *a);             /* those two, at the end of a frame */
void ec_record_discard(ec_record *r);                             /* its events are let go of, and there are none */
void ec_record_free(struct ec_app *a);

/* The recording as the text of a file, and back again. */
bool ec_record_write(const ec_record *r, FILE *file, char *error, size_t cap);
bool ec_record_read(ec_record *r, const char *text, size_t len, char *error, size_t cap);   /* `r` stays as it was when it fails */
/* one line for an event, as View Recording shows it */
void ec_record_describe(const struct ec_app *a, const ec_rec_event *e, char *out, size_t cap);

#endif
