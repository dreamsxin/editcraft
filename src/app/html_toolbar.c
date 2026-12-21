/* HTML Toolbar (Appendix A, 4.7). The strip and its overflow menu share the
 * same commands. Only the frame-start handler can edit or ask for a file. */
#include "app/app.h"
#include "app/html_toolbar.h"
#include "core/ec_cliptext.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ec_html_choice {
    const char *name, *body;
} ec_html_choice;

typedef enum ec_html_action { HTML_INSERT, HTML_BROWSE, HTML_IMAGE, HTML_TOGGLE } ec_html_action;
typedef struct ec_html_tool {
    const char *name, *icon, *body;
    const ec_html_choice *choices;
    ec_html_action action;
    bool divider;
} ec_html_tool;

/* ^! is a Cliptext field. ^? is a preceding attribute field, skipped when
 * wrapping text so the selection goes inside the element, never into HREF. */
static const ec_html_choice headings[] = {
    { "Heading 1", "<H1>^!</H1>" }, { "Heading 2", "<H2>^!</H2>" },
    { "Heading 3", "<H3>^!</H3>" }, { "Heading 4", "<H4>^!</H4>" },
    { "Heading 5", "<H5>^!</H5>" }, { "Heading 6", "<H6>^!</H6>" }, { NULL, NULL }
};
static const ec_html_choice lists[] = {
    { "Unordered List", "<UL>\n  <LI>^!</LI>\n  <LI>^!</LI>\n</UL>" },
    { "Ordered List", "<OL>\n  <LI>^!</LI>\n  <LI>^!</LI>\n</OL>" },
    { "Definition List", "<DL>\n  <DT>^!</DT>\n  <DD>^!</DD>\n</DL>" }, { NULL, NULL }
};
static const ec_html_choice controls[] = {
    { "Text Box", "<INPUT TYPE=\"text\" NAME=\"^!\">" },
    { "Form Button", "<INPUT TYPE=\"button\" VALUE=\"^!\" ONCLICK=\"^!\">" },
    { "List Box", "<SELECT NAME=\"^?\">\n  <OPTION>^!</OPTION>\n  <OPTION>^!</OPTION>\n</SELECT>" },
    { "Radio Button", "<INPUT TYPE=\"radio\" NAME=\"^!\" VALUE=\"^!\">" },
    { "Check Box", "<INPUT TYPE=\"checkbox\" NAME=\"^!\" VALUE=\"^!\">" },
    { "Text Area", "<TEXTAREA NAME=\"^?\" ROWS=\"^?\" COLS=\"^?\">^!</TEXTAREA>" },
    { "Reset Button", "<INPUT TYPE=\"reset\" VALUE=\"^!\">" },
    { "Submit Button", "<INPUT TYPE=\"submit\" VALUE=\"^!\">" },
    { "Password", "<INPUT TYPE=\"password\" NAME=\"^!\">" },
    { "Hidden Field", "<INPUT TYPE=\"hidden\" NAME=\"^!\" VALUE=\"^!\">" },
    { "Form Image", "<INPUT TYPE=\"image\" SRC=\"^!\">" }, { NULL, NULL }
};
static const ec_html_choice colors[] = {
    { "Black   #000000", "#000000" }, { "Silver   #C0C0C0", "#C0C0C0" },
    { "Gray   #808080", "#808080" }, { "White   #FFFFFF", "#FFFFFF" },
    { "Maroon   #800000", "#800000" }, { "Red   #FF0000", "#FF0000" },
    { "Purple   #800080", "#800080" }, { "Fuchsia   #FF00FF", "#FF00FF" },
    { "Green   #008000", "#008000" }, { "Lime   #00FF00", "#00FF00" },
    { "Olive   #808000", "#808000" }, { "Yellow   #FFFF00", "#FFFF00" },
    { "Navy   #000080", "#000080" }, { "Blue   #0000FF", "#0000FF" },
    { "Teal   #008080", "#008080" }, { "Aqua   #00FFFF", "#00FFFF" }, { NULL, NULL }
};
static const ec_html_choice characters[] = {
    { "&   Ampersand", "&amp;" }, { "<   Less than", "&lt;" }, { ">   Greater than", "&gt;" },
    { "\"   Quotation mark", "&quot;" }, { "'   Apostrophe", "&#39;" },
    { "Copyright", "&copy;" }, { "Registered", "&reg;" }, { "Trademark", "&trade;" },
    { "Euro", "&euro;" }, { "Pound", "&pound;" }, { "Yen", "&yen;" },
    { "Em dash", "&mdash;" }, { "En dash", "&ndash;" }, { "Ellipsis", "&hellip;" },
    { "Bullet", "&bull;" }, { "Degree", "&deg;" }, { NULL, NULL }
};
#define HTML_ROW2 "  <TR><TD>^!</TD><TD>^!</TD></TR>\n"
#define HTML_ROW3 "  <TR><TD>^!</TD><TD>^!</TD><TD>^!</TD></TR>\n"
static const ec_html_choice tables[] = {
    { "1 x 1", "<TABLE>\n  <TR><TD>^!</TD></TR>\n</TABLE>" },
    { "1 x 2", "<TABLE>\n" HTML_ROW2 "</TABLE>" },
    { "2 x 2", "<TABLE>\n" HTML_ROW2 HTML_ROW2 "</TABLE>" },
    { "2 x 3", "<TABLE>\n" HTML_ROW3 HTML_ROW3 "</TABLE>" },
    { "3 x 2", "<TABLE>\n" HTML_ROW2 HTML_ROW2 HTML_ROW2 "</TABLE>" },
    { "3 x 3", "<TABLE>\n" HTML_ROW3 HTML_ROW3 HTML_ROW3 "</TABLE>" },
    { "Header + 2 rows", "<TABLE>\n  <TR><TH>^!</TH><TH>^!</TH></TR>\n" HTML_ROW2 HTML_ROW2 "</TABLE>" },
    { NULL, NULL }
};
#undef HTML_ROW2
#undef HTML_ROW3
static const ec_html_choice objects[] = {
    { "Object", "<OBJECT DATA=\"^?\" TYPE=\"^?\">^!</OBJECT>" },
    { "PDF", "<OBJECT DATA=\"^?\" TYPE=\"application/pdf\">^!</OBJECT>" },
    { "SVG", "<OBJECT DATA=\"^?\" TYPE=\"image/svg+xml\">^!</OBJECT>" },
    { "Class ID", "<OBJECT CLASSID=\"clsid:^?\">^!</OBJECT>" }, { NULL, NULL }
};

static const ec_html_tool tools[] = {
    { "Browse", CUI_ICON_GLOBE, NULL, NULL, HTML_BROWSE, false },
    { "Bold", CUI_ICON_BOLD, "<B>^!</B>", NULL, HTML_INSERT, true },
    { "Italic", CUI_ICON_ITALIC, "<I>^!</I>", NULL, HTML_INSERT, false },
    { "Underline", CUI_ICON_UNDERLINE, "<U>^!</U>", NULL, HTML_INSERT, false },
    { "Font", CUI_ICON_TYPE, "<FONT SIZE=\"^?\">^!</FONT>", NULL, HTML_INSERT, false },
    { "Color", CUI_ICON_PALETTE, NULL, colors, HTML_INSERT, false },
    { "Non Breaking Space", CUI_ICON_DOT, "&nbsp;", NULL, HTML_INSERT, true },
    { "Break", CUI_ICON_LOG_IN, "<BR>", NULL, HTML_INSERT, false },
    { "Paragraph", CUI_ICON_ALIGN_LEFT, "<P>^!</P>", NULL, HTML_INSERT, false },
    { "Heading", CUI_ICON_HASH, NULL, headings, HTML_INSERT, false },
    { "Image", CUI_ICON_IMAGE, "<IMG SRC=\"^!\" ALT=\"^!\">", NULL, HTML_IMAGE, false },
    { "Anchor", CUI_ICON_LINK, "<A HREF=\"^?\">^!</A>", NULL, HTML_INSERT, false },
    { "Horizontal Ruler", CUI_ICON_MINUS, "<HR>", NULL, HTML_INSERT, false },
    { "Comment", CUI_ICON_MESSAGE_SQUARE, "<!-- ^! -->", NULL, HTML_INSERT, false },
    { "Special Character", CUI_ICON_AT_SIGN, NULL, characters, HTML_INSERT, false },
    { "Table", CUI_ICON_GRID_3X3, NULL, tables, HTML_INSERT, true },
    { "Center", CUI_ICON_TARGET, "<CENTER>^!</CENTER>", NULL, HTML_TOGGLE, false },
    { "Block Quotation", CUI_ICON_CHEVRONS_RIGHT, "<BLOCKQUOTE>^!</BLOCKQUOTE>", NULL, HTML_TOGGLE, false },
    { "Preformatted", CUI_ICON_TERMINAL, "<PRE>^!</PRE>", NULL, HTML_TOGGLE, false },
    { "List", CUI_ICON_LIST, NULL, lists, HTML_INSERT, false },
    { "Script", CUI_ICON_CODE, "<SCRIPT LANGUAGE=\"JavaScript\">\n<!--\n^!\n//-->\n</SCRIPT>", NULL, HTML_INSERT, true },
    { "Applet", CUI_ICON_PACKAGE, "<APPLET CODE=\"^?\" WIDTH=\"^?\" HEIGHT=\"^?\">\n^!\n</APPLET>", NULL, HTML_INSERT, false },
    { "Object", CUI_ICON_BOX, NULL, objects, HTML_INSERT, false },
    { "Form", CUI_ICON_LIST_CHECKS, "<FORM METHOD=POST ACTION=\"^?\">\n^!\n</FORM>", NULL, HTML_INSERT, false },
    { "Form Control", CUI_ICON_SQUARE_CHECK, NULL, controls, HTML_INSERT, false },
    { "Image Map", CUI_ICON_MAP_PIN, "<MAP NAME=\"^!\">\n  <AREA SHAPE=\"^!\" HREF=\"^!\" COORDS=\"^!\" ALT=\"^!\">\n</MAP>", NULL, HTML_INSERT, false },
    { "Frame", CUI_ICON_PANEL_LEFT, "<FRAMESET ROWS=\"^!,^!\" COLS=\"^!,^!\">\n"
        "  <FRAME NAME=\"^!\" SRC=\"^!\" SCROLLING=\"^!\">\n  <FRAME NAME=\"^!\" SRC=\"^!\" SCROLLING=\"^!\">\n</FRAMESET>", NULL, HTML_INSERT, false },
    { "Style", CUI_ICON_SLIDERS_HORIZONTAL, "<STYLE TYPE=\"text/css\" TITLE=\"^?\">\n^!\n</STYLE>", NULL, HTML_INSERT, true },
    { "Div", CUI_ICON_SQUARE, "<DIV ID=\"^?\" CLASS=\"^?\">\n^!\n</DIV>", NULL, HTML_INSERT, false },
    { "Span", CUI_ICON_TAG, "<SPAN CLASS=\"^?\">^!</SPAN>", NULL, HTML_INSERT, false }
};

/* Built-ins keep their identity even when renamed or moved. Custom profiles
 * have no stable number: match them by name, reclaiming deleted names. */
static int html_profile(const ec_document *d, const char **custom) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    int type = d->file_type, id = ec_file_type_builtin_id(type);
    if (type < 0 || (size_t)type >= count) return EC_FILE_TYPE_TEXT;
    if (id < 0) *custom = types[type].name;
    return id;
}

bool ec_html_toolbar_visible(const ec_app *a) {
    if (a->active < 0 || a->active >= a->count) return false;
    const char *name = NULL;
    int id = html_profile(&a->docs[a->active], &name);
    if (id >= 0 && id < EC_FILE_TYPE_BUILTIN_MAX)
        return (id == EC_FILE_TYPE_HTML) != a->html_toolbar.flipped[id];
    for (int i = 0; name && i < EC_FILE_TYPE_CUSTOM_MAX; i++)
        if (!strcmp(a->html_toolbar.custom[i], name)) return true;
    return false;
}

void ec_html_toolbar_toggle(ec_app *a) {
    if (a->active < 0 || a->active >= a->count) return;
    ec_html_toolbar *bar = &a->html_toolbar;
    const char *name = NULL;
    int id = html_profile(&a->docs[a->active], &name);
    if (id >= 0 && id < EC_FILE_TYPE_BUILTIN_MAX) bar->flipped[id] = !bar->flipped[id];
    else if (name) {
        int slot = -1;
        for (int i = 0; i < EC_FILE_TYPE_CUSTOM_MAX; i++) {
            if (!strcmp(bar->custom[i], name)) { bar->custom[i][0] = 0; return; }
            if (!bar->custom[i][0] || ec_file_type_of_name_exact(bar->custom[i]) < 0) slot = i;
        }
        if (slot >= 0) snprintf(bar->custom[slot], sizeof bar->custom[slot], "%s", name);
    }
}

static bool editable(const ec_document *d) {
    return !d->hex && !d->doc.read_only && !ec_view_word_count(&d->view) && ec_view_column_mode(&d->view) == EC_COLUMN_NONE;
}

static void queue_tool(cui_ctx *ui, ec_app *a, const ec_html_tool *tool, const char *body) {
    ec_html_toolbar *bar = &a->html_toolbar;
    const ec_document *d = &a->docs[a->active];
    bar->pending = tool;
    bar->body = body;
    bar->serial = d->serial;
    bar->seq = d->doc.edit_seq;
    bar->anchor = d->view.anchor;
    bar->caret = d->view.caret;
    bar->lower_pane = d->split_active;
    bar->direct_image = (cui_key_mods(ui) & CUI_MOD_SHIFT) != 0;
    cui_request_wakeup(ui, 0);
}

static void choices(cui_ctx *ui, ec_app *a, const ec_html_tool *tool) {
    for (const ec_html_choice *c = tool->choices; c->name; c++)
        if (cui_menu_item(ui, c->name)) queue_tool(ui, a, tool, c->body);
}

/* Keep the pickers as submenus even at narrow widths. The stock toolbar's
 * overflow turns every entry into a single action, losing the picker. */
void ec_html_toolbar_draw(cui_ctx *ui, ec_app *a) {
    if (!ec_html_toolbar_visible(a)) return;
    const ec_document *d = &a->docs[a->active];
    bool locked = !editable(d);
    const cui_theme *theme = cui_theme_get(ui);
    float left = cui_viewport_size(ui).x - 12;  /* plain toolbar padding */
    const float more = theme->control_md + 2;
    size_t count = sizeof tools / sizeof tools[0], i = 0;
    cui_toolbar(ui, "html", .style = CUI_TOOLBAR_PLAIN) {
        for (; i < count; i++) {
            const ec_html_tool *t = &tools[i];
            float width = (t->choices ? theme->control_md : theme->control_sm) + 2 + (t->divider ? 13 : 0);
            if (left < width + (i + 1 < count ? more : 0)) break;
            left -= width;
            if (t->divider) cui_toolbar_separator(ui);
            if (t->choices) {
                cui_push_disabled(ui, locked);
                if (cui_menu_begin(ui, t->name, &(cui_menu_opts){ .icon = t->icon, .icon_only = true,
                                   .variant = CUI_BUTTON_GHOST, .width = 196 })) {
                    a->menu_open = true;
                    choices(ui, a, t);
                    cui_menu_end(ui);
                } else cui_flyout_mark(ui);
                cui_pop_disabled(ui);
            } else if (cui_toolbar_button(ui, t->icon, .tooltip = t->name, .disabled = locked && t->action != HTML_BROWSE)) {
                queue_tool(ui, a, t, t->body);
            }
        }
        if (i < count) {
            cui_menu(ui, "More HTML tools", .icon = CUI_ICON_ELLIPSIS, .icon_only = true, .variant = CUI_BUTTON_GHOST, .width = 220) {
                a->menu_open = true;
                for (size_t j = i; j < count; j++) {
                    const ec_html_tool *t = &tools[j];
                    if (t->choices) {
                        cui_submenu(ui, t->name, .icon = t->icon, .disabled = locked) { choices(ui, a, t); }
                    } else if (cui_menu_item(ui, t->name, .icon = t->icon, .disabled = locked && t->action != HTML_BROWSE)) {
                        queue_tool(ui, a, t, t->body);
                    }
                }
            }
        }
    }
}

/* Toggle only an exact enclosing pair around this selection (or empty
 * caret). Replacing both tags in one edit makes unwrapping atomic. */
static bool toggle_pair(ec_view *v, const char *body) {
    const char *field = strstr(body, "^!");
    size_t before = (size_t)(field - body), after = strlen(field + 2), start, end;
    ec_view_sel(v, &start, &end);
    if (start < before || v->doc->len - end < after) return ec_view_insert_clip(v, body, NULL);
    for (size_t i = 0; i < before; i++)
        if (ec_doc_char(v->doc, start - before + i) != body[i]) return ec_view_insert_clip(v, body, NULL);
    for (size_t i = 0; i < after; i++)
        if (ec_doc_char(v->doc, end + i) != field[2 + i]) return ec_view_insert_clip(v, body, NULL);
    char *text = ec_doc_slice(v->doc, start, end);
    if (!text) return false;
    ec_view_clip_cancel(v);
    ec_doc_set_selection(v->doc, v->anchor, v->caret);
    ec_doc_break_undo(v->doc);
    bool ok = ec_doc_replace(v->doc, start - before, before + end - start + after, text, end - start);
    free(text);
    if (ok) ec_view_select(v, v->anchor - before, v->caret - before);
    return ok;
}

static bool insert_template(ec_view *v, const char *body) {
    if (!strstr(body, "^?")) return ec_view_insert_clip(v, body, NULL);
    bool wrap = ec_view_has_sel(v);
    char *clip = malloc(strlen(body) + 1);
    if (!clip) return false;
    size_t n = 0;
    while (*body) {
        if (body[0] == '^' && body[1] == '?') {
            if (!wrap) { clip[n++] = '^'; clip[n++] = '!'; }
            body += 2;
        } else clip[n++] = *body++;
    }
    clip[n] = 0;
    bool ok = ec_view_insert_clip(v, clip, NULL);
    free(clip);
    return ok;
}

/* The host supplies a general Open dialog. Use a file URL and keep quotes,
 * ampersands and Cliptext escapes in the file name literal. */
static bool insert_image(ec_app *a, ec_view *v) {
    char path[EC_PATH_MAX] = "";
    if (!a->pick_file(a, false, path, sizeof path) || !path[0]) return true;
    char *url = ec_browser_file_url(path);
    if (!url) return false;
    const char prefix[] = "<IMG SRC=\"", suffix[] = "\" ALT=\"^!\">";
    char *clip = malloc(sizeof prefix + strlen(url) * 6 + sizeof suffix);
    if (!clip) { free(url); return false; }
    size_t n = sizeof prefix - 1;
    memcpy(clip, prefix, n);
    for (const char *p = url; *p; p++) {
        const char *escape = *p == '&' ? "&amp;" : *p == '"' ? "%22" : *p == '<' ? "%3C" : *p == '>' ? "%3E" : *p == '^' ? "%5E" : NULL;
        if (escape) { size_t len = strlen(escape); memcpy(clip + n, escape, len); n += len; }
        else clip[n++] = *p;
    }
    memcpy(clip + n, suffix, sizeof suffix);
    bool ok = ec_view_insert_clip(v, clip, NULL);
    free(clip);
    free(url);
    return ok;
}

void ec_html_toolbar_pending(ec_app *a) {
    ec_html_toolbar *bar = &a->html_toolbar;
    const ec_html_tool *tool = bar->pending;
    if (!tool) return;
    bar->pending = NULL;
    if (!ec_html_toolbar_visible(a) || a->print.preview || a->ask != EC_ASK_NONE) return;
    ec_document *d = &a->docs[a->active];
    ec_view *v = &d->view;
    if (d->serial != bar->serial || d->doc.edit_seq != bar->seq || d->split_active != bar->lower_pane ||
        v->anchor != bar->anchor || v->caret != bar->caret) return;
    if (tool->action == HTML_BROWSE) { ec_app_run(a, EC_VIEW_IN_BROWSER); return; }
    if (!editable(d)) return;
    a->editor_focus_request = true;
    bool ok;
    if (tool->action == HTML_IMAGE && !bar->direct_image && a->pick_file) ok = insert_image(a, v);
    else if (tool->action == HTML_TOGGLE) ok = toggle_pair(v, bar->body);
    else ok = insert_template(v, bar->body);
    if (!ok) ec_app_statusf(a, "Could not insert %s.", tool->name);
}
