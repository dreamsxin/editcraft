/* ec_hex: see the header. */
#include "app/app.h"
#include "app/hex.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EC_HEX_VIEW "document bytes"   /* the view's id */

static ec_document *ec__shown(ec_app *a) { return a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL; }

bool ec_hex_on(const ec_app *a) { return a->active >= 0 && a->active < a->count && a->docs[a->active].hex; }

bool ec_hex_blocks(const ec_app *a, int cmd) {
    if (!ec_hex_on(a) || cmd < EC_EDIT_UNDO || cmd > EC_EDIT_HEX_VIEWER) return false;
    switch (cmd) {            /* the switches, the questions and the view itself go on working */
    case EC_EDIT_COPY_ON_MOUSE_SELECT: case EC_EDIT_PASTE_ON_RIGHT_CLICK: case EC_EDIT_FIXED_COLUMN_PASTE:
    case EC_EDIT_COPY_ON_SELECTION_ONLY: case EC_EDIT_LOCK_INSERT_MODE: case EC_EDIT_ALLOW_DRAG_DROP:
    case EC_EDIT_ALLOW_VIRTUAL_SPACE: case EC_EDIT_HEX_VIEWER: case EC_EDIT_CHARACTER_COUNT:
    case EC_EDIT_CUSTOMIZE_DATE_TIME: case EC_EDIT_TABS_TO_SPACES_IN_FILES:
        return false;
    default:
        return true;
    }
}

/* The bytes of the document's file, as Save would write them: made again when
 * the document, its text or its encoding is another than when they were made. */
static size_t ec__bytes(ec_app *a, ec_document *d) {
    ec_hex *h = &a->hex;
    char *text;
    size_t len = 0;
    if (h->serial == d->serial && h->seq == d->doc.edit_seq && h->enc == (int)d->doc.enc) return h->len;
    if (h->serial != d->serial) {                   /* another document: nothing is taken in it yet, and nothing is waited for */
        memset(&h->sel, 0, sizeof h->sel);
        h->pending = false;
    }
    h->serial = d->serial;
    h->seq = d->doc.edit_seq;
    h->enc = (int)d->doc.enc;
    free(h->bytes);
    h->bytes = NULL;
    h->len = 0;
    text = ec_saved_text(d, &len);
    if (text) h->bytes = ec_doc_encode_text(&d->doc, text, len, &h->len);
    free(text);
    if (!h->bytes) ec_app_statusf(a, "The text cannot be shown as bytes in this encoding on this system.");
    return h->len;
}

void ec_hex_toggle(ec_app *a) {
    ec_document *d = ec__shown(a);
    if (!d) return;
    ec_suggest_close(a);
    d->hex = !d->hex;
    if (d->hex) {
        ec__bytes(a, d);
        a->hex.focus = true;                        /* the keys work at once, as they do in the editor */
        if (a->hex.bytes)
            ec_app_statusf(a, "Hex Viewer: the document as the bytes of its file, %lu of them.  The arrows move, Shift and the pointer take a range, Ctrl+C copies it as hex. Edit > Hex Viewer shows the text again.", (unsigned long)a->hex.len);
    } else {
        a->editor_focus_request = true;
        ec_app_statusf(a, "Hex Viewer off.");
    }
}

void ec_hex_view(cui_ctx *ui, ec_app *a) {
    ec_document *d = ec__shown(a);
    ec_hex *h = &a->hex;
    cui_hex_result r;
    if (!d || !d->hex) return;
    ec__bytes(a, d);
    if (h->pending && h->len) cui_hex_view_goto(ui, EC_HEX_VIEW, h->offset < h->len ? h->offset : h->len - 1);
    h->pending = false;
    memset(&r, 0, sizeof r);
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .pad = 6, .bg = CUI_COLOR_BACKGROUND) {
        r = cui_hex_view(ui, EC_HEX_VIEW, h->bytes, h->len, &h->sel, .height = -1, .size = a->font_size, .focus = h->focus);
    }
    h->focus = false;
    h->copied = r.copied;
}

void ec_hex_goto(ec_app *a, unsigned long long offset) {
    ec_document *d = ec__shown(a);
    ec_hex *h = &a->hex;
    if (!d || !d->hex) return;
    ec__bytes(a, d);
    if (!h->len) { ec_app_statusf(a, "The document has no bytes to go to."); return; }
    h->offset = offset < h->len ? (size_t)offset : h->len - 1;
    h->pending = true;
    ec_app_statusf(a, "Offset 0x%llX of %llX bytes", (unsigned long long)h->offset, (unsigned long long)h->len);
}

void ec_hex_free(ec_app *a) {
    free(a->hex.bytes);
    a->hex.bytes = NULL;
    a->hex.len = 0;
    a->hex.serial = 0;
}
