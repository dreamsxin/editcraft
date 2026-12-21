/* ec_app: the application. See app.h. */
#include "app/app.h"
#include "app/host.h"
#include "app/acp.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char *ec_strdup(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

static void ec_status(ec_app *a, const char *text) { snprintf(a->status, sizeof a->status, "%s", text); }

void ec_app_statusf(ec_app *a, const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    vsnprintf(a->status, sizeof a->status, format, ap);
    va_end(ap);
}

/* ---------------------------------------------------------- the clipboard ---- */
/* The editor's clipboard goes through the interface library, which owns the
 * system clipboard. Commands run inside a frame, where the context is known. */
static cui_ctx *ec_ui;

static char *ec_clip_get(void *user) {
    const char *t = cui_get_clipboard_text(ec_ui);
    (void)user;
    return t && *t ? ec_strdup(t) : NULL;
}

static void ec_clip_set(void *user, const char *text, size_t len) {
    char *t = (char *)malloc(len + 1);
    (void)user;
    if (!t) return;
    memcpy(t, text, len);
    t[len] = 0;
    cui_set_clipboard_text(ec_ui, t);
    free(t);
}

/* ------------------------------------------------------------ documents ---- */
static ec_document *ec_doc_at(ec_app *a, int index) {
    return index >= 0 && index < a->count ? &a->docs[index] : NULL;
}

static ec_document *ec_current(ec_app *a) { return ec_doc_at(a, a->active); }

static bool ec_view_is_new(const ec_app *a, int index) {
    const ec_doc *d = &a->docs[index].doc;
    return !d->path && d->len == 0 && !d->modified;
}

/* The documents live in one array that grows and shrinks; each view points
 * at its own document, so after a move the pointers are made again. */
static void ec_relink(ec_app *a) {
    for (int i = 0; i < a->count; i++) {
        a->docs[i].view.doc = &a->docs[i].doc;
        a->docs[i].other.doc = &a->docs[i].doc;   /* the other pane's view, when the window is split */
        a->docs[i].lex.doc = &a->docs[i].doc;    /* what the lexer remembered is still true of the same text */
    }
}

static bool ec_room_for(ec_app *a, int count) {
    if (count <= a->cap) return true;
    int cap = a->cap ? a->cap * 2 : 8;
    while (cap < count) cap *= 2;
    ec_document *p = (ec_document *)realloc(a->docs, (size_t)cap * sizeof *p);
    if (!p) return false;
    a->docs = p;
    a->cap = cap;
    ec_relink(a);
    return true;
}

/* Tab/Indent: what a file type says of the tab stops, of what Tab inserts,
 * and of the auto indent */
static void ec_take_tab_indent(ec_document *d, const ec_tab_indent *s) {
    d->view.tab_size = s->tab_size;
    d->view.use_tabs = !s->insert_spaces;
    if (!d->auto_indent_override) d->view.auto_indent = s->auto_indent;
    d->view.indent_open = s->indent_open;
    d->view.indent_close = s->indent_close;
    d->view.end_statement = s->end_statement;
}

static void ec_take_type_options(ec_document *d) {
    const ec_type_options *options = ec_file_type_options(d->file_type);
    ec_take_tab_indent(d, ec_file_type_tab_indent(d->file_type));
    if (!d->wrap_override) {
        d->view.wrap_col = options->wrap_col;
        d->view.wrap_save = options->wrap_save;
        ec_view_set_wrap(&d->view, options->wrap_on ? options->wrap_method : EC_WRAP_OFF);
        d->view.wrap_last = options->wrap_method;
    }
}

void ec_view_start(ec_app *a, ec_view *v, ec_doc *d) {
    ec_view_init(v, d);
    ec_view_set_virtual_space(v, a->allow_virtual_space);
    v->fixed_column_paste = a->fixed_column_paste;
    v->indent_on_paste = a->indent_on_paste;
    v->clip.user = NULL;
    v->clip.get = ec_clip_get;
    v->clip.set = ec_clip_set;
}

/* the dialogs a command opens (step 1 of a frame), by the flags they set */
static bool ec_dialog_opened(const ec_app *a) {
    const ec_doc_options *o = &a->doc_options;
    return a->web_search.open || a->spell.open || a->compare.open || a->vcs.open || a->git_cli.open ||
        a->preferences.open || a->tags.open || a->tags.choosing || a->projects.open || a->projects.edit.open || a->multi.open || a->paste_filter.open || a->fill_open || a->about_open || o->wrap_open || o->tab_open || o->markers_open || o->go_line_open || o->go_column_open
        || o->sort_open || o->format_open || o->encoding_open || o->multi_open || o->rename_open || o->delete_open || o->recent_open || a->fonts.open || a->print.dialog
        || a->winlist.open || a->datetime.open || a->help.open || a->directories.open || a->cliptext.dialog || ec_uploads_dialog_open(a) ||
        a->ask == EC_ASK_RELOAD_WORKSPACE || ec_user_tools_dialog_open(a) || ec_filechanges_dialog_open(a) || ec_record_dialog_open(a);
}

void ec_app_activate(ec_app *a, int index) {
    if (index < 0 || index >= a->count || index == a->active) return;
    a->last_active = a->active;
    a->active = index;
    a->split_placing.on = a->split_placing.dragging = false;   /* a bar placed in the document left is placed no more */
}

/* Navigation remembers identities rather than tab indices. Updating the current
 * position for typing and arrow keys avoids a history entry for every byte. */
static void ec_nav_track(ec_app *a, bool ordinary_move) {
    ec_navigation *nav = &a->navigation;
    const ec_document *d = ec_current(a);
    if (!nav->enabled || !d || d->hex || a->print.preview || a->ask != EC_ASK_NONE || a->workspace_session.reload) return;
    ec_nav_place here = { d->serial, d->doc.edit_seq, d->view.caret, d->view.anchor };
    if (nav->count) {
        ec_nav_place *last = &nav->places[nav->current];
        if (last->serial == here.serial) {
            if (last->seq == here.seq && last->caret == here.caret && last->anchor == here.anchor) return;
            if (ordinary_move || last->seq != here.seq || last->caret == here.caret) {
                if (last->seq != here.seq) nav->count = nav->current + 1;
                *last = here;
                return;
            }
        }
        nav->count = nav->current + 1;
    }
    if (nav->count == EC_NAV_MAX) {
        memmove(nav->places, nav->places + 1, (EC_NAV_MAX - 1) * sizeof *nav->places);
        nav->count--;
    }
    nav->current = nav->count++;
    nav->places[nav->current] = here;
}

/* Skip closed and reloaded documents. Never interpret an old byte offset as
 * an insertion point inside a UTF-8 sequence or a CRLF pair. */
static size_t ec_nav_pos(const ec_doc *doc, size_t pos) {
    if (pos >= doc->len) return doc->len;
    while (pos && ((unsigned char)ec_doc_char(doc, pos) & 0xc0) == 0x80) pos--;
    if (pos && ec_doc_char(doc, pos) == '\n' && ec_doc_char(doc, pos - 1) == '\r') pos--;
    return pos;
}

static int ec_nav_target(const ec_app *a, bool forward, int *slot) {
    const ec_navigation *nav = &a->navigation;
    if (!nav->enabled || !nav->count || a->print.preview || a->active < 0 || a->active >= a->count || a->docs[a->active].hex) return -1;
    int step = forward ? 1 : -1;
    for (int i = nav->current + step; i >= 0 && i < nav->count; i += step) {
        const ec_nav_place *p = &nav->places[i];
        for (int k = 0; k < a->count; k++) {
            const ec_document *d = &a->docs[k];
            if (d->serial != p->serial || d->hex) continue;
            if (k == a->active && d->view.caret == ec_nav_pos(&d->doc, p->caret) &&
                d->view.anchor == ec_nav_pos(&d->doc, p->anchor)) break;
            *slot = i;
            return k;
        }
    }
    return -1;
}

bool ec_navigation_available(const ec_app *a, bool forward) {
    int slot;
    return ec_nav_target(a, forward, &slot) >= 0;
}

static bool ec_nav_go(ec_app *a, bool forward) {
    int slot = 0;
    ec_navigation *nav = &a->navigation;
    if (!nav->enabled) { ec_status(a, "Enable Go Back/Forward first."); return false; }
    ec_nav_track(a, false);
    int index = ec_nav_target(a, forward, &slot);
    if (index < 0) { ec_status(a, forward ? "No later location." : "No earlier location."); return false; }
    ec_app_activate(a, index);
    ec_document *d = &a->docs[index];
    ec_nav_place *p = &nav->places[slot];
    ec_view_column_clear(&d->view);
    ec_view_select(&d->view, ec_nav_pos(&d->doc, p->anchor), ec_nav_pos(&d->doc, p->caret));
    ec_folding_reveal(&d->view);
    ec_view_center(&d->view);
    nav->current = slot;
    *p = (ec_nav_place){ d->serial, d->doc.edit_seq, d->view.caret, d->view.anchor };
    a->editor_focus_request = true;
    return true;
}

/* where an index into the documents points once the tab `from` has moved to `to` */
static int ec_moved_index(int index, int from, int to) {
    if (index == from) return to;
    if (from < to) return index > from && index <= to ? index - 1 : index;
    return index >= to && index < from ? index + 1 : index;
}

void ec_app_move_tab(ec_app *a, int from, int to) {
    ec_document moved;
    if (from < 0 || to < 0 || from >= a->count || to >= a->count || from == to) return;
    moved = a->docs[from];
    if (from < to) memmove(&a->docs[from], &a->docs[from + 1], (size_t)(to - from) * sizeof(ec_document));
    else memmove(&a->docs[to + 1], &a->docs[to], (size_t)(from - to) * sizeof(ec_document));
    a->docs[to] = moved;
    a->active = ec_moved_index(a->active, from, to);
    a->last_active = ec_moved_index(a->last_active, from, to);
    a->ask_doc = ec_moved_index(a->ask_doc, from, to);
    a->ask_target = ec_moved_index(a->ask_target, from, to);
    a->keep = ec_moved_index(a->keep, from, to);
    a->discard = ec_moved_index(a->discard, from, to);
    ec_relink(a);
}

/* where the caret was when the file was closed last time, if it was */
static void ec_restore_place(ec_app *a, ec_document *d) {
    if (!d->doc.path || !a->prefs.restore_place) return;
    for (int i = 0; i < a->recent_count; i++) {
        if (a->recent[i] && strcmp(a->recent[i], d->doc.path) == 0) {
            d->view.caret = d->view.anchor = a->recent_caret[i] <= d->doc.len ? a->recent_caret[i] : d->doc.len;
            d->view.top_line = a->recent_top[i];
            return;
        }
    }
}

/* remember the caret of a document that closes, for when its file opens again */
static void ec_remember_place(ec_app *a, const ec_document *d) {
    if (!d->doc.path) return;
    for (int i = 0; i < a->recent_count; i++) {
        if (a->recent[i] && strcmp(a->recent[i], d->doc.path) == 0) {
            a->recent_anchor[i] = d->view.anchor;
            a->recent_caret[i] = d->view.caret;
            a->recent_top[i] = d->view.top_line;
            return;
        }
    }
}

void ec_app_trim_recent(ec_app *a) {
    while (a->recent_count > a->prefs.recent_limit) {
        free(a->recent[--a->recent_count]);
        a->recent[a->recent_count] = NULL;
    }
}

void ec_app_set_recent(ec_app *a, const char *path) {
    if (!a->prefs.recent_limit) return;
    char *copy = ec_strdup(path);
    int at = -1;
    if (!copy) return;                            /* path may be the entry this call replaces */
    for (int i = 0; i < a->recent_count; i++) if (a->recent[i] && strcmp(a->recent[i], path) == 0) { at = i; break; }
    if (at < 0) {                                   /* a new one: the oldest goes when the list is full */
        if (a->recent_count == a->prefs.recent_limit) {
            free(a->recent[a->recent_count - 1]);
            a->recent_count--;
        }
    } else {
        free(a->recent[at]);
        memmove(&a->recent[at], &a->recent[at + 1], (size_t)(a->recent_count - at - 1) * sizeof(char *));
        memmove(&a->recent_anchor[at], &a->recent_anchor[at + 1], (size_t)(a->recent_count - at - 1) * sizeof(size_t));
        memmove(&a->recent_caret[at], &a->recent_caret[at + 1], (size_t)(a->recent_count - at - 1) * sizeof(size_t));
        memmove(&a->recent_top[at], &a->recent_top[at + 1], (size_t)(a->recent_count - at - 1) * sizeof(size_t));
        a->recent_count--;
    }
    memmove(&a->recent[1], &a->recent[0], (size_t)a->recent_count * sizeof(char *));
    memmove(&a->recent_anchor[1], &a->recent_anchor[0], (size_t)a->recent_count * sizeof(size_t));
    memmove(&a->recent_caret[1], &a->recent_caret[0], (size_t)a->recent_count * sizeof(size_t));
    memmove(&a->recent_top[1], &a->recent_top[0], (size_t)a->recent_count * sizeof(size_t));
    a->recent[0] = copy;
    a->recent_anchor[0] = 0;
    a->recent_caret[0] = 0;
    a->recent_top[0] = 0;
    a->recent_count++;
}

/* a file leaves the recent files: it is gone (Delete File), or has another name (Rename) */
static void ec_recent_remove(ec_app *a, const char *path) {
    for (int i = 0; i < a->recent_count; i++) {
        size_t rest;
        if (!a->recent[i] || strcmp(a->recent[i], path) != 0) continue;
        free(a->recent[i]);
        rest = (size_t)(a->recent_count - i - 1);
        memmove(&a->recent[i], &a->recent[i + 1], rest * sizeof(char *));
        memmove(&a->recent_anchor[i], &a->recent_anchor[i + 1], rest * sizeof(size_t));
        memmove(&a->recent_caret[i], &a->recent_caret[i + 1], rest * sizeof(size_t));
        memmove(&a->recent_top[i], &a->recent_top[i + 1], rest * sizeof(size_t));
        a->recent_count--;
        return;
    }
}

static void ec_recent_rename(ec_app *a, const char *was, const char *path) {
    char *copy = ec_strdup(path);
    if (!copy) return;
    for (int i = 0; i < a->recent_count; i++) {
        if (a->recent[i] && strcmp(a->recent[i], was) == 0) {
            free(a->recent[i]);
            a->recent[i] = copy;                   /* where the caret was stays with the entry */
            return;
        }
    }
    free(copy);
}

static const char *const ec_html_template =
    "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n  <meta charset=\"UTF-8\">\n  <title></title>\n</head>\n<body>\n\n</body>\n</html>\n";

int ec_app_new(ec_app *a) {
    ec_document *d;
    int index = a->active >= 0 && ec_view_is_new(a, a->active) ? a->active : a->count;   /* the empty one that is showing is it */
    if (index == a->count && !ec_room_for(a, a->count + 1)) return -1;
    d = &a->docs[index];
    if (index == a->count) {
        memset(d, 0, sizeof *d);
        ec_doc_init(&d->doc);
        d->auto_completion = true;
        ec_view_start(a, &d->view, &d->doc);
        d->serial = ++a->next_document_serial;
        d->file_type = -1;                        /* no name yet: no type chosen for it */
        ec_take_type_options(d);
        a->count++;
    }
    d->doc.eol = (ec_eol)a->prefs.eol;
    d->doc.enc = ec_file_type_default_encoding(-1, (ec_enc)a->prefs.encoding);
    if (!d->doc.name) {
        char title[48];
        snprintf(title, sizeof title, "Untitled %d", ++a->untitled_no);
        d->doc.name = ec_strdup(title);
    }
    a->last_active = a->active;
    a->active = index;
    return index;
}

/* A loaded document joins the open ones: at the end, or in the place of the
 * empty untitled document that is showing. A file that is open already is
 * shown instead of being opened twice. */
static bool ec_attach(ec_app *a, ec_doc *doc) {
    ec_document *d;
    int index;
    if (doc->path) {
        for (int i = 0; i < a->count; i++) {
            if (a->docs[i].doc.path && strcmp(a->docs[i].doc.path, doc->path) == 0) {
                ec_app_activate(a, i);
                ec_doc_free(doc);
                return true;
            }
        }
    }
    /* Open Left/Right must not replace an empty Untitled used by the other side. */
    index = !a->compare.open && a->active >= 0 && ec_view_is_new(a, a->active) ? a->active : a->count;
    if (index == a->count && !ec_room_for(a, a->count + 1)) return false;
    d = &a->docs[index];
    if (index == a->count) a->count++;
    else {
        ec_view_clip_cancel(&d->view);
        ec_view_rows_free(&d->view);
        ec_split_end(d);
        ec_lock_release(d);
        ec_doc_free(&d->doc);
        ec_lex_cache_free(&d->lex);
    }
    memset(d, 0, sizeof *d);
    d->doc = *doc;
    d->auto_completion = true;
    d->serial = ++a->next_document_serial;
    d->file_type = -1;                            /* no type yet, so that the one it takes brings its settings */
    ec_view_start(a, &d->view, &d->doc);
    ec_app_set_file_type(a, d, ec_file_type_detect(d->doc.name, &d->doc));
    ec_restore_place(a, d);
    a->last_active = a->active;
    a->active = index;
    return true;
}

bool ec_app_open_text(ec_app *a, const char *path, const char *text, size_t len) {
    ec_doc doc;
    ec_eol eol;
    memset(&doc, 0, sizeof doc);
    ec_doc_init(&doc);
    if (!ec_doc_set_text(&doc, text, len)) { ec_doc_free(&doc); return false; }
    eol = ec_doc_detect_eol(&doc);
    doc.eol = eol == (ec_eol)-1 ? doc.eol : eol;
    if (path && !ec_doc_set_path(&doc, path)) { ec_doc_free(&doc); return false; }
    return ec_attach(a, &doc);
}

bool ec_app_load_file(ec_doc *doc, const char *path, ec_enc enc, char *error, size_t cap) {
    return ec_app_load_limited(doc, path, enc, NULL, error, cap);
}

bool ec_app_load_limited(ec_doc *doc, const char *path, ec_enc enc, const ec_load_limits *limits, char *error, size_t cap) {
    if ((int)enc >= 0) return ec_doc_load_limited(doc, path, enc, limits, error, cap);
    int type = ec_file_type_of_name(path);
    ec_enc configured = ec_file_type_default_encoding(type, (ec_enc)-1);
    unsigned char bom[3];
    size_t n = 0;
    FILE *file = ec_host_open_read(path);
    if (file) {
        n = fread(bom, 1, sizeof bom, file);
        fclose(file);
    }
    bool utf8 = n == 3 && bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF;
    bool utf16 = n >= 2 && ((bom[0] == 0xFE && bom[1] == 0xFF) || (bom[0] == 0xFF && bom[1] == 0xFE));
    if (utf8 || utf16) return ec_doc_load_limited(doc, path, (ec_enc)-1, limits, error, cap);
    if (!ec_doc_load_limited(doc, path, configured, limits, error, cap)) return false;
    if (type < 0) {
        int detected = ec_file_type_detect(path, doc);
        ec_enc from_line = ec_file_type_default_encoding(detected, configured);
        if (detected >= 0 && from_line != configured && from_line != doc->enc) {
            ec_doc decoded;
            ec_doc_init(&decoded);
            if (ec_doc_load_limited(&decoded, path, from_line, limits, NULL, 0) && ec_file_type_detect(path, &decoded) == detected) {
                ec_doc_free(doc);
                *doc = decoded;
            } else ec_doc_free(&decoded);
        }
    }
    return true;
}

/* A file is read and joins the open ones. `recent`: it goes among the recent
 * files, which the local copy of a remote file does not. */
static bool ec_open_file(ec_app *a, const char *path, ec_enc enc, bool recent, char *error, size_t cap,
                         const ec_tag *tag, size_t *pos) {
    ec_doc doc;
    char err[200];
    if (!path || !*path) return false;
    memset(&doc, 0, sizeof doc);
    ec_doc_init(&doc);
    ec_filechange_sample baseline = ec_host_filechange_probe(path, false);
    if (!ec_app_load_file(&doc, path, enc, err, sizeof err)) {
        ec_doc_free(&doc);
        if (error && cap) snprintf(error, cap, "%s", err);
        else ec_app_statusf(a, "%s", err);
        return false;
    }
    /* A stale tag should not create a tab or change the recent file list. */
    if (tag && !ec_tag_locate(&doc, tag, pos)) { ec_doc_free(&doc); return false; }
    uint64_t before = a->next_document_serial;
    if (!ec_attach(a, &doc)) {
        ec_doc_free(&doc);
        if (error && cap) snprintf(error, cap, "The document could not be opened.");
        return false;
    }
    if (a->next_document_serial != before) ec_filechanges_set_baseline(&a->docs[a->active], baseline);
    if (recent) {                                   /* a file of the disk, as a file of a server's local copy is not: held from here when Lock Files is on */
        if (a->lock_files && !ec_lock_take(a, &a->docs[a->active])) ec_app_statusf(a, "Opened but could not lock %s.", path);
        ec_app_set_recent(a, path);
        if (a->next_document_serial != before) ec_user_tools_event(ec_ui, a, a->active, false);
    }
    return true;
}

bool ec_app_open(ec_app *a, const char *path) { return ec_open_file(a, path, (ec_enc)-1, true, NULL, 0, NULL, NULL); }

/* OS drops live in CUI only until end_frame. Consume them once at frame
 * start, before any widget takes pointers into the movable document array. */
static void ec_open_dropped_files(cui_ctx *ui, ec_app *a) {
    int count = cui_dropped_file_count(ui);
    if (!count) return;
    if (a->compare.open && !a->compare.rules_open && !a->compare.align_open && a->ask == EC_ASK_NONE &&
        !a->workspace_session.reload && !a->print.run.on && !a->exit_discard_dirty && !ec_filechanges_dialog_open(a)) {
        ec_compare_drop(ui, a);
        return;
    }
    if (a->dialog_open || ec_dialog_opened(a) || a->ask != EC_ASK_NONE || a->workspace_session.reload ||
        a->print.run.on || a->exit_discard_dirty) {
        ec_status(a, "Finish the current dialog or operation, then drop the files again.");
        return;
    }
    int opened = 0, reused = 0, skipped = 0, unlocked = 0;
    const char *failed = NULL;
    for (int i = 0; i < count; i++) {
        const char *path = cui_dropped_file(ui, i);
        if (!path || !*path) { skipped++; continue; }
        /* Check identity before reading. A second drop must preserve unsaved
         * changes even if the file now has different bytes on disk. */
        int existing = -1;
        for (int k = 0; k < a->count; k++) {
            const ec_document *d = &a->docs[k];
            if (!d->remote && d->doc.path && ec_host_filechange_same_path(d->doc.path, path)) {
                existing = k;
                break;
            }
        }
        if (existing >= 0) {
            ec_app_activate(a, existing);
            reused++;
        } else {
            ec_host_stamp stamp;
            if (!ec_host_file_stamp(path, &stamp) || !ec_app_open(a, path)) {
                if (!failed) failed = ec_path_name(path);
                skipped++;
                continue;
            }
            opened++;
            if (a->lock_files && !a->docs[a->active].lock) unlocked++;
        }
    }
    if (opened || reused) {
        if (a->record.playing) ec_record_stop(a, "Playback stopped by file drop.");
        if (a->print.preview) ec_print_preview_toggle(a);
        a->split_placing.on = a->split_placing.dragging = false;
        a->editor_focus_request = true;
        cui_request_wakeup(ui, 0);
    }
    if (unlocked) ec_app_statusf(a, "Opened %d, already open %d, skipped %d. Could not lock %d file(s).", opened, reused, skipped, unlocked);
    else if (skipped) ec_app_statusf(a, "Opened %d, already open %d, skipped %d. Cannot open %s", opened, reused, skipped,
                                     failed && *failed ? failed : "this item. Drop regular files only.");
    else if (count > 1) ec_app_statusf(a, "Opened %d, already open %d.", opened, reused);
    else ec_app_statusf(a, reused ? "Already open: %s" : "Opened %s", a->docs[a->active].doc.name);
}

bool ec_app_open_at_tag(ec_app *a, const char *path, const ec_tag *tag, size_t *pos) {
    return ec_open_file(a, path, (ec_enc)-1, true, NULL, 0, tag, pos);
}

bool ec_app_has_header_source(const ec_document *d) {
    if (!d || d->remote || !d->doc.path) return false;
    const char *name = ec_path_name(d->doc.path), *dot = strrchr(name, '.');
    char ext[4];
    if (!dot || dot == name || strlen(dot + 1) >= sizeof ext) return false;
    for (size_t i = 0; ; i++) {
        ext[i] = (char)tolower((unsigned char)dot[i + 1]);
        if (!ext[i]) break;
    }
    return !strcmp(ext, "c") || !strcmp(ext, "cpp") || !strcmp(ext, "cc") || !strcmp(ext, "cxx") || !strcmp(ext, "ino");
}

static bool ec_open_header(ec_app *a, const ec_document *d) {
    static const char *const headers[] = { ".h", ".hpp", ".hh", ".hxx" };
    char path[EC_PATH_MAX];
    if (!ec_app_has_header_source(d)) { ec_status(a, "Open Header needs a local C or C++ source file."); return false; }
    size_t stem = (size_t)(strrchr(d->doc.path, '.') - d->doc.path);
    if (stem > sizeof path - sizeof ".hpp") { ec_status(a, "The header path is too long."); return false; }
    memcpy(path, d->doc.path, stem);
    for (size_t i = 0; i < sizeof headers / sizeof headers[0]; i++) {
        strcpy(path + stem, headers[i]);
        /* An open buffer may have unsaved changes, even if its file has disappeared. */
        for (int j = 0; j < a->count; j++) {
            const char *open = a->docs[j].doc.path;
            if (open && ec_host_filechange_same_path(open, path)) {
                ec_app_activate(a, j);
                return true;
            }
        }
        if (ec_host_filechange_probe(path, false).presence == EC_FILECHANGE_PRESENT) return ec_app_open(a, path);
    }
    ec_app_statusf(a, "No matching header in the folder of %s.", d->doc.name);
    return false;
}

bool ec_app_open_as(ec_app *a, const char *path, ec_enc enc, char *error, size_t cap) { return ec_open_file(a, path, enc, false, error, cap, NULL, NULL); }

/* The text Save writes for the document: its own, or with a line break where
 * every row but the last of a wrapped line ends (Word Wrap Options > Save
 * wrapped lines with CR/LF). malloc'd. */
char *ec_saved_text(const ec_document *d, size_t *len) {
    char *text;
    if (d->view.wrap != EC_WRAP_OFF && d->view.wrap_save) text = ec_view_wrapped_text(&d->view, len);
    else {
        *len = d->doc.len;
        text = ec_doc_slice(&d->doc, 0, d->doc.len);
    }
    if (text && ec_file_type_trim_on_save(d->file_type)) {
        size_t from = 0, out = 0;
        while (from < *len) {
            size_t end = from;
            while (end < *len && text[end] != '\r' && text[end] != '\n') end++;
            size_t trimmed = end;
            while (trimmed > from && (text[trimmed - 1] == ' ' || text[trimmed - 1] == '\t')) trimmed--;
            int line_break;
            ec_eol_at(text, *len, end, &line_break);
            memmove(text + out, text + from, trimmed - from);
            out += trimmed - from;
            memmove(text + out, text + end, (size_t)line_break);
            out += (size_t)line_break;
            from = end + (size_t)line_break;
        }
        text[out] = 0;
        *len = out;
    }
    return text;
}

/* The text Save writes goes to `path`, which the document takes as its file
 * from now on: what Save does, and Save As once a file was chosen. */
bool ec_app_save_to(ec_app *a, int index, const char *path) {
    ec_document *d = ec_doc_at(a, index);
    char err[200];
    size_t len;
    if (!d || ec_remote_save_pending(a, d)) return false;
    char *text = ec_saved_text(d, &len);
    if (!text) { ec_status(a, "Out of memory."); return false; }
    /* Save As keeps the old file locked until the new write succeeds. */
    if (d->lock && ec_host_filechange_same_path(d->doc.path, path)) ec_lock_release(d);
    bool ok = ec_doc_save_text(&d->doc, text, len, path, err, sizeof err);
    if (!ok) {
        free(text);
        ec_lock_take(a, d);
        ec_doc_invalidate_saved(&d->doc);   /* a failed write may have changed the file */
        d->doc.modified = true;
        ec_status(a, err[0] ? err : "The document name could not be saved.");
        return false;
    }
    ec_lock_release(d);
    ec_filechanges_document_stamp(d);
    ec_document_stamp(d);
    bool remote = d->remote && d->remote->copy && d->doc.path &&
                  (strcmp(d->doc.path, d->remote->copy) == 0 || ec_host_filechange_same_path(d->doc.path, d->remote->copy));
    if (d->remote && !remote) ec_remote_release(a, d); /* Save As to a file of the disk: the document is the server's no longer */
    ec_app_statusf(a, "Saved %s", d->doc.name);
    if (!d->remote) {
        if (a->lock_files && !ec_lock_take(a, d)) ec_app_statusf(a, "Saved but could not lock %s.", d->doc.name);
        ec_app_set_recent(a, d->doc.path);
    }
    if (remote) {
        ec_doc_invalidate_saved(&d->doc);
        /* Saving the private copy is not confirmation from the server. */
        d->doc.modified = true;
        ok = ec_uploads_save_remote(a, d, text, len);
    } else ec_user_tools_event(ec_ui, a, index, true);
    free(text);
    return ok;
}

static bool ec_save_document(ec_app *a, int index, bool ask_name, bool can_prompt) {
    ec_document *d = ec_doc_at(a, index);
    char buffer[EC_PATH_MAX] = "";
    if (!d) return false;
    const char *path = d->doc.path;
    if (ask_name || !path) {
        if (!a->pick_file || !a->pick_file(a, true, buffer, sizeof buffer) || !buffer[0]) return false;
        path = buffer;
    }
    if (!ec_filechanges_before_save(a, index, path, can_prompt ? ec_app_save_to : NULL)) return false;
    return ec_app_save_to(a, index, path);
}

bool ec_app_save(ec_app *a, int index) { return ec_save_document(a, index, false, false); }

static bool ec_save_copy_to(ec_app *a, int index, const char *path) {
    ec_document *d = ec_doc_at(a, index);
    char err[200];
    size_t len;
    if (!d) return false;
    char *text = ec_saved_text(d, &len);
    if (!text) { ec_status(a, "Out of memory."); return false; }
    bool ok = ec_doc_save_copy(&d->doc, text, len, path, err, sizeof err);
    free(text);
    if (!ok) { ec_status(a, err); return false; }
    ec_app_statusf(a, "Copy saved as %s", ec_path_name(path));
    return true;
}

bool ec_app_save_copy(ec_app *a, int index) {
    ec_document *d = ec_doc_at(a, index);
    char path[EC_PATH_MAX] = "";
    if (!d || !a->pick_file || !a->pick_file(a, true, path, sizeof path) || !path[0]) return false;
    if (d->doc.path && ec_host_filechange_same_path(d->doc.path, path)) {
        ec_status(a, "Choose a different file for Save Copy As.");
        return false;
    }
    if (!ec_filechanges_before_save(a, index, path, ec_save_copy_to)) return false;
    return ec_save_copy_to(a, index, path);
}

bool ec_app_rename(ec_app *a, int index, const char *name, char *err, size_t cap) {
    ec_document *d = ec_doc_at(a, index);
    char to[EC_PATH_MAX], was[EC_PATH_MAX];
    const char *s, *base, *cut;
    size_t folder;
    if (err && cap) err[0] = 0;
    if (!d) return false;
    if (ec_remote_save_pending(a, d)) { snprintf(err, cap, "Wait for the upload to finish before renaming."); return false; }
    while (*name == ' ' || *name == '\t') name++;
    if (!d->doc.path) { snprintf(err, cap, "The document has no file yet: save it first."); return false; }
    if (!*name) { snprintf(err, cap, "Give the new name of the file."); return false; }
    for (cut = name; *cut; cut++) {}                /* the blanks at the end are not part of a name */
    while (cut > name && (cut[-1] == ' ' || cut[-1] == '\t')) cut--;
    for (s = name; s < cut; s++) {
        if (*s == '/' || *s == '\\' || *s == ':' || (unsigned char)*s < 0x20) {
            snprintf(err, cap, "Give the name alone: the file stays in its folder.");
            return false;
        }
    }
    if ((cut - name == 1 && name[0] == '.') || (cut - name == 2 && name[0] == '.' && name[1] == '.')) {
        snprintf(err, cap, "That is not a file name.");
        return false;
    }
    if (d->doc.name && strlen(d->doc.name) == (size_t)(cut - name) && strncmp(d->doc.name, name, (size_t)(cut - name)) == 0) {
        ec_app_statusf(a, "The file is called %s already.", d->doc.name);
        return true;
    }
    base = d->doc.path;
    for (s = d->doc.path; *s; s++) if (*s == '/' || *s == '\\') base = s + 1;
    folder = (size_t)(base - d->doc.path);
    if (folder + (size_t)(cut - name) >= sizeof to) { snprintf(err, cap, "The name is too long."); return false; }
    memcpy(to, d->doc.path, folder);
    memcpy(to + folder, name, (size_t)(cut - name));
    to[folder + (size_t)(cut - name)] = 0;
    if (!ec_host_exists(d->doc.path)) { snprintf(err, cap, "The file is not on the disk any more."); return false; }
    if (ec_host_exists(to)) { snprintf(err, cap, "There is a file with that name already."); return false; }
    snprintf(was, sizeof was, "%s", d->doc.path);
    ec_lock_release(d);                             /* a file that is held (Lock Files) cannot be renamed */
    if (!ec_host_rename(was, to)) {
        ec_lock_take(a, d);
        snprintf(err, cap, "The file could not be renamed. Another program may have it open.");
        return false;
    }
    ec_doc_set_path(&d->doc, to);                   /* the text and its changes stay; the next save writes the new file */
    if (d->remote) {                                /* a file of the server: from now on it is saved under the new name there */
        free(d->remote->copy);
        d->remote->copy = ec_path_join("", to);
        snprintf(d->remote->name, sizeof d->remote->name, "%s", d->doc.name ? d->doc.name : to);
    }
    bool lock_failed = a->lock_files && !d->remote && !ec_lock_take(a, d);
    ec_document_stamp(d);
    ec_recent_rename(a, was, to);
    ec_app_statusf(a, lock_failed ? "Renamed but could not lock %s." : "Renamed as %s", d->doc.name ? d->doc.name : to);
    return true;
}

static void ec_close_scope(ec_app *a, int scope);

bool ec_app_delete_file(ec_app *a, int index) {
    ec_document *d = ec_doc_at(a, index);
    char path[EC_PATH_MAX], name[256];
    if (!d || !d->doc.path) { ec_status(a, "The document has no file: there is nothing to delete."); return false; }
    snprintf(path, sizeof path, "%s", d->doc.path);
    snprintf(name, sizeof name, "%s", d->doc.name ? d->doc.name : d->doc.path);
    if (ec_remote_save_pending(a, d)) return false;
    bool remote = d->remote != NULL;                /* read before the document closes */
    ec_lock_release(d);                             /* a file with a handle of ours on it cannot be deleted */
    if (!ec_host_remove(path)) {
        ec_lock_take(a, d);
        ec_status(a, "The file could not be deleted. Another program may have it open, or it is read-only.");
        return false;
    }
    a->ask_target = index;
    a->discard = index;                             /* closed without a question: its file is gone */
    ec_close_scope(a, EC_ASK_CLOSE);
    if (remote) ec_app_statusf(a, "Deleted the local copy of %s; the file on the server stays", name);   /* what was deleted is the copy */
    else {
        ec_recent_remove(a, path);
        ec_app_statusf(a, "Deleted %s", name);
    }
    return true;
}

bool ec_reload_file(ec_app *a, int index, ec_enc enc) {
    ec_document *d = ec_doc_at(a, index);
    ec_doc doc;
    char err[200];
    size_t caret, anchor;
    if (!d || !d->doc.path || ec_remote_save_pending(a, d)) return false;
    memset(&doc, 0, sizeof doc);
    ec_doc_init(&doc);
    ec_filechange_sample baseline = ec_host_filechange_probe(d->doc.path, false);
    if (!ec_app_load_file(&doc, d->doc.path, enc, err, sizeof err)) { ec_doc_free(&doc); ec_status(a, err); return false; }
    int old_type = ec_file_type_detect(d->doc.name, &d->doc);
    bool inferred = d->file_type == old_type;
    bool read_only = d->doc.read_only;
    caret = d->view.caret;
    anchor = d->view.anchor;
    ec_view_clip_cancel(&d->view);
    ec_view_rows_free(&d->view);                    /* the rows were of the old text */
    if (d->split) {                                /* the other pane's view stays: its place is kept inside the new text */
        ec_view_rows_free(&d->other);
        d->other.doc = &d->doc;
        if (d->other.caret > doc.len) d->other.caret = doc.len;
        if (d->other.anchor > doc.len) d->other.anchor = doc.len;
        if (d->other.virtual_pos > doc.len) d->other.virtual_pos = d->other.caret, d->other.virtual_cells = 0;
    }
    if (d->remote && d->doc.modified) {
        doc.modified = true;  /* reloading a private copy cannot confirm an upload */
        ec_doc_invalidate_saved(&doc);
    }
    d->synced_scroll = false;
    ec_doc_free(&d->doc);
    ec_lex_cache_free(&d->lex);                      /* the text is new: nothing of it is known */
    d->doc = doc;
    d->serial = ++a->next_document_serial;
    d->view.doc = &d->doc;
    d->doc.read_only = read_only;
    if (inferred) ec_app_set_file_type(a, d, ec_file_type_detect(d->doc.name, &d->doc));
    if (caret > doc.len) caret = doc.len;
    if (anchor > doc.len) anchor = doc.len;
    ec_view_select(&d->view, anchor, caret);
    ec_filechanges_set_baseline(d, baseline);
    ec_document_stamp(d);
    return true;
}

/* -------------------------------------------------------------- closing ---- */
static void ec_adjust(int *value, int removed, int count) {
    if (*value == removed) *value = -1;
    else if (*value > removed) (*value)--;
    if (*value >= count) *value = count - 1;
}

static void ec_close_now(ec_app *a, int index) {
    ec_document *d = ec_doc_at(a, index);
    if (!d) return;
    if (a->active == index) a->status[0] = 0;       /* what the status bar said was about that document */
    ec_remember_place(a, d);
    ec_view_clip_cancel(&d->view);
    ec_view_rows_free(&d->view);
    ec_split_end(d);
    ec_lock_release(d);
    ec_doc_free(&d->doc);
    ec_lex_cache_free(&d->lex);
    ec_remote_release(a, d);                        /* a file of the server: its local copy goes */
    memmove(&a->docs[index], &a->docs[index + 1], (size_t)(a->count - index - 1) * sizeof(ec_document));
    a->count--;
    ec_relink(a);
    if (a->active == index) a->active = index < a->count ? index : index - 1;   /* the tab that took its place, or the one before */
    else ec_adjust(&a->active, index, a->count);
    ec_adjust(&a->last_active, index, a->count);
    ec_adjust(&a->ask_doc, index, a->count);
    ec_adjust(&a->ask_target, index, a->count);
    ec_adjust(&a->keep, index, a->count);
    if (a->discard == index) a->discard = -1;
}

bool ec_app_replace_workspace(ec_app *a, ec_doc *docs, int count) {
    if (count < 0 || ec_remote_save_pending(a, NULL) || !ec_room_for(a, count)) return false;
    while (a->count) ec_close_now(a, a->count - 1);
    for (int i = 0; i < count; i++) {
        ec_attach(a, &docs[i]);                     /* all slots are reserved and all paths are distinct */
        memset(&docs[i], 0, sizeof docs[i]);
        ec_filechanges_document_stamp(&a->docs[i]);
        ec_lock_take(a, &a->docs[i]);
    }
    a->find.count_doc = NULL;
    a->editor_focus_request = true;
    return true;
}

/* Keep the tabs until the session has been written. A cancellation leaves
 * the tabs and the original active document in place. */
static void ec_exit_continue(ec_app *a, int from) {
    if (ec_remote_save_pending(a, NULL)) {
        a->ask = EC_ASK_NONE;
        a->ask_doc = -1;
        a->skip_session = false;
        a->active = a->exit_active;
        return;
    }
    for (int i = from; i < a->count; i++) {
        ec_filechanges_preserve_missing(a, i);
        if (!a->docs[i].doc.modified) continue;
        a->ask = EC_ASK_EXIT;
        a->ask_doc = i;
        a->active = i;
        return;
    }
    a->ask = EC_ASK_NONE;
    a->ask_doc = -1;
    a->active = a->exit_active;
    a->exit_discard_dirty = true;
    ec_app_quit(a);
}

/* Close every document of a scope, asking before one with changes is thrown
 * away. When the answer is needed the function returns with the question
 * set (a->ask) and comes back here when it has been given. */
static void ec_close_scope(ec_app *a, int scope) {
    for (;;) {
        int target = -1;
        for (int i = 0; i < a->count && target < 0; i++) {
            bool in = scope == EC_ASK_CLOSE ? i == a->ask_target : scope == EC_ASK_CLOSE_OTHERS ? i != a->keep
                  : scope == EC_ASK_CLOSE_PROJECT ? ec_projects_closing(a, a->docs[i].serial)
                  : scope == EC_ASK_CLOSE_PICKED ? ec_winlist_picked(a, i) : true;
            if (in) target = i;
        }
        if (target < 0) {                           /* nothing left to close */
            a->ask = EC_ASK_NONE;
            a->discard = -1;
            return;
        }
        if (ec_remote_save_pending(a, &a->docs[target])) {
            a->ask = EC_ASK_NONE;
            a->ask_doc = a->discard = -1;
            return;
        }
        if (a->discard != target) ec_filechanges_preserve_missing(a, target);
        if (a->docs[target].doc.modified && a->discard != target) {
            a->ask = scope;
            a->ask_doc = target;
            a->last_active = a->active;            /* show the document the question is about */
            a->active = target;
            return;
        }
        a->discard = -1;
        ec_close_now(a, target);
    }
}

void ec_app_close_tab(ec_app *a, int index) {
    if (!ec_doc_at(a, index)) return;
    a->ask_target = index;
    a->discard = -1;
    ec_close_scope(a, EC_ASK_CLOSE);
}

void ec_app_close_project(ec_app *a) {
    a->discard = -1;
    ec_close_scope(a, EC_ASK_CLOSE_PROJECT);
}

void ec_app_close_picked(ec_app *a) {
    a->discard = -1;
    ec_close_scope(a, EC_ASK_CLOSE_PICKED);
}

/* ------------------------------------------------------------ the commands ---- */

void ec_app_quit(ec_app *a) {
    ec_tidy_free(a);   /* a late result must not edit a document after the exit questions */
    if (a->quit) a->quit(a);
}

bool ec_app_close_requested(ec_app *a) {
    (void)a;
    ec_app_post_command(EC_FILE_EXIT);             /* runs when the next frame begins: it asks, and closes the window when every document is answered for */
    return false;
}

bool ec_app_open_url(ec_app *a, const char *text, size_t len) {
    char url[1200];
    size_t at = 0;
    bool www, mail;
    if (!text || !len || len >= sizeof url - 8) return false;
    www = len > 3 && text[3] == '.' && (text[0] | 32) == 'w' && (text[1] | 32) == 'w' && (text[2] | 32) == 'w';
    mail = !www && memchr(text, '@', len) && !memchr(text, ':', len);
    if (www || mail) {                               /* www.… gets its scheme, an address its mailto: */
        memcpy(url, www ? "http://" : "mailto:", 7);
        at = 7;
    }
    memcpy(url + at, text, len);
    url[at + len] = 0;
    if (!a->open_url) { ec_status(a, "Web addresses cannot be opened from here."); return false; }
    a->open_url(a, url);
    return true;
}

static bool ec_save_all(ec_app *a) {
    int shown = a->active;
    for (int i = 0; i < a->count; i++) {
        if (a->docs[i].doc.path && !a->docs[i].doc.modified) continue;
        a->active = i;
        if (!ec_app_save(a, i)) { a->active = shown; return false; }
    }
    a->active = shown < a->count ? shown : a->count - 1;
    return true;
}

const char *ec_enc_name(ec_enc enc) {
    switch (enc) {
    case EC_ENC_UTF8_BOM: return "UTF-8 BOM";
    case EC_ENC_UTF16LE: return "UTF-16 LE";
    case EC_ENC_UTF16BE: return "UTF-16 BE";
    case EC_ENC_SYSTEM: return "ANSI";
    default: return "UTF-8";
    }
}

/* Change File Format, and the PC / UNIX / Mac items of the menu */
void ec_app_set_eol(ec_app *a, ec_document *d, ec_eol eol) {
    ec_view_set_eol(&d->view, eol);
    ec_app_statusf(a, "Line breaks set to %s", ec_eol_name(eol));
}

/* Convert Encoding, and the encoding items of the menu: the text is not
 * changed, only what it is written as when the document is saved */
void ec_app_set_encoding(ec_app *a, ec_document *d, ec_enc enc) {
    if (d->doc.enc == enc) { ec_app_statusf(a, "The document is saved as %s already", ec_enc_name(enc)); return; }
    d->doc.enc = enc;
    d->doc.modified = true;                         /* the file changes when the document is saved */
    ec_app_statusf(a, "The document will be saved as %s", ec_enc_name(enc));
}

/* Edit > Insert > Insert File: the file's text goes where the caret is, as if
 * it were pasted (it takes the document's line breaks). */
static bool ec_insert_file(ec_app *a, ec_document *d) {
    char path[EC_PATH_MAX], err[200], *text;
    const char *base;
    ec_doc file;
    bool ok = false;
    path[0] = 0;
    if (!a->pick_file || !a->pick_file(a, false, path, sizeof path) || !path[0]) return false;
    ec_doc_init(&file);
    if (!ec_doc_load(&file, path, err, sizeof err)) { ec_doc_free(&file); ec_status(a, err); return false; }
    text = ec_doc_slice(&file, 0, file.len);
    ok = text && ec_view_type(&d->view, text, file.len);
    free(text);
    ec_doc_free(&file);
    if (ok) {
        for (base = path; *base; base++) {}
        while (base > path && base[-1] != '/' && base[-1] != '\\') base--;
        ec_app_statusf(a, "Inserted %s", base);
    }
    return ok;
}

/* The line comment prefix of a document: the one its syntax names, else the
 * one of its file type. For a file no syntax is picked for, a small table
 * of extensions says (the languages that have no syntax file yet). */
const char *ec_app_comment_prefix(const ec_document *d) {
    static const struct { const char *ext; const char *prefix; } table[] = {
        { "c", "//" }, { "h", "//" }, { "cpp", "//" }, { "hpp", "//" }, { "cxx", "//" }, { "cc", "//" },
        { "hxx", "//" }, { "cs", "//" }, { "java", "//" }, { "js", "//" }, { "ts", "//" }, { "json", "//" },
        { "go", "//" }, { "rs", "//" }, { "swift", "//" }, { "kt", "//" }, { "php", "//" }, { "scss", "//" },
        { "py", "#" }, { "rb", "#" }, { "sh", "#" }, { "bash", "#" }, { "zsh", "#" }, { "pl", "#" },
        { "pm", "#" }, { "yml", "#" }, { "yaml", "#" }, { "toml", "#" }, { "ini", ";" }, { "conf", "#" },
        { "sql", "--" }, { "lua", "--" }, { "hs", "--" }, { "asm", ";" },
        { "vb", "'" },
    };
    const char *name, *dot;
    size_t n;
    const ec_file_type *types = ec_file_types(&n);
    if (!d) return NULL;
    if (d->file_type >= 0 && (size_t)d->file_type < n) {
        const ec_syntax *s = ec_file_type_syntax(d->file_type);
        for (int k = 0; k < 2; k++) if (s && s->line_comment[k] && *s->line_comment[k]) return s->line_comment[k];
        if (types[d->file_type].comment) return types[d->file_type].comment;
        return NULL;
    }
    name = d->doc.name;
    if (!d->doc.path) return "//";               /* an untitled document, whatever its title: the common case */
    dot = NULL;
    for (const char *s = name; *s; s++) if (*s == '.') dot = s + 1;
    if (!dot || !*dot) return NULL;
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++)
        if (strcmp(dot, table[i].ext) == 0) return table[i].prefix;
    return NULL;
}

void ec_app_set_file_type(ec_app *a, ec_document *d, int type) {
    size_t n;
    (void)a;
    ec_file_types(&n);
    if (type < -1 || type >= (int)n) return;
    d->file_type = type;
    ec_take_type_options(d);
    ec_lex_cache_free(&d->lex);                   /* coloured again from the other syntax */
}

/* Document > Tab/Indent changed the settings of a file type: every open
 * document of the type takes them (a document without a type is Text). */
void ec_app_tab_indent_changed(ec_app *a, int type) {
    const ec_tab_indent *settings = ec_file_type_tab_indent(type);
    for (int i = 0; i < a->count; i++) {
        ec_document *d = &a->docs[i];
        if (d->file_type == type || (type <= 0 && d->file_type < 0)) {
            d->auto_indent_override = false;
            ec_take_tab_indent(d, settings);
            ec_view_scroll_x(&d->view, 0);        /* the columns are other ones now */
        }
    }
}

bool ec_app_lexer(const ec_app *a, const ec_document *d, ec_lexer *lx) {
    if (!a->show_syntax || !d || d->file_type < 0) return false;
    lx->syn = ec_file_type_syntax(d->file_type);
    lx->host = ec_file_type_host(d->file_type);
    return lx->syn != NULL;
}

/* Commands that only understand a stream selection must not use a column
 * selection as a caret-only or whole-document operation. */
bool ec_app_column_blocks(const ec_view *v, int cmd) {
    ec_column_mode mode = v ? ec_view_column_mode(v) : EC_COLUMN_NONE;
    if (mode != EC_COLUMN_TRACK && mode != EC_COLUMN_SELECTED) return false;
    switch (cmd) {
    case EC_EDIT_DELETE_WORD: case EC_EDIT_DELETE_LINE: case EC_EDIT_DELETE_TO_END_WORD:
    case EC_EDIT_DELETE_TO_END_LINE: case EC_EDIT_DELETE_WORD_BACK:
    case EC_EDIT_DELETE_DUPLICATED_LINES: case EC_EDIT_DELETE_BLANK_LINES:
    case EC_EDIT_TRIM_TRAILING: case EC_EDIT_TABS_TO_SPACES: case EC_EDIT_SPACES_TO_TABS:
    case EC_EDIT_JOIN_LINES_SPACES: case EC_EDIT_REVERSE_LINES:
    case EC_EDIT_LEADING_SPACES_TO_TABS: case EC_EDIT_REMOVE_LEADING: case EC_EDIT_JOIN_LINES:
    case EC_EDIT_INCREASE_INDENT: case EC_EDIT_DECREASE_INDENT:
    case EC_EDIT_UPPER: case EC_EDIT_LOWER: case EC_EDIT_INVERT_CASE: case EC_EDIT_CAPITALIZE:
    case EC_EDIT_TRANSPOSE: case EC_EDIT_DUPLICATE_LINE: case EC_EDIT_DUPLICATE_CHAR: case EC_EDIT_DUPLICATE_SELECTION:
    case EC_EDIT_MOVE_UP: case EC_EDIT_MOVE_DOWN: case EC_EDIT_SPLIT_LINES: case EC_EDIT_REFORMAT:
    case EC_EDIT_LINE_COMMENT: case EC_EDIT_LINE_COMMENT_INDENT: case EC_EDIT_LINE_UNCOMMENT:
    case EC_EDIT_ALIGN_LEFT: case EC_EDIT_ALIGN_CENTER: case EC_EDIT_ALIGN_RIGHT: case EC_EDIT_ALIGN_EQUAL_SIGNS:
    case EC_EDIT_BASE64_ENCODE: case EC_EDIT_BASE64_DECODE: case EC_EDIT_URL_ENCODE: case EC_EDIT_URL_DECODE:
    case EC_EDIT_STRIP_HTML: case EC_EDIT_ANSI_TO_ENTITY: case EC_EDIT_ENTITY_TO_ANSI:
    case EC_EDIT_HTML_TIDY_HTML: case EC_EDIT_HTML_TIDY_XML:
    case EC_EDIT_JSON_BEAUTIFY: case EC_EDIT_JSON_UNESCAPE:
    case EC_FILE_GO_TO_FILE: case EC_EDIT_SELECT_WORD_ALL: case EC_EDIT_COPY_AS_HTML:
    case EC_EDIT_CHARACTER_COUNT:
        return true;
    default:
        return false;
    }
}

bool ec_app_run(ec_app *a, int cmd) {
    const ec_command *info = ec_command_info(cmd);
    ec_document *d = ec_current(a);
    ec_view *v = d ? &d->view : NULL;
    ec_lexer lx;
    bool has_lx = ec_app_lexer(a, d, &lx);       /* the syntax the document is coloured with, for the commands that read its code */
    bool done = true;
    if (cmd <= EC_CMD_NONE || cmd >= EC_CMD_COUNT) return false;
    if (a->workspace_session.reload || a->ask == EC_ASK_EXIT || ec_filechanges_dialog_open(a)) return false;
    if (!info->ready) { ec_app_statusf(a, "%s is not in this build yet", info->label ? info->label : "That"); return false; }
    if (ec_app_column_blocks(v, cmd)) {
        ec_status(a, "This command requires a regular selection or caret. Press Esc to clear the column selection.");
        return false;
    }
    if (ec_hex_blocks(a, cmd)) { ec_status(a, "The document is shown as its bytes (Hex Viewer): this command waits for its text."); return false; }
    if (cmd == EC_SEARCH_FIND || cmd == EC_SEARCH_REPLACE) {
        a->find_files.show = false;
        if (v) ec_view_column_clear(v);
    }
    if (cmd >= EC_TOOLS_USER_TOOL_GROUPS && cmd <= EC_TOOLS_USER_GROUP_10) {
        ec_user_tools_select(a, cmd - EC_TOOLS_USER_TOOL_GROUPS);
        return true;
    }
    if (cmd >= EC_TOOLS_USER_TOOLS && cmd <= EC_TOOLS_USER_TOOL_20) {
        ec_user_tools_run(a, cmd - EC_TOOLS_USER_TOOLS);
        return true;
    }
    if (a->git_cli.job && (cmd == EC_FILE_SAVE_EXIT || cmd == EC_FILE_EXIT || cmd == EC_FILE_EXIT_WITHOUT_WORKSPACE)) {
        a->output.show = !a->git_cli.open;
        ec_app_statusf(a, "Finish or stop the Git operation before exiting.");
        return false;
    }
    if (cmd == EC_FILE_SVN_COMPARE_FILES) return ec_compare_open(a);
    if (cmd == EC_FILE_USE_GIT_CLI) return ec_git_command(a, cmd);
    if (cmd >= EC_FILE_SVN_UPDATE && cmd <= EC_FILE_SVN_USE_TORTOISESVN) {
        if (a->git_cli.job) return false;
        if (a->vcs.cli && cmd < EC_FILE_SVN_USE_TORTOISEGIT) return ec_git_command(a, cmd);
        return ec_vcs_command(a, cmd);
    }
    if (cmd == EC_TOOLS_SPELL_CHECK) return ec_spell_open(a);
    if (cmd >= EC_SEARCH_CTAGS_DEFINITION && cmd <= EC_SEARCH_CTAGS_CATEGORY) return ec_tags_command(a, cmd);
    if (cmd >= EC_PROJECT_SELECT && cmd <= EC_PROJECT_FILE) return ec_projects_command(a, cmd);
    if (ec_find_command(a, cmd)) return true;       /* Find, Replace and the Find Next family are the panel's own */
    switch (cmd) {
    case EC_FILE_FTP_UPLOAD: ec_uploads_open_current(a); break;
    case EC_FILE_FTP_UPLOAD_ALL: ec_uploads_open_all(a); break;
    case EC_FILE_FTP_SETTINGS: ec_uploads_open_settings(a); break;
    case EC_FILE_FTP_OPEN_REMOTE: ec_uploads_open_remote(a, false); break;      /* the Open Remote File dialog (uploads.c) */
    case EC_FILE_FTP_SAVE_AS_REMOTE: ec_uploads_open_remote(a, true); break;    /* Save As Remote File */
    case EC_FILE_FTP_DISCONNECT: ec_uploads_disconnect(a); break;
    case EC_FILE_EXPORT_WORKSPACE: case EC_FILE_IMPORT_WORKSPACE: case EC_FILE_RELOAD_WORKSPACE:
        return ec_workspace_session_command(a, cmd);
    case EC_TOOLS_SET_DIRECTORIES: ec_directories_open(a); break;
    case EC_TOOLS_AUTO_RUN_GROUPS: ec_user_tools_toggle_auto(a); break;
    case EC_TOOLS_CONFIGURE_USER_TOOLS: ec_user_tools_open(a); break;
    case EC_VIEW_HTML_TOOLBAR: ec_html_toolbar_toggle(a); break;
    case EC_EDIT_HTML_TIDY_HTML: case EC_EDIT_HTML_TIDY_XML:
        return ec_tidy_command(a, cmd == EC_EDIT_HTML_TIDY_XML);
    case EC_DOC_PERMANENT_SETTINGS:
        if (!d) return false;
        ec_preferences_open_type(a, d->file_type);
        break;
    case EC_VIEW_USER_TOOLBAR: a->show_user_toolbar = !a->show_user_toolbar; break;
    case EC_TOOLS_PREFERENCES: ec_preferences_open(a); break;
    case EC_FILE_PRINT: ec_print_open(a); break;                      /* File > Print: the dialog (print.c) */
    case EC_FILE_PRINT_PREVIEW: ec_print_preview_toggle(a); break;
    case EC_FILE_PRINT_SETUP: ec_preferences_open_print(a); break;    /* as in EditPlus: the Print page of the Preferences */
    case EC_FILE_PRINT_DIRECT: ec_print_start(a, a->active, 1, INT_MAX, 1, NULL, false); break;
    case EC_FILE_PRINT_ALL: ec_print_start(a, -1, 1, INT_MAX, 1, NULL, false); break;
    case EC_VIEW_PRINTER_MIRROR:
        a->prefs.print.mirror = !a->prefs.print.mirror;
        ec_app_statusf(a, "Printer font mirrors screen font: %s", a->prefs.print.mirror ? "on" : "off");
        break;
    case EC_VIEW_PRINTER_FONT: ec_set_font_open(a, true); break;      /* View > Printer Font > Set Printer Font */
    /* Tools > Record (record.c). The file dialogs of Export and Import open here, at the start of a frame */
    case EC_TOOLS_RECORD: ec_record_toggle(a); break;
    case EC_TOOLS_RECORD_EXPORT: ec_record_export(a); break;
    case EC_TOOLS_RECORD_IMPORT: ec_record_import(a); break;
    case EC_TOOLS_RECORD_PLAYBACK: ec_record_play(a, 1, false); break;
    case EC_TOOLS_RECORD_PLAYBACK_MULTIPLE: ec_record_ask_open(a); break;
    case EC_TOOLS_RECORD_VIEW: ec_record_view_open(a); break;
    case EC_VIEW_GO_SIDE_PANEL: {
        cui_id focused = ec_ui ? cui_focused_id(ec_ui) : 0;
        bool in_side = focused && (ec_side_has_input(ec_ui, a) || focused == a->cliptext.library_selector ||
            focused == cui_make_id(ec_ui, "directory path") || focused == ec_side_filter_id(ec_ui, a) ||
            focused == cui_make_id(ec_ui, "function filter") || focused == cui_make_id(ec_ui, "cliptext library path"));
        if (d && a->side.show && in_side) a->editor_focus_request = true;
        else ec_side_command(a, cmd);
        break;
    }
    case EC_VIEW_CLIPTEXT_WINDOW: case EC_VIEW_GO_CLIPTEXT_LIST: case EC_VIEW_DIRECTORY_WINDOW:
    case EC_VIEW_FUNCTION_LIST: case EC_SEARCH_GO_FUNCTION_LIST:
    case EC_VIEW_GO_DRIVE_LIST: case EC_VIEW_GO_CUSTOM_FILTER:
        ec_side_command(a, cmd); break;
    case EC_SEARCH_NEXT_FUNCTION: case EC_SEARCH_PREV_FUNCTION: case EC_DOC_FUNCTION_PATTERN:
        if (!d) return false;
        ec_functions_command(a, cmd); break;
    case EC_SEARCH_FIND_IN_FILES: ec_find_files_open(a, NULL); break;
    case EC_SEARCH_GO_BACK_ENABLE:
        a->navigation.enabled = !a->navigation.enabled;
        a->navigation.count = a->navigation.current = 0;
        ec_nav_track(a, false);
        ec_app_statusf(a, "Go Back/Forward %s.", a->navigation.enabled ? "enabled" : "disabled");
        break;
    case EC_SEARCH_GO_BACK: case EC_SEARCH_GO_FORWARD:
        return ec_nav_go(a, cmd == EC_SEARCH_GO_FORWARD);
    case EC_SEARCH_GO_LINE: if (d) ec_go_line_open(a); break;
    case EC_SEARCH_GO_COLUMN: if (d) ec_go_column_open(a); break;
    case EC_VIEW_OUTPUT_WINDOW:
        a->output.show = !a->output.show;
        if (!a->output.show) { a->output.list.owner = 0; a->editor_focus_request = true; }
        break;
    case EC_VIEW_GO_OUTPUT_WINDOW:
        a->output.show = true;
        if (a->output.count) {
            if (a->output.list.selected < 0) a->output.list.selected = 0;
            a->output.list.focus = a->output.list.scroll = true;
        }
        break;
    /* ---- File ---- */
    case EC_FILE_NEW_TEXT: ec_app_new(a); break;
    case EC_FILE_NEW_CONFIGURE_TEMPLATES: ec_preferences_open_templates(a); break;
    case EC_FILE_NEW_TEMPLATE: done = ec_template_create(a, 0); break;
    case EC_FILE_NEW_HTML:
        /* a new HTML page, the caret on the empty line of its body */
        if (ec_app_new(a) >= 0) {
            static const char body[] = "<body>\n";
            const char *body_end = strstr(ec_html_template, body) + sizeof body - 1;
            size_t line = 0;
            for (const char *p = ec_html_template; p < body_end; p++) if (*p == '\n') line++;
            d = ec_current(a);
            d->doc.enc = EC_ENC_UTF8;
            ec_app_set_file_type(a, d, ec_file_type_builtin_index(EC_FILE_TYPE_HTML));   /* it has no name yet: its type is the page's */
            if (ec_view_type(&d->view, ec_html_template, strlen(ec_html_template))) {
                size_t mark = ec_doc_line_start(&d->doc, line);
                ec_view_select(&d->view, mark, mark);
            }
        }
        break;
    case EC_FILE_OPEN: {
        char path[EC_PATH_MAX];
        path[0] = 0;
        if (a->pick_file && a->pick_file(a, false, path, sizeof path) && path[0]) ec_app_open(a, path);
        break;
    }
    case EC_FILE_CLOSE: if (a->active >= 0) ec_app_close_tab(a, a->active); break;
    case EC_FILE_CLOSE_ALL: case EC_WINDOW_CLOSE_ALL: a->discard = -1; ec_close_scope(a, EC_ASK_CLOSE_ALL); break;
    case EC_FILE_CLOSE_OTHERS: a->keep = a->active; a->discard = -1; ec_close_scope(a, EC_ASK_CLOSE_OTHERS); break;
    case EC_FILE_SAVE: done = ec_save_document(a, a->active, false, true); break;
    case EC_FILE_SAVE_ALL: ec_save_all(a); break;
    case EC_FILE_SAVE_COPY_AS: done = ec_app_save_copy(a, a->active); break;
    case EC_FILE_SAVE_AS: done = ec_save_document(a, a->active, true, true); break;
    case EC_FILE_GO_TO_FILE: done = ec_go_to_file(a, a->output.show && ec_row_list_has_input(ec_ui, &a->output.list)); break;
    case EC_FILE_OPEN_HEADER: done = ec_open_header(a, d); break;
    case EC_FILE_COPY_NAME:
        if (d && d->doc.path) { cui_set_clipboard_text(ec_ui, d->doc.path); ec_app_statusf(a, "Copied %s", d->doc.path); }
        else ec_status(a, "The document has no file name yet.");
        break;
    case EC_FILE_RENAME: if (d && d->doc.path) ec_rename_open(a, d); else done = false; break;
    case EC_FILE_DELETE_FILE:
        if (d && d->doc.path) ec_delete_open(a, d);
        else { ec_status(a, "The document has no file: there is nothing to delete."); done = false; }
        break;
    case EC_FILE_RELOAD_ALL:
        for (int i = 0; i < a->count; i++) if (a->docs[i].doc.path && !a->docs[i].doc.modified) ec_reload_file(a, i, (ec_enc)-1);
        ec_status(a, "Reloaded the documents without changes.");
        break;
    case EC_FILE_RECENT_CLEAR:
        for (int i = 0; i < a->recent_count; i++) free(a->recent[i]);
        a->recent_count = 0;
        break;
    case EC_FILE_RECENT_MORE: ec_recent_open(a); break;
    case EC_FILE_SAVE_EXIT:
        if (ec_remote_save_pending(a, NULL)) break;
        if (ec_save_all(a) && !ec_remote_save_pending(a, NULL)) ec_app_quit(a);
        break;
    case EC_FILE_EXIT: case EC_FILE_EXIT_WITHOUT_WORKSPACE:
        if (a->ask == EC_ASK_NONE) {
            a->skip_session = cmd == EC_FILE_EXIT_WITHOUT_WORKSPACE;
            a->exit_active = a->active;
            ec_exit_continue(a, 0);
        }
        break;

    /* ---- Edit ---- */
    case EC_EDIT_UNDO: done = v && ec_view_undo(v); break;
    case EC_EDIT_REDO: done = v && ec_view_redo(v); break;
    case EC_EDIT_UNDO_ALL: for (; v && ec_doc_can_undo(&d->doc);) ec_view_undo(v); break;
    case EC_EDIT_REDO_ALL: for (; v && ec_doc_can_redo(&d->doc);) ec_view_redo(v); break;
    /* With nothing selected, Copy and Cut take the current line, unless Copy on Selection Only is on */
    case EC_EDIT_CUT: done = v && (ec_view_cut(v) || (!a->copy_on_selection_only && ec_view_cut_line(v))); break;
    case EC_EDIT_COPY_AS_HTML:
        done = d && ec_copy_as_html(ec_ui, a, d);
        ec_status(a, done ? "Copied the selection as HTML text." : "Select text to copy as HTML.");
        break;
    case EC_EDIT_COPY_URL: {
        size_t start = 0, end = 0;
        done = d && !ec_view_virtual_cells(v) && ec_doc_url_at(&d->doc, v->caret, &start, &end);
        if (!done) { ec_status(a, "Place the caret on a URL or e-mail address."); break; }
        char *url = ec_doc_slice(&d->doc, start, end);
        if (!url) { ec_status(a, "Out of memory."); done = false; break; }
        cui_set_clipboard_text(ec_ui, url);
        free(url);
        ec_status(a, "Copied the address.");
        break;
    }
    case EC_EDIT_COPY: done = v && (ec_view_copy(v) || (!a->copy_on_selection_only && ec_view_copy_line(v))); break;
    case EC_EDIT_CUT_APPEND: done = v && ec_view_cut_append(v); break;
    case EC_EDIT_COPY_APPEND: done = v && ec_view_copy_append(v); break;
    case EC_EDIT_CUT_MARKED_LINES: done = v && ec_view_cut_marked_lines(v); break;
    case EC_EDIT_COPY_MARKED_LINES: done = v && ec_view_copy_marked_lines(v); break;
    case EC_EDIT_INSERT_FILE: done = v && ec_insert_file(a, d); break;
    case EC_EDIT_AUTO_INDENT_ON_PASTE:
        a->indent_on_paste = !a->indent_on_paste;
        for (int i = 0; i < a->count; i++) {
            a->docs[i].view.indent_on_paste = a->indent_on_paste;
            if (a->docs[i].split) a->docs[i].other.indent_on_paste = a->indent_on_paste;
        }
        ec_app_statusf(a, "Auto Indent on Paste %s.", a->indent_on_paste ? "on" : "off");
        break;
    case EC_EDIT_PASTE_WITH_FILTER: {
        ec_paste_filter *f = &a->paste_filter;
        if (!d || d->doc.read_only || f->open) return false;
        f->clipboard = ec_clip_get(NULL);
        if (!f->clipboard) { ec_status(a, "No text on the clipboard."); return false; }
        f->generation++;
        f->serial = d->serial;
        f->seq = d->doc.edit_seq;
        f->anchor = v->anchor;
        f->caret = v->caret;
        f->error[0] = 0;
        f->open = true;
        break;
    }
    case EC_EDIT_PASTE: done = v && ec_view_paste(v); break;
    case EC_EDIT_DELETE: done = v && ec_view_delete(v); break;
    case EC_EDIT_DELETE_WORD: done = v && ec_view_delete_word(v); break;
    case EC_EDIT_DELETE_LINE: done = v && ec_view_delete_line(v); break;
    case EC_EDIT_DELETE_TO_END_WORD: done = v && ec_view_delete_word_end(v); break;
    case EC_EDIT_DELETE_TO_END_LINE: done = v && ec_view_delete_to_line_end(v); break;
    case EC_EDIT_DELETE_WORD_BACK: done = v && ec_view_delete_word_left(v); break;
    case EC_EDIT_DELETE_DUPLICATED_LINES: done = v && ec_view_map_lines(v, EC_LINES_DROP_DUPLICATES); break;
    case EC_EDIT_DELETE_BLANK_LINES: done = v && ec_view_map_lines(v, EC_LINES_DROP_BLANK); break;
    case EC_EDIT_SELECT_WORD_ALL: {
        size_t count = v ? ec_view_select_word_all(v) : 0;
        done = count != 0;
        if (done) ec_app_statusf(a, "Selected %zu occurrence(s). Esc returns to one caret.", count);
        else ec_status(a, "No word selected. Place the caret on a word.");
        break;
    }
    case EC_EDIT_SELECT_WORD: if (v) ec_view_select_word(v); break;
    case EC_EDIT_SELECT_LINE: if (v) ec_view_select_line(v); break;
    case EC_EDIT_SELECT_ALL: if (v) ec_view_select_all(v); break;
    case EC_EDIT_COLUMN_SELECT:
        if (!v) return false;
        if (ec_view_column_mode(v) == EC_COLUMN_TRACK) ec_view_column_finish(v);
        else ec_view_column_begin(v, false);
        break;
    case EC_EDIT_BEGIN_END_COLUMN:
        if (!v) return false;
        if (ec_view_column_mode(v) == EC_COLUMN_MARK) ec_view_column_finish(v);
        else ec_view_column_begin(v, true);
        break;
    case EC_EDIT_BEGIN_END_SELECTION:
        if (!v) return false;
        ec_view_sticky_select(v, !v->sticky_select);
        ec_status(a, v->sticky_select ? "Selection begun: moving the caret extends it, until Begin/End Selection again." : "Selection ended.");
        break;
    case EC_EDIT_TRIM_TRAILING: done = v && ec_view_map_lines(v, EC_LINES_TRIM_TRAILING); break;
    case EC_EDIT_TABS_TO_SPACES: done = v && ec_view_map_lines(v, EC_LINES_TABS_TO_SPACES); break;
    case EC_EDIT_SPACES_TO_TABS: done = v && ec_view_map_lines(v, EC_LINES_SPACES_TO_TABS); break;
    case EC_EDIT_LEADING_SPACES_TO_TABS: done = v && ec_view_map_lines(v, EC_LINES_LEADING_SPACES_TO_TABS); break;
    case EC_EDIT_REMOVE_LEADING: done = v && ec_view_map_lines(v, EC_LINES_STRIP_LEADING); break;
    case EC_EDIT_JOIN_LINES: done = v && ec_view_join_lines(v); break;
    case EC_EDIT_JOIN_LINES_SPACES: case EC_EDIT_REVERSE_LINES:
        if (!v || ec_view_word_count(v) > 1) { ec_status(a, "Use one selection or press Esc first."); return false; }
        done = cmd == EC_EDIT_JOIN_LINES_SPACES ? ec_view_join_lines_spaces(v) : ec_view_map_lines(v, EC_LINES_REVERSE);
        if (!done) ec_status(a, "No lines changed.");
        break;
    case EC_EDIT_EXTEND_NUMBER_SELECTION:
        a->extend_number = !a->extend_number;
        ec_app_statusf(a, "Extend Number Selection %s.", a->extend_number ? "on" : "off");
        break;
    case EC_EDIT_INCREASE_INDENT: done = v && ec_view_indent(v, 1); break;
    case EC_EDIT_DECREASE_INDENT: done = v && ec_view_indent(v, -1); break;
    case EC_EDIT_UPPER: done = v && ec_view_change_case(v, EC_CASE_UPPER); break;
    case EC_EDIT_LOWER: done = v && ec_view_change_case(v, EC_CASE_LOWER); break;
    case EC_EDIT_INVERT_CASE: done = v && ec_view_change_case(v, EC_CASE_INVERT); break;
    case EC_EDIT_CAPITALIZE: done = v && ec_view_change_case(v, EC_CASE_CAPITALIZE); break;
    case EC_EDIT_CUSTOMIZE_DATE_TIME: ec_datetime_open(a); break;
    case EC_EDIT_DATE: case EC_EDIT_DATE_LONG: case EC_EDIT_TIME: case EC_EDIT_TIME_LONG: {
        /* Edit > Insert: what Customize Date/Time makes of each (datetime.c) */
        int which = cmd == EC_EDIT_DATE ? EC_DT_DATE : cmd == EC_EDIT_DATE_LONG ? EC_DT_DATE_LONG : cmd == EC_EDIT_TIME ? EC_DT_TIME : EC_DT_TIME_LONG;
        const char *text = ec_app_datetime(a, which);
        done = v && *text && ec_view_type(v, text, strlen(text));
        break;
    }
    case EC_EDIT_TRANSPOSE: done = v && ec_view_transpose(v); break;
    case EC_EDIT_DUPLICATE_LINE: done = v && ec_view_duplicate_line(v); break;
    case EC_EDIT_DUPLICATE_CHAR: done = v && ec_view_duplicate_char(v); break;
    case EC_EDIT_DUPLICATE_SELECTION: done = v && ec_view_duplicate_selection(v); break;
    case EC_EDIT_PASTE_AS_COLUMN: done = v && ec_view_paste_column(v); break;
    case EC_EDIT_FIXED_COLUMN_PASTE:
        a->fixed_column_paste = !a->fixed_column_paste;
        for (int i = 0; i < a->count; i++) a->docs[i].view.fixed_column_paste = a->fixed_column_paste;
        ec_status(a, a->fixed_column_paste ? "Fixed Column Paste on." : "Fixed Column Paste off.");
        break;
    case EC_EDIT_MOVE_UP: done = v && ec_view_move_lines(v, true); break;
    case EC_EDIT_MOVE_DOWN: done = v && ec_view_move_lines(v, false); break;
    case EC_EDIT_SPLIT_LINES: done = v && ec_view_split_lines(v, a->format_col); break;
    case EC_EDIT_REFORMAT: done = v && ec_view_reformat(v, a->format_col); break;
    case EC_EDIT_LINE_COMMENT: case EC_EDIT_LINE_COMMENT_INDENT: case EC_EDIT_LINE_UNCOMMENT: {
        const char *prefix = d ? ec_app_comment_prefix(d) : NULL;
        if (!prefix) { ec_app_statusf(a, "The file type %s has no line comment.", d && d->doc.name ? d->doc.name : ""); done = false; break; }
        if (cmd == EC_EDIT_LINE_COMMENT) done = v && ec_view_line_comment(v, prefix, false);
        else if (cmd == EC_EDIT_LINE_COMMENT_INDENT) done = v && ec_view_line_comment(v, prefix, true);
        else done = v && ec_view_line_uncomment(v, prefix);
        break;
    }
    case EC_EDIT_ALLOW_VIRTUAL_SPACE:
        a->allow_virtual_space = !a->allow_virtual_space;
        for (int i = 0; i < a->count; i++) ec_view_set_virtual_space(&a->docs[i].view, a->allow_virtual_space);
        break;
    case EC_EDIT_INSERT_PAGE_BREAK:                     /* EditPlus: the page break is the character ASCII 12 */
        done = v && ec_view_type(v, "\f", 1);
        if (done) ec_status(a, "Page break inserted.");
        break;
    case EC_EDIT_SUGGEST_CLIPTEXT: done = d && ec_acp_suggest_cliptext(a, d); break;
    case EC_EDIT_QUICK_INSERT:
        a->quick_insert = !a->quick_insert;
        ec_app_statusf(a, "Quick Insert %s.", a->quick_insert ? "on" : "off");
        break;
    case EC_EDIT_SUGGEST_TAGS: case EC_EDIT_SUGGEST_CTAGS:
        ec_suggest_command(a, EC_SUGGEST_TAGS);
        break;
    case EC_EDIT_SUGGEST_DOCUMENT: ec_suggest_command(a, 0); break;
    case EC_EDIT_HEX_VIEWER: ec_hex_toggle(a); break;
    case EC_EDIT_SUGGEST_OPEN_FILES: ec_suggest_command(a, 1); break;
    case EC_EDIT_LOCK_INSERT_MODE:
        a->lock_insert = !a->lock_insert;
        if (a->lock_insert) for (int i = 0; i < a->count; i++) a->docs[i].view.overtype = false;
        ec_app_statusf(a, a->lock_insert ? "Insert mode locked: the Insert key does not switch to overtype." : "Insert mode unlocked.");
        break;
    case EC_EDIT_ALLOW_DRAG_DROP:
        a->allow_drag_drop = !a->allow_drag_drop;
        ec_app_statusf(a, "Drag & drop %s.", a->allow_drag_drop ? "on: the selection can be dragged" : "off");
        break;
    case EC_EDIT_COPY_ON_MOUSE_SELECT:
        a->copy_on_mouse_select = !a->copy_on_mouse_select;
        ec_app_statusf(a, "Copy on Mouse Select %s.", a->copy_on_mouse_select ? "on" : "off");
        break;
    case EC_EDIT_PASTE_ON_RIGHT_CLICK:
        a->paste_on_right_click = !a->paste_on_right_click;
        ec_app_statusf(a, "Paste on Right Click %s.", a->paste_on_right_click ? "on" : "off");
        break;
    case EC_EDIT_COPY_ON_SELECTION_ONLY:
        a->copy_on_selection_only = !a->copy_on_selection_only;
        ec_app_statusf(a, "Copy on Selection Only %s.", a->copy_on_selection_only ? "on: Copy and Cut need a selection" : "off: with nothing selected they take the line");
        break;
    case EC_EDIT_FILL_SELECTION: {
        size_t first, last;
        int left, right;
        bool column = v && ec_view_column_range(v, &first, &left, &last, &right);
        if (v && !d->doc.read_only && (column || ec_view_has_sel(v))) {
            if (column && ec_view_column_mode(v) == EC_COLUMN_TRACK) ec_view_column_finish(v);
            a->fill_text[0] = 0;
            a->fill_column = column;
            a->fill_mode = EC_FILL_INSERT;
            a->fill_generation++;
            a->fill_open = true;
        } else done = false;
        break;
    }
    case EC_EDIT_ALIGN_LEFT: done = v && ec_view_align(v, EC_ALIGN_LEFT, a->format_col); break;
    case EC_EDIT_ALIGN_CENTER: done = v && ec_view_align(v, EC_ALIGN_CENTER, a->format_col); break;
    case EC_EDIT_ALIGN_RIGHT: done = v && ec_view_align(v, EC_ALIGN_RIGHT, a->format_col); break;
    case EC_EDIT_ALIGN_EQUAL_SIGNS: done = v && ec_view_align(v, EC_ALIGN_EQUAL_SIGNS, 0); break;
    case EC_EDIT_STRIP_HTML: case EC_EDIT_ANSI_TO_ENTITY: case EC_EDIT_ENTITY_TO_ANSI:
    case EC_EDIT_JSON_BEAUTIFY: case EC_EDIT_JSON_UNESCAPE: {
        if (!v || d->doc.read_only) return false;
        if (ec_view_word_count(v) > 1) { ec_status(a, "Use a single selection or press Esc first."); return false; }
        ec_view_text_op op = cmd == EC_EDIT_STRIP_HTML ? EC_TEXT_STRIP_HTML :
                             cmd == EC_EDIT_ANSI_TO_ENTITY ? EC_TEXT_ANSI_TO_ENTITY :
                             cmd == EC_EDIT_ENTITY_TO_ANSI ? EC_TEXT_ENTITY_TO_ANSI :
                             cmd == EC_EDIT_JSON_BEAUTIFY ? EC_TEXT_JSON_BEAUTIFY : EC_TEXT_JSON_UNESCAPE;
        done = ec_view_transform(v, op);
        if (done) ec_app_statusf(a, "%s completed.", info->label);
        else if (cmd == EC_EDIT_JSON_BEAUTIFY) ec_status(a, "No change. Check the JSON or its existing formatting.");
        else if (cmd == EC_EDIT_JSON_UNESCAPE) ec_status(a, "No change. Select a JSON string or escaped text.");
        else ec_status(a, "No text was converted.");
        break;
    }
    case EC_EDIT_BASE64_ENCODE: done = v && ec_view_transform(v, EC_TEXT_BASE64_ENCODE); break;
    case EC_EDIT_BASE64_DECODE: done = v && ec_view_transform(v, EC_TEXT_BASE64_DECODE); break;
    case EC_EDIT_URL_ENCODE: done = v && ec_view_transform(v, EC_TEXT_URL_ENCODE); break;
    case EC_EDIT_URL_DECODE: done = v && ec_view_transform(v, EC_TEXT_URL_DECODE); break;
    case EC_EDIT_CHAR_CODE:
        if (d) {
            uint32_t cp = 0;
            if (!ec_view_virtual_cells(&d->view) && d->view.caret < d->doc.len && ec_doc_decode(&d->doc, d->view.caret, &cp) > 0) {
                unsigned char bytes[8];
                char hex[sizeof bytes * 3 + 1] = "";
                size_t count = ec_io_encode_character(d->doc.enc, cp, bytes, sizeof bytes);
                for (size_t i = 0; i < count; i++) snprintf(hex + i * 3, sizeof hex - i * 3, "%02X%s", bytes[i], i + 1 < count ? " " : "");
                ec_app_statusf(a, "U+%04lX  (dec %lu)  %s: %s", (unsigned long)cp, (unsigned long)cp,
                               ec_enc_name(d->doc.enc), count ? hex : "unrepresentable");
            } else ec_status(a, "The caret is at the end of the text.");
        }
        break;
    case EC_EDIT_CHARACTER_COUNT:
        if (d) {
            /* characters, not bytes: the bytes after the first of a UTF-8 character are not counted */
            size_t x, y, from, to, chars = 0;
            ec_view_sel(v, &x, &y);
            from = x != y ? x : 0;
            to = x != y ? y : d->doc.len;
            for (size_t i = from; i < to; i++) if (((unsigned char)ec_doc_char(&d->doc, i) & 0xC0) != 0x80) chars++;
            if (x != y) ec_app_statusf(a, "%lu characters selected", (unsigned long)chars);
            else ec_app_statusf(a, "%lu characters in %lu lines", (unsigned long)chars, (unsigned long)ec_doc_line_count(&d->doc));
        }
        break;

    /* ---- Search ---- */
    case EC_SEARCH_MATCH_BRACE: case EC_SEARCH_SELECT_BRACE:
        /* a lexer at hand: brackets in strings and comments do not count */
        done = d && (cmd == EC_SEARCH_MATCH_BRACE ? ec_view_match_bracket(&d->view, has_lx ? &lx : NULL, &d->lex)
                                                  : ec_view_select_bracket(&d->view, has_lx ? &lx : NULL, &d->lex));
        if (!done) ec_app_statusf(a, "No bracket to match here.");
        break;
    case EC_SEARCH_MATCH_TAG: done = d && ec_view_match_tag(&d->view); if (!done) ec_app_statusf(a, "No tag to match here."); break;
    case EC_SEARCH_SELECT_TAG: done = d && ec_view_select_tag(&d->view); if (!done) ec_app_statusf(a, "No tag to match here."); break;
    case EC_SEARCH_WEB: return ec_search_web_open(a);
    case EC_SEARCH_GO_URL:
        /* the URL the caret is in, else the next one, round the document: it
         * is selected and opened. Pressed again it goes on to the next one,
         * not back to the one it just opened, whose end the caret is at */
        if (d) {
            size_t pos, n, from, to;
            ec_view_sel(&d->view, &from, &to);
            from = ec_view_has_sel(&d->view) && to < d->doc.len ? to + 1 : v->caret;
            if (ec_doc_find_url(&d->doc, from, true, &pos, &n)) {
                char *url = ec_doc_slice(&d->doc, pos, pos + n);
                ec_view_select(&d->view, pos, pos + n);
                ec_view_ensure_visible(&d->view);
                done = url && ec_app_open_url(a, url, n);
                free(url);
            } else ec_status(a, "There is no URL or e-mail address in the document.");
        }
        break;
    case EC_SEARCH_MARKER_TOGGLE:
        if (d) {
            bool on = ec_doc_marker_toggle(&d->doc, ec_view_caret_line(v));
            ec_app_statusf(a, "%s on line %lu.  %lu marker%s.", on ? "Marker set" : "Marker cleared",
                           (unsigned long)(ec_view_caret_line(v) + 1), (unsigned long)ec_doc_marker_count(&d->doc),
                           ec_doc_marker_count(&d->doc) == 1 ? "" : "s");
        }
        break;
    case EC_SEARCH_MARKER_CLEAR_ALL:
        if (d) { ec_doc_markers_clear(&d->doc); ec_status(a, "All markers cleared."); }
        break;
    case EC_SEARCH_MARKER_INVERT:
        if (d) { ec_doc_markers_invert(&d->doc, ec_doc_line_count(&d->doc)); ec_app_statusf(a, "%lu marker%s.", (unsigned long)ec_doc_marker_count(&d->doc), ec_doc_marker_count(&d->doc) == 1 ? "" : "s"); }
        break;
    case EC_SEARCH_MARKER_NEXT:
        if (d) {
            size_t line;
            if (ec_doc_marker_next(&d->doc, ec_view_caret_line(v), &line)) {
                ec_view_select(&d->view, ec_doc_line_start(&d->doc, line), ec_doc_line_start(&d->doc, line));
                ec_view_ensure_visible(&d->view);
            } else ec_status(a, "There is no marker after the caret.");
        }
        break;
    case EC_SEARCH_MARKER_PREV:
        if (d) {
            size_t line;
            if (ec_doc_marker_prev(&d->doc, ec_view_caret_line(v), &line)) {
                ec_view_select(&d->view, ec_doc_line_start(&d->doc, line), ec_doc_line_start(&d->doc, line));
                ec_view_ensure_visible(&d->view);
            } else ec_status(a, "There is no marker before the caret.");
        }
        break;
    case EC_SEARCH_MARKER_LIST:
        if (d) a->marker_list_open = true;
        break;
    case EC_EDIT_DELETE_MARKED_LINES: done = v && ec_view_delete_lines_where(v, true); break;
    case EC_EDIT_DELETE_UNMARKED_LINES: done = v && ec_view_delete_lines_where(v, false); break;
    case EC_EDIT_SET_MARKER_DUP_LINES:
        if (v && ec_view_mark_duplicates(v))
            ec_app_statusf(a, "%lu line%s appear more than once: marked.", (unsigned long)ec_doc_marker_count(&d->doc), ec_doc_marker_count(&d->doc) == 1 ? "" : "s");
        else ec_status(a, "No duplicated lines.");
        break;

    /* ---- View ---- */
    case EC_VIEW_TOOLBAR: a->show_toolbar = !a->show_toolbar; break;
    case EC_VIEW_STATUS_BAR: a->show_status_bar = !a->show_status_bar; break;
    case EC_VIEW_DOCUMENT_TABS: a->show_tabs = !a->show_tabs; break;
    case EC_VIEW_LINE_NUMBER: a->show_line_numbers = !a->show_line_numbers; break;
    case EC_VIEW_RULER: a->show_ruler = !a->show_ruler; break;
    case EC_VIEW_ZOOM_CTRL_WHEEL: a->zoom_ctrl_wheel = !a->zoom_ctrl_wheel; break;
    case EC_VIEW_SYNTAX_HIGHLIGHTING: a->show_syntax = !a->show_syntax; ec_app_statusf(a, "Syntax highlighting %s.", a->show_syntax ? "on" : "off"); break;
    case EC_VIEW_BRACE_HIGHLIGHTING: a->show_brace = !a->show_brace; ec_app_statusf(a, "Brace highlighting %s.", a->show_brace ? "on" : "off"); break;
    case EC_VIEW_URL_HIGHLIGHTING: a->show_url = !a->show_url; ec_app_statusf(a, "URL highlighting %s.", a->show_url ? "on" : "off"); break;
    case EC_VIEW_WORD_HIGHLIGHTING: a->show_word = !a->show_word; ec_app_statusf(a, "Word highlighting %s.", a->show_word ? "on" : "off"); break;
    case EC_VIEW_CURSOR_INDICATOR: a->show_cursor_indicator = !a->show_cursor_indicator; ec_app_statusf(a, "Cursor indicator %s.", a->show_cursor_indicator ? "on" : "off"); break;
    case EC_VIEW_INDENT_GUIDE: a->show_indent_guide = !a->show_indent_guide; ec_app_statusf(a, "Indent guide %s.", a->show_indent_guide ? "on" : "off"); break;
    case EC_VIEW_FOLDING_USE: ec_folding_run(a, EC_FOLD_USE); break;                 /* View > Code Folding (folding.c) */
    case EC_VIEW_FOLDING_COLLAPSE: ec_folding_run(a, EC_FOLD_COLLAPSE); break;
    case EC_VIEW_FOLDING_EXPAND: ec_folding_run(a, EC_FOLD_EXPAND); break;
    case EC_VIEW_FOLDING_TOGGLE: ec_folding_run(a, EC_FOLD_TOGGLE); break;
    case EC_VIEW_FOLDING_COLLAPSE_LEVEL: ec_folding_run(a, EC_FOLD_COLLAPSE_LEVEL); break;
    case EC_VIEW_FOLDING_EXPAND_LEVEL: ec_folding_run(a, EC_FOLD_EXPAND_LEVEL); break;
    case EC_VIEW_FOLDING_COLLAPSE_ALL: ec_folding_run(a, EC_FOLD_COLLAPSE_ALL); break;
    case EC_VIEW_FOLDING_EXPAND_ALL: ec_folding_run(a, EC_FOLD_EXPAND_ALL); break;
    case EC_VIEW_BROWSER_TOOLBAR: a->show_browser_toolbar = !a->show_browser_toolbar; break;
    case EC_VIEW_IN_BROWSER: case EC_VIEW_IN_BROWSER_2: case EC_VIEW_IN_BROWSER_3: case EC_VIEW_IN_BROWSER_4:
        ec_view_in_browser(a, cmd - EC_VIEW_IN_BROWSER);
        break;
    case EC_VIEW_WS_TABS: a->show_ws_tabs = !a->show_ws_tabs; break;
    case EC_VIEW_WS_SPACES: a->show_ws_spaces = !a->show_ws_spaces; break;
    case EC_VIEW_WS_LINE_BREAK: a->show_ws_break = !a->show_ws_break; break;
    case EC_VIEW_WS_ALL: {                            /* all of them, or none when all show */
        bool on = !(a->show_ws_tabs && a->show_ws_spaces && a->show_ws_break);
        a->show_ws_tabs = a->show_ws_spaces = a->show_ws_break = on;
        break;
    }
    case EC_VIEW_FONT_LARGER: if (a->font_size < 72) a->font_size += 1; break;
    case EC_VIEW_FONT_SMALLER: if (a->font_size > 6) a->font_size -= 1; break;
    case EC_VIEW_SET_FONT: ec_set_font_open(a, false); break;
    case EC_VIEW_FULL_SCREEN:                          /* the window covers its monitor, or is back where it was */
        if (!a->full_screen || !ec_host_can_full_screen()) { ec_status(a, "Full screen is not there on this system yet."); done = false; break; }
        a->full_screen_on = !a->full_screen_on;
        a->full_screen(a, a->full_screen_on);
        ec_status(a, a->full_screen_on ? "Full screen. View > Full Screen (Alt+Shift+0) is back." : "Full screen off.");
        break;

    /* ---- Document ---- */
    case EC_DOC_AUTO_COMPLETION:
        if (!d) return false;
        d->auto_completion = !d->auto_completion;
        ec_app_statusf(a, "Auto Completion %s.", d->auto_completion ? "on" : "off");
        break;
    case EC_DOC_AUTO_INDENT: if (v) { d->auto_indent_override = true; v->auto_indent = !v->auto_indent; ec_app_statusf(a, "Auto indent %s", v->auto_indent ? "on" : "off"); } break;
    case EC_DOC_WORD_WRAP:                           /* off, or back to the method Word Wrap Options last asked for */
        if (v) {
            d->wrap_override = true;
            ec_view_set_wrap(v, v->wrap == EC_WRAP_OFF ? v->wrap_last : EC_WRAP_OFF);
            ec_app_statusf(a, "Word wrap %s", v->wrap == EC_WRAP_OFF ? "off" : v->wrap == EC_WRAP_COLUMN ? "on, after the format column" : "on, at the window edge");
        }
        break;
    case EC_DOC_WORD_WRAP_OPTIONS: if (d) ec_wrap_options_open(a, d); break;
    case EC_DOC_TAB_INDENT: if (d) ec_tab_options_open(a, d); break;
    case EC_DOC_COLUMN_MARKER_SET: if (d) ec_markers_open(a, d); break;
    case EC_DOC_COLUMN_MARKER_SHOW:                    /* the file type's live setting, as Set Column Marker changes it */
        if (d) {
            bool show;
            const int *markers = ec_file_type_column_markers(d->file_type, &show);
            int type = d->file_type < 0 ? 0 : d->file_type;
            if (ec_file_type_set_column_markers(type, markers, !show)) ec_app_statusf(a, "Column markers %s.", show ? "hidden" : "shown");
        }
        break;
    case EC_DOC_COLUMN_MARKER_NEXT: case EC_DOC_COLUMN_MARKER_PREV:
        /* the caret goes to the marker after (before) its column on the line,
         * round the markers when there is none; one it stands on does not count */
        if (d) {
            bool show;
            const int *markers = ec_file_type_column_markers(d->file_type, &show);
            int col = ec_view_caret_col(v), best = -1;
            for (int pass = 0; pass < 2 && best < 0; pass++)   /* the nearest one past the caret, else the nearest one of all */
                for (int i = 0; i < EC_TYPE_MARKER_MAX; i++) {
                    int m = markers[i];
                    if (m <= 0 || (pass == 0 && (cmd == EC_DOC_COLUMN_MARKER_NEXT ? m - 1 <= col : m - 1 >= col))) continue;
                    if (cmd == EC_DOC_COLUMN_MARKER_NEXT ? (best < 0 || m < best) : m > best) best = m;
                }
            if (best < 0) { ec_status(a, "This file type has no column marker: Document > Column Marker > Set Column Marker."); done = false; }
            else {
                ec_view_move_to_column(v, ec_view_caret_line(v), best - 1, false);
                ec_view_ensure_visible(v);
                ec_app_statusf(a, "Column marker at column %d", best);
            }
        }
        break;
    case EC_DOC_EOL_PC: if (v) ec_app_set_eol(a, d, EC_EOL_CRLF); break;
    case EC_DOC_EOL_UNIX: if (v) ec_app_set_eol(a, d, EC_EOL_LF); break;
    case EC_DOC_EOL_MAC: if (v) ec_app_set_eol(a, d, EC_EOL_CR); break;
    case EC_DOC_FORMAT_CHANGE: if (d) ec_format_open(a, d); break;
    case EC_DOC_ENC_UTF8: if (d) ec_app_set_encoding(a, d, EC_ENC_UTF8); break;
    case EC_DOC_ENC_UTF8_BOM: if (d) ec_app_set_encoding(a, d, EC_ENC_UTF8_BOM); break;
    case EC_DOC_ENC_UTF16LE: if (d) ec_app_set_encoding(a, d, EC_ENC_UTF16LE); break;
    case EC_DOC_ENC_UTF16BE: if (d) ec_app_set_encoding(a, d, EC_ENC_UTF16BE); break;
    case EC_DOC_ENC_SYSTEM: if (d) ec_app_set_encoding(a, d, EC_ENC_SYSTEM); break;
    case EC_DOC_ENCODING_CONVERT: if (d) ec_encoding_open(a, d, false); break;
    case EC_DOC_FORMAT_MULTIPLE: case EC_DOC_TYPE_MULTIPLE: case EC_EDIT_TABS_TO_SPACES_IN_FILES:
        if (a->count) ec_multi_open(a, cmd); else done = false;
        break;
    case EC_DOC_ENCODING_CONVERT_MULTIPLE: if (d) ec_encoding_multi_open(a); else done = false; break;
    case EC_DOC_RELOAD_AS: if (d && d->doc.path) ec_encoding_open(a, d, true); else done = false; break;
    case EC_DOC_READ_ONLY:
        if (d) { d->doc.read_only = !d->doc.read_only; ec_app_statusf(a, "Read only %s", d->doc.read_only ? "on" : "off"); }
        break;
    case EC_DOC_MONITOR_CLIPBOARD: ec_clipboard_monitor_toggle(ec_ui, a); break;
    case EC_DOC_LOG_FILE_WATCH: if (d && d->doc.path) ec_log_watch_toggle(a, d); else done = false; break;
    case EC_DOC_RELOAD:
        if (d && d->doc.path) {
            if (d->doc.modified) { ec_status(a, "The document has changes. Save them, or use Undo after reloading."); done = false; }
            else done = ec_reload_file(a, a->active, (ec_enc)-1);
        } else done = false;
        break;
    case EC_TOOLS_SUM: {
        char sum[144];
        size_t count = 0;
        ec_sum_result result = v && !d->hex ? ec_view_sum(v, sum, sizeof sum, &count) : EC_SUM_EMPTY;
        done = result == EC_SUM_OK;
        if (done) ec_app_statusf(a, "Sum: %s (%zu number%s)", sum, count, count == 1 ? "" : "s");
        else ec_status(a, result == EC_SUM_RANGE ? "Number or sum outside the supported range." : "Select numbers to sum.");
        break;
    }
    case EC_TOOLS_SORT: ec_sort_open(a); break;
    case EC_DOC_TYPE_REFRESH:                       /* the syntax files are read again; every document is coloured afresh */
        ec_file_types_reload();
        for (int i = 0; i < a->count; i++) ec_lex_cache_free(&a->docs[i].lex);
        ec_app_statusf(a, "The syntax files are read again. Configured ACP files were refreshed.");
        break;

    /* ---- Window ---- */
    case EC_WINDOW_ALWAYS_ON_TOP: case EC_WINDOW_TRAY_ICON: case EC_WINDOW_SCROLL_SYNC:
    case EC_WINDOW_NEXT_ROW: case EC_WINDOW_PREV_ROW: case EC_FILE_PROPERTIES: case EC_FILE_LOCK_FILES:
    case EC_EDIT_UNDO_REDO_LAST_SAVE:
        done = ec_window_command(a, cmd); break;     /* what the window and its files are to the system (window.c) */
    case EC_WINDOW_SPLIT: ec_split_command(a); break;
    case EC_WINDOW_NEXT_PANE: case EC_WINDOW_PREV_PANE: done = ec_split_next(a); break;
    case EC_WINDOW_NEXT: if (a->count > 1) ec_app_activate(a, (a->active + 1) % a->count); break;
    case EC_WINDOW_LIST: ec_winlist_open(a); break;
    case EC_WINDOW_PREV: if (a->count > 1) ec_app_activate(a, (a->active + a->count - 1) % a->count); break;
    case EC_WINDOW_LAST_VISITED:
        if (a->last_active >= 0 && a->last_active != a->active) ec_app_activate(a, a->last_active);
        break;
    case EC_WINDOW_1: case EC_WINDOW_2: case EC_WINDOW_3: case EC_WINDOW_4: case EC_WINDOW_5:
    case EC_WINDOW_6: case EC_WINDOW_7: case EC_WINDOW_8: case EC_WINDOW_9:
        ec_app_activate(a, cmd - EC_WINDOW_1);
        break;

    /* ---- Help ---- */
    case EC_HELP_CONTEXT: case EC_HELP_TOPICS: case EC_HELP_KEYBOARD_MAP: case EC_HELP_FEEDBACK:
        ec_help_open(a, cmd);
        break;
    case EC_HELP_ABOUT: a->about_open = true; break;

    default:
        done = false;
        break;
    }
    return done;
}

/* --------------------------------------------------------- input queue ---- */
/* What the input hook took since the last frame, in order. */
enum { EV_COMMAND, EV_KEY, EV_TEXT, EV_OUTPUT_KEY, EV_SIDE_KEY, EV_TEMPLATE, EV_PANE_KEY, EV_PREVIEW_KEY };
#define EC_QUEUE_MAX 1024
typedef struct { uint8_t kind, key; int16_t mods; int16_t cmd; char *text; } ec_event;
static ec_event ec_queue[EC_QUEUE_MAX];
static int ec_queue_count;
static bool ec_consumed[CUI_KEY_COUNT];       /* keys whose press the hook took: their release is taken too */

static bool ec_queue_add(uint8_t kind, uint8_t key, int mods, int cmd, const char *text) {
    ec_event *e;
    char *copy = NULL;
    if (ec_queue_count >= EC_QUEUE_MAX) return false;
    if (text) { copy = ec_strdup(text); if (!copy) return false; }
    e = &ec_queue[ec_queue_count++];
    e->kind = kind;
    e->key = key;
    e->mods = (int16_t)mods;
    e->cmd = (int16_t)cmd;
    e->text = copy;
    return true;
}

void ec_app_post_command(int cmd) { ec_queue_add(EV_COMMAND, 0, 0, cmd, NULL); }
void ec_app_post_template(int index) { ec_queue_add(EV_TEMPLATE, 0, 0, index, NULL); }

/* The input hook: it decides who gets each key and queues what it takes. It
 * builds nothing and runs nothing.
 *
 * The state it reads is that of the last frame built. So the rule for the
 * editor is not "the editor has the keyboard" -- that flag takes a frame or
 * two to come back after a dialog closed, and a key pressed meanwhile would
 * be lost -- but "nothing else has it": no menu, no dialog, no text field.
 * The editor is where typing goes by default. */
static bool ec_editor_takes_keys(const ec_app *a) {
    return !a->menu_open && !a->dialog_open && !a->field_focused;
}

static bool ec_route(cui_ctx *ui, const cui_input_event *ev, ec_app *a);
static bool ec_input(cui_ctx *ui, const cui_input_event *ev, void *user) {
    ec_app *a = (ec_app *)user;
    if (ec_help_input(ui, ev, a)) return true;
    bool took = ec_route(ui, ev, a);
    ec_record_take(a, ev, took);                    /* recorded while Record Keystrokes is on; the user's own input stops a playback */
    return took;
}

static bool ec_route(cui_ctx *ui, const cui_input_event *ev, ec_app *a) {
    if (ev->kind == CUI_INPUT_FOCUS) { ec_filechanges_focus(a, ev->focused); return false; }
    int key = ev->key, mods, cmd;
    bool side_input = ec_side_has_input(ui, a);
    bool output_input = a->output.show && ec_row_list_has_input(ui, &a->output.list);
    if (ev->kind == CUI_INPUT_TEXT) {
        ec_document *d = ec_current(a);
        if (!d || d->doc.read_only || side_input || output_input || !ec_editor_takes_keys(a) || d->hex || a->split_placing.on || a->print.preview) return false;   /* a menu, a dialog or a text field has the keyboard; or the Hex Viewer shows the document; or the pages of it do */
        /* The text event has no modifier field of its own. Sample now, not
         * when the queue runs after Shift or the Windows key was released. */
        return ec_queue_add(EV_TEXT, 0, cui_key_mods(ui), 0, ev->text);
    }
    if (ev->kind != CUI_INPUT_KEY || key <= 0 || key >= CUI_KEY_COUNT) return false;
    if (!ev->down) { if (ec_consumed[key]) { ec_consumed[key] = false; return true; } return false; }
    mods = ev->mods & (CUI_MOD_CTRL | CUI_MOD_SHIFT | CUI_MOD_ALT | CUI_MOD_SUPER);
    cmd = ec_shortcut_lookup(&a->prefs, mods, key);
    bool hex = ec_hex_on(a);                           /* the Hex Viewer shows the document: its keys are its own */
    /* while the Find panel is up, F3 and its friends answer even when one of
     * its fields has the keyboard; the menu and the dialogs keep their keys */
    {
        bool find_cmd = a->find.open && !a->menu_open && !a->dialog_open &&
                        (cmd == EC_SEARCH_FIND || cmd == EC_SEARCH_REPLACE ||
                         cmd == EC_SEARCH_FIND_NEXT || cmd == EC_SEARCH_FIND_PREVIOUS);
        bool show_command = !a->menu_open && !a->dialog_open &&
            (cmd == EC_SEARCH_FIND_IN_FILES || cmd == EC_VIEW_GO_OUTPUT_WINDOW || cmd == EC_VIEW_OUTPUT_WINDOW ||
             cmd == EC_VIEW_DIRECTORY_WINDOW || cmd == EC_VIEW_CLIPTEXT_WINDOW || cmd == EC_VIEW_GO_CLIPTEXT_LIST || cmd == EC_VIEW_GO_SIDE_PANEL ||
             cmd == EC_HELP_CONTEXT || cmd == EC_HELP_TOPICS || cmd == EC_VIEW_FUNCTION_LIST || cmd == EC_SEARCH_GO_FUNCTION_LIST ||
             cmd == EC_SEARCH_NEXT_FUNCTION || cmd == EC_SEARCH_PREV_FUNCTION);
        bool stop_recording = a->record.on && cmd == EC_TOOLS_RECORD;   /* the key that ends a recording is the application's, whoever has the keyboard */
        if (!ec_editor_takes_keys(a) && !find_cmd && !show_command && !stop_recording) return false;
    }
    if (cmd != EC_CMD_NONE) {
        if (ec_hex_blocks(a, cmd)) return false;           /* shown as bytes: Ctrl+C and Ctrl+A are the view's, the other Edit commands wait for the text */
        if (ec_queue_add(EV_COMMAND, (uint8_t)key, mods, cmd, NULL)) { ec_consumed[key] = true; return true; }
        return false;
    }
    if (a->split_placing.on) {                        /* the bar between two panes is being placed: four keys are its own, and nothing else reaches the text */
        if ((key == CUI_KEY_UP || key == CUI_KEY_DOWN || key == CUI_KEY_ENTER || key == CUI_KEY_ESCAPE) && ec_queue_add(EV_PANE_KEY, (uint8_t)key, mods, 0, NULL)) {
            ec_consumed[key] = true;
            return true;
        }
        return false;
    }
    if (a->print.preview) {                           /* the pages of the document are shown: their keys are the preview's, and nothing reaches the text */
        if (!a->find.open && !a->find_files.show && ec_print_preview_key_wants(key) && ec_queue_add(EV_PREVIEW_KEY, (uint8_t)key, mods, 0, NULL)) {
            ec_consumed[key] = true;
            return true;
        }
        return false;
    }
    if (hex) {                                         /* the view has the keyboard: only the Escape that shuts the Find panel is the app's */
        if (key == CUI_KEY_ESCAPE && (a->find.open || a->find_files.show) && ec_queue_add(EV_KEY, (uint8_t)key, mods, 0, NULL)) {
            ec_consumed[key] = true;
            return true;
        }
        return false;
    }
    /* Escape shuts the Find panel, when nothing else has the keyboard (with
     * a field focused, the first Escape only leaves the field) */
    if (output_input && (key == CUI_KEY_ESCAPE || key == CUI_KEY_UP || key == CUI_KEY_DOWN || key == CUI_KEY_ENTER)) {
        if (!ec_queue_add(EV_OUTPUT_KEY, (uint8_t)key, mods, 0, NULL)) return false;
        ec_consumed[key] = true;
        return true;
    }
    if (side_input && (key == CUI_KEY_ESCAPE || key == CUI_KEY_UP || key == CUI_KEY_DOWN ||
                       key == CUI_KEY_ENTER || key == CUI_KEY_BACKSPACE)) {
        if (!ec_queue_add(EV_SIDE_KEY, (uint8_t)key, mods, 0, NULL)) return false;
        ec_consumed[key] = true;
        return true;
    }
    if (output_input || side_input) return false;
    if (key == CUI_KEY_ESCAPE && (a->find.open || a->find_files.show || ec_current(a)) && ec_queue_add(EV_KEY, (uint8_t)key, mods, 0, NULL)) {
        ec_consumed[key] = true;
        return true;
    }
    if (ec_current(a) && ec_editor_handles(mods, key) && ec_queue_add(EV_KEY, (uint8_t)key, mods, 0, NULL)) {
        ec_consumed[key] = true;
        return true;
    }
    return false;
}

static void ec_run_queue(ec_app *a) {
    int count = ec_queue_count;
    ec_queue_count = 0;
    for (int i = 0; i < count; i++) {
        ec_event *e = &ec_queue[i];
        ec_document *d = ec_current(a);
        if (e->kind == EV_COMMAND) {
            ec_app_run(a, e->cmd);
            if (e->cmd == EC_FILE_SVN_COMPARE_FILES) a->compare.requested[0] = a->compare.requested[1] = 0;
        }
        else if (a->workspace_session.reload || a->ask == EC_ASK_EXIT || ec_filechanges_dialog_open(a)) { /* the save question owns input */ }
        else if (e->kind == EV_TEMPLATE) ec_template_create(a, e->cmd);
        else if (e->kind == EV_SIDE_KEY) ec_side_key(a, e->key);
        else if (e->kind == EV_PANE_KEY) ec_split_key(a, e->key, e->mods);
        else if (e->kind == EV_PREVIEW_KEY) ec_print_preview_key(a, e->key);
        else if (e->kind == EV_OUTPUT_KEY) {
            ec_row_list *list = &a->output.list;
            if (e->key == CUI_KEY_ESCAPE) { list->owner = 0; a->editor_focus_request = true; }
            else if (e->key == CUI_KEY_ENTER) a->output_jump = list->selected;
            else {
                int next = list->selected + (e->key == CUI_KEY_UP ? -1 : 1);
                if (next >= 0 && next < a->output.count) {
                    list->selected = next;
                    list->focus = list->scroll = true;
                }
            }
        }
        else if (e->kind == EV_KEY) {
            if (a->suggest.open && ec_suggest_key(a, e->key)) { /* the list of suggestions takes Up, Down, Enter, Tab and Esc while it is open */ }
            else if (e->key == CUI_KEY_ESCAPE && d && ec_view_column_mode(&d->view) != EC_COLUMN_NONE)
                ec_view_column_clear(&d->view);
            else if (e->key == CUI_KEY_ESCAPE && d && ec_view_word_count(&d->view))
                ec_view_select(&d->view, d->view.caret, d->view.caret);
            else if (e->key == CUI_KEY_ESCAPE && d && ec_view_clip_cancel(&d->view)) { /* leave Cliptext navigation */ }
            else if (e->key == CUI_KEY_ESCAPE && a->find_files.show) a->find_files.show = false;
            else if (e->key == CUI_KEY_ESCAPE && a->find.open) a->find.open = false;   /* the Find panel's own Escape */
            else if (d && !a->prefs.smart_home && e->key == CUI_KEY_HOME && !(e->mods & ~CUI_MOD_SHIFT)) {
                ec_view *v = &d->view;
                ec_view_move_to_row(v, ec_view_caret_line(v), ec_view_caret_row(v), 0, (e->mods & CUI_MOD_SHIFT) != 0);
            }
            else if (d && !(e->key == CUI_KEY_INSERT && a->lock_insert)) ec_editor_key(&d->view, e->mods, e->key);   /* Lock Insert Mode: the Insert key does nothing */
        }
        else if (d && e->kind == EV_TEXT && e->text) {
            bool space = e->text[0] == ' ' && !e->text[1];
            bool suppress = (e->mods & (CUI_MOD_SHIFT | CUI_MOD_SUPER | CUI_MOD_CTRL | CUI_MOD_ALT)) != 0;
            if (!space || !d->auto_completion || !ec_acp_expand_space(a, d, suppress))
                ec_view_type(&d->view, e->text, strlen(e->text));
        }
        ec_nav_track(a, e->kind == EV_KEY && !(e->mods & CUI_MOD_CTRL) &&
                        e->key != CUI_KEY_PAGE_UP && e->key != CUI_KEY_PAGE_DOWN);
        free(e->text);
        e->text = NULL;
    }
}

/* -------------------------------------------------------------- dialogs ---- */
/* The answer to the question of a document's changes: 1 saves them, 2 throws
 * them away, 3 closes nothing. The dialog gives it; so may anything else. */
void ec_app_answer(ec_app *a, int answer) {
    if (a->ask == EC_ASK_RELOAD_WORKSPACE) {
        if (answer) ec_workspace_session_answer(a, answer);
        return;
    }
    if (a->ask == EC_ASK_NONE || !ec_doc_at(a, a->ask_doc)) { a->ask = EC_ASK_NONE; return; }
    if (a->ask == EC_ASK_EXIT) {
        int index = a->ask_doc;
        if (answer == 3 || (answer == 1 && !ec_app_save(a, index))) {
            a->ask = EC_ASK_NONE;
            a->ask_doc = -1;
            a->skip_session = false;
            a->active = a->exit_active;
        } else if (answer) ec_exit_continue(a, index + 1);
        return;
    }
    if (answer == 3 || (answer == 1 && !ec_app_save(a, a->ask_doc))) {
        a->ask = EC_ASK_NONE;
        a->skip_session = false;                    /* an exit that does not take place leaves the session to be written, as always */
        return;
    }
    if (answer == 2) a->discard = a->ask_doc;
    ec_close_scope(a, a->ask);
}

static void ec_ask_dialog(cui_ctx *ui, ec_app *a) {
    int answer = 0;                                 /* 1 save, 2 do not save, 3 cancel */
    bool open = true;
    char text[300];
    if (a->ask == EC_ASK_NONE || !ec_doc_at(a, a->ask_doc)) { a->ask = EC_ASK_NONE; return; }
    a->dialog_open = true;
    snprintf(text, sizeof text, "Save the changes to %s before %s?",
             a->docs[a->ask_doc].doc.name ? a->docs[a->ask_doc].doc.name : "the document",
             a->ask == EC_ASK_RELOAD_WORKSPACE ? "reloading the workspace" : "closing it");
    cui_dialog(ui, "EditCraft", &open, .description = text, .persistent = true, .no_close_button = true) {
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Save", .variant = CUI_BUTTON_PRIMARY)) answer = 1;
            if (cui_button(ui, "Don't save")) answer = 2;
            if (cui_button(ui, "Cancel")) answer = 3;
        }
    }
    if (answer) {
        if (a->ask == EC_ASK_RELOAD_WORKSPACE) cui_request_wakeup(ui, 0);
        ec_app_answer(a, answer);
        if (answer == 1) cui_request_wakeup(ui, 0);   /* a remote save can start after this frame's poll */
    }
}

static void ec_paste_filter_close(ec_paste_filter *f) {
    free(f->clipboard);
    f->clipboard = NULL;
    f->open = f->pending = false;
}

static void ec_paste_filter_pending(ec_app *a) {
    ec_paste_filter *f = &a->paste_filter;
    ec_document *d = ec_current(a);
    ec_matcher m;
    f->pending = false;
    if (!d || d->serial != f->serial || d->doc.edit_seq != f->seq || d->doc.read_only ||
        d->view.anchor != f->anchor || d->view.caret != f->caret || a->ask != EC_ASK_NONE) {
        ec_status(a, "Paste canceled: the destination changed.");
        ec_paste_filter_close(f);
        return;
    }
    if (!ec_matcher_init(&m, f->pattern, strlen(f->pattern), f->case_sensitive, false, true) || !m.regex) {
        snprintf(f->error, sizeof f->error, "%s", m.error[0] ? m.error : "Regular expressions unavailable.");
        return;
    }
    size_t len = 0;
    char *text = ec_search_filter(&m, f->clipboard, strlen(f->clipboard), f->replacement, &len);
    if (!text || !len || !ec_utf8_valid(text, len)) {
        snprintf(f->error, sizeof f->error, "%s", !text ? "Could not filter the clipboard." :
                 !len ? "The filter left no text to paste." : "The result is not valid UTF-8.");
    } else {
        bool ok = ec_view_paste_text(&d->view, text, len);
        ec_status(a, ok ? "Pasted filtered text." : "Could not paste the filtered text.");
        ec_paste_filter_close(f);
    }
    free(text);
}

static void ec_paste_filter_dialog(cui_ctx *ui, ec_app *a) {
    ec_paste_filter *f = &a->paste_filter;
    bool submit = false;
    a->dialog_open = true;
    cui_dialog(ui, "Paste with Filter", &f->open, .width = 460,
               .description = "Replace matches on each line before pasting. The clipboard stays unchanged.") {
        cui_push_id_int(ui, (int)f->generation);
        int flags = cui_input(ui, "filter pattern", f->pattern, sizeof f->pattern, .label = "Regular expression",
                              .error = f->error[0] ? f->error : NULL, .autofocus = true, .select_all = true, .width = CUI_FILL);
        flags |= cui_input(ui, "filter replacement", f->replacement, sizeof f->replacement, .label = "Replace with",
                           .placeholder = "Use $1 to $9 for captured text", .width = CUI_FILL);
        if (cui_checkbox(ui, "Case sensitive", &f->case_sensitive) || (flags & CUI_CHANGED)) f->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) f->open = false;
            if (cui_button(ui, "Paste", .variant = CUI_BUTTON_PRIMARY, .disabled = !f->pattern[0])) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!f->open) ec_paste_filter_close(f);
    else if (submit && f->pattern[0]) {
        f->pending = true;
        cui_request_wakeup(ui, 0);
    }
}

static void ec_fill_dialog(cui_ctx *ui, ec_app *a) {
    bool submit = false;
    if (!a->fill_open) return;
    a->dialog_open = true;
    cui_dialog(ui, "Fill Selection", &a->fill_open, .width = 440) {
        cui_push_id_int(ui, (int)a->fill_generation);
        submit = (cui_input(ui, "fill selection text", a->fill_text, sizeof a->fill_text,
                            .label = "Enter character or string", .autofocus = true, .width = CUI_FILL) & CUI_SUBMITTED) != 0;
        cui_pop_id(ui);
        cui_row(ui, .gap = 16) {
            cui_radio(ui, "Insert", &a->fill_mode, EC_FILL_INSERT);
            cui_radio(ui, "Replace", &a->fill_mode, EC_FILL_REPLACE, .disabled = !a->fill_column);
            cui_radio(ui, "Repeat", &a->fill_mode, EC_FILL_REPEAT, .disabled = !a->fill_column);
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) a->fill_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY, .disabled = !a->fill_text[0])) submit = true;
        }
    }
    if (a->fill_open && submit && a->fill_text[0]) {
        a->fill_open = false;
        a->fill_pending = true;
    }
}

static void ec_about_dialog(cui_ctx *ui, ec_app *a) {
    a->dialog_open = true;
    if (!a->wordmark) {
        char *dir = ec_host_exe_dir();
        char *path = dir ? ec_path_join(dir, "assets/wordmark.png") : NULL;
        if (path) a->wordmark = cui_image_load(ui, path, NULL, NULL);
        free(path);
        free(dir);
    }
    cui_dialog(ui, "About EditCraft", &a->about_open, .width = 400) {
        if (a->wordmark) {
            cui_row(ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_CENTER) {
                cui_image(ui, a->wordmark, .width = CUI_PX(320), .height = CUI_PX(86), .radius = 6);
            }
        }
        cui_text(ui, "EditCraft " EC_VERSION_STRING "  |  A text editor built with CUI.");
        cui_dialog_footer(ui) { if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) a->about_open = false; }
    }
}

static void ec_no_document(cui_ctx *ui, ec_app *a) {
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL) {
        cui_spacer(ui);
        if (cui_empty_state(ui, "No document is open", .icon = CUI_ICON_FILE_TEXT,
                            .description = "Drop files here or use File > Open (Ctrl+O).", .action = "New document"))
            ec_app_new(a);
        cui_spacer(ui);
    }
}

/* --------------------------------------------------------------- frame ---- */
void ec_app_frame(cui_ctx *ui, ec_app *a) {
    static char title[EC_PATH_MAX + 192];
    char wanted[EC_PATH_MAX + 192];
    ec_document *d;
    ec_ui = ui;
    if (!a->hook_set) { cui_set_input_hook(ui, ec_input, a); a->hook_set = true; }

    /* 1. what the input hook queued */
    ec_relink(a);
    ec_run_queue(a);
    ec_window_pending(a);
    ec_html_toolbar_pending(a);
    ec_tidy_pending(ui, a);
    ec_workspace_session_pending(a);
    ec_directories_pending(a);
    ec_help_pending(a);
    ec_search_web_pending(a);
    ec_uploads_pending(ui, a);
    ec_git_pending(ui, a);
    ec_vcs_pending(ui, a);
    ec_compare_pending(a);
    ec_spell_pending(a);
    ec_tags_pending(a);
    ec_user_tools_pending(ui, a);
    ec_workspace_pending(a);
    ec_side_pending(a);
    ec_cliptext_pending(a);
    bool dark = a->prefs.colors.dark, follow = a->prefs.colors.follow_system;
    ec_preferences_pending(a);
    if (dark != a->prefs.colors.dark || follow != a->prefs.colors.follow_system)
        ec_colors_apply_theme(ui, NULL, &a->prefs.colors);
    ec_doc_options_pending(a);
    ec_multi_pending(a);
    ec_projects_pending(a);
    ec_print_pending(a, ui);                       /* the next pages of a job go to the printer; Printer Setup that was asked for */
    ec_fonts_pending(a, ui);
    ec_winlist_pending(a);
    ec_open_dropped_files(ui, a);
    ec_filechanges_pending(ui, a, a->ask == EC_ASK_NONE && !a->menu_open && !a->dialog_open && !ec_dialog_opened(a));
    if (!a->workspace_session.reload && a->ask != EC_ASK_EXIT && !ec_filechanges_dialog_open(a)) ec_app_watch(ui, a);
    if (a->paste_filter.pending) ec_paste_filter_pending(a);
    if (a->fill_pending) {
        a->fill_pending = false;
        d = ec_current(a);
        bool ok = d && (a->fill_column ? ec_view_fill_column(&d->view, a->fill_text, (ec_fill_mode)a->fill_mode)
                                       : ec_view_fill_selection(&d->view, a->fill_text));
        if (!ok) ec_status(a, "Could not fill the selection.");
    }

    ec_functions_pending(a);
    ec_suggest_frame(a);                      /* the list of suggestions follows what was typed */
    /* last: what a playback feeds in goes through the hook and the queue, like the user's input, after everything the
     * frame's other work decided is in place for it */
    if (a->record.playing || a->record.export_asked) {
        ec_record_pending(a, ui);
        ec_run_queue(a);
    }

    /* 2. the editor keeps the keyboard unless a menu, a dialog or a field has
     * it. dialog_open is from the frame before: a dialog that step 1 opened
     * is asked by its own flag, or the editor would be given the keyboard
     * back on the very frame the dialog's field takes it. */
    d = ec_current(a);
    if (d && !d->hex && !a->print.preview && a->editor_id && !ec_dialog_opened(a) && !a->dialog_open && !a->menu_open &&
        (a->editor_focus_request || (!a->editor_focused && !a->field_focused &&
         !(a->output.show && ec_row_list_has_input(ui, &a->output.list)) &&
         !ec_side_has_input(ui, a))))
        cui_request_component_focus(ui, a->editor_id);
    a->editor_focus_request = false;

    /* 3. the interface. The frame is one stack: the ordinary column, and the
     * Find panel lying over its top right corner when it is open. */
    a->menu_open = false;
    a->dialog_open = false;
    a->inspect.has_ime_anchor = false;
    cui_box(ui, .dir = CUI_STACK, .align = CUI_ALIGN_END, .justify = CUI_JUSTIFY_START, .width = CUI_FILL, .height = CUI_FILL, .bg = CUI_COLOR_BACKGROUND) {
        cui_box(ui, .width = CUI_FILL, .height = CUI_FILL) {
            ec_menu_bar(ui, a);
            d = ec_current(a);
            if (!d) a->print.preview = false;      /* the pages went with the last document */
            if (!ec_print_preview_toolbar(ui, a)) {   /* the Print Preview has a toolbar of its own, in place of the others */
                if (a->show_toolbar) ec_toolbar(ui, a);
                if (a->show_user_toolbar) ec_user_toolbar(ui, a);
                if (a->show_browser_toolbar) ec_browser_toolbar(ui, a);
                ec_html_toolbar_draw(ui, a);
            }
            if (a->show_tabs && a->prefs.layout.document_tabs == EC_LAYOUT_TABS_TOP) ec_doc_tabs(ui, a);
            d = ec_current(a);
            cui_row(ui, .width = CUI_FILL, .height = CUI_FILL) {
                if (!a->side_floating && a->prefs.layout.side_panel == EC_LAYOUT_SIDE_LEFT) ec_side_panel(ui, a);
                if (d && ec_print_preview_on(a)) ec_print_preview(ui, a);
                else if (d && !d->hex) ec_editor(ui, a);
                else if (d) ec_hex_view(ui, a);
                else ec_no_document(ui, a);
                ec_window_scroll(a);
                if (!a->side_floating && a->prefs.layout.side_panel == EC_LAYOUT_SIDE_RIGHT) ec_side_panel(ui, a);
            }
            if (a->show_tabs && a->prefs.layout.document_tabs == EC_LAYOUT_TABS_BOTTOM) ec_doc_tabs(ui, a);
            ec_output_panel(ui, a);
            if (a->show_status_bar) ec_status_bar(ui, a);
        }
        ec_side_float(ui, a);
        ec_find_panel(ui, a);
        ec_find_files_panel(ui, a);
        ec_suggest_panel(ui, a);
    }
    ec_ask_dialog(ui, a);
    if (a->about_open) ec_about_dialog(ui, a);
    if (a->help.open) ec_help_dialog(ui, a);
    if (a->web_search.open) ec_search_web_dialog(ui, a);
    ec_uploads_dialogs(ui, a);
    if (a->directories.open) ec_directories_dialog(ui, a);
    if (a->git_cli.open) ec_git_dialog(ui, a);
    if (a->vcs.open) ec_vcs_dialog(ui, a);
    if (a->compare.open) ec_compare_dialog(ui, a);
    if (a->spell.open) ec_spell_dialog(ui, a);
    if (a->tags.open || a->tags.choosing) ec_tags_dialog(ui, a);
    ec_user_tools_dialogs(ui, a);
    ec_filechanges_dialog(ui, a);
    ec_cliptext_dialogs(ui, a);
    ec_find_marker_list(ui, a);
    ec_preferences_panel(ui, a);
    if (a->paste_filter.open) ec_paste_filter_dialog(ui, a);
    ec_fill_dialog(ui, a);
    ec_functions_dialog(ui, a);
    ec_doc_options_dialogs(ui, a);
    if (a->multi.open) ec_multi_dialog(ui, a);
    if (a->projects.open || a->projects.edit.open) ec_projects_dialog(ui, a);
    if (a->fonts.open) ec_font_dialog(ui, a);
    if (a->print.dialog) ec_print_dialog(ui, a);
    if (a->winlist.open) ec_winlist_dialog(ui, a);
    if (a->datetime.open) ec_datetime_dialog(ui, a);
    if (ec_record_dialog_open(a)) ec_record_dialog(ui, a);
    if (a->print.run.on && !a->print.dialog) ec_print_progress(ui, a);   /* on top of everything: the job can be stopped from it */

    d = ec_current(a);
    a->editor_focused = d && !d->hex && !a->print.preview && a->editor_id && cui_component_has_input(ui, a->editor_id);
    bool clip_selector_focused = a->side.show && a->side.page == EC_SIDE_CLIPTEXT &&
                                 a->cliptext.library_selector && a->cliptext.library_selector == cui_focused_id(ui);
    a->field_focused = (cui_wants_keyboard(ui) || clip_selector_focused) && !a->editor_focused;

    /* Dialog jumps, output rows and mouse navigation take effect after the queue. */
    if (!cui_mouse_down(ui, CUI_MOUSE_LEFT)) ec_nav_track(a, false);
    if (a->inspect.path) ec_inspect_stage(ui, a);

    if (a->set_title) {
        const ec_project *project = ec_projects_active(a);
        const char *label = project && project->show_title ? project->name : "";
        if (d) {
            char address[600];
            const char *name;
            if (d->remote && a->prefs.layout.title_full_path) { ec_remote_url(d, address, sizeof address); name = address; }   /* a file of the server: where it is there */
            else name = a->prefs.layout.title_full_path && d->doc.path ? d->doc.path : d->doc.name;
            snprintf(wanted, sizeof wanted, "%s%s - %s%sEditCraft", name ? name : "Untitled", d->doc.modified ? " *" : "",
                     label, *label ? " - " : "");
        }
        else snprintf(wanted, sizeof wanted, "%s%sEditCraft", label, *label ? " - " : "");
        if (strcmp(wanted, title) != 0) { snprintf(title, sizeof title, "%s", wanted); a->set_title(a, title); }
    }
}

/* --------------------------------------------------------- lifetime ---- */
void ec_app_init(ec_app *a, const char *config_dir) {
    memset(a, 0, sizeof *a);
    a->active = a->last_active = a->ask_doc = a->ask_target = a->keep = a->discard = -1;
    a->show_toolbar = a->show_status_bar = a->show_tabs = a->show_line_numbers = a->zoom_ctrl_wheel = true;
    a->show_syntax = a->show_brace = true;
    a->navigation.enabled = true;
    /* as EditPlus has them at first: the selection can be dragged, URLs are
     * coloured and the indent guide shows; the rest waits to be asked for */
    a->allow_drag_drop = a->show_url = a->show_indent_guide = true;
    a->folding = true;                               /* View > Code Folding > Use Code Folding: on at first, as EditPlus is believed to have it */
    a->font_size = 13;
    a->editor_font = CUI_FONT_MONO;
    a->font_fallback = -1;
    a->prefs.reload_files = a->prefs.reload_buffers = a->prefs.create_document = true;
    a->prefs.line_spacing = 100;
    a->prefs.smart_home = a->prefs.restore_place = true;
    a->prefs.recent_limit = EC_RECENT_MAX;
    a->vcs.cli = true;
    a->prefs.spell = (ec_spell_options){ .ignore_urls = true, .ignore_caps = true, .ignore_mixed = true,
                                         .skip_html = true, .latin_only = true };
#ifdef _WIN32
    a->prefs.spell.system = true;
#endif
    ec_print_prefs_defaults(&a->prefs.print);
    a->printer_font_size = 13;                        /* the printer's own font, for printing while the screen font is not mirrored */
    a->print.printer = a->print.is_default = -1;
    a->printing = ec_host_print_interface();          /* the self-test puts a stand-in here */
    a->prefs.layout = ec_layout_defaults();
#ifdef _WIN32
    a->prefs.eol = EC_EOL_CRLF;
#else
    a->prefs.eol = EC_EOL_LF;
#endif
    a->prefs.encoding = EC_ENC_UTF8;
    a->format_col = 80;
    a->date_default[0] = a->date_default[1] = a->date_default[2] = a->date_default[3] = true;   /* Insert: the system's own date and time formats, until Customize Date/Time says otherwise */
    a->find.wrap = true;                            /* EditPlus asks; going round the document is the friendlier default */
    ec_directories_init(&a->directories, config_dir);
    const char *active_config = ec_directories_config(&a->directories);
    if (active_config) a->config_dir = ec_strdup(active_config);
    ec_user_tools_init(a);
    ec_tags_init(a);
    ec_projects_init(a);
    ec_find_init();                                 /* the regular expression engine of the interface library */
    ec_commands_init();
    ec_acp_init(a);
    ec_workspace_init(a);
    ec_side_init(&a->side);
    ec_functions_init(&a->functions);
    ec_templates_defaults(&a->prefs.templates);
}

void ec_app_free(ec_app *a) {
    ec_paste_filter_close(&a->paste_filter);
    ec_tidy_free(a);
    ec_git_free(a);
    ec_vcs_free(a);
    ec_compare_free(a);
    ec_spell_free(a);
    ec_window_free(a);                              /* the files are not held any more (Lock Files) */
    for (int i = 0; i < a->count; i++) {
        ec_view_clip_cancel(&a->docs[i].view);
        ec_view_rows_free(&a->docs[i].view);
        ec_split_end(&a->docs[i]);
        ec_doc_free(&a->docs[i].doc);
        ec_lex_cache_free(&a->docs[i].lex);
        ec_remote_release(a, &a->docs[i]);
    }
    free(a->docs);
    for (int i = 0; i < a->recent_count; i++) free(a->recent[i]);
    ec_workspace_session_free(a);
    ec_user_tools_free(a);
    ec_projects_free(&a->projects);
    ec_tags_free(&a->tags);
    ec_uploads_free(a);
    ec_browser_free(a);
    ec_suggest_free(a);
    ec_acp_free(a);
    ec_hex_free(a);
    ec_print_app_free(a);
    ec_record_free(a);
    free(a->config_dir);
    ec_output_clear(&a->output);
    ec_side_free(&a->side);
    ec_cliptext_free(&a->cliptext);
    ec_functions_free(&a->functions);
    ec_fonts_free(&a->fonts);
    ec_winlist_free(&a->winlist);
    ec_watch_free(a);
    ec_inspect_free(&a->inspect);
    memset(a, 0, sizeof *a);
}
