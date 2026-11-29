/* Function List uses one regex per file type and indexes the active document. */
#include "app/app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EC_FUNCTION_LIMIT 20000
#define EC_FUNCTION_LINE_MAX 4096
#define EC_FUNCTION_SCAN_LINES 512

const char *ec_function_builtin_pattern(int file_type) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (file_type < 0 || (size_t)file_type >= count) return "";
    const char *syntax = types[file_type].stx;
    if (!syntax) return "";
    if (strcmp(syntax, "python") == 0)
        return "^[ \\t]*(async[ \\t]+)?def[ \\t]+[A-Za-z_][A-Za-z0-9_]*[ \\t]*\\(";
    if (strcmp(syntax, "javascript") == 0 || strcmp(syntax, "php") == 0)
        return "^[ \\t]*(export[ \\t]+)?(default[ \\t]+)?(async[ \\t]+)?function[ \\t]+[A-Za-z_$][A-Za-z0-9_$]*[ \\t]*\\(";
    if (strcmp(syntax, "cpp") == 0 || strcmp(syntax, "java") == 0)
        return "^[ \\t]*[A-Za-z_][A-Za-z0-9_:* &<>]*[ \\t*&]+[A-Za-z_][A-Za-z0-9_:]*[ \\t]*\\([^;]*\\)[ \\t]*[A-Za-z_ &]*\\{?[ \\t]*$";
    if (strcmp(syntax, "shell") == 0)
        return "^[ \\t]*(function[ \\t]+[A-Za-z_][A-Za-z0-9_]*|[A-Za-z_][A-Za-z0-9_]*[ \\t]*\\(\\))[ \\t]*";
    return "";
}

static const ec_function_profile *ec_function_document_profile(const ec_app *a, const ec_document *d) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (!d || d->file_type < 0 || (size_t)d->file_type >= count) return NULL;
    return ec_function_profile_get(&a->prefs, types[d->file_type].name);
}

static const char *ec_function_default(const ec_app *a, const ec_document *d, bool *partial) {
    const ec_function_profile *profile = ec_function_document_profile(a, d);
    *partial = profile && profile->partial;
    return profile ? profile->pattern : ec_function_builtin_pattern(d ? d->file_type : -1);
}

static const char *ec_function_pattern(const ec_app *a, const ec_document *d, bool *partial) {
    if (d && d->function_pattern_override) {
        *partial = d->function_partial;
        return d->function_pattern;
    }
    return ec_function_default(a, d, partial);
}

static ec_document *ec_function_document(ec_app *a) {
    return a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
}

void ec_functions_init(ec_functions *f) {
    ec_row_list_reset(&f->list);
    f->activate = -1;
}

static void ec_functions_clear(ec_functions *f) {
    for (int i = 0; i < f->count; i++) free(f->rows[i].text);
    f->count = f->visible_count = 0;
    f->limited = false;
    f->activate = -1;
}

void ec_functions_free(ec_functions *f) {
    ec_functions_clear(f);
    free(f->rows);
    free(f->visible);
}

static bool ec_function_add(ec_functions *f, size_t line, const char *text, size_t length) {
    if (f->count == EC_FUNCTION_LIMIT) return false;
    if (f->count == f->capacity) {
        int capacity = f->capacity ? f->capacity * 2 : 64;
        if (capacity > EC_FUNCTION_LIMIT) capacity = EC_FUNCTION_LIMIT;
        ec_function_row *rows = realloc(f->rows, (size_t)capacity * sizeof *rows);
        if (!rows) return false;
        f->rows = rows;
        int *visible = realloc(f->visible, (size_t)capacity * sizeof *visible);
        if (!visible) return false;
        f->visible = visible;
        f->capacity = capacity;
    }
    char *copy = malloc(length + 1);
    if (!copy) return false;
    memcpy(copy, text, length);
    copy[length] = 0;
    f->rows[f->count++] = (ec_function_row){ line, copy };
    return true;
}

static unsigned char ec_ascii_lower(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c;
}

static bool ec_function_contains(const char *text, const char *query) {
    if (!*query) return true;
    for (; *text; text++) {
        const char *p = text, *q = query;
        while (*p && *q && ec_ascii_lower((unsigned char)*p) == ec_ascii_lower((unsigned char)*q)) { p++; q++; }
        if (!*q) return true;
    }
    return false;
}

static void ec_functions_filter(ec_functions *f) {
    bool focus = f->list.focus;
    f->visible_count = 0;
    for (int i = 0; i < f->count; i++) {
        if (ec_function_contains(f->rows[i].text, f->filter)) f->visible[f->visible_count++] = i;
    }
    ec_row_list_reset(&f->list);
    f->list.selected = f->visible_count ? 0 : -1;
    f->list.focus = focus && f->visible_count;
    f->list.scroll = f->visible_count > 0;
}

static bool ec_function_line_matches(const ec_document *d, const ec_matcher *matcher, size_t line, size_t length,
                                     char *text, size_t *pos, size_t *match) {
    size_t from = ec_doc_line_start(&d->doc, line);
    ec_doc_copy(&d->doc, from, from + length, text, EC_FUNCTION_LINE_MAX + 1);
    return ec_search_text(matcher, text, length, 0, pos, match, NULL, NULL, 0) && *match != 0;
}

static void ec_functions_prepare(ec_app *a) {
    ec_functions *f = &a->functions;
    const ec_document *d = ec_function_document(a);
    uint64_t serial = d ? d->serial : 0, revision = d ? d->doc.edit_seq : 0;
    bool partial;
    const char *pattern = ec_function_pattern(a, d, &partial);
    if (serial == f->document && revision == f->revision && partial == f->indexed_partial &&
        strcmp(pattern, f->indexed_pattern) == 0) return;

    if (serial != f->document && !f->retain_filter) f->filter[0] = 0;
    f->document = serial;
    f->revision = revision;
    f->indexed_partial = partial;
    snprintf(f->indexed_pattern, sizeof f->indexed_pattern, "%s", pattern);
    ec_functions_clear(f);
    f->scan_line = f->scan_end = 0;
    if (d && *pattern && ec_matcher_init(&f->matcher, f->indexed_pattern, strlen(f->indexed_pattern), true, false, true))
        f->scan_end = ec_doc_line_count(&d->doc);
    ec_functions_filter(f);
}

/* Add results in document order in short slices so typing and scrolling do
 * not have to wait for a full scan of a large document. */
static void ec_functions_scan(ec_app *a) {
    ec_functions *f = &a->functions;
    if (f->scan_line >= f->scan_end) return;
    const ec_document *d = ec_function_document(a);
    char text[EC_FUNCTION_LINE_MAX + 1];
    clock_t started = clock();
    for (int examined = 0; f->scan_line < f->scan_end && examined < EC_FUNCTION_SCAN_LINES; examined++) {
        if (examined && started != (clock_t)-1 && clock() - started >= CLOCKS_PER_SEC / 100) break;
        size_t line = f->scan_line++, length = ec_view_line_len(&d->view, line), pos, match;
        if (!length) continue;
        if (length > EC_FUNCTION_LINE_MAX) { f->limited = true; continue; }
        if (!ec_function_line_matches(d, &f->matcher, line, length, text, &pos, &match)) continue;
        size_t left = f->indexed_partial ? pos : 0, right = f->indexed_partial ? pos + match : length;
        while (left < right && (text[left] == ' ' || text[left] == '\t')) left++;
        while (right > left && (text[right - 1] == ' ' || text[right - 1] == '\t')) right--;
        if (left == right) continue;
        int index = f->count;
        if (!ec_function_add(f, line, text + left, right - left)) {
            f->limited = true;
            f->scan_line = f->scan_end;
            break;
        }
        if (ec_function_contains(f->rows[index].text, f->filter)) {
            if (!f->visible_count) f->list.selected = 0;
            f->visible[f->visible_count++] = index;
        }
    }
}

static void ec_function_jump(ec_app *a, size_t line) {
    ec_document *d = ec_function_document(a);
    if (!d) return;
    size_t pos = ec_doc_line_start(&d->doc, line), end = pos + ec_view_line_len(&d->view, line);
    while (pos < end && (ec_doc_char(&d->doc, pos) == ' ' || ec_doc_char(&d->doc, pos) == '\t')) pos++;
    ec_view_select(&d->view, pos, pos);
    ec_view_center(&d->view);
    a->functions.list.owner = 0;
    a->functions.list.focus = false;
    a->editor_focus_request = true;
}

void ec_functions_focus(ec_app *a) {
    ec_functions *f = &a->functions;
    ec_functions_prepare(a);
    ec_functions_scan(a);
    if (f->visible_count) f->list.focus = f->list.scroll = true;
    else f->focus_filter = true;
}

void ec_functions_command(ec_app *a, int command) {
    ec_document *d = ec_function_document(a);
    ec_functions *f = &a->functions;
    if (!d) return;
    if (command == EC_DOC_FUNCTION_PATTERN) {
        f->draft_document = d->serial;
        const char *pattern = ec_function_pattern(a, d, &f->draft_partial);
        snprintf(f->draft_pattern, sizeof f->draft_pattern, "%s", pattern);
        f->dialog_generation++;
        f->error[0] = 0;
        f->dialog_open = true;
        return;
    }
    bool partial;
    const char *pattern = ec_function_pattern(a, d, &partial);
    ec_matcher matcher;
    bool next = command == EC_SEARCH_NEXT_FUNCTION;
    if (*pattern && ec_matcher_init(&matcher, pattern, strlen(pattern), true, false, true)) {
        size_t line = ec_view_caret_line(&d->view), count = ec_doc_line_count(&d->doc);
        char text[EC_FUNCTION_LINE_MAX + 1];
        while (next ? line + 1 < count : line > 0) {
            line = next ? line + 1 : line - 1;
            size_t length = ec_view_line_len(&d->view, line), pos, match;
            if (length && length <= EC_FUNCTION_LINE_MAX &&
                ec_function_line_matches(d, &matcher, line, length, text, &pos, &match)) {
                ec_function_jump(a, line);
                return;
            }
        }
    }
    ec_app_statusf(a, "%s", next ? "No next function." : "No previous function.");
}

void ec_functions_key(ec_app *a, int key) {
    ec_functions *f = &a->functions;
    if (key == CUI_KEY_ENTER) f->activate = f->list.selected;
    else if (key == CUI_KEY_ESCAPE) {
        f->list.owner = 0;
        f->list.focus = false;
        a->editor_focus_request = true;
    } else if (key == CUI_KEY_UP || key == CUI_KEY_DOWN) {
        int row = f->list.selected + (key == CUI_KEY_UP ? -1 : 1);
        if (row >= 0 && row < f->visible_count) {
            f->list.selected = row;
            f->list.focus = f->list.scroll = true;
        }
    }
}

void ec_functions_pending(ec_app *a) {
    ec_functions *f = &a->functions;
    if (f->dialog_pending) {
        ec_document *d = ec_function_document(a);
        f->dialog_pending = false;
        if (d && d->serial == f->draft_document) {
            snprintf(d->function_pattern, sizeof d->function_pattern, "%s", f->draft_pattern);
            bool partial;
            const char *pattern = ec_function_default(a, d, &partial);
            d->function_pattern_override = strcmp(f->draft_pattern, pattern) != 0 || f->draft_partial != partial;
            d->function_partial = f->draft_partial;
        }
        a->editor_focus_request = true;
    }
    if (f->activate >= 0) {
        ec_functions_prepare(a); /* an edit or tab change can invalidate a queued row */
        int row = f->activate;
        f->activate = -1;
        if (a->side.show && a->side.page == EC_SIDE_FUNCTIONS && row >= 0 && row < f->visible_count)
            ec_function_jump(a, f->rows[f->visible[row]].line);
    }
}

void ec_functions_panel(cui_ctx *ui, ec_app *a) {
    ec_functions *f = &a->functions;
    ec_functions_prepare(a);
    ec_functions_scan(a);
    bool scanning = f->scan_line < f->scan_end;
    if (scanning) cui_request_redraw(ui);
    int flags = cui_input(ui, "function filter", f->filter, sizeof f->filter, .label = "Filter functions",
                          .clearable = true, .size = CUI_SIZE_SM, .width = CUI_FILL, .autofocus = f->focus_filter);
    f->focus_filter = false;
    if (flags & CUI_CHANGED) ec_functions_filter(f);
    if ((flags & CUI_SUBMITTED) && f->visible_count) f->list.focus = true;
    cui_checkbox(ui, "Retain Filter Text", &f->retain_filter);
    if (f->limited) cui_text(ui, "Some results were omitted.", .color = CUI_COLOR_TEXT_MUTED);
    if (!f->visible_count) {
        const char *note = scanning ? "Scanning for functions…" :
                           !f->indexed_pattern[0] ? "No function pattern for this document." :
                           f->count ? "No matching functions." : "No functions found.";
        cui_text(ui, note, .color = CUI_COLOR_TEXT_MUTED);
    }
    float height = cui_get_rect(ui, cui_make_id(ui, "function entries")).h;
    int first, last;
    ec_row_list_scroll(ui, &f->list, "function entries", height);
    cui_virtual_list_begin(ui, "function entries", f->visible_count, EC_LIST_ROW, CUI_FILL, &first, &last);
    for (int i = first; i < last; i++) {
        const ec_function_row *row = &f->rows[f->visible[i]];
        char label[EC_FUNCTION_LINE_MAX + 32];
        snprintf(label, sizeof label, "%zu  %s", row->line + 1, row->text);
        if (ec_row_list_item(ui, &f->list, i, label, NULL)) f->activate = i;
        if (cui_last_hovered(ui)) cui_tooltip(ui, label);
    }
    cui_virtual_list_end(ui);
}

void ec_functions_dialog(cui_ctx *ui, ec_app *a) {
    ec_functions *f = &a->functions;
    if (!f->dialog_open) return;
    a->dialog_open = true;
    bool submit = false;
    cui_dialog(ui, "Function Pattern", &f->dialog_open, .width = 500) {
        cui_push_id_int(ui, (int)f->dialog_generation);
        int flags = cui_input(ui, "function pattern", f->draft_pattern, sizeof f->draft_pattern,
                              .label = "Function pattern regular expression", .error = f->error[0] ? f->error : NULL,
                              .autofocus = true, .width = CUI_FILL);
        cui_pop_id(ui);
        if (flags & CUI_CHANGED) f->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_checkbox(ui, "Partial display", &f->draft_partial);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Default")) {
                const char *pattern = ec_function_default(a, ec_function_document(a), &f->draft_partial);
                snprintf(f->draft_pattern, sizeof f->draft_pattern, "%s", pattern);
                f->error[0] = 0;
                f->dialog_generation++;
            }
            if (cui_button(ui, "Cancel")) f->dialog_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
    }
    if (f->dialog_open && submit) {
        ec_matcher matcher;
        if (!f->draft_pattern[0] || ec_matcher_init(&matcher, f->draft_pattern, strlen(f->draft_pattern), true, false, true)) {
            f->dialog_open = false;
            f->dialog_pending = true;
        } else snprintf(f->error, sizeof f->error, "%s", matcher.error);
    }
}
