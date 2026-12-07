/* ec_watch: Document > Log File Watch and Document > Monitor Clipboard.
 * The first "monitors and reloads file changes automatically", the second
 * "monitors and insert the changed contents of clipboard" at the end of the
 * current document (docs/附录 A). Both are looks taken at intervals: a real
 * window has no frame while nothing happens, so each asks for a wakeup when
 * its next look is due. What they do is done between the commands and the
 * building of the interface, where a command is. */
#include "app/app.h"
#include "app/host.h"

#include <stdlib.h>
#include <string.h>

static const double ec__file_every = 1.0;      /* seconds between looks at the files */
static const double ec__clip_every = 0.5;      /* seconds between looks at the clipboard */

static char *ec__copy(const char *s) {
    size_t n = strlen(s) + 1;
    char *copy = (char *)malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

void ec_document_stamp(ec_document *d) {
    d->has_stamp = d->log_watch && d->doc.path && ec_host_file_stamp(d->doc.path, &d->stamp);
}

void ec_log_watch_toggle(ec_app *a, ec_document *d) {
    d->log_watch = !d->log_watch;
    if (d->log_watch) ec_document_stamp(d);       /* what the file is now is not a change */
    ec_app_statusf(a, "Log File Watch %s", d->log_watch ? "on" : "off");
}

static bool ec__any_watched(const ec_app *a) {
    for (int i = 0; i < a->count; i++)
        if (a->docs[i].log_watch && a->docs[i].doc.path) return true;
    return false;
}

/* The files that are watched, each looked at every second: a document whose file changed is read again. It
 * is not when it has changes of its own, which would be lost. The caret goes to the new end of the text when
 * it was at the end before: the document follows the file as a log grows, and leaves the reading alone
 * when the reader has gone back into it. */
static void ec__watch_files(cui_ctx *ui, ec_app *a, double now) {
    if (now - a->watch.file_time < ec__file_every) {
        cui_request_wakeup(ui, (float)(ec__file_every - (now - a->watch.file_time)));
        return;
    }
    a->watch.file_time = now;
    for (int i = 0; i < a->count; i++) {
        ec_document *d = &a->docs[i];
        ec_host_stamp now_stamp;
        bool at_end = d->view.caret == d->doc.len && d->view.anchor == d->doc.len;
        bool read_only = d->doc.read_only;
        if (!d->log_watch || !d->doc.path) continue;
        if (!ec_host_file_stamp(d->doc.path, &now_stamp)) {
            d->has_stamp = false;
            continue;
        }
        if (d->has_stamp && now_stamp.written == d->stamp.written && now_stamp.size == d->stamp.size) continue;
        if (d->doc.modified) {
            if (i == a->active) ec_app_statusf(a, "%s changed on disk. Local changes kept.", d->doc.name);
        } else {
            if (!ec_reload_file(a, i, (ec_enc)-1)) continue;
            d->doc.read_only = read_only;
            if (at_end) {
                ec_view_select(&d->view, d->doc.len, d->doc.len);
                ec_view_ensure_visible(&d->view);
            }
            if (i == a->active) ec_app_statusf(a, "Read %s again: it changed on disk.", d->doc.name);
        }
        d->stamp = now_stamp;
        d->has_stamp = true;
    }
    cui_request_wakeup(ui, (float)ec__file_every);
}

void ec_clipboard_monitor_toggle(cui_ctx *ui, ec_app *a) {
    const char *text;
    free(a->watch.clip_seen);
    a->watch.clip_seen = NULL;
    a->watch.monitor_clipboard = !a->watch.monitor_clipboard;
    if (a->watch.monitor_clipboard) {              /* what is in the clipboard now is not put anywhere: what it changes to is */
        text = cui_get_clipboard_text(ui);
        if (text && *text) a->watch.clip_seen = ec__copy(text);
    }
    ec_app_statusf(a, "Monitor Clipboard %s", a->watch.monitor_clipboard ? "on" : "off");
}

/* The clipboard, looked at every half second while it is monitored. Empty reads can also mean that another
 * program had the clipboard open: keep the last text in that case. Each new text is an undo step of its own. */
static void ec__watch_clipboard(cui_ctx *ui, ec_app *a, double now) {
    ec_document *d;
    const char *text;
    char *copy;
    size_t len, end;
    if (now - a->watch.clip_time < ec__clip_every) {
        cui_request_wakeup(ui, (float)(ec__clip_every - (now - a->watch.clip_time)));
        return;
    }
    a->watch.clip_time = now;
    cui_request_wakeup(ui, (float)ec__clip_every);
    text = cui_get_clipboard_text(ui);
    if (!text || !*text || (a->watch.clip_seen && strcmp(text, a->watch.clip_seen) == 0)) return;
    copy = ec__copy(text);
    if (!copy) return;
    free(a->watch.clip_seen);
    a->watch.clip_seen = copy;
    d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    if (!d || d->doc.read_only) return;
    len = strlen(copy);
    if (!ec_utf8_valid(copy, len)) return;
    end = d->doc.len;
    ec_doc_set_selection(&d->doc, d->view.anchor, d->view.caret);
    ec_doc_break_undo(&d->doc);
    if (!ec_doc_insert(&d->doc, end, copy, len)) return;
    if (d->view.caret == end && d->view.anchor == end && !ec_view_virtual_cells(&d->view) &&
        ec_view_column_mode(&d->view) == EC_COLUMN_NONE) {
        ec_view_select(&d->view, d->doc.len, d->doc.len);
        ec_view_ensure_visible(&d->view);
    } else ec_doc_break_undo(&d->doc);
    ec_app_statusf(a, "Put the clipboard at the end of the document.");
}

void ec_app_watch(cui_ctx *ui, ec_app *a) {
    bool files = ec__any_watched(a);
    if (!files && !a->watch.monitor_clipboard) return;
    if (files) ec__watch_files(ui, a, cui_time(ui));
    if (a->watch.monitor_clipboard) ec__watch_clipboard(ui, a, cui_time(ui));
}

void ec_watch_free(ec_app *a) {
    free(a->watch.clip_seen);
    memset(&a->watch, 0, sizeof a->watch);
}
