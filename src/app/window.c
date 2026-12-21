/* ec_window: what the window and its files are to the system. The commands
 * of Window > Others and File > Others, and the work each frame begins with:
 * a window that was minimized goes to the tray when that is asked for, and
 * the other documents take the place of the one that was scrolled. */
#include "app/window.h"
#include "app/app.h"
#include "app/host.h"

#include <stdio.h>
#include <string.h>

static ec_document *ec_window_document(const ec_app *a) {
    return a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
}

/* The tab Next Document Row (or Prev Document Row) goes to: the one at the
 * same place in the row under (or over) the one shown. -1 when there is none. */
static int ec_tab_row_target(const ec_app *a, bool next) {
    const ec_tab_rows *rows = &a->tab_rows;
    int start = 0, row, from, to, column;
    if (!a->show_tabs || a->active < 0 || a->active >= a->count || rows->count < 2 ||
        rows->ends[rows->count - 1] != a->count) return -1;
    for (row = 0; row < rows->count; row++) {
        if (a->active < rows->ends[row]) break;
        start = rows->ends[row];
    }
    if (row >= rows->count) return -1;
    if (row + 1 == rows->count && a->active >= rows->page_start && a->active < rows->page_end) start = rows->page_start;
    row += next ? 1 : -1;
    if (row < 0 || row >= rows->count) return -1;         /* already in the first row, or in the last one */
    from = row ? rows->ends[row - 1] : 0;
    to = rows->ends[row];
    if (row + 1 == rows->count) { from = rows->page_start; to = rows->page_end; }
    if (to <= from) return -1;
    column = a->active - start;
    if (column > to - from - 1) column = to - from - 1;   /* a shorter row: its last tab */
    return from + column;
}

bool ec_window_can_run(ec_app *a, int cmd) {
    const ec_document *d = ec_window_document(a);
    switch (cmd) {
    case EC_WINDOW_ALWAYS_ON_TOP: return a->stay_on_top != NULL;
    case EC_WINDOW_TRAY_ICON: return a->window_tray && a->window_minimized;
    case EC_WINDOW_SCROLL_SYNC: case EC_FILE_LOCK_FILES: return true;
    case EC_WINDOW_NEXT_ROW: case EC_WINDOW_PREV_ROW: return ec_tab_row_target(a, cmd == EC_WINDOW_NEXT_ROW) >= 0;
    case EC_FILE_PROPERTIES:
        return d && d->doc.path && !d->remote && a->file_properties != NULL && ec_host_exists(d->doc.path);
    case EC_EDIT_UNDO_REDO_LAST_SAVE:
        return d && !d->hex && !a->print.preview && ec_doc_can_to_saved(&d->doc) && !ec_remote_save_pending(a, d);
    default: return true;
    }
}

bool ec_window_is_on(const ec_app *a, int cmd) {
    switch (cmd) {
    case EC_WINDOW_ALWAYS_ON_TOP: return a->always_on_top;
    case EC_WINDOW_TRAY_ICON: return a->tray_icon;
    case EC_WINDOW_SCROLL_SYNC: return a->scroll_sync;
    case EC_FILE_LOCK_FILES: return a->lock_files;
    case EC_VIEW_CURSOR_INDICATOR: return a->show_cursor_indicator;
    default: return false;
    }
}

/* ------------------------------------------------------------- the locks ---- */

bool ec_lock_take(ec_app *a, ec_document *d) {
    if (!d) return false;
    if (d->lock) return true;
    if (!a->lock_files || d->remote || !d->doc.path) return false;
    d->lock = ec_host_lock_file(d->doc.path);
    return d->lock != NULL;
}

void ec_lock_release(ec_document *d) {
    if (!d || !d->lock) return;
    ec_host_unlock(d->lock);
    d->lock = NULL;
}

/* File > Others > Lock Files: the files that are open are held from now on,
 * and each file that is opened or saved; or let go, all of them. A document
 * whose file is not on the disk is held when it is saved. */
static void ec_lock_files_command(ec_app *a) {
    int locked = 0, failed = 0;
    a->lock_files = !a->lock_files;
    for (int i = 0; i < a->count; i++) {
        ec_document *d = &a->docs[i];
        if (!a->lock_files) { ec_lock_release(d); continue; }
        if (d->remote || !d->doc.path || !ec_host_exists(d->doc.path)) continue;   /* as in EditPlus: not for a file of a server */
        if (ec_lock_take(a, d)) locked++;
        else failed++;
    }
    if (!a->lock_files) ec_app_statusf(a, "Lock Files off.");
    else if (failed) ec_app_statusf(a, "Lock Files on: %d locked, %d failed. Check file access and other writers.", locked, failed);
    else ec_app_statusf(a, "Lock Files on: %d locked.", locked);
}

/* ------------------------------------------------------------ the commands ---- */

bool ec_window_command(ec_app *a, int cmd) {
    ec_document *d = ec_window_document(a);
    ec_view *v = d ? &d->view : NULL;
    int target;
    const char *name = d && d->doc.name ? d->doc.name : "the document";
    switch (cmd) {
    case EC_WINDOW_ALWAYS_ON_TOP:
        a->always_on_top = !a->always_on_top;
        if (a->stay_on_top && a->stay_on_top(a, a->always_on_top)) {
            ec_app_statusf(a, "Always on Top %s.", a->always_on_top ? "on: the window stays above the other programs' windows" : "off");
            return true;
        }
        a->always_on_top = !a->always_on_top;
        ec_app_statusf(a, "%s", "The window could not be changed.");
        return false;
    case EC_WINDOW_TRAY_ICON:
        if (!ec_window_can_run(a, cmd)) return false;
        a->tray_icon = !a->tray_icon;
        if (!a->tray_icon && a->tray_hidden) {       /* switched off while the window is in the tray: it comes back */
            if (a->window_tray) a->window_tray(a, false);
            a->tray_hidden = false;
        }
        ec_app_statusf(a, "Minimize as Tray Icon %s.", a->tray_icon ? "on: a minimized window is an icon in the notification area; click the icon to come back" : "off");
        return true;
    case EC_WINDOW_SCROLL_SYNC:
        a->scroll_sync = !a->scroll_sync;
        a->scroll_seen.serial = 0;                   /* nothing is compared with the place it was left at */
        ec_app_statusf(a, "Scroll Sync %s.", a->scroll_sync ? "on: the other documents are scrolled with the one shown" : "off");
        return true;
    case EC_WINDOW_NEXT_ROW: case EC_WINDOW_PREV_ROW:
        target = ec_tab_row_target(a, cmd == EC_WINDOW_NEXT_ROW);
        if (target < 0) return false;
        ec_app_activate(a, target);
        return true;
    case EC_FILE_PROPERTIES:
        if (!ec_window_can_run(a, cmd) || !a->file_properties(a, d->doc.path)) {
            ec_app_statusf(a, "Cannot show properties for this file.");
            return false;
        }
        return true;
    case EC_FILE_LOCK_FILES:
        ec_lock_files_command(a);
        return true;
    case EC_EDIT_UNDO_REDO_LAST_SAVE: {
        ec_saved result;
        if (!v || d->doc.read_only || d->hex || a->print.preview) return false;
        if (ec_remote_save_pending(a, d)) { ec_app_statusf(a, "%s", "Wait for the upload to finish."); return false; }
        result = ec_view_to_saved(v);
        switch (result) {
        case EC_SAVED_UNDONE: ec_app_statusf(a, "Undone back to the last save of %s.", name); break;
        case EC_SAVED_REDONE: ec_app_statusf(a, "Redone up to the last save of %s.", name); break;
        case EC_SAVED_GONE:
            ec_app_statusf(a, "Cannot reach the last save of %s in the current history and format.", name);
            return false;
        default: ec_app_statusf(a, "%s is as it was last saved.", name); break;
        }
        return true;
    }
    default:
        return false;
    }
}

/* ------------------------------------------------------- the frame's start ---- */

/* Minimize as Tray Icon: a window that was minimized is hidden, and an icon
 * stands for it; one that is not minimized any more (the icon was clicked)
 * has the icon taken away. */
static void ec_tray_follow(ec_app *a) {
    bool minimized;
    if (!a->tray_icon || !a->window_minimized || !a->window_tray) {
        if (a->tray_hidden && a->window_tray) a->window_tray(a, false);
        a->tray_hidden = false;
        return;
    }
    minimized = a->window_minimized(a);
    if (minimized && !a->tray_hidden) {
        if (a->window_tray(a, true)) a->tray_hidden = true;
        else ec_app_statusf(a, "%s", "The window could not be moved to the notification area.");
    } else if (!minimized && a->tray_hidden) {
        a->window_tray(a, false);
        a->tray_hidden = false;
    }
}

/* Scroll Sync: the document shown was scrolled since it was last looked at:
 * every other document shows the same place, as far as its own text goes. The
 * panes of a split window are left alone, as they are two places of one text. */
void ec_window_scroll(ec_app *a) {
    ec_document *d = ec_window_document(a);
    ec_view *v = d ? &d->view : NULL;
    if (!a->scroll_sync || !v || d->hex || a->print.preview) { a->scroll_seen.serial = 0; return; }
    if (a->scroll_seen.serial == d->serial && a->scroll_seen.lower == d->split_active &&
        (v->top_line != a->scroll_seen.line || v->top_row != a->scroll_seen.row || v->scroll_x != a->scroll_seen.x)) {
        for (int i = 0; i < a->count; i++) {
            ec_document *other = &a->docs[i];
            if (other == d || other->hex) continue;
            ec_view *target = &other->view;
            ec_view_folding(target, a->folding);
            if (target->wrap == EC_WRAP_WINDOW) target->wrap_cells = v->wrap_cells;
            ec_view_scroll_to(target, v->top_line, v->top_row, v->scroll_x);
            other->synced_scroll = true;
            other->synced_anchor = target->anchor;
            other->synced_caret = target->caret;
        }
    }
    a->scroll_seen.serial = d->serial;
    a->scroll_seen.lower = d->split_active;
    a->scroll_seen.line = v->top_line;
    a->scroll_seen.row = v->top_row;
    a->scroll_seen.x = v->scroll_x;
}

void ec_window_pending(ec_app *a) {
    if (!a->show_tabs) a->tab_rows.count = 0;        /* the rows are not there to go to */
    ec_tray_follow(a);
}

void ec_window_start(ec_app *a) {
    if (!a->window_tray || !a->window_minimized) a->tray_icon = false;
    if (a->always_on_top && (!a->stay_on_top || !a->stay_on_top(a, true))) a->always_on_top = false;
}

void ec_window_tabs_laid_out(ec_app *a, int rows, const int *ends, int page_start, int page_end) {
    if (rows < 0 || rows > EC_LAYOUT_TAB_ROWS_MAX) return;
    a->tab_rows.count = rows;
    if (rows) memcpy(a->tab_rows.ends, ends, (size_t)rows * sizeof *ends);
    a->tab_rows.page_start = page_start;
    a->tab_rows.page_end = page_end;
}

void ec_window_free(ec_app *a) {
    for (int i = 0; i < a->count; i++) ec_lock_release(&a->docs[i]);
}
