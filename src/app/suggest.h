/* ec_suggest: Edit > Suggest. The words of the document (Suggest from
 * Document) or of every open file (Suggest from All Open Files) that begin
 * with the part of a word that is before the caret are offered in a list under
 * the caret. What is typed makes that part longer or shorter, and the list
 * follows; the word taken replaces the part. The list has no keyboard of its
 * own: the editor keeps it, and the keys the list takes are told apart at the
 * start of the frame (ec_suggest_key). */
#ifndef EC_SUGGEST_H
#define EC_SUGGEST_H

#include <stdbool.h>
#include <stdint.h>

struct ec_app;
struct ec_clip_library;
struct cui_ctx;

/* Shift+F2: the current library's titles, with their bodies kept until the
 * list closes (the library can be edited or reloaded in the meantime). */
bool ec_suggest_clips(struct ec_app *a, const struct ec_clip_library *library);

enum { EC_SUGGEST_VISIBLE = 10,    /* rows of the list that show at once */
       EC_SUGGEST_GAP = 4 };        /* between two rows: the chosen row has a background of its own, which must not touch the next row's place */

enum { EC_SUGGEST_TAGS = 3 };

typedef struct ec_suggest {
    bool open;
    int source;                   /* 0: the document; 1: all open files; 2: Cliptext; 3: tags */
    char **bodies;                /* Cliptext only, indexed like words */
    uint64_t serial;              /* the document the list belongs to */
    size_t start;                 /* where the part of the word before the caret begins */
    char prefix[256];             /* that part */
    char **words;                 /* every distinct word of the source, in the order of the alphabet */
    int count;
    int *shown;                   /* the words that begin with the part: indexes into words */
    int shown_count, selected;
    float x, y;                   /* the left top of the list, fixed where it first shows: under the caret's row */
    bool placed;
    bool take;                    /* a row was clicked: its word is taken once the list is drawn */
    bool held;                    /* the pointer is down on the list: the press takes the keyboard from the editor for a moment, and the list stays until the click is over */
    bool mouse_seen, hover_armed; /* the pointer chooses a row once it has moved since the list opened, a key chose or the part changed */
    float mouse_x, mouse_y;
} ec_suggest;

/* Suggest from Document (all_files false) and Suggest from All Open Files. */
void ec_suggest_command(struct ec_app *a, int source);
/* A key while the list is open: true when the list took it. */
bool ec_suggest_key(struct ec_app *a, int key);
/* At the start of a frame: the list follows what was typed, and closes when
 * there is no part of a word before the caret any more. */
void ec_suggest_frame(struct ec_app *a);
/* The list under the caret, when it is open: drawn over the frame. */
void ec_suggest_panel(struct cui_ctx *ui, struct ec_app *a);
void ec_suggest_close(struct ec_app *a);
void ec_suggest_free(struct ec_app *a);

#endif
