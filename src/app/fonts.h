/* ec_fonts: the fonts the editor's text can be drawn in (fonts.c). */
#ifndef EC_FONTS_H
#define EC_FONTS_H

#include "app/workspace.h"          /* EC_PATH_MAX */

#include <stdbool.h>

#define EC_FONT_MAX 2048            /* as many fonts as the list holds */

typedef struct ec_font_entry {
    char path[EC_PATH_MAX];         /* the file, UTF-8 */
    char family[64], style[32];     /* as the file names its face; the file's own name when it gives none */
    int loaded;                     /* the interface library's font once it was loaded, for the sample and then the editor: -1 until then, -2 when it would not load */
} ec_font_entry;

typedef struct ec_fonts {
    ec_font_entry *items;           /* the fonts of the system that take one width, by family, style and path */
    int count, cap;
    bool listed;                    /* the system was asked for them */
    bool open;                      /* View > Screen Font > Set Font */
    bool printer;                   /* the dialog is Set Printer Font: the font chosen is the printer's own, not the editor's */
    char filter[64];
    int sel;                        /* the row chosen in the dialog: 0 is the built-in font, else the item sel - 1 */
    char size[8];                   /* the size asked for, in points */
    int shown[EC_FONT_MAX + 1];    /* the rows the filter leaves, in the order they are listed */
    int shown_count;
    int preview_row;                /* the row the sample waits for */
    int rest;                       /* frames since the choice came to that row: the sample loads the font once it has rested */
    unsigned generation;            /* counts the openings: the controls of the dialog are new each time */
    char error[80];                 /* what was wrong with the size, under its field */
    char note[160];                 /* said under the list: a font file that could not be read */
} ec_fonts;

struct ec_app;
typedef struct cui_ctx cui_ctx;

void ec_fonts_free(ec_fonts *f);
/* The editor draws in the first face of `file` from this frame on; an empty
 * `file` is the built-in font. The file and the size are what the next start
 * comes up with. False when the file is not a font that can be drawn: nothing
 * changes then. */
bool ec_app_set_font(struct ec_app *a, cui_ctx *ui, const char *file, int size);
/* At start-up, once the interface library has its context and the font for
 * CJK is known: the font the last start was left with. One that is gone gives
 * way to the built-in font. */
void ec_app_font_restore(struct ec_app *a, cui_ctx *ui);
void ec_set_font_open(struct ec_app *a, bool printer); /* View > Screen Font > Set Font; with printer: View > Printer Font > Set Printer Font, and the font chosen is the one the pages are set in */
void ec_fonts_pending(struct ec_app *a, cui_ctx *ui);   /* the start of a frame: the sample of the row chosen */
void ec_font_dialog(cui_ctx *ui, struct ec_app *a);     /* the dialog, when it is open */

#endif
