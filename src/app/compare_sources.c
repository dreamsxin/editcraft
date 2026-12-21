/* Disk inputs are private read-only snapshots. The editor's normal Open path
 * (including file watches and automatic tools) runs only for Open as Tab. */
#include "app/app.h"
#include "app/compare_sources.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

ec_document *ec_compare_tab(ec_app *a, uint64_t serial) {
    if (serial) for (int i = 0; i < a->count; i++) {
        if (a->docs[i].serial == serial && !a->docs[i].hex) return &a->docs[i];
    }
    return NULL;
}

ec_document *ec_compare_side(ec_app *a, int side) {
    ec_compare *c = &a->compare;
    return c->sources.disk[side] ? c->sources.disk[side] : ec_compare_tab(a, c->serial[side]);
}

static void free_disk(ec_document *d) {
    if (!d) return;
    ec_doc_free(&d->doc);
    free(d);
}

void ec_compare_sources_free(ec_compare *c) {
    for (int i = 0; i < 2; i++) free_disk(c->sources.disk[i]);
    c->sources = (ec_compare_sources){0};
}

static void source_draft(ec_compare *c) {
    ec_compare_sources *s = &c->sources;
    for (int i = 0; i < 2; i++) {
        s->draft[i].serial = c->serial[i];
        snprintf(s->draft[i].path, sizeof s->draft[i].path, "%s", s->disk[i] ? s->disk[i]->doc.path : "");
    }
    s->generation++;
    s->error[0] = 0;
}

void ec_compare_choose(ec_compare *c) {
    source_draft(c);
    c->sources.choosing = true;
}

static bool set_path(ec_compare_sources *s, int side, const char *path) {
    if (!path || !*path || strlen(path) >= sizeof s->draft[side].path) {
        snprintf(s->error, sizeof s->error, "The file path is empty or too long.");
        return false;
    }
    s->draft[side].serial = 0;
    strcpy(s->draft[side].path, path);
    s->generation++;
    s->error[0] = 0;
    return true;
}

void ec_compare_drop(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    ec_compare_sources *s = &c->sources;
    int count = cui_dropped_file_count(ui);
    if (count < 1 || count > 2) {
        snprintf(s->error, sizeof s->error, "Drop one file on either side or two files together.");
        return;
    }
    if (!s->choosing) source_draft(c);
    /* The chooser stacks its two fields; the comparison itself is split. */
    cui_vec2 mouse = cui_mouse_pos(ui), viewport = cui_viewport_size(ui);
    int side = count == 2 ? 0 : s->choosing ? mouse.y >= viewport.y * 0.5f : mouse.x >= viewport.x * 0.5f;
    ec_compare_choice first = s->draft[0];
    for (int i = 0; i < count; i++) {
        if (!set_path(s, side + i, cui_dropped_file(ui, i))) { s->draft[0] = first; return; }
    }
    if (!s->choosing || count == 2) s->apply = true;
    cui_request_wakeup(ui, 0);
}

static const char *load_disk(ec_document **out, const char *path, char *error, size_t cap) {
    ec_host_stamp stamp;
    if (!*path) return "Choose an open tab or enter a file path.";
    if (!ec_host_file_stamp(path, &stamp)) return "Choose an existing regular file.";
    /* A BOM and UTF-16 code units can require more bytes than the UTF-8 buffer. */
    if (stamp.size > 2 * EC_COMPARE_BYTES + 3) return "The file exceeds the comparison limit.";
    ec_document *d = calloc(1, sizeof *d);
    if (!d) return "Not enough memory to load the file.";
    *out = d;
    ec_doc_init(&d->doc);
    if (!ec_app_load_file(&d->doc, path, (ec_enc)-1, error, cap)) return *error ? error : "Cannot load this file.";
    d->doc.read_only = true;
    d->stamp = stamp;
    d->has_stamp = true;
    ec_host_stamp after;
    if (!ec_host_file_stamp(path, &after) || after.written != stamp.written || after.size != stamp.size)
        return "The file changed while loading. Try again.";
    if (d->doc.len > EC_COMPARE_BYTES) return "The decoded text exceeds 1 MiB.";
    if (ec_doc_line_count(&d->doc) > EC_COMPARE_LINES + 1) return "The text exceeds 10,000 lines.";
    for (size_t row = 0; row < ec_doc_line_count(&d->doc); row++) {
        size_t start = ec_doc_line_start(&d->doc, row);
        size_t end = ec_doc_line_end(&d->doc, row) - ec_doc_line_term(&d->doc, row);
        if (row == EC_COMPARE_LINES && start < d->doc.len) return "The text exceeds 10,000 lines.";
        if (end - start > 1024) return "A line exceeds the viewer's 1,024-byte limit.";
        for (size_t p = start; p < end; p++) if (!ec_doc_char(&d->doc, p)) return "The text contains a NUL byte.";
    }
    return NULL;
}

/* Do not replace either side until both choices have been validated. Swap and
 * tab changes reuse existing disk snapshots even if the file has since moved. */
static bool apply_sources(ec_app *a, bool reload) {
    ec_compare *c = &a->compare;
    ec_compare_sources *s = &c->sources;
    ec_document *next[2] = {0}, *loaded[2] = {0};
    const char *error = NULL;
    char detail[192] = "";
    int side = 0;
    for (; side < 2; side++) {
        ec_compare_choice *pick = &s->draft[side];
        if (pick->serial) {
            if (!ec_compare_tab(a, pick->serial)) error = "That tab is no longer available.";
            else if (side && pick->serial == s->draft[0].serial) error = "Select two different tabs.";
        } else {
            if (side && !s->draft[0].serial && *pick->path && ec_host_filechange_same_path(s->draft[0].path, pick->path))
                error = "Choose two different files.";
            if (!error && !reload) for (int j = 0; j < 2; j++) {
                if (s->disk[j] && !strcmp(s->disk[j]->doc.path, pick->path)) next[side] = s->disk[j];
            }
            if (!error && !next[side]) {
                error = load_disk(&loaded[side], pick->path, detail, sizeof detail);
                next[side] = loaded[side];
            }
        }
        if (error) break;
    }
    if (error) {
        for (int i = 0; i < 2; i++) free_disk(loaded[i]);
        snprintf(s->error, sizeof s->error, "%s: %s", side ? "Right" : "Left", error);
        return false;
    }
    bool swap = c->serial[0] == s->draft[1].serial && c->serial[1] == s->draft[0].serial &&
                s->disk[0] == next[1] && s->disk[1] == next[0];
    if (!swap) c->undo_serial = 0;
    for (int i = 0; i < 2; i++) {
        if (s->disk[i] != next[0] && s->disk[i] != next[1]) free_disk(s->disk[i]);
        s->disk[i] = next[i];
        c->serial[i] = s->draft[i].serial;
    }
    s->choosing = false;
    s->error[0] = 0;
    return true;
}

static bool open_as_tab(ec_app *a, int side) {
    ec_compare *c = &a->compare;
    ec_compare_sources *s = &c->sources;
    if (!s->disk[side]) return false;
    const char *path = s->disk[side]->doc.path;
    uint64_t serial = 0;
    for (int i = 0; i < a->count; i++) {
        ec_document *d = &a->docs[i];
        if (d->remote || !d->doc.path || !ec_host_filechange_same_path(path, d->doc.path)) continue;
        if (d->hex || d->serial == c->serial[1 - side]) {
            snprintf(s->error, sizeof s->error, "This file is already on the other side or in Hex Viewer.");
            return false;
        }
        serial = d->serial;
        break;
    }
    if (!serial) {
        ec_host_stamp stamp;
        if (!ec_host_file_stamp(path, &stamp) || stamp.size != s->disk[side]->stamp.size || stamp.written != s->disk[side]->stamp.written) {
            snprintf(s->error, sizeof s->error, "File changed on disk. Reload the snapshots first.");
            return false;
        }
        if (!ec_app_open(a, path)) {
            snprintf(s->error, sizeof s->error, "Cannot open this file as a tab.");
            return false;
        }
        serial = a->docs[a->active].serial;
    }
    source_draft(c);
    s->draft[side].serial = serial;
    return apply_sources(a, false);
}

bool ec_compare_sources_pending(ec_app *a) {
    ec_compare_sources *s = &a->compare.sources;
    int browse = s->browse, edit = s->edit;
    bool apply = s->apply, reload = s->reload;
    s->browse = s->edit = 0;
    s->apply = s->reload = false;
    if (!browse && !edit && !apply && !reload) return false;
    if (a->record.playing || a->record.injecting || a->ask != EC_ASK_NONE || a->workspace_session.reload) {
        snprintf(s->error, sizeof s->error, "Finish playback or the current operation first.");
        return false;
    }
    if (edit) return open_as_tab(a, edit - 1);
    if (reload) source_draft(&a->compare);
    if (browse) {
        char path[EC_PATH_MAX] = "";
        if (!a->pick_file || !a->pick_file(a, false, path, sizeof path) || !*path) return false;
        if (!set_path(s, browse - 1, path) || s->choosing) return false;
    }
    return apply_sources(a, reload);
}

/* The dropdown always offers live tabs. In the chooser the final option
 * switches to a file path; in the viewer it identifies the disk snapshot. */
static bool source_select(cui_ctx *ui, ec_app *a, int side, uint64_t *serial, const char *file) {
    int recent = a->compare.sources.choosing ? a->recent_count : 0;
    size_t capacity = (size_t)a->count + 1 + recent;
    const char **items = cui_frame_alloc(ui, capacity * sizeof *items);
    uint64_t *ids = cui_frame_alloc(ui, capacity * sizeof *ids);
    int n = 0, pick = -1;
    if (!items || !ids) return false;
    for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        if (d->hex) continue;
        const char *name = d->doc.name ? d->doc.name : "Untitled";
        size_t cap = strlen(name) + 64;
        char *label = cui_frame_alloc(ui, cap);
        if (!label) return false;
        snprintf(label, cap, "%d. %s%s%s", i + 1, name, d->doc.modified ? " *" : "", d->doc.read_only ? " (read only)" : "");
        if (d->serial == *serial) pick = n;
        items[n] = label;
        ids[n++] = d->serial;
    }
    if (file) {
        if (!*serial) pick = n;
        items[n] = file;
        ids[n++] = 0;
    }
    int first_recent = n;
    for (int i = 0; i < recent; i++) {
        const char *path = a->recent[i];
        size_t cap = strlen(path) + 32;
        char *label = cui_frame_alloc(ui, cap);
        if (!label) return false;
        snprintf(label, cap, "Recent %d. %s", i + 1, path);
        items[n++] = label;
    }
    if (pick < 0 && file) pick = first_recent - 1;
    if (pick < 0) return false;
    if (!cui_select(ui, side ? "compare after" : "compare before", items, n, &pick, .width = CUI_FILL, .disabled = n < 2)) return false;
    if (pick >= first_recent) {
        set_path(&a->compare.sources, side, a->recent[pick - first_recent]);
        return false;
    }
    *serial = ids[pick];
    return true;
}

static bool browse_button(cui_ctx *ui, int side) {
    return cui_button(ui, side ? "Browse Right" : "Browse Left", .size = CUI_SIZE_SM);
}

void ec_compare_choose_page(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    ec_compare_sources *s = &c->sources;
    bool submit = false;
    for (int i = 0; i < 2; i++) {
        ec_compare_choice *pick = &s->draft[i];
        cui_box(ui, .gap = 5, .width = CUI_FILL) {
            cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
                cui_label(ui, i ? "Right" : "Left");
                if (source_select(ui, a, i, &pick->serial, "File on disk")) {
                    if (pick->serial) pick->path[0] = 0;
                    s->error[0] = 0;
                    s->generation++;
                }
                if (browse_button(ui, i)) s->browse = i + 1;
            }
            cui_push_id_int(ui, (int)s->generation);
            int flags = cui_input(ui, i ? "right path" : "left path", pick->path, sizeof pick->path, .width = CUI_FILL,
                                  .placeholder = pick->serial ? "Using the open tab. Type a path to use a disk file instead." : "Enter a file path or drop a file");
            cui_pop_id(ui);
            if (flags & CUI_CHANGED) { pick->serial = 0; s->error[0] = 0; }
            if (flags & CUI_SUBMITTED) submit = true;
        }
    }
    if (s->error[0]) cui_text(ui, s->error, .color = CUI_COLOR_DANGER);
    cui_dialog_footer(ui) {
        if (cui_button(ui, "Swap")) {
            ec_compare_choice tmp = s->draft[0];
            s->draft[0] = s->draft[1];
            s->draft[1] = tmp;
            s->generation++;
            s->error[0] = 0;
            cui_request_wakeup(ui, 0);
        }
        if (cui_button(ui, "Cancel")) s->choosing = false;
        if (cui_button(ui, "Compare", .variant = CUI_BUTTON_PRIMARY) || submit) s->apply = true;
    }
}

static void source_header(cui_ctx *ui, ec_app *a, int side, const ec_document *d) {
    ec_compare *c = &a->compare;
    ec_compare_sources *s = &c->sources;
    bool disk = s->disk[side] != NULL, compact = cui_viewport_size(ui).x < 880;
    char label[EC_PATH_MAX + 16], info[192], date[48] = "";
    int t[6];
    const ec_doc *doc = &d->doc;
    if (disk) snprintf(label, sizeof label, "%s%s", compact ? "" : "Disk: ", doc->name ? doc->name : doc->path);
    if (!compact && d->has_stamp && ec_host_stamp_time(d->stamp, t))
        snprintf(date, sizeof date, "   %04d-%02d-%02d %02d:%02d", t[0], t[1], t[2], t[3], t[4]);
    const char *kind = disk ? "Read-only snapshot" : doc->read_only ? "Read-only tab" : doc->modified ? "Modified tab" : "Open tab";
    if (compact && disk) kind = "Disk (read-only)";
    const char *eol = doc->eol == EC_EOL_CRLF ? "CRLF" : doc->eol == EC_EOL_CR ? "CR" : "LF";
    snprintf(info, sizeof info, "%s   %s   %s   %llu bytes%s", kind, ec_enc_name(doc->enc), eol,
             disk ? d->stamp.size : (unsigned long long)doc->len, date);
    cui_box(ui, .width = CUI_FILL, .gap = 3) {
        cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
            cui_label(ui, side ? "Right" : "Left");
            uint64_t serial = c->serial[side];
            if (source_select(ui, a, side, &serial, disk ? label : NULL)) {
                source_draft(c);
                if (serial == c->serial[1 - side]) s->draft[1 - side] = s->draft[side];
                s->draft[side].serial = serial;
                s->apply = c->pending = true;
            }
            if (doc->path && !d->remote) cui_tooltip(ui, doc->path);
            bool browse = compact ? cui_icon_button(ui, CUI_ICON_FOLDER_OPEN, .size = CUI_SIZE_SM,
                                                     .tooltip = side ? "Browse Right" : "Browse Left") : browse_button(ui, side);
            if (browse) { source_draft(c); s->browse = side + 1; }
        }
        cui_text(ui, info, .size = 12, .color = CUI_COLOR_TEXT_MUTED, .width = CUI_FILL, .nowrap = true);
    }
}

bool ec_compare_header(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    ec_compare_sources *s = &c->sources;
    ec_document *left = ec_compare_side(a, 0), *right = ec_compare_side(a, 1);
    if (!left || !right || c->seq[0] != left->doc.edit_seq || c->seq[1] != right->doc.edit_seq) c->pending = true;
    if (c->pending) { cui_text(ui, "Refreshing comparison..."); return false; }
    cui_row(ui, .gap = 10, .width = CUI_FILL) {
        source_header(ui, a, 0, left);
        if (cui_button(ui, "Swap")) {
            source_draft(c);
            ec_compare_choice tmp = s->draft[0];
            s->draft[0] = s->draft[1];
            s->draft[1] = tmp;
            s->apply = c->pending = true;
        }
        source_header(ui, a, 1, right);
    }
    if (s->error[0]) cui_text(ui, s->error, .color = CUI_COLOR_DANGER, .nowrap = true, .width = CUI_FILL);
    if (c->error) cui_text(ui, c->error, .color = CUI_COLOR_DANGER);
    return !c->pending && !c->error;
}
