/* ec_docopts: the small dialogs of the Document, Search, File and Tools menus
 * that ask for a few settings, a number or a name: Word Wrap Options,
 * Tab/Indent, Go to Line/Offset, Go to Column, Sort, Change File Format, the
 * Encoding dialog (Reload As, Convert Encoding), Rename, Delete File and More
 * Recent Files. Each shows a draft; OK copies the draft to the document or
 * the file, Cancel drops it. The fields are those of the EditPlus dialogs
 * where the facts have them (docs/附录 A); the layouts are this program's
 * own, and so are the Rename and Delete File dialogs and the layout of the
 * two Go To dialogs. */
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
    d->wrap_override = true;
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
                              .label = "Tab size", .error = o->error[0] ? o->error : NULL, .autofocus = true, .select_all = true, .width = CUI_FILL);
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

/* ------------------------------------------------------- Set Column Marker ---- */

/* The markers are the file type's, as Tab/Indent is (docs/附录 A §5: Marker
 * 1 - 20, Show markers). The layout is ours: four fields to a row. */
void ec_markers_open(ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    bool show;
    const int *columns = ec_file_type_column_markers(d->file_type, &show);
    o->marker_type = d->file_type < 0 ? 0 : d->file_type;
    o->marker_show = show;
    for (int i = 0; i < EC_TYPE_MARKER_MAX; i++) snprintf(o->marker_col[i], sizeof o->marker_col[i], "%d", columns[i]);
    o->error[0] = 0;
    o->generation++;
    o->markers_open = true;
}

static void ec_markers_dialog(cui_ctx *ui, ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    bool submit = false;
    a->dialog_open = true;
    cui_dialog(ui, "Set Column Marker", &o->markers_open, .width = 440) {
        cui_push_id_int(ui, (int)o->generation);   /* the controls are new each time it opens: the field that takes the keyboard at once does so again */
        for (int row = 0; row < EC_TYPE_MARKER_MAX; row += 4) {
            cui_row(ui, .gap = 8) {
                for (int i = row; i < row + 4; i++) {
                    char label[24];
                    int flags;
                    snprintf(label, sizeof label, "Marker %d", i + 1);
                    flags = cui_input(ui, label, o->marker_col[i], sizeof o->marker_col[i],
                                      .label = label, .autofocus = i == 0, .select_all = i == 0, .width = CUI_FILL);
                    if (flags & CUI_CHANGED) o->error[0] = 0;
                    if (flags & CUI_SUBMITTED) submit = true;
                }
            }
        }
        if (o->error[0]) cui_text(ui, o->error, .color = CUI_COLOR_DANGER);   /* under the grid: a field of it is too narrow for the reason */
        cui_checkbox(ui, "Show markers", &o->marker_show);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->markers_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->markers_open || !submit) return;
    {
        int columns[EC_TYPE_MARKER_MAX], count = 0;
        size_t n;
        const ec_file_type *types = ec_file_types(&n);
        const char *name = o->marker_type >= 0 && (size_t)o->marker_type < n ? types[o->marker_type].name : "Text";
        for (int i = 0; i < EC_TYPE_MARKER_MAX; i++) {
            long col = 0;
            if (!ec__number(o->marker_col[i], 0, EC_TYPE_COLUMN_MAX, &col)) {   /* nothing is 0 */
                snprintf(o->error, sizeof o->error, "Marker %d: a column number from 1 to %d, or nothing.", i + 1, EC_TYPE_COLUMN_MAX);
                return;
            }
            columns[i] = (int)col;
            if (col) count++;
        }
        o->markers_open = false;
        if (ec_file_type_set_column_markers(o->marker_type, columns, o->marker_show))
            ec_app_statusf(a, "%d column marker%s for the %s type%s.", count, count == 1 ? "" : "s", name, o->marker_show ? "" : ", hidden");
    }
}

/* ---------------------------------------------------------- Go To dialogs ---- */

/* Search > Go To > Go to Line/Offset; in the Hex Viewer the number is an offset in the bytes */
void ec_go_line_open(ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    o->go_offset = ec_hex_on(a);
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

/* a byte offset: digits, or 0x and hexadecimal digits (the Hex Viewer's Go to) */
static bool ec__offset(const char *text, unsigned long long *out) {
    char *end;
    int base = 10;
    while (*text == ' ' || *text == '\t') text++;
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) { base = 16; text += 2; }
    if (!*text || *text == '-' || *text == '+') return false;
    *out = strtoull(text, &end, base);
    if (end == text) return false;
    while (*end == ' ' || *end == '\t') end++;
    return !*end;
}

static void ec_go_line_dialog(cui_ctx *ui, ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    bool submit = false, offset = o->go_offset;
    const char *text = o->go_line;
    char note[160];
    long n = 0;
    unsigned long long at = 0;
    size_t line = 0;
    bool relative = false;
    a->dialog_open = true;
    cui_dialog(ui, offset ? "Go to Offset" : "Go to Line/Offset", &o->go_line_open, .width = 380) {
        cui_push_id_int(ui, (int)o->generation);   /* the controls are new each time it opens: the field that takes the keyboard at once does so again */
        int flags = cui_input(ui, "go to line", o->go_line, sizeof o->go_line,
                              .label = offset ? "Byte offset (a number, or 0x and hexadecimal digits)" : "Line number (+n or -n to go n lines on)",
                              .error = o->error[0] ? o->error : NULL, .autofocus = true, .width = CUI_FILL);
        if (flags & CUI_CHANGED) o->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->go_line_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->go_line_open || !submit || !d) return;
    if (offset) {                                     /* the Hex Viewer: where the cursor goes in the bytes */
        if (!ec__offset(o->go_line, &at)) {
            snprintf(o->error, sizeof o->error, "The offset is a number of bytes: digits, or 0x and hexadecimal digits.");
            return;
        }
        o->go_line_open = false;
        ec_hex_goto(a, at);
        return;
    }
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

/* ----------------------------------------------------------------- Sort ---- */

enum { EC_SORT_COL_MAX = 2000 };   /* Starting column #, the range EditPlus gives */

void ec_sort_open(ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    if (!o->sort_column[0]) snprintf(o->sort_column, sizeof o->sort_column, "1");
    o->sort_all = false;                            /* of this opening only: sorting every document is not a setting to carry over */
    o->error[0] = 0;
    o->generation++;
    o->sort_open = true;
}

/* one document: its selected lines, or all of them */
static bool ec__sort_document(ec_document *d, const ec_sort *s) {
    if (d->doc.read_only || !ec_view_sort_lines(&d->view, s)) return false;
    ec_view_ensure_visible(&d->view);               /* the caret went to the start of the sorted lines */
    return true;
}

static void ec_sort_dialog(cui_ctx *ui, ec_app *a) {
    static bool never = false;                      /* Locale sensitive: the core compares code points, by no locale */
    ec_doc_options *o = &a->doc_options;
    bool submit = false;
    ec_sort s;
    long col = 1;
    int sorted = 0, writable = 0;
    a->dialog_open = true;
    cui_dialog(ui, "Sort", &o->sort_open, .width = 400) {
        cui_push_id_int(ui, (int)o->generation);    /* the controls are new each time it opens */
        cui_row(ui, .gap = 16) {
            cui_radio(ui, "Ascending", &o->sort_order, 0);
            cui_radio(ui, "Descending", &o->sort_order, 1);
        }
        int flags = cui_input(ui, "starting column", o->sort_column, sizeof o->sort_column,
                              .label = "Starting column #", .error = o->error[0] ? o->error : NULL, .autofocus = true, .select_all = true, .width = CUI_FILL);
        if (flags & CUI_CHANGED) o->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_checkbox(ui, "Case sensitive", &o->sort_case);
        cui_checkbox(ui, "Remove duplicates", &o->sort_unique);
        cui_checkbox(ui, "Locale sensitive", &never, .disabled = true);
        cui_checkbox(ui, "Numeric sort", &o->sort_numeric);
        cui_checkbox(ui, "Sort all open files", &o->sort_all);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->sort_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->sort_open || !submit) return;
    if (o->sort_column[0] && !ec__number(o->sort_column, 1, EC_SORT_COL_MAX, &col)) {
        snprintf(o->error, sizeof o->error, "The starting column is a whole number from 1 to %d, or nothing.", EC_SORT_COL_MAX);
        return;
    }
    o->sort_open = false;
    memset(&s, 0, sizeof s);
    s.descending = o->sort_order == 1;
    s.case_sensitive = o->sort_case;
    s.unique = o->sort_unique;
    s.numeric = o->sort_numeric;
    s.column = (int)col;
    for (int i = 0; i < a->count; i++) {
        if (!o->sort_all && i != a->active) continue;
        if (a->docs[i].doc.read_only) continue;
        writable++;
        if (ec__sort_document(&a->docs[i], &s)) sorted++;
    }
    if (!writable) ec_app_statusf(a, "Nothing to sort: the document can only be read.");
    else if (!sorted) ec_app_statusf(a, o->sort_all ? "The documents are in order already." : "The lines are in order already.");
    else if (o->sort_all) ec_app_statusf(a, "Sorted %d of %d document%s.", sorted, writable, writable == 1 ? "" : "s");
    else ec_app_statusf(a, "Sorted%s.", o->sort_unique ? ", duplicates removed" : "");
}

/* ----------------------------------------------------- Change File Format ---- */

void ec_format_open(ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    o->format_eol = d->doc.eol == EC_EOL_CR ? 2 : d->doc.eol == EC_EOL_LF ? 1 : 0;
    o->generation++;
    o->format_open = true;
}

static void ec_format_dialog(cui_ctx *ui, ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    bool submit = false;
    a->dialog_open = true;
    cui_dialog(ui, "Change File Format", &o->format_open, .description = "The line breaks of the document, and so of the file it is saved as", .width = 400) {
        cui_push_id_int(ui, (int)o->generation);
        cui_radio(ui, "PC (Windows)", &o->format_eol, 0);
        cui_radio(ui, "UNIX", &o->format_eol, 1);
        cui_radio(ui, "Mac", &o->format_eol, 2);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->format_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->format_open || !submit || !d) return;
    o->format_open = false;
    ec_app_set_eol(a, d, o->format_eol == 1 ? EC_EOL_LF : o->format_eol == 2 ? EC_EOL_CR : EC_EOL_CRLF);
}

/* ------------------------------------------------------ Encoding dialog ---- */

const ec_enc ec_encoding_choices[] = { EC_ENC_UTF8, EC_ENC_UTF8_BOM, EC_ENC_UTF16LE, EC_ENC_UTF16BE, EC_ENC_SYSTEM };   /* app.h counts them */

/* The Encoding dialog (docs/附录 A §5.16), for Reload As and for Convert Encoding */
void ec_encoding_open(ec_app *a, ec_document *d, bool reload) {
    ec_doc_options *o = &a->doc_options;
    o->encoding_reload = reload;
    o->encoding_index = 0;
    if (d) for (int i = 0; i < EC_ENCODING_CHOICES; i++) if (ec_encoding_choices[i] == d->doc.enc) o->encoding_index = i;
    o->generation++;
    o->encoding_open = true;
}

static void ec_encoding_dialog(cui_ctx *ui, ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    bool reload = o->encoding_reload, submit = false;
    const char *names[EC_ENCODING_CHOICES];
    for (int i = 0; i < EC_ENCODING_CHOICES; i++) names[i] = ec_enc_name(ec_encoding_choices[i]);
    a->dialog_open = true;
    cui_dialog(ui, reload ? "Reload As" : "Convert Encoding", &o->encoding_open,
               .description = reload ? "The document is read again from its file, as this encoding. Changes that were not saved are lost."
                                     : "From now on the document is saved in this encoding. Its text does not change.",
               .width = 420) {
        cui_push_id_int(ui, (int)o->generation);
        cui_select(ui, "encoding", names, EC_ENCODING_CHOICES, &o->encoding_index, .label = "Encoding", .width = CUI_FILL);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->encoding_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->encoding_open || !submit || !d) return;
    o->encoding_open = false;
    if (reload) ec_reload_file(a, a->active, ec_encoding_choices[o->encoding_index]);
    else ec_app_set_encoding(a, d, ec_encoding_choices[o->encoding_index]);
}

/* Convert Encoding Multiple: the open documents are listed, ticked; the ticked
 * ones take the encoding chosen below. The layout is our own: the manual says
 * only that it converts several documents. */
void ec_encoding_multi_open(ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    o->multi_count = a->count < EC_ENCODING_MULTI_MAX ? a->count : EC_ENCODING_MULTI_MAX;
    for (int i = 0; i < o->multi_count; i++) o->multi_checked[i] = true;
    o->encoding_index = 0;
    if (d) for (int i = 0; i < EC_ENCODING_CHOICES; i++) if (ec_encoding_choices[i] == d->doc.enc) o->encoding_index = i;
    o->generation++;
    o->multi_open = true;
}

static void ec_encoding_multi_dialog(cui_ctx *ui, ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    bool submit = false;
    const char *names[EC_ENCODING_CHOICES];
    char label[EC_PATH_MAX + 48];
    ec_enc enc;
    int changed = 0, ticked = 0;
    for (int i = 0; i < EC_ENCODING_CHOICES; i++) names[i] = ec_enc_name(ec_encoding_choices[i]);
    a->dialog_open = true;
    cui_dialog(ui, "Convert Encoding Multiple", &o->multi_open,
               .description = "The ticked documents are saved in this encoding from now on. Their text does not change.",
               .width = 480) {
        cui_push_id_int(ui, (int)o->generation);
        if (o->multi_count > 0) {                   /* the list scrolls when there are many documents */
            cui_scroll_begin(ui, &(cui_scroll_opts){ .id = "documents", .width = CUI_FILL, .gap = 2,
                                                     .height = { CUI_SIZE_FIXED, (float)(o->multi_count < 10 ? o->multi_count * 26 : 260) } });
            for (int i = 0; i < o->multi_count; i++) {
                const ec_document *doc = &a->docs[i];
                const char *name = doc->doc.name ? doc->doc.name : "Untitled";
                for (int j = 0; j < i; j++)               /* two documents can share a name: the path then tells them apart */
                    if (a->docs[j].doc.name && strcmp(a->docs[j].doc.name, name) == 0 && doc->doc.path) name = doc->doc.path;
                snprintf(label, sizeof label, "%s%s (%s)", name, doc->doc.modified ? " *" : "", ec_enc_name(doc->doc.enc));
                cui_checkbox(ui, label, &o->multi_checked[i]);
            }
            cui_scroll_end(ui);
        } else cui_label(ui, "No document is open.");
        cui_select(ui, "encoding", names, EC_ENCODING_CHOICES, &o->encoding_index, .label = "Encoding", .width = CUI_FILL);
        cui_dialog_footer(ui) {
            if (o->multi_count > 0 && cui_button(ui, "None")) for (int i = 0; i < o->multi_count; i++) o->multi_checked[i] = false;
            if (o->multi_count > 0 && cui_button(ui, "All")) for (int i = 0; i < o->multi_count; i++) o->multi_checked[i] = true;
            if (cui_button(ui, "Cancel")) o->multi_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->multi_open || !submit) return;
    o->multi_open = false;
    enc = ec_encoding_choices[o->encoding_index];
    for (int i = 0; i < o->multi_count; i++) {      /* as Convert Encoding does for one document */
        if (!o->multi_checked[i]) continue;
        ticked++;
        if (a->docs[i].doc.enc == enc) continue;
        a->docs[i].doc.enc = enc;
        a->docs[i].doc.modified = true;             /* the file changes when the document is saved */
        changed++;
    }
    if (!ticked) ec_app_statusf(a, "No document was ticked.");
    else if (!changed) ec_app_statusf(a, "The documents are saved as %s already", ec_enc_name(enc));
    else ec_app_statusf(a, "%d document%s will be saved as %s", changed, changed == 1 ? "" : "s", ec_enc_name(enc));
}

/* ----------------------------------- Batch changes to the open documents ---- */

/* The rows are a snapshot, not tab indexes. A moved document keeps its tick;
 * one closed or replaced before the next frame is no longer a target. */
static ec_document *ec__multi_doc(ec_app *a, int row) {
    uint64_t serial = a->multi.serial[row];
    if (row < a->count && a->docs[row].serial == serial) return &a->docs[row];
    for (int i = 0; i < a->count; i++) if (a->docs[i].serial == serial) return &a->docs[i];
    return NULL;
}

static bool ec__multi_allowed(const ec_multi *m, const ec_document *d) {
    return d && (!d->doc.read_only || m->cmd == EC_DOC_TYPE_MULTIPLE);
}

void ec_multi_open(ec_app *a, int cmd) {
    ec_multi *m = &a->multi;
    if (m->open || m->pending || a->active < 0 || a->active >= a->count) return;
    const ec_document *d = &a->docs[a->active];
    m->cmd = cmd;
    m->choice = cmd == EC_DOC_FORMAT_MULTIPLE ? (int)d->doc.eol : d->file_type < 0 ? 0 : d->file_type;
    m->count = a->count < EC_MULTI_MAX ? a->count : EC_MULTI_MAX;
    for (int i = 0; i < m->count; i++) {
        m->serial[i] = a->docs[i].serial;
        m->checked[i] = ec__multi_allowed(m, &a->docs[i]);
    }
    a->doc_options.generation++;
    m->open = true;
}

void ec_multi_pending(ec_app *a) {
    ec_multi *m = &a->multi;
    int picked = 0, changed = 0, skipped = 0;
    if (!m->pending) return;
    m->pending = false;
    for (int i = 0; i < m->count; i++) {
        if (!m->checked[i]) continue;
        picked++;
        ec_document *d = ec__multi_doc(a, i);
        if (!ec__multi_allowed(m, d)) { skipped++; continue; }
        if (m->cmd == EC_DOC_TYPE_MULTIPLE) {
            if (d->file_type != m->choice) {
                ec_app_set_file_type(a, d, m->choice);
                if (d->file_type == m->choice) changed++;
            }
            continue;
        }
        ec_view *v = &d->view;
        if (m->cmd == EC_DOC_FORMAT_MULTIPLE) {
            /* Even a document already labelled PC can have mixed line breaks. */
            ec_eol before = d->doc.eol;
            if (!ec_view_set_eol(v, (ec_eol)m->choice)) {
                if (before != d->doc.eol) changed++;   /* no break yet: just the default for new lines */
                continue;
            }
        } else {
            if (!ec_view_expand_all_tabs(v)) continue;
        }
        ec_view_column_clear(v);
        ec_view_select(v, v->caret, v->caret);
        ec_view_ensure_visible(v);
        changed++;
    }
    if (!picked) ec_app_statusf(a, "No document was ticked.");
    else ec_app_statusf(a, "%s: %d of %d updated, %d skipped.", ec_command_info(m->cmd)->label, changed, picked, skipped);
}

void ec_multi_dialog(cui_ctx *ui, ec_app *a) {
    ec_multi *m = &a->multi;
    bool submit = false;
    if (!m->open) return;
    bool format = m->cmd == EC_DOC_FORMAT_MULTIPLE, type = m->cmd == EC_DOC_TYPE_MULTIPLE;
    const char *note = type ? "Change the file type of the ticked documents without changing their text."
                     : format ? "Change all line breaks in the ticked documents. Files are not saved."
                     : "Expand all tabs in each ticked document using its own tab size. Files are not saved.";
    size_t n;
    const ec_file_type *types = ec_file_types(&n);
    a->dialog_open = true;
    cui_dialog(ui, ec_command_info(m->cmd)->label, &m->open, .description = note, .width = 480) {
        cui_push_id_int(ui, (int)a->doc_options.generation);
        if (a->count > EC_MULTI_MAX) cui_label(ui, "Only the first 256 documents are listed.");
        cui_scroll_begin(ui, &(cui_scroll_opts){ .id = "documents", .width = CUI_FILL, .gap = 2,
                                                 .height = { CUI_SIZE_FIXED, (float)(m->count < 10 ? m->count * 26 : 260) } });
        for (int i = 0; i < m->count; i++) {
            const ec_document *d = ec__multi_doc(a, i);
            if (!d) continue;
            const char *name = d->doc.name ? d->doc.name : "Untitled";
            char label[EC_PATH_MAX + EC_FILE_TYPE_NAME_MAX + 32], tabs[32];
            if (d->doc.path) for (int j = 0; j < a->count; j++) {
                const ec_doc *other = &a->docs[j].doc;
                if (other != &d->doc && other->name && !strcmp(other->name, name)) { name = d->doc.path; break; }
            }
            snprintf(tabs, sizeof tabs, "Tab size %d", d->view.tab_size);
            const char *detail = format ? ec_eol_name(d->doc.eol) : !type ? tabs
                               : d->file_type >= 0 && (size_t)d->file_type < n ? types[d->file_type].name : "Text";
            snprintf(label, sizeof label, "%s%s (%s)%s", name, d->doc.modified ? " *" : "", detail, d->doc.read_only ? " [read only]" : "");
            cui_checkbox(ui, label, &m->checked[i], .disabled = !ec__multi_allowed(m, d));
        }
        cui_scroll_end(ui);
        if (format) {
            cui_row(ui, .gap = 16) {
                cui_radio(ui, "PC (Windows)", &m->choice, EC_EOL_CRLF);
                cui_radio(ui, "UNIX", &m->choice, EC_EOL_LF);
                cui_radio(ui, "Mac", &m->choice, EC_EOL_CR);
            }
        } else if (type) {
            const char *names[EC_FILE_TYPE_MAX];
            for (size_t i = 0; i < n; i++) names[i] = types[i].name;
            cui_select(ui, "file type", names, (int)n, &m->choice, .label = "File type", .width = CUI_FILL);
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "None")) for (int i = 0; i < m->count; i++) m->checked[i] = false;
            if (cui_button(ui, "All")) for (int i = 0; i < m->count; i++) m->checked[i] = ec__multi_allowed(m, ec__multi_doc(a, i));
            if (cui_button(ui, "Cancel")) m->open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!m->open || !submit) return;
    m->open = false;
    m->pending = true;
    cui_request_wakeup(ui, 0);
}

/* ----------------------------------------------------------------- Rename ---- */

void ec_rename_open(ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    snprintf(o->rename_name, sizeof o->rename_name, "%s", d->doc.name ? d->doc.name : "");
    o->error[0] = 0;
    o->generation++;
    o->rename_open = true;
}

/* The file is named in a field of its own, not in the description: a path has
 * no blanks to break at, and a long one would carry the dialog's title row
 * past its edge. */
static void ec_rename_dialog(cui_ctx *ui, ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    char path[EC_PATH_MAX];
    bool submit = false;
    a->dialog_open = true;
    snprintf(path, sizeof path, "%s", d && d->doc.path ? d->doc.path : "");
    cui_dialog(ui, "Rename", &o->rename_open, .description = "The file gets the new name in its folder. The document and its changes go with it.", .width = 480) {
        cui_push_id_int(ui, (int)o->generation);
        cui_input(ui, "file", path, sizeof path, .label = "File", .read_only = true, .width = CUI_FILL);
        int flags = cui_input(ui, "new name", o->rename_name, sizeof o->rename_name,
                              .label = "New file name", .error = o->error[0] ? o->error : NULL, .autofocus = true, .select_all = true, .width = CUI_FILL);
        if (flags & CUI_CHANGED) o->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->rename_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!o->rename_open || !submit || !d) return;
    if (!ec_app_rename(a, a->active, o->rename_name, o->error, sizeof o->error)) return;   /* it stays open, with the reason under the field */
    o->rename_open = false;
}

/* ------------------------------------------------------------- Delete File ---- */

void ec_delete_open(ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    (void)d;
    o->generation++;
    o->delete_open = true;
}

static void ec_delete_dialog(cui_ctx *ui, ec_app *a, ec_document *d) {
    ec_doc_options *o = &a->doc_options;
    char path[EC_PATH_MAX];                        /* as in Rename: the file in a field, the question in the description */
    bool go = false;
    a->dialog_open = true;
    snprintf(path, sizeof path, "%s", d && d->doc.path ? d->doc.path : "");
    cui_dialog(ui, "Delete File", &o->delete_open,
               .description = "The file is deleted from the disk. The document closes, and changes that were not saved are lost.", .width = 480) {
        cui_push_id_int(ui, (int)o->generation);
        cui_input(ui, "file", path, sizeof path, .label = "File", .read_only = true, .width = CUI_FILL);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) o->delete_open = false;
            if (cui_button(ui, "Delete", .variant = CUI_BUTTON_DANGER)) go = true;
        }
        cui_pop_id(ui);
    }
    if (!o->delete_open || !go || !d) return;
    o->delete_open = false;
    ec_app_delete_file(a, a->active);
}

/* ------------------------------------------------------ More Recent Files ---- */

void ec_recent_open(ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    o->recent_sel = 0;
    o->generation++;
    o->recent_open = true;
}

static void ec_recent_dialog(cui_ctx *ui, ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    int first = 0, last = -1;
    a->dialog_open = true;
    cui_dialog(ui, "More Recent Files", &o->recent_open, .description = "The files opened lately, the latest first", .width = 640) {
        cui_push_id_int(ui, (int)o->generation);
        if (a->recent_count == 0) {
            cui_label(ui, "No recent files.");
        } else {
            if (o->recent_sel >= a->recent_count) o->recent_sel = 0;
            cui_virtual_list_begin(ui, "recent files", a->recent_count, 30, (cui_size){ CUI_SIZE_FIXED, 300 }, &first, &last);
            for (int i = first > 0 ? first : 0; i < a->recent_count && i <= last; i++) {
                if (cui_list_item(ui, a->recent[i], .selected = i == o->recent_sel)) {
                    o->recent_sel = i;
                    o->recent_goto = i;
                    o->recent_pending = true;   /* opened when the next frame begins, not while this one is drawn */
                    o->recent_open = false;
                }
            }
            cui_virtual_list_end(ui);
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Close", .variant = CUI_BUTTON_PRIMARY)) o->recent_open = false;
        }
        cui_pop_id(ui);
    }
}

/* What a dialog decided while it was drawn, for the start of the next frame. */
void ec_doc_options_pending(ec_app *a) {
    ec_doc_options *o = &a->doc_options;
    if (!o->recent_pending) return;
    o->recent_pending = false;
    if (o->recent_goto >= 0 && o->recent_goto < a->recent_count && a->recent[o->recent_goto]) ec_app_open(a, a->recent[o->recent_goto]);
}

/* ------------------------------------------------------------------- all ---- */

void ec_doc_options_dialogs(cui_ctx *ui, ec_app *a) {
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    if (a->doc_options.wrap_open) ec_wrap_dialog(ui, a, d);
    if (a->doc_options.tab_open) ec_tab_dialog(ui, a);
    if (a->doc_options.markers_open) ec_markers_dialog(ui, a);
    if (a->doc_options.go_line_open) ec_go_line_dialog(ui, a, d);
    if (a->doc_options.go_column_open) ec_go_column_dialog(ui, a, d);
    if (a->doc_options.sort_open) ec_sort_dialog(ui, a);
    if (a->doc_options.format_open) ec_format_dialog(ui, a, d);
    if (a->doc_options.encoding_open) ec_encoding_dialog(ui, a, d);
    if (a->doc_options.multi_open) ec_encoding_multi_dialog(ui, a);
    if (a->doc_options.rename_open) ec_rename_dialog(ui, a, d);
    if (a->doc_options.delete_open) ec_delete_dialog(ui, a, d);
    if (a->doc_options.recent_open) ec_recent_dialog(ui, a);
}
