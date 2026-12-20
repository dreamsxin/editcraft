/* ec_hex: Edit > Hex Viewer. A document shown in it is its file's bytes: the
 * text in the encoding it is saved with, the byte order mark included. The
 * view is the interface library's (cui_hex_view): the offsets, the bytes in
 * hexadecimal and as characters; a byte or a range of them is taken with the
 * pointer or the keys and copied. It only shows: nothing is changed there,
 * the commands of the Edit menu wait until the text is shown again, and the
 * same command shows it. Search > Go to Line/Offset goes to an offset in it,
 * and View > Screen Font > Larger/Smaller Font Size change its type. The
 * bytes are made when the document comes to the view, and again when it
 * changes. */
#ifndef EC_HEX_H
#define EC_HEX_H

#include <cui/cui.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ec_app;
struct cui_ctx;

typedef struct ec_hex {
    uint64_t serial;             /* the document whose bytes are kept */
    uint64_t seq;                /* the document as it was when they were made */
    int enc;                     /* and its encoding then */
    unsigned char *bytes;        /* NULL when they could not be made, or none were yet */
    size_t len;
    cui_hex_selection sel;       /* the bytes taken in the view */
    bool focus;                  /* the view takes the keyboard on the frame it is shown */
    bool pending;                /* Go to Line/Offset asked for an offset */
    size_t offset;
    bool copied;                 /* Ctrl+C in the view put the bytes taken on the clipboard (the self-test looks at it) */
} ec_hex;

/* Edit > Hex Viewer: the document shown is its bytes, or its text again. */
void ec_hex_toggle(struct ec_app *a);
/* The view, in place of the editor, for a document shown in Hex Viewer. */
void ec_hex_view(struct cui_ctx *ui, struct ec_app *a);
/* Search > Go to Line/Offset in the Hex Viewer: the cursor goes to `offset`,
 * which is kept inside the bytes. */
void ec_hex_goto(struct ec_app *a, unsigned long long offset);
/* Is the document shown in Hex Viewer? */
bool ec_hex_on(const struct ec_app *a);
/* While the document's bytes are shown, the commands that would change it or
 * work on the text's selection do not run: the keys are the view's (Ctrl+C
 * and Ctrl+A are its own), the rest waits for the text. */
bool ec_hex_blocks(const struct ec_app *a, int cmd);
void ec_hex_free(struct ec_app *a);

#endif
