/* ec_docopts: the small dialogs of the Document and Search menus that ask for
 * a few settings of the document or a number: Word Wrap Options, Tab/Indent,
 * Go to Line/Offset and Go to Column. Each shows a draft of the document's
 * settings; OK copies the draft to the document, Cancel drops it. The field
 * layout of the two Go To dialogs is not in the EditPlus facts: it is this
 * program's own. */
#include "app/app.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const ec_wrap_methods[] = { "Wrap at window edge", "Wrap after format column number" };
enum { EC_WRAP_COL_MAX = 4096, EC_TAB_MAX = 64 };

/* a whole number written in digits (a sign is allowed), from `lo` to `hi` */
static bool ec__number(const char *text, long lo, long hi, long *out) {
    char *end;
    long n;
    while (*text == ' ' || *text == '\t') text++;
    if (!*text) return false;
    n = strtol(text, &end, 10);
    if (end == text) return false;
    while (*end == ' ' || *end == '\t') end++;
    if (*end || n < lo || n > hi) return false;
    *out = n;
    return true;
}

/* a field meant for one character: empty gives 0 */
static bool ec__one_char(const char *text, char *out) {
    while (*text == ' ' || *text == '\t') text++;
    if (!*text) { *out = 0; return true; }
    if ((unsigned char)text[0] >= 0x80 || text[1]) return false;
    *out = text[0];
    return true;
}

/* ------------------------------------------------------- Word Wrap Options ---- */

void ec_wrap_options_open(ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    ec_wrap method = d->view.wrap == EC_WRAP_OFF ? d->view.wrap_last : d->view.wrap;
    o->wrap_on = d->view.wrap != EC_WRAP_OFF;
    o->wrap_save = d->view.wrap_save;
    o->wrap_method = method == EC_WRAP_COLUMN;
    snprintf(o->wrap_col, sizeof o->wrap_col, "%d", d->view.wrap_col);
    o->error[0] = 0;
    o->generation++;
    o->wrap_open = true;
}

static void ec_wrap_dialog(cui_ctx *ui, ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    bool submit = false;
    long col = 0;
    a->dialog_open = true;
    cui_dialog(ui, "Word Wrap Options", &o->wrap_open, .width = 440) {
        cui_push_id_int(ui, (int)o->generation);   /* the controls are new each time it opens: the field that takes the keyboard at once does so again */
        cui_checkbox(ui, "Enable word wrap", &o->wrap_on);
        cui_checkbox(ui, "Save wrapped lines with CR/LF", &o->wrap_save);
        cui_select(ui, "word wrap method", ec_wrap_methods, 2, &o->wrap_method, .label = "Word wrap method", .width = CUI_FILL);
        int flags = cui_input(ui, "format column number", o->wrap_col, sizeof o->wrap_col,
                              .label = "Format column number", .error = o->error[0] ? o->error : NULL, .width = CUI_FILL);
        if (flags & CUI_CHANGED) o->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->wrap_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->wrap_open || !submit) return;
    if (!ec__number(o->wrap_col, 1, EC_WRAP_COL_MAX, &col)) {
        snprintf(o->error, sizeof o->error, "The format column number is a whole number from 1 to %d.", EC_WRAP_COL_MAX);
        return;
    }
    o->wrap_open = false;
    if (!d) return;
    d->view.wrap_save = o->wrap_save;
    d->view.wrap_col = (int)col;
    ec_view_set_wrap(&d->view, o->wrap_on ? (o->wrap_method ? EC_WRAP_COLUMN : EC_WRAP_WINDOW) : EC_WRAP_OFF);
    if (!o->wrap_on) ec_app_statusf(a, "Word wrap off");
    else ec_app_statusf(a, "Word wrap on, %s", o->wrap_method ? "after the format column" : "at the window edge");
}

/* --------------------------------------------------------------- Tab/Indent ---- */

/* The settings are the file type's: the dialog shows the type of the document (Text when it has none). */
void ec_tab_options_open(ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    const ec_tab_indent *s = ec_file_type_tab_indent(d->file_type);
    o->tab_type = d->file_type < 0 ? 0 : d->file_type;
    snprintf(o->tab_size, sizeof o->tab_size, "%d", s->tab_size);
    o->insert_spaces = s->insert_spaces;
    o->auto_indent = s->auto_indent;
    o->indent_open[0] = s->indent_open;            /* NUL when there is none, which is what the field shows */
    o->indent_open[1] = 0;
    o->indent_close[0] = s->indent_close;
    o->indent_close[1] = 0;
    o->end_statement[0] = s->end_statement;
    o->end_statement[1] = 0;
    o->error[0] = 0;
    o->generation++;
    o->tab_open = true;
}

static void ec_tab_dialog(cui_ctx *ui, ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    bool submit = false;
    long size = 0;
    char open = 0, close = 0, end = 0;
    a->dialog_open = true;
    cui_dialog(ui, "Tab/Indent", &o->tab_open, .width = 440) {
        cui_push_id_int(ui, (int)o->generation);   /* the controls are new each time it opens: the field that takes the keyboard at once does so again */
        int flags = cui_input(ui, "tab size", o->tab_size, sizeof o->tab_size,
                              .label = "Tab size", .error = o->error[0] ? o->error : NULL, .autofocus = true, .width = CUI_FILL);
        if (flags & CUI_CHANGED) o->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_checkbox(ui, "Insert spaces instead of tab", &o->insert_spaces);
        cui_checkbox(ui, "Enable auto indent", &o->auto_indent);
        cui_row(ui, .gap = 8) {
            cui_input(ui, "auto indent open", o->indent_open, sizeof o->indent_open, .label = "Auto indent open", .width = CUI_FILL);
            cui_input(ui, "auto indent close", o->indent_close, sizeof o->indent_close, .label = "Auto indent close", .width = CUI_FILL);
            cui_input(ui, "end of statement", o->end_statement, sizeof o->end_statement, .label = "End of statement", .width = CUI_FILL);
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->tab_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->tab_open || !submit) return;
    if (!ec__number(o->tab_size, 1, EC_TAB_MAX, &size)) {
        snprintf(o->error, sizeof o->error, "The tab size is a whole number from 1 to %d.", EC_TAB_MAX);
        return;
    }
    if (!ec__one_char(o->indent_open, &open) || !ec__one_char(o->indent_close, &close) || !ec__one_char(o->end_statement, &end)) {
        snprintf(o->error, sizeof o->error, "The auto indent characters and the end of statement are one character each, or nothing.");
        return;
    }
    o->tab_open = false;
    {
        ec_tab_indent settings;
        settings.tab_size = (int)size;
        settings.insert_spaces = o->insert_spaces;
        settings.auto_indent = o->auto_indent;
        settings.indent_open = open;
        settings.indent_close = close;
        settings.end_statement = end;
        if (ec_file_type_set_tab_indent(o->tab_type, &settings)) ec_app_tab_indent_changed(a, o->tab_type);
    }
}

/* ---------------------------------------------------------- Go To dialogs ---- */

void ec_go_line_open(ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    o->go_line[0] = 0;
    o->error[0] = 0;
    o->generation++;
    o->go_line_open = true;
}

void ec_go_column_open(ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    o->go_column[0] = 0;
    o->error[0] = 0;
    o->generation++;
    o->go_column_open = true;
}

/* the line at the top of the window, as far down as the window can be filled */
static void ec__show_line(ec_view *v, size_t line) {
    size_t n = ec_doc_line_count(v->doc), top_line, top_row;
    if (!n) return;
    ec_view_rows_move(v, n - 1, ec_view_row_count(v, n - 1) - 1, -(ec_view_visible_lines(v) - 1), &top_line, &top_row);
    if (line > top_line || (line == top_line && top_row)) { v->top_line = top_line; v->top_row = top_row; }   /* as far as the window is filled */
    else ec_view_scroll_to_line(v, line);
}

static void ec_go_line_dialog(cui_ctx *ui, ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    bool submit = false;
    const char *text = o->go_line;
    char note[160];
    long n = 0;
    size_t line = 0;
    bool relative = false;
    a->dialog_open = true;
    cui_dialog(ui, "Go to Line/Offset", &o->go_line_open, .width = 380) {
        cui_push_id_int(ui, (int)o->generation);   /* the controls are new each time it opens: the field that takes the keyboard at once does so again */
        int flags = cui_input(ui, "go to line", o->go_line, sizeof o->go_line,
                              .label = "Line number (+n or -n to go n lines on)", .error = o->error[0] ? o->error : NULL,
                              .autofocus = true, .width = CUI_FILL);
        if (flags & CUI_CHANGED) o->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->go_line_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->go_line_open || !submit || !d) return;
    while (*text == ' ' || *text == '\t') text++;
    relative = *text == '+' || *text == '-';
    if (!ec__number(o->go_line, relative ? -(long)ec_doc_line_count(&d->doc) : 1, (long)ec_doc_line_count(&d->doc), &n)) {
        snprintf(o->error, sizeof o->error, "The document has %lu lines: give a number from 1 to %lu.", (unsigned long)ec_doc_line_count(&d->doc), (unsigned long)ec_doc_line_count(&d->doc));
        return;
    }
    o->go_line_open = false;
    if (relative) {
        long target = (long)ec_view_caret_line(&d->view) + n;
        line = target < 0 ? 0 : target >= (long)ec_doc_line_count(&d->doc) ? ec_doc_line_count(&d->doc) - 1 : (size_t)target;
        snprintf(note, sizeof note, "%+ld lines: line %lu", n, (unsigned long)(line + 1));
    } else {
        line = (size_t)n - 1;
        snprintf(note, sizeof note, "Line %lu", (unsigned long)(line + 1));
    }
    ec_view_move(&d->view, ec_doc_line_start(&d->doc, line), false);
    ec__show_line(&d->view, line);
    ec_app_statusf(a, "%s", note);
}

static void ec_go_column_dialog(cui_ctx *ui, ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    bool submit = false;
    long col = 0;
    a->dialog_open = true;
    cui_dialog(ui, "Go to Column", &o->go_column_open, .width = 380) {
        cui_push_id_int(ui, (int)o->generation);   /* the controls are new each time it opens: the field that takes the keyboard at once does so again */
        int flags = cui_input(ui, "go to column", o->go_column, sizeof o->go_column,
                              .label = "Column number", .error = o->error[0] ? o->error : NULL, .autofocus = true, .width = CUI_FILL);
        if (flags & CUI_CHANGED) o->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->go_column_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->go_column_open || !submit || !d) return;
    if (!ec__number(o->go_column, 1, INT_MAX, &col)) {
        snprintf(o->error, sizeof o->error, "The column number is a whole number from 1 on.");
        return;
    }
    o->go_column_open = false;
    ec_view_move_to_column(&d->view, ec_view_caret_line(&d->view), (int)col - 1, false);
    ec_app_statusf(a, "Column %ld", col);
}

/* ------------------------------------------------------------------- all ---- */

void ec_doc_options_dialogs(cui_ctx *ui, ec_app *a) {
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    if (a->doc_options.wrap_open) ec_wrap_dialog(ui, a, d);
    if (a->doc_options.tab_open) ec_tab_dialog(ui, a);
    if (a->doc_options.go_line_open) ec_go_line_dialog(ui, a, d);
    if (a->doc_options.go_column_open) ec_go_column_dialog(ui, a, d);
}
