/* ec_find: the Find and Replace panel, and what it does. The panel is not a
 * dialog: it lies over the top right corner of the editor, and the editor
 * goes on working around it, so that the text can be edited and F3 pressed
 * while the panel is showing. Its fields are those of the EditPlus dialogs:
 * Find what; Find, Previous and Set Marker; Case sensitive, Whole word
 * only, Regular expression and Wrap at the end of the file; Replace with,
 * Replace and Replace All. The looking itself is the core's (ec_search). */
#include "app/app.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EC_FIND_NONE ((size_t)-1)

/* ---------------------------------------------------- regular expressions ---- */

/* CUI's engine, in the shape the core wants one. */
static bool ec_cui_regex(const char *pattern, size_t pattern_len, bool case_sensitive, const char *text, size_t text_len, size_t from,
                         size_t *pos, size_t *match_len, size_t *group_start, size_t *group_end, size_t groups, const char **error) {
    char pat[512];
    cui_regex_match m;
    int r, k;
    memset(&m, 0, sizeof m);
    if (error) *error = NULL;
    if (pattern_len >= sizeof pat) {
        if (error) *error = "the pattern is too long";
        return false;
    }
    if (text_len > (size_t)INT_MAX || from > (size_t)INT_MAX) {
        if (error) *error = "the line is too long";
        return false;
    }
    memcpy(pat, pattern, pattern_len);
    pat[pattern_len] = '\0';
    r = cui_regex_search(pat, case_sensitive ? 0 : CUI_REGEX_ICASE, text, (int)text_len, (int)from, &m, error);
    if (r <= 0) {
        if (r == 0 && error) *error = NULL;         /* none found is no error */
        return false;
    }
    *pos = (size_t)m.start;
    *match_len = (size_t)(m.end - m.start);
    /* CUI slot 0 is the full match. The core supplies it separately and
     * expects the first parenthesized expression in output slot 0. */
    for (k = 0; (size_t)k < groups && k < m.groups && k + 1 < CUI_REGEX_GROUPS; k++) {
        if (group_start) group_start[k] = m.group_start[k + 1] < 0 ? 0 : (size_t)m.group_start[k + 1];
        if (group_end) group_end[k] = m.group_end[k + 1] < 0 ? EC_FIND_NONE : (size_t)m.group_end[k + 1];
    }
    return true;
}

void ec_find_init(void) {
    ec_search_set_regex(ec_cui_regex);
}

/* -------------------------------------------------------------- the matcher ---- */

static ec_document *ec_shown_doc(ec_app *a) {
    return a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
}

static bool ec_is_open(const ec_app *a, const ec_doc *d) {
    for (int i = 0; i < a->count; i++) {
        if (&a->docs[i].doc == d) return true;
    }
    return false;
}

/* Makes the matcher from what the panel shows when that changed, and counts
 * the matches in the document when the matcher or the text did. false when
 * there is nothing to look for. */
static bool ec_update(ec_app *a, const ec_document *d) {
    ec_find *f = &a->find;
    if (f->dirty || f->matcher.pattern != f->what) {
        ec_matcher_init(&f->matcher, f->what, strlen(f->what), f->case_sensitive, f->whole_word, f->regex);
        f->dirty = false;
        f->count = EC_FIND_NONE;
    }
    if (d && f->matcher.ok &&
        (f->count == EC_FIND_NONE || !ec_is_open(a, f->count_doc) || f->count_doc != &d->doc || f->count_seq != d->doc.edit_seq)) {
        f->count = ec_doc_count_matches(&d->doc, &f->matcher);
        f->count_doc = &d->doc;
        f->count_seq = d->doc.edit_seq;
    }
    return d != NULL && f->matcher.ok;
}

bool ec_find_matcher(ec_app *a, const ec_document *d, ec_matcher *m) {
    if (!a->find.open || !ec_update(a, d)) return false;
    *m = a->find.matcher;
    return true;
}

/* ------------------------------------------------------------------ looking ---- */

/* The match from `from` on (backward: the one that ends at or before it),
 * from the other end of the document when this end is passed and wrapping
 * is allowed. The match found is selected. */
static bool ec_find_from(ec_app *a, size_t from, bool backward) {
    ec_document *d = ec_shown_doc(a);
    ec_find *f = &a->find;
    size_t pos = 0, n = 0;
    bool found, wrapped = false;
    if (!d) return false;
    if (!ec_update(a, d)) {
        ec_app_statusf(a, "%s", f->matcher.error[0] ? f->matcher.error : "Nothing to look for.");
        return false;
    }
    found = ec_doc_find(&d->doc, &f->matcher, from, !backward, &pos, &n);
    if (!found && f->wrap) {
        found = ec_doc_find(&d->doc, &f->matcher, backward ? d->doc.len : 0, !backward, &pos, &n);
        wrapped = found;
    }
    if (!found) {
        f->note[0] = '\0';
        if (f->wrap) ec_app_statusf(a, "\"%s\" was not found.", f->what);
        else ec_app_statusf(a, "\"%s\" was not found from here to the %s of the file.", f->what, backward ? "top" : "end");
        return false;
    }
    ec_view_select(&d->view, pos, pos + n);
    snprintf(f->note, sizeof f->note, "%s", wrapped ? (backward ? "Past the top of the file: the search went on from the end"
                                                                : "Past the end of the file: the search went on from the top") : "");
    return true;
}

/* Find Next / Find Previous: from where the selection ends or begins, or from the caret */
static bool ec_find_next(ec_app *a, bool backward) {
    ec_document *d = ec_shown_doc(a);
    size_t x, y;
    if (!d) return false;
    if (ec_view_has_sel(&d->view)) {
        ec_view_sel(&d->view, &x, &y);
        return ec_find_from(a, backward ? x : y, backward);
    }
    return ec_find_from(a, d->view.caret, backward);
}

/* Find Next Word / Find Previous Word: the word at the caret is what is looked for */
static bool ec_find_word(ec_app *a, bool backward) {
    ec_document *d = ec_shown_doc(a);
    size_t x, y;
    char *word;
    bool one_line;
    if (!d) return false;
    if (!ec_view_has_sel(&d->view)) ec_view_select_word(&d->view);
    ec_view_sel(&d->view, &x, &y);
    if (y == x || y - x >= sizeof a->find.what) return false;
    word = ec_doc_slice(&d->doc, x, y);
    if (!word) return false;
    one_line = !strchr(word, '\n') && !strchr(word, '\r');
    if (one_line) snprintf(a->find.what, sizeof a->find.what, "%s", word);
    free(word);
    if (!one_line) return false;
    a->find.dirty = true;
    return ec_find_from(a, backward ? x : y, backward);   /* from the word's own ends: the next one, not the word itself */
}

/* Find and Replace: the panel opens (with the row that replaces for
 * Replace). What is selected in the editor, when it is on one line, is what
 * is looked for. */
static void ec_find_show(ec_app *a, bool replace) {
    ec_document *d = ec_shown_doc(a);
    ec_find *f = &a->find;
    f->open = true;
    if (replace) f->replace = true;
    f->focus = true;
    if (d && ec_view_has_sel(&d->view)) {
        size_t x, y;
        ec_view_sel(&d->view, &x, &y);
        if (y > x && y - x < sizeof f->what) {
            char *text = ec_doc_slice(&d->doc, x, y);
            if (text) {
                if (!strchr(text, '\n') && !strchr(text, '\r')) {
                    snprintf(f->what, sizeof f->what, "%s", text);
                    f->dirty = true;
                }
                free(text);
            }
        }
    }
}

bool ec_find_command(ec_app *a, int cmd) {
    switch (cmd) {
    case EC_SEARCH_FIND: ec_find_show(a, false); break;
    case EC_SEARCH_REPLACE: ec_find_show(a, true); break;
    case EC_SEARCH_FIND_NEXT: case EC_SEARCH_FIND_PREVIOUS:
        if (!a->find.matcher.ok && !a->find.what[0]) ec_find_show(a, false);   /* nothing was ever asked for: ask now */
        else ec_find_next(a, cmd == EC_SEARCH_FIND_PREVIOUS);
        break;
    case EC_SEARCH_FIND_NEXT_WORD: case EC_SEARCH_FIND_PREVIOUS_WORD:
        ec_find_word(a, cmd == EC_SEARCH_FIND_PREVIOUS_WORD);
        break;
    default: return false;
    }
    return true;
}

/* ----------------------------------------------------------------- replacing ---- */

/* Replace: what is selected when it is a match, else the next one is only selected (the core says which) */
void ec_find_replace_current(ec_app *a) {
    ec_document *d = ec_shown_doc(a);
    ec_find *f = &a->find;
    int r;
    if (!d || !ec_update(a, d)) {
        if (d) ec_app_statusf(a, "%s", f->matcher.error[0] ? f->matcher.error : "Nothing to look for.");
        return;
    }
    r = ec_view_replace(&d->view, &f->matcher, f->with, strlen(f->with), f->wrap);
    if (r < 0) ec_app_statusf(a, "\"%s\" was not found.", f->what);
    else if (r == 0) ec_app_statusf(a, "The next \"%s\" is selected: Replace again to replace it.", f->what);
    else ec_app_statusf(a, "Replaced with \"%s\".", f->with);
}

void ec_find_replace_every(ec_app *a) {
    ec_document *d = ec_shown_doc(a);
    ec_find *f = &a->find;
    size_t n;
    if (!d || !ec_update(a, d)) {
        if (d) ec_app_statusf(a, "%s", f->matcher.error[0] ? f->matcher.error : "Nothing to look for.");
        return;
    }
    n = ec_view_replace_all(&d->view, &f->matcher, f->with, strlen(f->with), false);
    ec_app_statusf(a, "%lu occurrence%s of \"%s\" replaced%s.", (unsigned long)n, n == 1 ? "" : "s", f->what,
                   d->doc.read_only ? " (the document is read only)" : "");
}

/* Set Marker: a marker on every line with a match */
static void ec_find_set_marker(ec_app *a) {
    ec_document *d = ec_shown_doc(a);
    ec_find *f = &a->find;
    size_t n;
    if (!d || !ec_update(a, d)) return;
    n = ec_doc_mark_lines(&d->doc, &f->matcher);
    ec_app_statusf(a, "Markers set on %lu line%s with \"%s\".", (unsigned long)n, n == 1 ? "" : "s", f->what);
}

/* -------------------------------------------------------------------- the panel ---- */

void ec_find_panel(cui_ctx *ui, ec_app *a) {
    ec_find *f = &a->find;
    ec_document *d = ec_shown_doc(a);
    char count[96];
    int flags;
    bool ok;
    if (!f->open || !d) {
        f->focus = false;
        return;
    }
    ok = ec_update(a, d);
    cui_column(ui, .width = 560, .bg = CUI_COLOR_SURFACE_RAISED, .border = 1, .radius = 6, .pad = 8, .gap = 6, .elevation = CUI_ELEVATION_FLOATING) {
        cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
            flags = cui_input(ui, "find what", f->what, sizeof f->what,
                              .placeholder = "Find what", .autofocus = f->focus, .size = CUI_SIZE_SM, .width = CUI_FILL,
                              .error = ok || !f->what[0] ? NULL : f->matcher.error);
            if (flags & CUI_CHANGED) f->dirty = true;
            if (flags & CUI_SUBMITTED) ec_find_next(a, (cui_key_mods(ui) & CUI_MOD_SHIFT) != 0);   /* Enter finds the next one, Shift+Enter the one before */
            if (cui_button(ui, "Previous", .size = CUI_SIZE_SM, .tooltip = "Find Previous (Shift+F3)", .disabled = !ok)) ec_find_next(a, true);
            if (cui_button(ui, "Find", .size = CUI_SIZE_SM, .tooltip = "Find Next (F3)", .disabled = !ok)) ec_find_next(a, false);
            if (cui_button(ui, "x", .size = CUI_SIZE_SM, .tooltip = "Close (Esc)")) f->open = false;
        }
        if (f->replace) {
            cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                flags = cui_input(ui, "replace with", f->with, sizeof f->with, .placeholder = "Replace with", .size = CUI_SIZE_SM, .width = CUI_FILL);
                (void)flags;
                if (cui_button(ui, "Replace", .size = CUI_SIZE_SM, .tooltip = "Replace the match, then select the next one", .disabled = !ok || d->doc.read_only)) ec_find_replace_current(a);
                if (cui_button(ui, "Replace All", .size = CUI_SIZE_SM, .tooltip = "Replace every match in the document (one undo step)", .disabled = !ok || d->doc.read_only)) ec_find_replace_every(a);
            }
        }
        cui_row(ui, .gap = 12, .align = CUI_ALIGN_CENTER) {
            if (cui_checkbox(ui, "Case sensitive", &f->case_sensitive)) f->dirty = true;
            if (cui_checkbox(ui, "Whole word only", &f->whole_word)) f->dirty = true;
            if (cui_checkbox(ui, "Regular expression", &f->regex)) f->dirty = true;
            if (cui_checkbox(ui, "Wrap at the end of the file", &f->wrap)) f->dirty = true;
            if (cui_button(ui, "Set Marker", .size = CUI_SIZE_SM, .tooltip = "A marker on every line with a match", .disabled = !ok)) ec_find_set_marker(a);
        }
        /* how many there are, and whether the last search had to go round the document */
        count[0] = '\0';
        if (f->what[0] && !f->matcher.ok) snprintf(count, sizeof count, "%s", f->matcher.error);
        else if (f->what[0]) snprintf(count, sizeof count, "%s%s%lu match%s in this document", f->note, f->note[0] ? ".  " : "",
                                      (unsigned long)f->count, f->count == 1 ? "" : "es");
        if (count[0]) cui_text_ex(ui, count, &(cui_text_opts){ .size = 12, .nowrap = true,
                                     .color = f->what[0] && !f->matcher.ok ? CUI_COLOR_TEXT_MUTED : CUI_COLOR_TEXT_MUTED });
    }
    f->focus = false;
}

/* --------------------------------------------------------------- Marker List ---- */

void ec_find_marker_list(cui_ctx *ui, ec_app *a) {
    ec_document *d = ec_shown_doc(a);
    size_t marks[512], n, i;
    int first = 0, last = -1;
    char body[128], title[200], trailing[32];
    if (!a->marker_list_open || !d) return;
    n = ec_doc_markers_get(&d->doc, marks, 512);
    if (a->find.marker_sel >= n) a->find.marker_sel = n ? n - 1 : 0;
    a->dialog_open = true;
    cui_dialog(ui, "Marker List", &a->marker_list_open, .description = "The lines with a marker in this document", .width = 600) {
        if (n == 0) {
            cui_label(ui, "No markers in the document. Set one with Toggle Marker (F9), or with Set Marker in the Find panel.");
        } else {
            cui_virtual_list_begin(ui, "markers", (int)n, 34, (cui_size){ CUI_SIZE_FIXED, 264 }, &first, &last);
            for (i = (size_t)(first > 0 ? first : 0); i < n && (int)i <= last; i++) {
                size_t line = ec_doc_line_of(&d->doc, marks[i]), ls = ec_doc_line_start(&d->doc, line);
                size_t take = ec_doc_line_end(&d->doc, line) - ls;      /* this line's text only, not the next one's */
                size_t len, k;
                if (take > 120) take = 120;
                len = ec_doc_copy(&d->doc, ls, ls + take, body, sizeof body);
                for (k = 0; k < len && k < sizeof body - 1; k++) {   /* the line's text, on one line and without a tab in it */
                    if (body[k] == '\t') body[k] = ' ';
                    else if ((unsigned char)body[k] < 0x20) body[k] = ' ';
                }
                body[len < sizeof body - 1 ? len : sizeof body - 1] = '\0';
                for (k = 0; body[k] == ' '; k++) {}                  /* the indentation is not what the row is for */
                snprintf(title, sizeof title, "%lu   %s", (unsigned long)(line + 1), body + k);
                snprintf(trailing, sizeof trailing, "line %lu", (unsigned long)(line + 1));
                if (cui_list_item(ui, title, .selected = i == a->find.marker_sel, .trailing = trailing)) {
                    a->find.marker_sel = i;
                    ec_view_select(&d->view, ls, ls);                /* the caret goes to the line, and the list closes */
                    a->marker_list_open = false;
                }
            }
            cui_virtual_list_end(ui);
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Clear All Markers", .disabled = n == 0)) {
                ec_doc_markers_clear(&d->doc);
                a->find.marker_sel = 0;
                ec_app_statusf(a, "All markers cleared.");
            }
            if (cui_button(ui, "Close", .variant = CUI_BUTTON_PRIMARY)) a->marker_list_open = false;
        }
    }
}
