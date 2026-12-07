/* ec_winlist: Window > Window List. The dialog lists the documents that are
 * open. One or many of them are picked: a click picks one, Ctrl+click adds
 * one to the pick or takes it out, Shift+click takes the range from the last
 * one clicked, and the keys do the same with Shift. The buttons act on the
 * pick: Activate shows the first of it, Save saves each of them, Close
 * Window(s) closes them, asking about changes as Close does; Up and Down move
 * each selected tab one place, preserving their order. Sort orders the tabs
 * by name. Upload opens the transfer dialog with the selected documents.
 *
 * Documents are remembered by their serials, which stay with them when tabs
 * move or close. The buttons only record what was asked for: it is done at
 * the start of the next frame, because the editor of a frame was built for
 * the documents as they were (a tab moved now would leave it drawing another
 * document's slot), and a question about changes or a file dialog may follow
 * a close or a save, and neither may come up while the frame that drew the
 * dialog is still being built. */
#include "app/app.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* the document with this serial: its index, or -1 */
static int ec__at(const ec_app *a, uint64_t serial) {
    for (int i = 0; i < a->count; i++) if (a->docs[i].serial == serial) return i;
    return -1;
}

static bool ec__has(const ec_winlist *w, uint64_t serial) {
    for (int i = 0; i < w->picked_count; i++) if (w->picked[i] == serial) return true;
    return false;
}

static void ec__pick(ec_winlist *w, uint64_t serial) {
    if (ec__has(w, serial)) return;
    if (w->picked_count == w->picked_cap) {
        int cap = w->picked_cap ? w->picked_cap * 2 : 16;
        uint64_t *picked = (uint64_t *)realloc(w->picked, (size_t)cap * sizeof *picked);
        if (!picked) return;
        w->picked = picked;
        w->picked_cap = cap;
    }
    w->picked[w->picked_count++] = serial;
}

static void ec__unpick(ec_winlist *w, uint64_t serial) {
    for (int i = 0; i < w->picked_count; i++)
        if (w->picked[i] == serial) {
            w->picked[i] = w->picked[--w->picked_count];
            return;
        }
}

static void ec__pick_only(ec_winlist *w, uint64_t serial) {
    w->picked_count = 0;
    ec__pick(w, serial);
}

/* the documents from the anchor to the cursor, in the order of the tabs */
static void ec__pick_range(ec_app *a, ec_winlist *w) {
    int from = ec__at(a, w->anchor), to = ec__at(a, w->cursor);
    if (from > to) { int t = from; from = to; to = t; }
    if (from < 0 || to < 0) { ec__pick_only(w, w->cursor); return; }
    w->picked_count = 0;
    for (int i = from; i <= to; i++) ec__pick(w, a->docs[i].serial);
}

/* the first of the pick in the order of the tabs, else the document the keyboard is on: its index, or -1 */
static int ec__first(const ec_app *a, const ec_winlist *w) {
    for (int i = 0; i < a->count; i++) if (ec__has(w, a->docs[i].serial)) return i;
    return ec__at(a, w->cursor);
}

/* the order of two names: letters without regard to their case, and a run of
 * digits as a number, so that "Untitled 2" comes before "Untitled 10" */
static int ec__name_cmp(const char *a, const char *b) {
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            char *ea, *eb;
            unsigned long na = strtoul(a, &ea, 10), nb = strtoul(b, &eb, 10);
            if (na != nb) return na < nb ? -1 : 1;
            a = ea;
            b = eb;
            continue;
        }
        {
            int ca = tolower((unsigned char)*a++), cb = tolower((unsigned char)*b++);
            if (ca != cb) return ca < cb ? -1 : 1;
        }
    }
    return *a ? 1 : *b ? -1 : 0;
}

/* the tabs in the order of the documents' names; the document shown stays the one shown */
static void ec__sort(ec_app *a) {
    int n = a->count;
    uint64_t *serials = (uint64_t *)malloc((size_t)n * sizeof *serials);
    int *order = (int *)malloc((size_t)n * sizeof *order);
    if (!serials || !order) { free(serials); free(order); return; }
    for (int i = 0; i < n; i++) {                        /* each takes its place among those before it */
        int j = i;
        serials[i] = a->docs[i].serial;
        order[i] = i;
        while (j > 0 && ec__name_cmp(a->docs[order[j - 1]].doc.name ? a->docs[order[j - 1]].doc.name : "",
                                     a->docs[order[j]].doc.name ? a->docs[order[j]].doc.name : "") > 0) {
            int t = order[j - 1];
            order[j - 1] = order[j];
            order[j] = t;
            j--;
        }
    }
    for (int k = 0; k < n; k++) {                        /* moved into place from the left: those before k are done with */
        int at = ec__at(a, serials[order[k]]);
        if (at >= 0 && at != k) ec_app_move_tab(a, at, k);
    }
    free(serials);
    free(order);
}

/* Move each selected tab at most one place without moving past another
 * selected tab. Iterate from the edge we are moving toward. */
static void ec__move(ec_app *a, int way) {
    const ec_winlist *w = &a->winlist;
    if (w->picked_count == 0) {
        int i = ec__first(a, w), to = i + way;
        if (i >= 0 && to >= 0 && to < a->count) ec_app_move_tab(a, i, to);
        return;
    }
    int i = way < 0 ? 1 : a->count - 2;
    while (i >= 0 && i < a->count && i + way >= 0 && i + way < a->count) {
        if (ec__has(w, a->docs[i].serial) && !ec__has(w, a->docs[i + way].serial))
            ec_app_move_tab(a, i, i + way);
        i -= way;
    }
}

/* the folder of a document's file, to tell documents of one name apart: nothing for a document without a file */
static void ec__folder(char *out, size_t cap, const ec_document *d) {
    const char *path = d->doc.path, *slash = strrchr(path ? path : "", '/'), *back = strrchr(path ? path : "", '\\');
    out[0] = 0;
    if (!path) return;
    if (back && (!slash || back > slash)) slash = back;
    if (slash && slash > path) snprintf(out, cap, "%.*s", (int)(slash - path), path);
}

/* ------------------------------------------------------------ lifetime ---- */

void ec_winlist_free(ec_winlist *w) {
    free(w->picked);
    memset(w, 0, sizeof *w);
}

bool ec_winlist_picked(const ec_app *a, int index) {
    return index >= 0 && index < a->count && ec__has(&a->winlist, a->docs[index].serial);
}

void ec_winlist_open(ec_app *a) {
    ec_winlist *w = &a->winlist;
    if (a->active < 0 || a->active >= a->count) return;
    w->cursor = w->anchor = a->docs[a->active].serial;
    ec__pick_only(w, w->cursor);
    w->action = EC_WINLIST_NONE;
    w->mouse_was_down = false;
    w->clicked_serial = 0;
    w->generation++;
    w->open = true;
}

/* The start of a frame: what a button asked for */
void ec_winlist_pending(ec_app *a) {
    ec_winlist *w = &a->winlist;
    int action = w->action, i;
    if (action == EC_WINLIST_NONE) return;
    w->action = EC_WINLIST_NONE;
    if (action == EC_WINLIST_UP) ec__move(a, -1);
    else if (action == EC_WINLIST_DOWN) ec__move(a, 1);
    else if (action == EC_WINLIST_SORT) ec__sort(a);
    else if (action == EC_WINLIST_UPLOAD) {
        ec_uploads_open_selected(a, w->picked, (size_t)w->picked_count);
    } else if (action == EC_WINLIST_ACTIVATE) {
        i = ec__first(a, w);
        if (i >= 0) ec_app_activate(a, i);
    } else if (action == EC_WINLIST_SAVE) {
        for (i = 0; i < a->count; i++)
            if (ec_winlist_picked(a, i) && !ec_app_save(a, i)) break;
    } else if (action == EC_WINLIST_CLOSE && !w->open) {
        ec_app_close_picked(a);
    }
}

/* ------------------------------------------------------------ the dialog ---- */

void ec_winlist_dialog(cui_ctx *ui, ec_app *a) {
    ec_winlist *w = &a->winlist;
    bool released, enter = false;
    int first = 0, last = -1, at = ec__at(a, w->cursor);
    float row_h = 30, list_h;
    if (!a->count) { w->open = false; return; }
    if (at < 0) {                                     /* the document the keyboard was on is gone: the one shown */
        at = a->active >= 0 && a->active < a->count ? a->active : 0;
        w->cursor = a->docs[at].serial;
    }
    a->dialog_open = true;
    released = w->mouse_was_down && !cui_mouse_down(ui, CUI_MOUSE_LEFT);
    w->mouse_was_down = cui_mouse_down(ui, CUI_MOUSE_LEFT);
    list_h = fmaxf(fminf(cui_viewport_size(ui).y - 420.0f, 240.0f), 96.0f);
    cui_dialog(ui, "Window List", &w->open,
               .description = "The documents that are open. Click picks one; Ctrl+click adds to the pick; Shift+click takes a range.", .width = 620) {
        cui_push_id_int(ui, (int)w->generation);
        /* the keys: no field is in the dialog, so the list has them. Up and Down move to a document and pick it, with
         * Shift from the anchor to it; Space adds the one under the keyboard to the pick or takes it out; Enter shows the pick */
        int mods = cui_key_mods(ui);
        int step = cui_key_pressed(ui, CUI_KEY_DOWN) ? 1 : cui_key_pressed(ui, CUI_KEY_UP) ? -1
                : cui_key_pressed(ui, CUI_KEY_PAGE_DOWN) ? 8 : cui_key_pressed(ui, CUI_KEY_PAGE_UP) ? -8 : 0;
        enter = cui_key_pressed(ui, CUI_KEY_ENTER);
        if (step) {
            int to = at + step;
            to = to < 0 ? 0 : to >= a->count ? a->count - 1 : to;
            w->cursor = a->docs[to].serial;
            if (mods & CUI_MOD_SHIFT) ec__pick_range(a, w);
            else { ec__pick_only(w, w->cursor); w->anchor = w->cursor; }
            at = to;
        }
        if (cui_key_pressed(ui, CUI_KEY_SPACE)) {
            if (ec__has(w, w->cursor)) ec__unpick(w, w->cursor);
            else ec__pick(w, w->cursor);
        }

        cui_virtual_list_begin(ui, "documents", a->count, row_h, (cui_size){ CUI_SIZE_FIXED, list_h }, &first, &last);
        for (int i = first; i < a->count && i <= last; i++) {
            const ec_document *d = &a->docs[i];
            char title[300], folder[EC_PATH_MAX];
            snprintf(title, sizeof title, "%s%s", d->doc.name ? d->doc.name : "Untitled", d->doc.modified ? " *" : "");
            ec__folder(folder, sizeof folder, d);
            /* what the library makes of Enter or Space on the row that has its focus is not a click: only the pointer picks */
            if (cui_list_item(ui, title, .trailing = *folder ? folder : NULL, .selected = ec__has(w, d->serial)) && released) {
                int click = cui_key_mods(ui);
                w->cursor = d->serial;
                if (click & CUI_MOD_SHIFT) ec__pick_range(a, w);
                else if (click & CUI_MOD_CTRL) {
                    if (ec__has(w, d->serial)) ec__unpick(w, d->serial);
                    else ec__pick(w, d->serial);
                } else {
                    double now = cui_time(ui);
                    bool twice = w->clicked_serial == d->serial && now - w->clicked_at <= 0.4;
                    ec__pick_only(w, d->serial);
                    w->anchor = d->serial;
                    w->clicked_at = now;
                    if (twice) { w->action = EC_WINLIST_ACTIVATE; w->open = false; }
                }
                w->clicked_serial = click & (CUI_MOD_SHIFT | CUI_MOD_CTRL) ? 0 : d->serial;
            }
        }
        cui_virtual_list_end(ui);
        if (at < first || at >= last) cui_scroll_to(ui, "documents", (float)(at > 2 ? at - 2 : 0) * row_h);   /* the document under the keyboard stays in view */

        cui_row(ui, .gap = 8) {
            if (cui_button(ui, "Save")) w->action = EC_WINLIST_SAVE;
            if (cui_button(ui, "Close Window(s)")) { w->action = EC_WINLIST_CLOSE; w->open = false; }
            if (cui_button(ui, "Up")) w->action = EC_WINLIST_UP;
            if (cui_button(ui, "Down")) w->action = EC_WINLIST_DOWN;
            if (cui_button(ui, "Sort")) w->action = EC_WINLIST_SORT;
            if (cui_button(ui, "Upload", .disabled = w->picked_count == 0)) { w->action = EC_WINLIST_UPLOAD; w->open = false; }
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Activate")) w->action = EC_WINLIST_ACTIVATE;
            if (cui_button(ui, "Cancel")) w->open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) { w->action = EC_WINLIST_ACTIVATE; w->open = false; }
        }
        cui_pop_id(ui);
    }
    if (enter) { w->action = EC_WINLIST_ACTIVATE; w->open = false; }
    if (w->action) cui_request_wakeup(ui, 0);
}
