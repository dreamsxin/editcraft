/* Compare snapshots of open text buffers. Copying a change is a single edit
 * of the destination tab. Saving it stays with the user. */
#include "app/app.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The viewer paints at most 1024 bytes of each line. Don't show partial lines. */
enum { EC_COMPARE_BYTES = 1024 * 1024, EC_COMPARE_LINES = 10000, EC_COMPARE_LINE = 1024 };
enum { COPY_NONE, COPY_LEFT, COPY_RIGHT, COPY_UNDO };

static size_t compare_lines(const ec_doc *d) {
    size_t n = ec_doc_line_count(d);
    return n && ec_doc_line_start(d, n - 1) == d->len ? n - 1 : n;
}

static const char *ec_compare_snapshot(const ec_doc *d, char **out, bool *bare_cr) {
    size_t lines = compare_lines(d);
    if (d->len > EC_COMPARE_BYTES) return "The text exceeds 1 MiB.";
    if (lines > EC_COMPARE_LINES) return "The text exceeds 10,000 lines.";
    for (size_t i = 0; i < lines; i++) {
        size_t len = ec_doc_line_end(d, i) - ec_doc_line_start(d, i) - (size_t)ec_doc_line_term(d, i);
        if (len > EC_COMPARE_LINE) return "A line exceeds the viewer's 1,024-byte limit.";
    }
    char *s = ec_doc_slice(d, 0, d->len);
    if (!s) return "Not enough memory to compare the texts.";
    if (memchr(s, 0, d->len)) { free(s); return "The text contains a NUL byte."; }
    /* Only the display copy translates standalone CR to LF. */
    for (size_t i = 0; i < d->len; i++) {
        if (s[i] == '\r' && s[i + 1] != '\n') { s[i] = '\n'; *bare_cr = true; }
    }
    *out = s;
    return NULL;
}

static void ec_compare_clear(ec_compare *c) {
    free(c->text[0]);
    free(c->text[1]);
    c->text[0] = c->text[1] = NULL;
    c->error = NULL;
    c->bare_cr = false;
    c->result = (cui_diff_result){0};
}

void ec_compare_free(ec_app *a) {
    ec_compare *c = &a->compare;
    ec_compare_clear(c);
    c->open = c->pending = false;
    c->action = COPY_NONE;
    c->undo_serial = 0;
    c->notice = NULL;
}

static int ec_compare_default(const ec_app *a, int preferred, int except) {
    if (preferred >= 0 && preferred < a->count && preferred != except && !a->docs[preferred].hex) return preferred;
    for (int i = 0; i < a->count; i++) if (i != except && !a->docs[i].hex) return i;
    return -1;
}

bool ec_compare_open(ec_app *a) {
    ec_compare *c = &a->compare;
    int right = ec_compare_default(a, a->active, -1);
    int left = ec_compare_default(a, a->last_active, right);
    if (left < 0 || right < 0) {
        ec_app_statusf(a, "Compare Files needs two open text tabs.");
        return false;
    }
    ec_compare_free(a);
    c->serial[0] = a->docs[left].serial;
    c->serial[1] = a->docs[right].serial;
    c->generation++;
    c->current = 0;
    c->open = c->pending = true;
    ec_app_statusf(a, "Compare Files | Copies edit the destination tab. Save it separately.");
    return true;
}

static bool writable(ec_app *a, const ec_document *d) {
    return !d->hex && !d->doc.read_only && !ec_remote_save_pending(a, d) && a->ask == EC_ASK_NONE &&
           !a->workspace_session.reload && !a->record.playing && !a->record.injecting;
}

static bool can_undo(ec_app *a, const ec_document *d) {
    return d->serial == a->compare.undo_serial && d->doc.edit_seq == a->compare.undo_seq &&
           writable(a, d) && ec_doc_can_undo(&d->doc);
}

/* Resolve the selected block with exactly the same line diff and flags as
 * the viewer. Split and inline display rows are not document line numbers. */
static bool selected_hunk(const ec_compare *c, cui_diff_hunk *hunk) {
    if (c->current < 0 || c->current >= c->result.changes || c->result.approximate) return false;
    int cap = c->current + 1;
    cui_diff_hunk *list = malloc((size_t)cap * sizeof *list);
    if (!list) return false;
    cui_diff_stats stats;
    int count = cui_diff_compute(c->text[0], strlen(c->text[0]), c->text[1], strlen(c->text[1]),
                                 c->ignore_eol ? CUI_DIFF_IGNORE_EOL : 0, list, cap, &stats);
    bool ok = count == c->result.changes && !stats.approximate;
    if (ok) *hunk = list[c->current];
    free(list);
    return ok;
}

static const char *copy_hunk(ec_compare *c, const ec_doc *src, ec_document *target, int side) {
    cui_diff_hunk h;
    if (!selected_hunk(c, &h)) return "Select an exact difference first.";
    size_t from = side ? h.old_start : h.new_start, n = side ? h.old_count : h.new_count;
    size_t to = side ? h.new_start : h.old_start, count = side ? h.new_count : h.old_count;
    ec_doc *dst = &target->doc;
    if (from + n > compare_lines(src) || to + count > compare_lines(dst)) return "Comparison changed. Try again.";
    if (compare_lines(dst) - count + n > EC_COMPARE_LINES) return "Copy would exceed 10,000 lines.";
    size_t begin = ec_doc_line_start(dst, to), end = ec_doc_line_start(dst, to + count);
    size_t start = ec_doc_line_start(src, from), limit = ec_doc_line_start(src, from + n);
    /* When EOL is ignored an insertion can follow an unterminated final
     * line. Supply its separator instead of joining the two lines. */
    bool prefix = n && begin == dst->len && to && !ec_doc_line_term(dst, to - 1);
    char *text = malloc(limit - start + n + 3);
    if (!text) return "Not enough memory to copy the difference.";
    const char *eol = ec_eol_bytes(dst->eol);
    size_t term = ec_eol_len(dst->eol), len = 0;
    if (prefix) { memcpy(text, eol, term); len = term; }
    for (size_t i = from; i < from + n; i++) {
        size_t p = ec_doc_line_start(src, i), q = ec_doc_line_end(src, i);
        int ending = ec_doc_line_term(src, i);
        if (c->ignore_eol) q -= (size_t)ending;
        ec_doc_copy(src, p, q, text + len, q - p + 1);
        len += q - p;
        if (c->ignore_eol && (ending || end < dst->len)) { memcpy(text + len, eol, term); len += term; }
    }
    if (dst->len - (end - begin) + len > EC_COMPARE_BYTES) { free(text); return "Copy would exceed 1 MiB."; }
    ec_view *v = &target->view;
    ec_doc_set_selection(dst, v->anchor, v->caret);
    ec_doc_break_undo(dst);
    bool ok = ec_doc_replace(dst, begin, end - begin, text, len);
    free(text);
    if (!ok) return "Could not apply the difference.";
    ec_view_clip_cancel(v);
    ec_view_column_clear(v);
    ec_view_select(v, begin, begin + len);
    c->undo_serial = target->serial;
    c->undo_seq = dst->edit_seq;
    return side ? "Copied to right. Not saved." : "Copied to left. Not saved.";
}

/* Run queued edits at frame start, before the editor and either side of
 * the comparison are built. Never keep pointers into the tab array. */
void ec_compare_pending(ec_app *a) {
    ec_compare *c = &a->compare;
    ec_document *docs[2] = { NULL, NULL };
    if (!c->open) return;
    for (int i = 0; i < a->count; i++) {
        ec_document *d = &a->docs[i];
        if (d->hex) continue;
        for (int j = 0; j < 2; j++) if (d->serial == c->serial[j]) docs[j] = d;
    }
    if (!docs[0] || !docs[1] || docs[0] == docs[1]) {
        ec_compare_free(a);
        ec_app_statusf(a, "Compare Files closed because a selected text tab is no longer available.");
        return;
    }
    bool changed = c->seq[0] != docs[0]->doc.edit_seq || c->seq[1] != docs[1]->doc.edit_seq;
    if (c->action) {
        int side = c->action == COPY_UNDO ? docs[1]->serial == c->undo_serial : c->action == COPY_RIGHT;
        ec_document *target = docs[side];
        if (changed || c->pending || c->error) c->notice = "Documents changed. Copy cancelled.";
        else if (!writable(a, target)) c->notice = "Destination is not editable.";
        else if (c->action == COPY_UNDO) {
            c->notice = can_undo(a, target) && ec_view_undo(&target->view) ? "Copy undone." : "Copy is no longer the last edit.";
            c->undo_serial = 0;
        } else c->notice = copy_hunk(c, &docs[1 - side]->doc, target, side);
        c->action = COPY_NONE;
        c->pending = true;
    } else if (changed) c->notice = NULL;
    if (!c->pending && !changed) return;
    ec_compare_clear(c);
    c->pending = false;
    for (int j = 0; j < 2; j++) {
        c->seq[j] = docs[j]->doc.edit_seq;
        if (!c->error) c->error = ec_compare_snapshot(&docs[j]->doc, &c->text[j], &c->bare_cr);
    }
    if (c->current < 0) c->current = 0;
}

static void compare_navigation(cui_ctx *ui, ec_compare *c) {
    int count = c->result.changes;
    if (cui_button(ui, "Previous", .size = CUI_SIZE_SM, .disabled = !count || !c->current))
        c->current = c->current < 0 ? count - 1 : c->current - 1;
    if (cui_button(ui, "Next", .size = CUI_SIZE_SM, .disabled = !count || c->current + 1 >= count)) c->current++;
    cui_checkbox(ui, "Inline", &c->inline_view);
    cui_checkbox(ui, "Show All", &c->show_all);
    if (cui_checkbox(ui, "Ignore EOL", &c->ignore_eol)) { c->current = 0; c->notice = NULL; }
}

static void compare_merge(cui_ctx *ui, ec_app *a, ec_document *left, ec_document *right) {
    ec_compare *c = &a->compare;
    bool selected = c->current >= 0 && c->current < c->result.changes && !c->result.approximate;
    if (cui_button(ui, "Copy to Left", .size = CUI_SIZE_SM, .disabled = !selected || !writable(a, left))) c->action = COPY_LEFT;
    cui_tooltip(ui, "Replace the selected block on the left with the right side. An empty side deletes the block.");
    if (cui_button(ui, "Copy to Right", .size = CUI_SIZE_SM, .disabled = !selected || !writable(a, right))) c->action = COPY_RIGHT;
    cui_tooltip(ui, "Replace the selected block on the right with the left side. An empty side deletes the block.");
    if (cui_button(ui, "Undo Copy", .size = CUI_SIZE_SM, .disabled = !can_undo(a, left) && !can_undo(a, right))) c->action = COPY_UNDO;
}

static void ec_compare_content(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    const char **names = cui_frame_alloc(ui, (size_t)a->count * sizeof *names);
    int *ids = cui_frame_alloc(ui, (size_t)a->count * sizeof *ids);
    int count = 0, pick[2] = { -1, -1 };
    if (!names || !ids) { cui_text(ui, "Not enough memory to list the tabs."); return; }
    for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        if (d->hex) continue;
        const char *name = d->doc.name ? d->doc.name : "Untitled";
        size_t cap = strlen(name) + 40;
        char *label = cui_frame_alloc(ui, cap);
        if (!label) { cui_text(ui, "Not enough memory to list the tabs."); return; }
        snprintf(label, cap, "%d. %s%s%s", i + 1, name, d->doc.modified ? " *" : "", d->doc.read_only ? " (read only)" : "");
        names[count] = label;
        ids[count] = i;
        for (int j = 0; j < 2; j++) if (c->serial[j] == d->serial) {
            pick[j] = count;
            if (c->seq[j] != d->doc.edit_seq) c->pending = true;
        }
        count++;
    }
    if (pick[0] < 0 || pick[1] < 0) c->pending = true;
    if (c->pending) { cui_text(ui, "Refreshing comparison..."); return; }
    int changed = -1;
    bool swap = false;
    cui_row(ui, .gap = 10, .align = CUI_ALIGN_END) {
        if (cui_select(ui, "compare before", names, count, &pick[0], .label = "Left", .width = CUI_FILL)) changed = 0;
        swap = cui_button(ui, "Swap");
        if (cui_select(ui, "compare after", names, count, &pick[1], .label = "Right", .width = CUI_FILL)) changed = 1;
    }
    if (swap || changed >= 0) {
        if (swap || pick[0] == pick[1]) {
            uint64_t old = c->serial[0];
            c->serial[0] = c->serial[1];
            c->serial[1] = old;
        } else {
            c->serial[changed] = a->docs[ids[pick[changed]]].serial;
            c->undo_serial = 0;
        }
        c->notice = NULL;
        c->pending = true;
        c->current = 0;
        return;
    }
    if (c->error) { cui_text(ui, c->error, .color = CUI_COLOR_DANGER); return; }
    cui_vec2 viewport = cui_viewport_size(ui);
    bool narrow = viewport.x < 880;
    ec_document *left = &a->docs[ids[pick[0]]], *right = &a->docs[ids[pick[1]]];
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
        compare_navigation(ui, c);
        if (!narrow) {
            cui_box(ui, .width = CUI_FILL) {}
            compare_merge(ui, a, left, right);
        }
    }
    if (narrow) cui_row(ui, .gap = 8) { compare_merge(ui, a, left, right); }
    float height = fminf(580.0f, fmaxf(72.0f, viewport.y - (narrow ? 437 : 395)));
    c->result = cui_diff_view(ui, "comparison", c->text[0], c->text[1], .height = height, .current = &c->current,
                              .mode = c->inline_view ? CUI_DIFF_INLINE : CUI_DIFF_SPLIT, .no_fold = c->show_all, .ignore_eol = c->ignore_eol);
    if (c->result.recomputed || c->result.current_changed) cui_request_wakeup(ui, 0);
    cui_row(ui, .gap = 12, .align = CUI_ALIGN_CENTER) {
        if (c->result.changes)
            cui_textf(ui, "Change %d of %d    +%d  -%d", c->current + 1, c->result.changes, c->result.added, c->result.removed);
        else if (c->ignore_eol || !strcmp(c->text[0], c->text[1])) cui_text(ui, "No differences.");
        else cui_text(ui, "Could not compare the texts.", .color = CUI_COLOR_DANGER);
        if (c->result.approximate) cui_text(ui, "Approximate diff. Copy disabled.", .color = CUI_COLOR_WARNING);
        else if (c->notice) cui_text(ui, c->notice, .color = CUI_COLOR_TEXT_SECONDARY);
        else if (c->bare_cr) cui_text(ui, "CR compared as LF.", .color = CUI_COLOR_TEXT_MUTED);
    }
}

void ec_compare_dialog(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    if (!c->open) return;
    a->dialog_open = true;
    cui_dialog(ui, "Compare Files", &c->open, .width = 980,
               .description = "Copy replaces the selected block in the destination tab. An empty source deletes it. Changes are not saved automatically.") {
        cui_push_id_int(ui, (int)c->generation);
        ec_compare_content(ui, a);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Close", .variant = CUI_BUTTON_PRIMARY)) c->open = false;
        }
        cui_pop_id(ui);
    }
    if (!c->open) ec_compare_free(a);
    else if (c->pending || c->action) cui_request_wakeup(ui, 0);
}
