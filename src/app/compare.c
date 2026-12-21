/* File > Git/SVN > Compare Files. Nothing here reads or writes a file: the
 * two inputs are the open buffers, including their unsaved edits. */
#include "app/app.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* CUI caches the diff, caps Myers' search and word marking separately, and
 * paints only the first 1024 bytes of each line. Never show a partial line. */
enum { EC_COMPARE_BYTES = 1024 * 1024, EC_COMPARE_LINES = 10000, EC_COMPARE_LINE = 1024 };

static const char *ec_compare_snapshot(const ec_doc *d, char **out, bool *bare_cr) {
    size_t lines = ec_doc_line_count(d);
    if (d->len > EC_COMPARE_BYTES) return "The text exceeds 1 MiB.";
    if (lines && ec_doc_line_start(d, lines - 1) == d->len) lines--;
    if (lines > EC_COMPARE_LINES) return "The text exceeds 10,000 lines.";
    for (size_t i = 0; i < lines; i++) {
        size_t len = ec_doc_line_end(d, i) - ec_doc_line_start(d, i) - (size_t)ec_doc_line_term(d, i);
        if (len > EC_COMPARE_LINE) return "A line exceeds the viewer's 1,024-byte limit.";
    }
    char *s = ec_doc_slice(d, 0, d->len);
    if (!s) return "Not enough memory to compare the texts.";
    if (memchr(s, 0, d->len)) { free(s); return "The text contains a NUL byte."; }
    /* The viewer recognizes LF and CRLF, but not classic Mac line breaks. */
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
    c->serial[0] = a->docs[left].serial;
    c->serial[1] = a->docs[right].serial;
    c->generation++;
    c->open = c->pending = true;
    return true;
}

/* Resolve identities again after queued closes, moves, edits or reloads.
 * No document pointer or tab index survives the frame. */
void ec_compare_pending(ec_app *a) {
    ec_compare *c = &a->compare;
    const ec_doc *docs[2] = { NULL, NULL };
    if (!c->open) return;
    for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        if (d->hex) continue;
        for (int j = 0; j < 2; j++) if (d->serial == c->serial[j]) docs[j] = &d->doc;
    }
    if (!docs[0] || !docs[1]) {
        ec_compare_free(a);
        ec_app_statusf(a, "Compare Files closed because a selected text tab is no longer available.");
        return;
    }
    if (!c->pending && c->seq[0] == docs[0]->edit_seq && c->seq[1] == docs[1]->edit_seq) return;
    ec_compare_clear(c);
    c->pending = false;
    for (int j = 0; j < 2; j++) {
        c->seq[j] = docs[j]->edit_seq;
        if (!c->error) c->error = ec_compare_snapshot(docs[j], &c->text[j], &c->bare_cr);
    }
}

static void ec_compare_content(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    const char **names = cui_frame_alloc(ui, (size_t)a->count * sizeof *names);
    uint64_t *ids = cui_frame_alloc(ui, (size_t)a->count * sizeof *ids);
    int count = 0, pick[2] = { -1, -1 };
    if (!names || !ids) { cui_text(ui, "Not enough memory to list the tabs."); return; }
    for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        if (d->hex) continue;
        const char *name = d->doc.name ? d->doc.name : "Untitled";
        size_t cap = strlen(name) + 24;
        char *label = cui_frame_alloc(ui, cap);
        if (!label) { cui_text(ui, "Not enough memory to list the tabs."); return; }
        snprintf(label, cap, "%d. %s%s", i + 1, name, d->doc.modified ? " *" : "");
        names[count] = label;
        ids[count] = d->serial;
        for (int j = 0; j < 2; j++) if (c->serial[j] == d->serial) {
            pick[j] = count;
            if (c->seq[j] != d->doc.edit_seq) c->pending = true;
        }
        count++;
    }
    if (pick[0] < 0 || pick[1] < 0) c->pending = true;
    if (c->pending) { cui_text(ui, "Refreshing comparison..."); return; }

    int changed = -1;
    cui_row(ui, .gap = 12) {
        if (cui_select(ui, "compare before", names, count, &pick[0], .label = "Before", .width = CUI_FILL)) changed = 0;
        if (cui_select(ui, "compare after", names, count, &pick[1], .label = "After", .width = CUI_FILL)) changed = 1;
    }
    if (c->error) cui_text(ui, c->error, .color = CUI_COLOR_DANGER);
    else {
        /* Reserve space for both descriptions, the selectors and the footer. */
        float height = fminf(540.0f, fmaxf(72.0f, cui_viewport_size(ui).y - 356.0f));
        c->result = cui_diff_view(ui, "comparison", c->text[0], c->text[1], .height = height);
        if (c->result.changes) {
            cui_textf(ui, "%d change%s    +%d  -%d%s", c->result.changes, c->result.changes == 1 ? "" : "s",
                      c->result.added, c->result.removed, c->result.approximate ? "    Search limit reached; some changes are grouped." : "");
        } else if (!strcmp(c->text[0], c->text[1])) cui_text(ui, "No differences.");
        else cui_text(ui, "Could not compare the texts.", .color = CUI_COLOR_DANGER);
        if (c->bare_cr) cui_text(ui, "Standalone CR line breaks are compared as LF.", .color = CUI_COLOR_TEXT_MUTED);
    }
    /* A select still shows the old label in its activation frame. Update
     * both sides together next frame; choosing the opposite tab swaps them. */
    if (changed >= 0) {
        if (pick[0] == pick[1]) c->serial[1 - changed] = c->serial[changed];
        c->serial[changed] = ids[pick[changed]];
        c->pending = true;
    }
}

void ec_compare_dialog(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    if (!c->open) return;
    a->dialog_open = true;
    cui_dialog(ui, "Compare Files", &c->open, .width = 980,
               .description = "Open text tabs, including unsaved edits. Per tab: up to 1 MiB, 10,000 lines and 1,024 bytes per line. No NUL bytes.") {
        cui_push_id_int(ui, (int)c->generation);
        ec_compare_content(ui, a);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Close", .variant = CUI_BUTTON_PRIMARY)) c->open = false;
        }
        cui_pop_id(ui);
    }
    if (!c->open) ec_compare_free(a);
    else if (c->pending) cui_request_wakeup(ui, 0);
}
