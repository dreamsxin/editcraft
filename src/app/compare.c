/* Compare snapshots of open text buffers. Copying a change is a single edit
 * of the destination tab. Saving it stays with the user. */
#include "app/app.h"
#include "app/compare_map.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Bound allocations and edits here. The shared builder checks the viewer's
 * line count and per-line byte limits on both original snapshots. */
enum { COPY_NONE, COPY_LEFT, COPY_RIGHT, COPY_UNDO };

static size_t compare_lines(const ec_doc *d) {
    size_t n = ec_doc_line_count(d);
    return n && ec_doc_line_start(d, n - 1) == d->len ? n - 1 : n;
}

static const char *ec_compare_snapshot(const ec_doc *d, char **out) {
    if (d->len > EC_COMPARE_BYTES) return "The text exceeds 1 MiB.";
    char *s = ec_doc_slice(d, 0, d->len);
    if (!s) return "Not enough memory to compare the texts.";
    if (memchr(s, 0, d->len)) { free(s); return "The text contains a NUL byte."; }
    /* The shared diff maps original bytes, including standalone CR. */
    *out = s;
    return NULL;
}

static void ec_compare_clear(ec_compare *c) {
    ec_large_free(&c->large);
    c->mode = EC_COMPARE_NORMAL;
    c->preview = (ec_compare_preview){0};
    ec_diff_free(&c->data);
    c->text[0] = c->text[1] = NULL;
    c->error = NULL;
    c->result = (cui_diff_result){0};
}

static void clear_alignment(ec_compare *c) {
    c->align_open = c->align_pending = false;
    c->alignment.count = c->proposed.count = 0;
    c->align_error[0] = 0;
}

void ec_compare_free(ec_app *a) {
    ec_compare *c = &a->compare;
    ec_compare_clear(c);
    ec_compare_sources_free(c);
    c->serial[0] = c->serial[1] = 0;
    c->seq[0] = c->seq[1] = 0;
    clear_alignment(c);
    c->open = c->pending = false;
    c->rules_open = c->rules_pending = false;
    c->rules = (ec_diff_rules){ .ignore_eol = c->rules.ignore_eol };
    c->rule_error[0] = 0;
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
    uint64_t first = c->requested[0], second = c->requested[1];
    c->requested[0] = c->requested[1] = 0;
    if (c->open) return true;
    ec_compare_free(a);
    if (first) {
        ec_document *d = ec_compare_tab(a, first);
        if (!d || (second && !ec_compare_tab(a, second))) {
            ec_app_statusf(a, "The selected tab is no longer available.");
            return false;
        }
        c->serial[0] = first;
        c->serial[1] = second;
        if (first == second) {
            if (!d->doc.path || d->remote || strlen(d->doc.path) >= EC_PATH_MAX) {
                ec_app_statusf(a, "Compare with Saved Version requires a local file.");
                return false;
            }
            c->serial[0] = 0;
            ec_compare_choose(c);
            snprintf(c->sources.draft[0].path, EC_PATH_MAX, "%s", d->doc.path);
            c->sources.apply = true;
        } else if (!second) {
            ec_compare_choose(c);
            c->sources.browse = 2;
        }
    } else {
        int right = ec_compare_default(a, a->active, -1);
        int left = ec_compare_default(a, a->last_active, right);
        if (left < 0) {
            if (right >= 0) c->serial[0] = a->docs[right].serial;
            ec_compare_choose(c);
        } else {
            c->serial[0] = a->docs[left].serial;
            c->serial[1] = a->docs[right].serial;
        }
    }
    c->generation++;
    c->current = 0;
    c->open = true;
    c->pending = !c->sources.choosing;
    ec_app_statusf(a, "Compare Files | Disk snapshots are read-only. Copies edit tabs without saving.");
    return true;
}

static bool writable(ec_app *a, const ec_document *d) {
    return !d->hex && !d->doc.read_only && !ec_remote_save_pending(a, d) && a->ask == EC_ASK_NONE &&
           !a->workspace_session.reload && !a->record.playing && !a->record.injecting;
}

static bool can_undo(ec_app *a, const ec_document *d) {
    return d->serial && d->serial == a->compare.undo_serial && d->doc.edit_seq == a->compare.undo_seq &&
           writable(a, d) && ec_doc_can_undo(&d->doc);
}

/* Filtered rows can omit source lines. Check both at the buttons and again
 * at execution, and never use a hunk the viewer did not report. */
static bool copyable(const ec_compare *c) {
    return c->mode == EC_COMPARE_NORMAL && !ec_diff_filtered(&c->rules) && !c->rules_pending && !c->align_pending && !c->data.stats.approximate && !c->result.approximate &&
           c->data.count == c->result.changes && c->current >= 0 && c->current < c->data.count;
}

static const char *copy_hunk(ec_compare *c, const ec_doc *src, ec_document *target, int side) {
    if (!copyable(c)) return "Select an exact difference in the original view first.";
    cui_diff_hunk h = c->data.hunks[c->current];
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
        if (c->rules.ignore_eol) q -= (size_t)ending;
        ec_doc_copy(src, p, q, text + len, q - p + 1);
        len += q - p;
        /* A forced pair can place an unterminated source line before a suffix. */
        if ((c->rules.ignore_eol && ending) || (!ending && end < dst->len)) { memcpy(text + len, eol, term); len += term; }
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

/* Keep the selected change close to its original byte position when the
 * rules hide earlier differences or restore skipped lines. */
static int compare_relocate(const ec_compare *c, const ec_diff_data *next) {
    if ((!ec_diff_filtered(&c->rules) && !ec_diff_filtered(&c->draft)) ||
        c->current < 0 || c->current >= c->data.count) return 0;
    cui_diff_hunk old = c->data.hunks[c->current];
    int side = old.old_count ? 0 : 1, best = 0;
    size_t pos, end, distance = SIZE_MAX;
    ec_diff_range(&c->data, side, side ? old.new_start : old.old_start, side ? old.new_count : old.old_count, &pos, &end);
    for (int i = 0; i < next->count; i++) {
        cui_diff_hunk h = next->hunks[i];
        size_t start;
        ec_diff_range(next, side, side ? h.new_start : h.old_start, side ? h.new_count : h.old_count, &start, &end);
        size_t gap = pos < start ? start - pos : pos >= end ? pos - end + 1 : 0;
        if (gap < distance) { distance = gap; best = i; }
        if (start >= pos || !gap) break;
    }
    return best;
}

/* Do not feed oversized inputs to the normal viewer: it draws only the
 * first 1,024 bytes per line, even when it has compared the rest. */
static const char *large_reason(const ec_doc *doc) {
    if (doc->len > EC_COMPARE_BYTES) return "The text exceeds 1 MiB.";
    size_t lines = compare_lines(doc);
    if (lines > EC_COMPARE_LINES) return "The text exceeds 10,000 lines.";
    for (size_t row = 0; row < lines; row++) {
        size_t bytes = ec_doc_line_end(doc, row) - ec_doc_line_start(doc, row);
        if (bytes > 1024 && bytes - ec_doc_line_term(doc, row) > 1024) return "A line exceeds 1,024 bytes.";
    }
    return NULL;
}

static bool offer_large(ec_compare *c, ec_document *docs[2]) {
    const char *reason = large_reason(&docs[0]->doc);
    if (!reason) reason = large_reason(&docs[1]->doc);
    if (!reason) return false;
    ec_compare_clear(c);
    clear_alignment(c);
    c->rules_open = c->rules_pending = false;
    c->pending = false;
    c->current = 0;
    c->undo_serial = 0;
    c->mode = EC_COMPARE_OFFER;
    c->error = reason;
    for (int i = 0; i < 2; i++) {
        const ec_doc *doc = &docs[i]->doc;
        c->seq[i] = doc->edit_seq;
        if (doc->len > EC_LARGE_BYTES || compare_lines(doc) > EC_LARGE_LINES) {
            c->mode = EC_COMPARE_FAILED;
            c->error = "Large comparison supports up to 16 MiB and 250,000 lines per side.";
        }
    }
    return true;
}

static void step_large(ec_compare *c, const ec_doc *left, const ec_doc *right) {
    if (c->mode == EC_COMPARE_CANCEL) {
        ec_large_free(&c->large);
        c->mode = EC_COMPARE_STOPPED;
        return;
    }
    if (c->mode == EC_COMPARE_START) {
        ec_large_free(&c->large);
        c->preview = (ec_compare_preview){0};
        c->current = 0;
        c->error = NULL;
        ec_large_start(&c->large, left, right, c->rules.ignore_eol);
        c->mode = EC_COMPARE_RUNNING;
    } else if (c->mode == EC_COMPARE_RUNNING) {
        ec_large_step(&c->large, left, right);
    } else return;
    if (c->large.done) {
        c->error = c->large.error;
        c->mode = c->error ? EC_COMPARE_FAILED : EC_COMPARE_READY;
    }
}

static void compare_refresh(ec_compare *c, ec_document *docs[2]) {
    ec_diff_data next = {0};
    char *raw[2] = { NULL, NULL };
    const char *error = ec_compare_snapshot(&docs[0]->doc, &raw[0]);
    if (!error) error = ec_compare_snapshot(&docs[1]->doc, &raw[1]);
    bool apply = c->rules_pending, align = c->align_pending;
    c->rules_pending = c->align_pending = false;
    char *message = align ? c->align_error : apply ? c->rule_error : c->build_error;
    size_t cap = align ? sizeof c->align_error : apply ? sizeof c->rule_error : sizeof c->build_error;
    if (error) snprintf(message, cap, "%s", error);
    else if (!ec_diff_build_aligned(&next, raw[0], raw[1], apply ? &c->draft : &c->rules,
                                    align ? &c->proposed : &c->alignment, message, cap)) error = message;
    free(raw[0]);
    free(raw[1]);
    if (align) {
        if (error) return;
        c->alignment = c->proposed;
        c->align_open = false;
        c->notice = NULL;
        c->current = 0;
        if (c->alignment.count) {
            cui_diff_anchor row = next.viewer.pairs[c->selected_pair];
            for (int i = 0; i < next.count; i++) {
                c->current = i;
                if (next.hunks[i].old_start >= row.old_line && next.hunks[i].new_start >= row.new_line) break;
            }
        }
    }
    if (apply && error) {
        /* A bad draft never replaces the live comparison. If a tab changed
         * too, its sequence still causes a refresh under the old rules. */
        c->rules_open = true;
        c->field_generation++;
        return;
    }
    if (apply) {
        c->current = compare_relocate(c, &next);
        c->rules = c->draft;
        c->rules_open = false;
        c->rule_error[0] = 0;
        c->notice = NULL;
    }
    ec_compare_clear(c);
    c->pending = false;
    c->error = error;
    c->data = next;
    for (int j = 0; j < 2; j++) {
        c->seq[j] = docs[j]->doc.edit_seq;
        c->text[j] = c->data.text[j];
    }
    if (c->current < 0) c->current = 0;
}

/* Run queued edits at frame start, before the editor and either side of
 * the comparison are built. Never keep pointers into the tab array. */
void ec_compare_pending(ec_app *a) {
    ec_compare *c = &a->compare;
    if (c->marked && !ec_compare_tab(a, c->marked)) c->marked = 0;
    if (!c->open) return;
    if (ec_compare_sources_pending(a)) {
        clear_alignment(c);
        c->action = COPY_NONE;
        c->notice = NULL;
        c->pending = true;
        c->current = 0;
    }
    if (c->sources.choosing) return;
    ec_document *docs[2] = { ec_compare_side(a, 0), ec_compare_side(a, 1) };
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
    } else if (changed) c->notice = c->align_open || c->alignment.count ? "Text changed. Alignment cleared." : NULL;
    if (changed || c->seq[0] != docs[0]->doc.edit_seq || c->seq[1] != docs[1]->doc.edit_seq) {
        clear_alignment(c);
        c->pending = true;
    }
    if (c->pending && offer_large(c, docs)) return;
    if (!c->pending && c->mode != EC_COMPARE_NORMAL) {
        step_large(c, &docs[0]->doc, &docs[1]->doc);
        return;
    }
    if (c->pending || c->rules_pending || c->align_pending) compare_refresh(c, docs);
}

static void compare_navigation(cui_ctx *ui, ec_compare *c) {
    int count = c->result.changes;
    if (cui_button(ui, "Previous", .size = CUI_SIZE_SM, .disabled = !count || !c->current))
        c->current = c->current < 0 ? count - 1 : c->current - 1;
    if (cui_button(ui, "Next", .size = CUI_SIZE_SM, .disabled = !count || c->current + 1 >= count)) c->current++;
    cui_checkbox(ui, "Inline", &c->inline_view);
    cui_checkbox(ui, "Show All", &c->show_all);
    bool ignore_eol = c->rules.ignore_eol;
    if (cui_checkbox(ui, "Ignore EOL", &ignore_eol)) {
        c->draft = c->rules;
        c->draft.ignore_eol = ignore_eol;
        c->rules_pending = true;
    }
}

static void compare_merge(cui_ctx *ui, ec_app *a, ec_document *left, ec_document *right) {
    ec_compare *c = &a->compare;
    bool selected = copyable(c);
    if (cui_button(ui, "Copy to Left", .size = CUI_SIZE_SM, .disabled = !selected || !writable(a, left))) c->action = COPY_LEFT;
    cui_tooltip(ui, "Replace the selected block on the left with the right side. An empty side deletes the block.");
    if (cui_button(ui, "Copy to Right", .size = CUI_SIZE_SM, .disabled = !selected || !writable(a, right))) c->action = COPY_RIGHT;
    cui_tooltip(ui, "Replace the selected block on the right with the left side. An empty side deletes the block.");
    if (cui_button(ui, "Undo Copy", .size = CUI_SIZE_SM, .disabled = !can_undo(a, left) && !can_undo(a, right))) c->action = COPY_UNDO;
}

static void compare_rules_page(cui_ctx *ui, ec_compare *c) {
    ec_diff_rules *r = &c->draft;
    cui_heading(ui, "Comparison rules", 3);
    cui_push_id_int(ui, (int)c->field_generation);
    int flags = cui_input(ui, "compare pattern", r->pattern, sizeof r->pattern,
                          .label = "Ignore matches of this regular expression on each line",
                          .placeholder = "Leave empty to keep all text", .width = CUI_FILL,
                          .autofocus = true, .select_all = true);
    cui_pop_id(ui);
    if (flags & CUI_CHANGED) c->rule_error[0] = 0;
    if (c->rule_error[0]) cui_text(ui, c->rule_error, .color = CUI_COLOR_DANGER);
    cui_secondary(ui, "Matches are removed before the other rules run. Each match must contain at least one character.");
    cui_checkbox(ui, "Ignore spaces and tabs", &r->ignore_space);
    cui_checkbox(ui, "Ignore ASCII case (including regex matches)", &r->ignore_case);
    cui_checkbox(ui, "Ignore blank lines", &r->ignore_blank);
    cui_checkbox(ui, "Ignore EOL", &r->ignore_eol);
    cui_dialog_footer(ui) {
        if (cui_button(ui, "Reset")) {
            c->draft = (ec_diff_rules){0};
            c->rule_error[0] = 0;
            c->field_generation++;
            cui_request_wakeup(ui, 0);
        }
        if (cui_button(ui, "Cancel")) c->rules_open = false;
        if (cui_button(ui, "Apply", .variant = CUI_BUTTON_PRIMARY) || (flags & CUI_SUBMITTED)) c->rules_pending = true;
    }
}

static void compare_summary(cui_ctx *ui, const ec_compare *c) {
    const ec_diff_rules *r = &c->rules;
    char blank[80] = "", summary[480];
    if (r->ignore_blank)
        snprintf(blank, sizeof blank, "  Blank lines (%d left, %d right)", c->data.ignored[0], c->data.ignored[1]);
    snprintf(summary, sizeof summary, "Copy disabled. Ignored:%s%s%s%s%s%s", r->ignore_space ? "  Spaces and tabs" : "",
             r->ignore_case ? "  ASCII case" : "", blank, r->ignore_eol ? "  EOL" : "",
             r->pattern[0] ? "  Regex: " : "", r->pattern);
    cui_text(ui, summary, .font = CUI_FONT_MEDIUM, .color = CUI_COLOR_WARNING, .nowrap = true, .width = CUI_FILL);
}

static void large_content(cui_ctx *ui, ec_app *a, const ec_doc *left, const ec_doc *right) {
    ec_compare *c = &a->compare;
    if (c->mode == EC_COMPARE_RUNNING || c->mode == EC_COMPARE_CANCEL) {
        cui_progress(ui, c->large.progress, .label = "Comparing all lines", .show_value = true, .width = CUI_FILL);
        cui_secondary(ui, "Read-only. Cancelling discards the incomplete comparison.");
        return;
    }
    if (c->mode != EC_COMPARE_READY) {
        if (c->mode == EC_COMPARE_FAILED) {
            cui_text(ui, c->error, .color = CUI_COLOR_DANGER);
            return;
        }
        cui_heading(ui, c->mode == EC_COMPARE_STOPPED ? "Comparison cancelled" : "Large file comparison", 3);
        if (c->error) cui_text(ui, c->error, .color = CUI_COLOR_WARNING);
        cui_text(ui, "Compare all lines in read-only mode. Change boundaries may be approximate. Long lines are shown in sections.");
        cui_secondary(ui, "Up to 16 MiB and 250,000 lines per side. Only Ignore EOL applies; other rules and merging are unavailable.");
        cui_checkbox(ui, "Ignore EOL", &c->rules.ignore_eol);
        return;
    }
    ec_diff_data *data = &c->large.data;
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
        if (cui_button(ui, "Previous", .size = CUI_SIZE_SM, .disabled = c->current <= 0)) c->current--;
        if (cui_button(ui, "Next", .size = CUI_SIZE_SM, .disabled = c->current + 1 >= data->count)) c->current++;
        if (cui_checkbox(ui, "Ignore EOL", &c->rules.ignore_eol)) c->mode = EC_COMPARE_START;
        if (data->count) cui_textf(ui, "Change %d of %d    +%d  -%d", c->current + 1, data->count, data->stats.added, data->stats.removed);
    }
    if (c->mode == EC_COMPARE_START) return;
    cui_text(ui, data->stats.approximate ? "Read-only preview. Approximate blocks. Content filters and merge are off."
                                        : "Read-only preview. All lines compared without content filters.",
             .color = data->stats.approximate ? CUI_COLOR_WARNING : CUI_COLOR_TEXT_SECONDARY,
             .width = CUI_FILL, .nowrap = true);
    float height = fmaxf(84, cui_viewport_size(ui).y - 346 - (c->sources.error[0] ? 38 : 0));
    ec_compare_preview_draw(ui, &c->preview, left, right, data, &c->current, height);
}

static void ec_compare_content(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    bool valid = ec_compare_header(ui, a);
    if (c->pending) return;
    if (c->mode != EC_COMPARE_NORMAL) {
        large_content(ui, a, &ec_compare_side(a, 0)->doc, &ec_compare_side(a, 1)->doc);
        return;
    }
    if (!valid) return;
    cui_vec2 viewport = cui_viewport_size(ui);
    bool narrow = viewport.x < 880;
    ec_document *left = ec_compare_side(a, 0), *right = ec_compare_side(a, 1);
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
        compare_navigation(ui, c);
        if (!narrow) {
            cui_box(ui, .width = CUI_FILL) {}
            compare_merge(ui, a, left, right);
        }
    }
    if (narrow) cui_row(ui, .gap = 8) { compare_merge(ui, a, left, right); }
    bool filtered = ec_diff_filtered(&c->rules);
    if (filtered) compare_summary(ui, c);
    float height = fmaxf(48, viewport.y - (narrow ? 388 : 346) - (filtered ? 36 : 0) - (c->sources.error[0] ? 38 : 0));
    int previous_count = c->result.changes;
    cui_row(ui, .gap = 6, .width = CUI_FILL) {
        c->result = cui_diff_view(ui, "comparison", c->text[0], c->text[1], .height = height, .width = CUI_FILL,
                                  .current = &c->current, .mode = c->inline_view ? CUI_DIFF_INLINE : CUI_DIFF_SPLIT,
                                  .no_fold = c->show_all, .ignore_eol = c->rules.ignore_eol,
                                  .anchors = c->data.viewer.pairs, .anchor_count = c->data.viewer.count);
        ec_compare_map(ui, &c->data, &c->current, height);
    }
    if (previous_count != c->result.changes || c->result.recomputed || c->result.current_changed) cui_request_wakeup(ui, 0);
    cui_row(ui, .gap = 12, .align = CUI_ALIGN_CENTER) {
        if (c->result.changes != c->data.count) cui_text(ui, "Could not display all differences. Copy disabled.", .color = CUI_COLOR_DANGER);
        else if (c->result.changes)
            cui_textf(ui, "Change %d of %d    +%d  -%d", c->current + 1, c->result.changes, c->result.added, c->result.removed);
        else cui_text(ui, filtered ? "No differences under these rules." : "No differences.");
        if (c->alignment.count) cui_textf(ui, "Aligned pairs: %d", c->alignment.count);
        if (c->result.approximate || c->data.stats.approximate) cui_text(ui, "Approximate diff. Copy disabled.", .color = CUI_COLOR_WARNING);
        else if (c->notice) cui_text(ui, c->notice, .color = CUI_COLOR_TEXT_SECONDARY);
        else if (c->data.bare_cr) cui_text(ui, "CR compared as LF.", .color = CUI_COLOR_TEXT_MUTED);
    }
}

static void begin_alignment(ec_compare *c) {
    c->align_open = true;
    c->field_generation++;
    c->align_error[0] = 0;
    c->proposed = c->alignment;
    c->selected_pair = 0;
    cui_diff_hunk h = {0};
    if (c->current >= 0 && c->current < c->data.count) h = c->data.hunks[c->current];
    for (int side = 0; side < 2; side++) {
        int row = side ? h.new_start : h.old_start;
        int lines = c->data.lines[side];
        int line = row < lines - c->data.ignored[side] ? c->data.source[side][row] : lines - 1;
        snprintf(c->line[side], sizeof c->line[side], "%d", line + 1);
    }
}

static int alignment_line(const char *s, int limit) {
    int n = 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9') return -1;
        n = n * 10 + (*s - '0');
        if (n > limit) return -1;
    }
    return n - 1;
}

static const char *add_pair(ec_compare *c, int left, int right) {
    ec_diff_alignment *draft = &c->proposed;
    if (left < 0 || right < 0) return "Enter a valid line number for each file.";
    if (c->data.map[0][left].row < 0 || c->data.map[1][right].row < 0)
        return "A rule hides this line. Use Show Original first.";
    if (draft->count == EC_DIFF_ANCHORS) return "Remove a pair before adding another.";
    int at = 0;
    for (int i = 0; i < draft->count; i++) {
        cui_diff_anchor pair = draft->pairs[i];
        if (pair.old_line == left || pair.new_line == right) return "A line can belong to only one pair.";
        if ((pair.old_line < left) != (pair.new_line < right)) return "This pair crosses an existing alignment.";
        if (pair.old_line < left) at++;
    }
    memmove(draft->pairs + at + 1, draft->pairs + at, (size_t)(draft->count - at) * sizeof *draft->pairs);
    draft->pairs[at] = (cui_diff_anchor){left, right};
    draft->count++;
    c->selected_pair = at;
    return NULL;
}

static void compare_align_page(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    ec_diff_alignment *draft = &c->proposed;
    int line[2], flags = 0;
    cui_heading(ui, "Align lines", 3);
    cui_push_id_int(ui, (int)c->field_generation);
    cui_row(ui, .gap = 16, .width = CUI_FILL) {
        for (int side = 0; side < 2; side++) {
            char label[64];
            snprintf(label, sizeof label, "%s line (1-%d)", side ? "Right" : "Left", c->data.lines[side]);
            flags |= cui_input(ui, side ? "right line" : "left line", c->line[side], sizeof c->line[side],
                               .label = label, .width = CUI_FILL, .autofocus = !side, .select_all = true);
            line[side] = alignment_line(c->line[side], c->data.lines[side]);
        }
    }
    cui_pop_id(ui);
    if (flags & CUI_CHANGED) c->align_error[0] = 0;
    cui_row(ui, .gap = 16, .width = CUI_FILL) {
        for (int side = 0; side < 2; side++) {
            char preview[1025] = "";
            const ec_document *source = ec_compare_side(a, side);
            if (line[side] >= 0 && source) {
                const ec_doc *doc = &source->doc;
                ec_diff_line original = c->data.map[side][line[side]];
                ec_doc_copy(doc, original.begin, original.end, preview, sizeof preview);
                preview[strcspn(preview, "\r\n")] = 0;
            }
            cui_text(ui, line[side] < 0 ? "Out of range" : *preview ? preview : "(empty line)",
                     .font = a->editor_font, .nowrap = true, .width = CUI_FILL);
        }
    }
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
        if (cui_button(ui, "Add Pair") || (flags & CUI_SUBMITTED)) {
            const char *error = add_pair(c, line[0], line[1]);
            snprintf(c->align_error, sizeof c->align_error, "%s", error ? error : "");
            cui_request_wakeup(ui, 0);
        }
        cui_textf(ui, "%d / %d pairs", draft->count, EC_DIFF_ANCHORS);
        cui_box(ui, .width = CUI_FILL) {}
        if (cui_button(ui, "Remove", .disabled = !draft->count)) {
            int at = c->selected_pair;
            draft->count--;
            memmove(draft->pairs + at, draft->pairs + at + 1, (size_t)(draft->count - at) * sizeof *draft->pairs);
            if (at && at == draft->count) c->selected_pair--;
            c->align_error[0] = 0;
            cui_request_wakeup(ui, 0);
        }
        if (cui_button(ui, "Clear All", .disabled = !draft->count)) {
            draft->count = c->selected_pair = 0;
            c->align_error[0] = 0;
            cui_request_wakeup(ui, 0);
        }
    }
    if (c->align_error[0]) cui_text(ui, c->align_error, .color = CUI_COLOR_DANGER);
    float height = fminf(180, fmaxf(44, cui_viewport_size(ui).y - 420));
    cui_scroll(ui, .id = "alignment pairs", .height = CUI_PX(height), .gap = 3) {
        if (!draft->count) cui_secondary(ui, "Automatic alignment. Use Add Pair to fix two lines together.");
        for (int i = 0; i < draft->count; i++) {
            char label[72];
            snprintf(label, sizeof label, "Left %d     /     Right %d", draft->pairs[i].old_line + 1, draft->pairs[i].new_line + 1);
            if (cui_list_item(ui, label, .selected = c->selected_pair == i)) c->selected_pair = i;
        }
    }
    cui_dialog_footer(ui) {
        if (cui_button(ui, "Cancel")) c->align_open = false;
        if (cui_button(ui, "Apply", .variant = CUI_BUTTON_PRIMARY)) c->align_pending = true;
    }
}

void ec_compare_dialog(cui_ctx *ui, ec_app *a) {
    ec_compare *c = &a->compare;
    if (!c->open) return;
    a->dialog_open = true;
    bool page = c->rules_open, align = c->align_open, filtered = ec_diff_filtered(&c->rules);
    ec_compare_sources *s = &c->sources;
    bool choose = s->choosing, disk = s->disk[0] || s->disk[1];
    const char *description = choose ? "Choose tabs or disk files. Drop two files together to compare read-only snapshots."
        : align ? "Pair original line numbers in ascending order. Editing or switching tabs clears the pairs."
        : page ? "Only Ignore EOL allows copying. Other rules show simplified text without changing either tab."
        : NULL;
    bool *open = choose ? &s->choosing : align ? &c->align_open : page ? &c->rules_open : &c->open;
    bool large = c->mode != EC_COMPARE_NORMAL;
    bool running = c->mode == EC_COMPARE_RUNNING || c->mode == EC_COMPARE_CANCEL;
    bool compact = large && c->mode != EC_COMPARE_READY;
    float width = choose ? 760 : page || align ? 640 : compact ? fminf(960, cui_viewport_size(ui).x - 32) : cui_viewport_size(ui).x - 32;
    cui_dialog(ui, "Compare Files", open, .width = width, .description = description) {
        cui_push_id_int(ui, (int)c->generation);
        if (choose) ec_compare_choose_page(ui, a);
        else if (align) compare_align_page(ui, a);
        else if (page) compare_rules_page(ui, c);
        else {
            ec_compare_content(ui, a);
            if (large) {
                cui_dialog_footer(ui) {
                    if (running) {
                        if (cui_button(ui, "Cancel", .variant = CUI_BUTTON_PRIMARY)) c->mode = EC_COMPARE_CANCEL;
                    } else {
                        if (cui_button(ui, "Files...")) ec_compare_choose(c);
                        if (disk && cui_button(ui, "Reload")) s->reload = true;
                        if (cui_button(ui, "Close")) c->open = false;
                        if ((c->mode == EC_COMPARE_OFFER || c->mode == EC_COMPARE_STOPPED) &&
                            cui_button(ui, "Compare Read-Only", .variant = CUI_BUTTON_PRIMARY)) c->mode = EC_COMPARE_START;
                    }
                }
            } else cui_dialog_footer(ui) {
                if (cui_button(ui, "Files...", .size = CUI_SIZE_SM)) ec_compare_choose(c);
                if (disk && cui_button(ui, "Reload", .size = CUI_SIZE_SM)) s->reload = true;
                if (!filtered && s->disk[0] && cui_button(ui, "Open Left", .size = CUI_SIZE_SM)) s->edit = 1;
                if (!filtered && s->disk[1] && cui_button(ui, "Open Right", .size = CUI_SIZE_SM)) s->edit = 2;
                if (cui_button(ui, "Align", .size = CUI_SIZE_SM, .disabled = c->pending || c->error || !c->data.lines[0] || !c->data.lines[1]))
                    begin_alignment(c);
                if (cui_button(ui, "Rules", .size = CUI_SIZE_SM)) {
                    c->draft = c->rules;
                    c->rule_error[0] = 0;
                    c->field_generation++;
                    c->rules_open = true;
                }
                if (filtered && cui_button(ui, "Show Original", .size = CUI_SIZE_SM)) {
                    c->draft = (ec_diff_rules){0};
                    c->rules_pending = true;
                }
                if (cui_button(ui, "Close", .size = CUI_SIZE_SM, .variant = CUI_BUTTON_PRIMARY)) c->open = false;
            }
        }
        cui_pop_id(ui);
    }
    if (choose && !s->choosing) {
        s->error[0] = 0;
        if (!large && !c->text[0] && !c->error) c->open = false;
    }
    if (!c->open) ec_compare_free(a);
    else if (running || c->mode == EC_COMPARE_START || c->pending || c->action || c->rules_pending || c->align_pending || align != c->align_open || page != c->rules_open ||
             choose != s->choosing || s->browse || s->apply || s->edit || s->reload) cui_request_wakeup(ui, 0);
}
