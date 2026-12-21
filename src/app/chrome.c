/* ec_chrome: the menu bar, the toolbar, the document tabs and the status bar.
 * The menus are the EditPlus menu tree of ec_commands.c, menu by menu, with
 * its submenus. A command that cannot run now shows disabled; one that is a
 * setting shows a check mark when it is on. */
#include "app/app.h"
#include "app/host.h"

#include <stdio.h>
#include <string.h>

#define EC_TABS_MAX 256

static ec_document *ec_shown(ec_app *a) { return a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL; }

/* ------------------------------------------------------- command state ---- */
static bool ec_can_run(ec_app *a, int cmd) {
    const ec_command *info = ec_command_info(cmd);
    ec_document *d = ec_shown(a);
    size_t first, last;
    int left, right;
    bool doc = d != NULL, ro = doc && d->doc.read_only;
    bool sel = doc && (ec_view_has_sel(&d->view) || ec_view_column_range(&d->view, &first, &left, &last, &right));
    if (!info->ready || (doc && ec_app_column_blocks(&d->view, cmd)) || ec_hex_blocks(a, cmd)) return false;
    if (cmd == EC_FILE_SVN_COMPARE_FILES) return true;   /* Either side can come from disk. */
    if (cmd == EC_FILE_USE_GIT_CLI) return !a->git_cli.job && !a->vcs.request;
    if (cmd >= EC_FILE_SVN_UPDATE && cmd <= EC_FILE_SVN_USE_TORTOISESVN)
        return !a->git_cli.job && ec_vcs_can_run(a, cmd);
    if (cmd == EC_TOOLS_SPELL_CHECK) return doc && !d->hex && !a->print.preview && d->doc.len;
    if (cmd >= EC_PROJECT_SELECT && cmd <= EC_PROJECT_FILE) {
        const ec_project *project = ec_projects_active(a);
        if (cmd == EC_PROJECT_INI_FILE) return true;
        if (!project || a->ask != EC_ASK_NONE) return false;
        switch (cmd) {
        case EC_PROJECT_ADD: case EC_PROJECT_REMOVE: return doc && d->doc.path && !d->remote;
        case EC_PROJECT_ADD_ALL: return a->count > 0;
        case EC_PROJECT_NEXT: case EC_PROJECT_PREV: return a->projects.book.count > 1;
        case EC_PROJECT_FILE: case EC_PROJECT_LOAD: case EC_PROJECT_CLOSE: return project->count > 0;
        default: return true;
        }
    }
    switch (cmd) {
    case EC_WINDOW_ALWAYS_ON_TOP: case EC_WINDOW_TRAY_ICON: case EC_WINDOW_SCROLL_SYNC:
    case EC_WINDOW_NEXT_ROW: case EC_WINDOW_PREV_ROW: case EC_FILE_PROPERTIES: case EC_FILE_LOCK_FILES:
    case EC_EDIT_UNDO_REDO_LAST_SAVE:
        return ec_window_can_run(a, cmd);
    case EC_VIEW_CLIPTEXT_WINDOW: case EC_VIEW_GO_CLIPTEXT_LIST: case EC_VIEW_DIRECTORY_WINDOW: case EC_VIEW_GO_SIDE_PANEL:
    case EC_VIEW_GO_DRIVE_LIST: case EC_VIEW_GO_CUSTOM_FILTER:
    case EC_VIEW_FUNCTION_LIST: case EC_SEARCH_GO_FUNCTION_LIST:
    case EC_TOOLS_PREFERENCES: case EC_EDIT_FIXED_COLUMN_PASTE: case EC_EDIT_AUTO_INDENT_ON_PASTE:
    case EC_SEARCH_FIND_IN_FILES: case EC_VIEW_OUTPUT_WINDOW: case EC_VIEW_GO_OUTPUT_WINDOW:
    case EC_FILE_PRINT_SETUP: case EC_VIEW_PRINTER_MIRROR: case EC_VIEW_PRINTER_FONT:
        return true;
    case EC_FILE_PRINT: case EC_FILE_PRINT_DIRECT: return doc;   /* the text is printed, in the Hex Viewer too */
    case EC_FILE_PRINT_PREVIEW: return doc && !d->hex;
    case EC_FILE_PRINT_ALL: return a->count > 0;
    case EC_EDIT_UNDO: return doc && !ro && ec_doc_can_undo(&d->doc);
    case EC_EDIT_REDO: return doc && !ro && ec_doc_can_redo(&d->doc);
    case EC_FILE_NEW_TEMPLATE: return a->prefs.templates.count > 0;
    /* with nothing selected they take the current line, unless Copy on Selection Only is on */
    case EC_EDIT_CUT: return doc && !ro && (sel || !a->copy_on_selection_only);
    case EC_FILE_GO_TO_FILE: return doc || (a->output.show && a->output.list.selected >= 0);
    case EC_EDIT_SELECT_WORD_ALL: return doc;
    case EC_EDIT_COPY_AS_HTML: return doc && ec_view_has_sel(&d->view) && ec_view_word_count(&d->view) <= 1;
    case EC_FILE_OPEN_HEADER: return ec_app_has_header_source(d);
    case EC_EDIT_COPY_URL: return doc;
    case EC_SEARCH_WEB: return doc && a->open_url && !d->hex && !a->print.preview && !a->record.playing;
    case EC_EDIT_COPY: return doc && (sel || !a->copy_on_selection_only);
    case EC_EDIT_INSERT_PAGE_BREAK: return doc && !ro;
    case EC_SEARCH_CTAGS_DEFINITION: return doc && !d->hex && !a->print.preview;
    case EC_SEARCH_CTAGS_CONFIGURE: case EC_SEARCH_CTAGS_CATEGORY: case EC_SEARCH_CTAGS_RUN: return a->tags.config != NULL;
    case EC_EDIT_SUGGEST_TAGS: case EC_EDIT_SUGGEST_CTAGS:
    case EC_EDIT_SUGGEST_CLIPTEXT: case EC_EDIT_SUGGEST_DOCUMENT: case EC_EDIT_SUGGEST_OPEN_FILES: return doc && !ro;
    case EC_EDIT_QUICK_INSERT: return true;
    case EC_DOC_PERMANENT_SETTINGS: case EC_VIEW_HTML_TOOLBAR: return doc;
    case EC_EDIT_HTML_TIDY_HTML: case EC_EDIT_HTML_TIDY_XML:
        return doc && !ro && !d->hex && !a->print.preview && !a->tidy.job && d->doc.len && ec_view_word_count(&d->view) <= 1;
    case EC_DOC_AUTO_COMPLETION: return doc;
    case EC_DOC_FORMAT_MULTIPLE: case EC_DOC_TYPE_MULTIPLE: case EC_EDIT_TABS_TO_SPACES_IN_FILES:
        return a->count > 0;
    case EC_WINDOW_SPLIT: return doc && !d->hex;
    case EC_WINDOW_NEXT_PANE: case EC_WINDOW_PREV_PANE: return doc && d->split;
    case EC_VIEW_URL_HIGHLIGHTING: {                  /* as in EditPlus: not available in a document that syntax highlighting colours */
        ec_lexer lx;
        return !ec_app_lexer(a, d, &lx);
    }
    case EC_EDIT_CUT_APPEND: return sel && !ro;
    case EC_EDIT_COPY_APPEND: return sel;
    case EC_EDIT_INSERT_FILE: return doc && !ro;
    case EC_EDIT_CUT_MARKED_LINES: return doc && !ro && ec_doc_marker_count(&d->doc) > 0;
    case EC_EDIT_COPY_MARKED_LINES: return doc && ec_doc_marker_count(&d->doc) > 0;
    case EC_EDIT_COLUMN_SELECT: case EC_EDIT_BEGIN_END_COLUMN: case EC_EDIT_BEGIN_END_SELECTION:
    case EC_SEARCH_NEXT_FUNCTION: case EC_SEARCH_PREV_FUNCTION: case EC_DOC_FUNCTION_PATTERN:
    case EC_DOC_WORD_WRAP: case EC_DOC_WORD_WRAP_OPTIONS: case EC_DOC_TAB_INDENT:
    case EC_DOC_COLUMN_MARKER_SET: case EC_DOC_COLUMN_MARKER_SHOW: case EC_DOC_COLUMN_MARKER_NEXT: case EC_DOC_COLUMN_MARKER_PREV:
    case EC_VIEW_IN_BROWSER: case EC_VIEW_IN_BROWSER_2: case EC_VIEW_IN_BROWSER_3: case EC_VIEW_IN_BROWSER_4:
    case EC_SEARCH_GO_LINE: case EC_SEARCH_GO_COLUMN: case EC_SEARCH_GO_URL:
        return doc;
    case EC_SEARCH_GO_BACK_ENABLE: case EC_EDIT_EXTEND_NUMBER_SELECTION: return true;
    case EC_SEARCH_GO_BACK: case EC_SEARCH_GO_FORWARD:
        return ec_navigation_available(a, cmd == EC_SEARCH_GO_FORWARD);
    case EC_TOOLS_SUM: return sel && !d->hex;
    case EC_EDIT_JOIN_LINES_SPACES: case EC_EDIT_REVERSE_LINES:
        return doc && !ro && ec_view_word_count(&d->view) <= 1;
    case EC_TOOLS_SORT: case EC_DOC_FORMAT_CHANGE:                   /* they change the text */
        return doc && !ro;
    case EC_DOC_ENCODING_CONVERT: case EC_FILE_SAVE_COPY_AS: case EC_DOC_ENCODING_CONVERT_MULTIPLE:
        return doc;
    case EC_FILE_RENAME: case EC_FILE_DELETE_FILE: case EC_DOC_RELOAD_AS:   /* of the document's file */
        return doc && d->doc.path != NULL;
    case EC_EDIT_SPLIT_LINES: case EC_EDIT_REFORMAT: case EC_EDIT_ALIGN_LEFT: case EC_EDIT_ALIGN_CENTER:
    case EC_EDIT_ALIGN_RIGHT: case EC_EDIT_ALIGN_EQUAL_SIGNS:
        return doc && !ro;
    case EC_EDIT_BASE64_ENCODE: case EC_EDIT_BASE64_DECODE: case EC_EDIT_URL_ENCODE: case EC_EDIT_URL_DECODE:
        return doc && sel && !ro;
    case EC_EDIT_LINE_COMMENT: case EC_EDIT_LINE_COMMENT_INDENT: case EC_EDIT_LINE_UNCOMMENT:
        return doc && !ro && ec_app_comment_prefix(d) != NULL;
    case EC_EDIT_DUPLICATE_CHAR: return doc && !ro && ec_view_caret_line(&d->view) > 0;
    case EC_EDIT_FILL_SELECTION: case EC_EDIT_DUPLICATE_SELECTION: return sel && !ro;
    case EC_EDIT_STRIP_HTML: case EC_EDIT_ANSI_TO_ENTITY: case EC_EDIT_ENTITY_TO_ANSI:
    case EC_EDIT_JSON_BEAUTIFY: case EC_EDIT_JSON_UNESCAPE:
        return doc && !ro && d->doc.len && ec_view_word_count(&d->view) <= 1;
    case EC_EDIT_PASTE_WITH_FILTER: case EC_EDIT_PASTE_AS_COLUMN: return doc && !ro;
    case EC_EDIT_CHAR_CODE: return doc && !ec_view_virtual_cells(&d->view) && d->view.caret < d->doc.len;
    case EC_SEARCH_MARKER_TOGGLE: case EC_SEARCH_MARKER_CLEAR_ALL: case EC_SEARCH_MARKER_INVERT:
    case EC_SEARCH_MARKER_NEXT: case EC_SEARCH_MARKER_PREV: case EC_SEARCH_MARKER_LIST:
    case EC_EDIT_SET_MARKER_DUP_LINES:
        return doc;
    case EC_EDIT_DELETE_MARKED_LINES: return doc && !ro && ec_doc_marker_count(&d->doc) > 0;
    case EC_EDIT_DELETE_UNMARKED_LINES: return doc && !ro && ec_doc_marker_count(&d->doc) < ec_doc_line_count(&d->doc);
    case EC_FILE_SAVE: case EC_FILE_SAVE_AS: case EC_FILE_CLOSE: case EC_DOC_READ_ONLY: case EC_DOC_TYPE_CHANGE:
    case EC_SEARCH_MATCH_BRACE: case EC_SEARCH_SELECT_BRACE: case EC_SEARCH_MATCH_TAG: case EC_SEARCH_SELECT_TAG:
    case EC_SEARCH_FIND: case EC_SEARCH_REPLACE: case EC_SEARCH_FIND_NEXT: case EC_SEARCH_FIND_PREVIOUS:
    case EC_SEARCH_FIND_NEXT_WORD: case EC_SEARCH_FIND_PREVIOUS_WORD:
        return doc;
    case EC_FILE_FTP_UPLOAD: return doc;
    case EC_FILE_FTP_UPLOAD_ALL: return a->count > 0;
    case EC_FILE_FTP_OPEN_REMOTE: return !a->uploads.open && !a->uploads.running && !a->uploads.settings_open;
    case EC_FILE_FTP_SAVE_AS_REMOTE: return doc && !a->uploads.open && !a->uploads.running && !a->uploads.settings_open;
    case EC_DOC_LOG_FILE_WATCH: return doc && d->doc.path;
    case EC_DOC_RELOAD: return doc && d->doc.path && !d->doc.modified;
    case EC_FILE_SAVE_ALL: case EC_FILE_CLOSE_ALL: case EC_FILE_CLOSE_OTHERS: case EC_FILE_SAVE_EXIT:
    case EC_FILE_RELOAD_ALL: case EC_WINDOW_CLOSE_ALL: case EC_WINDOW_LIST:
        return a->count > 0;
    case EC_FILE_RECENT_CLEAR: return a->recent_count > 0;
    case EC_FILE_RECENT_MORE: return a->recent_count > 0;
    case EC_WINDOW_NEXT: case EC_WINDOW_PREV: return a->count > 1;
    case EC_VIEW_FULL_SCREEN: return a->full_screen != NULL && ec_host_can_full_screen();
    case EC_WINDOW_LAST_VISITED: return a->last_active >= 0 && a->last_active < a->count && a->last_active != a->active;
    case EC_WINDOW_1: case EC_WINDOW_2: case EC_WINDOW_3: case EC_WINDOW_4: case EC_WINDOW_5:
    case EC_WINDOW_6: case EC_WINDOW_7: case EC_WINDOW_8: case EC_WINDOW_9:
        return cmd - EC_WINDOW_1 < a->count;
    case EC_VIEW_FOLDING_COLLAPSE: case EC_VIEW_FOLDING_EXPAND: case EC_VIEW_FOLDING_TOGGLE:
    case EC_VIEW_FOLDING_COLLAPSE_LEVEL: case EC_VIEW_FOLDING_EXPAND_LEVEL: case EC_VIEW_FOLDING_COLLAPSE_ALL: case EC_VIEW_FOLDING_EXPAND_ALL:
        return doc;                                   /* they fold the lines of the document shown */
    case EC_TOOLS_RECORD_EXPORT: case EC_TOOLS_RECORD_VIEW: return a->record.n > 0;   /* of what was recorded */
    case EC_TOOLS_RECORD_PLAYBACK: case EC_TOOLS_RECORD_PLAYBACK_MULTIPLE: return doc && a->record.n > 0;
    default: return true;
    }
}

/* the commands that are settings: are they on? */
static bool ec_is_on(ec_app *a, int cmd) {
    ec_document *d = ec_shown(a);
    switch (cmd) {
    case EC_FILE_USE_GIT_CLI: return a->vcs.cli;
    case EC_FILE_SVN_USE_TORTOISEGIT: return !a->vcs.cli && a->vcs.git;
    case EC_FILE_SVN_USE_TORTOISESVN: return !a->vcs.cli && !a->vcs.git;
    case EC_DOC_MONITOR_CLIPBOARD: return a->watch.monitor_clipboard;
    case EC_DOC_LOG_FILE_WATCH: return d && d->log_watch;
    case EC_EDIT_COLUMN_SELECT: return d && ec_view_column_mode(&d->view) == EC_COLUMN_TRACK;
    case EC_EDIT_BEGIN_END_COLUMN: return d && ec_view_column_mode(&d->view) == EC_COLUMN_MARK;
    case EC_EDIT_BEGIN_END_SELECTION: return d && d->view.sticky_select;
    case EC_VIEW_TOOLBAR: return a->show_toolbar;
    case EC_VIEW_USER_TOOLBAR: return a->show_user_toolbar;
    case EC_VIEW_BROWSER_TOOLBAR: return a->show_browser_toolbar;
    case EC_VIEW_HTML_TOOLBAR: return ec_html_toolbar_visible(a);
    case EC_TOOLS_AUTO_RUN_GROUPS: return a->user_tools.auto_enabled;
    case EC_VIEW_STATUS_BAR: return a->show_status_bar;
    case EC_VIEW_CLIPTEXT_WINDOW: return a->side.show && a->side.page == EC_SIDE_CLIPTEXT;
    case EC_VIEW_DIRECTORY_WINDOW: return a->side.show && a->side.page == EC_SIDE_DIRECTORY;
    case EC_VIEW_FUNCTION_LIST: return a->side.show && a->side.page == EC_SIDE_FUNCTIONS;
    case EC_VIEW_OUTPUT_WINDOW: return a->output.show;
    case EC_VIEW_DOCUMENT_TABS: return a->show_tabs;
    case EC_VIEW_LINE_NUMBER: return a->show_line_numbers;
    case EC_VIEW_RULER: return a->show_ruler;
    case EC_EDIT_ALLOW_VIRTUAL_SPACE: return a->allow_virtual_space;
    case EC_EDIT_AUTO_INDENT_ON_PASTE: return a->indent_on_paste;
    case EC_EDIT_FIXED_COLUMN_PASTE: return a->fixed_column_paste;
    case EC_EDIT_QUICK_INSERT: return a->quick_insert;
    case EC_EDIT_EXTEND_NUMBER_SELECTION: return a->extend_number;
    case EC_SEARCH_GO_BACK_ENABLE: return a->navigation.enabled;
    case EC_EDIT_LOCK_INSERT_MODE: return a->lock_insert;
    case EC_EDIT_ALLOW_DRAG_DROP: return a->allow_drag_drop;
    case EC_EDIT_COPY_ON_MOUSE_SELECT: return a->copy_on_mouse_select;
    case EC_EDIT_PASTE_ON_RIGHT_CLICK: return a->paste_on_right_click;
    case EC_EDIT_COPY_ON_SELECTION_ONLY: return a->copy_on_selection_only;
    case EC_VIEW_ZOOM_CTRL_WHEEL: return a->zoom_ctrl_wheel;
    case EC_VIEW_SYNTAX_HIGHLIGHTING: return a->show_syntax;
    case EC_VIEW_BRACE_HIGHLIGHTING: return a->show_brace;
    case EC_VIEW_URL_HIGHLIGHTING: return a->show_url;
    case EC_VIEW_WORD_HIGHLIGHTING: return a->show_word;
    case EC_VIEW_INDENT_GUIDE: return a->show_indent_guide;
    case EC_VIEW_FOLDING_USE: return a->folding;
    case EC_TOOLS_RECORD: return a->record.on;
    case EC_VIEW_WS_TABS: return a->show_ws_tabs;
    case EC_VIEW_WS_SPACES: return a->show_ws_spaces;
    case EC_VIEW_WS_LINE_BREAK: return a->show_ws_break;
    case EC_VIEW_WS_ALL: return a->show_ws_tabs && a->show_ws_spaces && a->show_ws_break;
    case EC_VIEW_FULL_SCREEN: return a->full_screen_on;
    case EC_VIEW_PRINTER_MIRROR: return a->prefs.print.mirror;
    case EC_WINDOW_ALWAYS_ON_TOP: case EC_WINDOW_TRAY_ICON: case EC_WINDOW_SCROLL_SYNC:
    case EC_FILE_LOCK_FILES: case EC_VIEW_CURSOR_INDICATOR: return ec_window_is_on(a, cmd);
    default: break;
    }
    if (!d) return false;
    switch (cmd) {
    case EC_FILE_PRINT_PREVIEW: return a->print.preview;
    case EC_DOC_COLUMN_MARKER_SHOW: {                /* the file type's live setting */
        bool show;
        ec_file_type_column_markers(d->file_type, &show);
        return show;
    }
    case EC_EDIT_HEX_VIEWER: return d->hex;
    case EC_WINDOW_SPLIT: return d->split;
    case EC_DOC_AUTO_INDENT: return d->view.auto_indent;
    case EC_DOC_AUTO_COMPLETION: return d->auto_completion;
    case EC_DOC_WORD_WRAP: return d->view.wrap != EC_WRAP_OFF;
    case EC_DOC_READ_ONLY: return d->doc.read_only;
    case EC_DOC_EOL_PC: return d->doc.eol == EC_EOL_CRLF;
    case EC_DOC_EOL_UNIX: return d->doc.eol == EC_EOL_LF;
    case EC_DOC_EOL_MAC: return d->doc.eol == EC_EOL_CR;
    case EC_DOC_ENC_UTF8: return d->doc.enc == EC_ENC_UTF8;
    case EC_DOC_ENC_UTF8_BOM: return d->doc.enc == EC_ENC_UTF8_BOM;
    case EC_DOC_ENC_UTF16LE: return d->doc.enc == EC_ENC_UTF16LE;
    case EC_DOC_ENC_UTF16BE: return d->doc.enc == EC_ENC_UTF16BE;
    case EC_DOC_ENC_SYSTEM: return d->doc.enc == EC_ENC_SYSTEM;
    default: return false;
    }
}

static void ec_command_item(cui_ctx *ui, ec_app *a, int cmd, const char *label) {
    const char *name = label ? label : ec_command_info(cmd)->label;
    if (cui_menu_item(ui, name, .shortcut = ec_shortcut_display(a, cmd), .checked = ec_is_on(a, cmd), .disabled = !ec_can_run(a, cmd)))
        ec_app_post_command(cmd);
}

/* ------------------------------------------------------------ the menus ---- */
/* A menu whose items the app lists itself: the recent files, the templates,
 * and the open documents in the Window menu. The names live in their own
 * buffers: the interface draws them when the frame is laid out. */
static void ec_dynamic_menu(cui_ctx *ui, ec_app *a, int cmd, const char *label) {
    static char names[EC_RECENT_MAX][EC_PATH_MAX + 24];
    switch (cmd) {
    case EC_FILE_RECENT:
        cui_submenu(ui, label) {
            if (a->recent_count == 0) cui_menu_label(ui, "No recent files");
            for (int i = 0; i < a->recent_count; i++) {
                if (cui_menu_item(ui, a->recent[i])) ec_app_open(a, a->recent[i]);
            }
        }
        break;
    case EC_FILE_NEW_TEMPLATE:
        cui_submenu(ui, label, .disabled = !ec_can_run(a, cmd)) {
            for (int i = 0; i < a->prefs.templates.count; i++) {
                cui_push_id_int(ui, i);
                if (cui_menu_item(ui, a->prefs.templates.entries[i].name)) ec_app_post_template(i);
                cui_pop_id(ui);
            }
        }
        break;
    case EC_DOC_TYPE_CHANGE: {                      /* the file types; the document's is marked */
        size_t n;
        const ec_file_type *types = ec_file_types(&n);
        ec_document *d = ec_shown(a);
        cui_submenu(ui, label, .disabled = d == NULL) {
            for (size_t i = 0; i < n; i++) {
                bool current = d && (d->file_type == (int)i || (d->file_type < 0 && i == 0));
                if (cui_menu_item(ui, types[i].name, .checked = current)) {
                    ec_app_set_file_type(a, d, (int)i);
                    ec_app_statusf(a, "File type: %s", types[i].name);
                }
            }
        }
        break;
    }
    case EC_TOOLS_USER_TOOL_GROUPS:
        cui_submenu(ui, label) {
            for (int i = 0; i < EC_TOOL_GROUPS; i++) {
                cui_push_id_int(ui, i);
                if (cui_menu_item(ui, ec_user_tools_group_name(a, i), .checked = i == ec_user_tools_active_group(a)))
                    ec_app_post_command(EC_TOOLS_USER_TOOL_GROUPS + i);
                cui_pop_id(ui);
            }
            cui_menu_separator(ui);
            ec_command_item(ui, a, EC_TOOLS_AUTO_RUN_GROUPS, NULL);
        }
        break;
    case EC_TOOLS_USER_TOOLS:
        cui_submenu(ui, label) {
            int count = ec_user_tools_count(a);
            if (!count) cui_menu_label(ui, "No tools in this group");
            for (int i = 0; i < count; i++) {
                cui_push_id_int(ui, i);
                ec_command_item(ui, a, EC_TOOLS_USER_TOOLS + i, ec_user_tools_label(a, i));
                cui_pop_id(ui);
            }
        }
        break;
    case EC_WINDOW_1:
        cui_submenu(ui, label) {
            for (int i = 0; i < a->count && i < 9; i++) {
                snprintf(names[i], sizeof names[i], "%d  %s", i + 1, a->docs[i].doc.name ? a->docs[i].doc.name : "Untitled");
                if (cui_menu_item(ui, names[i], .checked = i == a->active)) ec_app_activate(a, i);
            }
        }
        break;
    default:
        break;
    }
}

static void ec_rows(cui_ctx *ui, ec_app *a, const ec_menu *menu, int from, int to);

/* one row of a menu; `end` is where the menu it opens stops, when it opens one */
static void ec_row(cui_ctx *ui, ec_app *a, const ec_menu *menu, int at, int end) {
    const ec_menu_row *row = &menu->rows[at];
    if (row->flags & EC_MF_SEP) cui_menu_separator(ui);
    else if (row->flags & EC_MF_DYNAMIC) ec_dynamic_menu(ui, a, row->cmd, row->label);
    else if (row->flags & EC_MF_SUB) {
        cui_submenu(ui, row->label) { ec_rows(ui, a, menu, at + 1, end); }
    } else ec_command_item(ui, a, row->cmd, row->label);
}

static void ec_rows(cui_ctx *ui, ec_app *a, const ec_menu *menu, int from, int to) {
    for (int i = from; i < to; ) {
        int next = ec_menu_row_end(menu, i);
        ec_row(ui, a, menu, i, next - 1);
        i = next;
    }
}

void ec_menu_bar(cui_ctx *ui, ec_app *a) {
    cui_menu_bar(ui, "menu") {
        for (int i = 0; i < ec_menu_count; i++) {
            if (cui_menu_bar_menu_begin(ui, ec_menus[i].title, NULL)) {
                a->menu_open = true;
                ec_rows(ui, a, &ec_menus[i], 0, ec_menus[i].count);
                cui_menu_bar_menu_end(ui);
            }
        }
    }
}

/* --------------------------------------------------------- the toolbar ---- */
void ec_user_toolbar(cui_ctx *ui, ec_app *a) {
    int count = ec_user_tools_count(a);
    cui_toolbar(ui, "user tools", .style = CUI_TOOLBAR_PLAIN) {
        if (!count && cui_toolbar_button(ui, CUI_ICON_SETTINGS, .label = "Configure User Tools"))
            ec_app_post_command(EC_TOOLS_CONFIGURE_USER_TOOLS);
        for (int i = 0; i < count; i++) {
            char number[8];
            snprintf(number, sizeof number, "%d", i + 1);
            cui_push_id_int(ui, i);
            const char *icon = ec_user_tools_icon(a, i);
            if (cui_toolbar_button(ui, icon, .label = icon ? NULL : number, .tooltip = ec_user_tools_label(a, i),
                                   .shortcut = ec_shortcut_display(a, EC_TOOLS_USER_TOOLS + i)))
                ec_app_post_command(EC_TOOLS_USER_TOOLS + i);
            cui_pop_id(ui);
        }
    }
}

void ec_toolbar(cui_ctx *ui, ec_app *a) {
    int count;
    const ec_toolbar_item *items = ec_toolbar_items(&a->prefs.toolbar, &count);
    ec_document *d = ec_shown(a);
    bool any = false, separator = false;
    cui_toolbar(ui, "standard", .style = CUI_TOOLBAR_PLAIN) {
        for (int i = 0; i < count; i++) {
            int cmd = items[i].command;
            const char *icon = ec_toolbar_icon(cmd);
            separator = separator || items[i].separator;
            if (items[i].hidden || !icon) continue;
            if (any && separator) cui_toolbar_separator(ui);
            any = true;
            separator = false;
            const char *key = ec_shortcut_display(a, cmd);
            bool disabled = !ec_can_run(a, cmd) || (cmd == EC_EDIT_PASTE && d && d->doc.read_only);
            bool on = ec_is_on(a, cmd);
            if (cui_toolbar_button(ui, icon, .label = cmd == EC_FILE_SAVE_ALL ? "All" : NULL,
                                   .tooltip = ec_toolbar_tip(cmd), .shortcut = *key ? key : NULL,
                                   .disabled = disabled, .toggle = on ? &on : NULL))
                ec_app_post_command(cmd);
        }
    }
}

/* ------------------------------------------------------------ the tabs ---- */
void ec_project_tab_menu(cui_ctx *ui, ec_app *a) {
    cui_push_id(ui, "tab project menu");
    cui_menu(ui, "Project", .icon = CUI_ICON_FOLDER, .icon_only = true, .variant = CUI_BUTTON_GHOST, .width = 250) {
        a->menu_open = true;
        for (int i = 0; i < ec_menu_count; i++) if (!strcmp(ec_menus[i].title, "Project"))
            ec_rows(ui, a, &ec_menus[i], 0, ec_menus[i].count);
    }
    cui_context_menu(ui, "project list") {
        a->menu_open = true;
        const ec_project_book *book = &a->projects.book;
        for (int i = 0; i < book->count; i++) {
            cui_push_id_int(ui, i);
            if (cui_menu_item(ui, book->projects[i].name, .checked = i == book->active)) {
                a->projects.select_pending = i + 1;
                cui_request_wakeup(ui, 0);
            }
            cui_pop_id(ui);
        }
    }
    cui_pop_id(ui);
}

/* Both strips share one popup. Match only the actual hit on the press frame,
 * then keep its serial even if the pointer moves or the tabs are reordered. */
static void ec_tab_compare_menu(cui_ctx *ui, ec_app *a, const cui_doc_tab *tabs, int count) {
    const char *menu = "document tab compare";
    cui_id hit = 0;
    uint64_t pressed = 0;
    if (cui_mouse_clicked(ui, CUI_MOUSE_RIGHT)) {
        cui_id hot = cui_hovered_id(ui);
        if (tabs) cui_push_id(ui, "docs");
        for (int i = 0; hot && i < count; i++) {
            char label[40];
            if (!tabs) snprintf(label, sizeof label, "doc-tab-%llu", (unsigned long long)a->docs[i].serial);
            if (hot != cui_make_id(ui, tabs ? tabs[i].title : label)) continue;
            hit = hot;
            pressed = a->docs[i].serial;
            break;
        }
        if (tabs) cui_pop_id(ui);
    }
    if (!cui_context_menu_for_begin(ui, menu, hit)) return;
    a->menu_open = true;
    uint64_t *target = cui_state(ui, cui_make_id(ui, "target"), sizeof *target);
    if (pressed) *target = pressed;
    ec_compare *c = &a->compare;
    const ec_document *doc = ec_compare_tab(a, *target);
    bool same = *target == c->marked;
    bool pairable = doc && !same && ec_compare_tab(a, c->marked);
    bool local = doc && !doc->remote && doc->doc.path && doc->doc.path[0] && strlen(doc->doc.path) < EC_PATH_MAX;
    if (cui_menu_item(ui, "Select for Compare", .disabled = !doc, .checked = same)) {
        c->marked = *target;
        ec_app_statusf(a, "Selected for comparison: %s", doc->doc.name ? doc->doc.name : "Untitled");
    }
    bool pair = cui_menu_item(ui, "Compare with Selected", .disabled = !pairable);
    bool file = cui_menu_item(ui, "Compare with File...", .disabled = !doc);
    bool saved = cui_menu_item(ui, "Compare with Saved Version", .disabled = !local);
    if (pair || file || saved) {
        c->requested[0] = pair ? c->marked : *target;
        c->requested[1] = file ? 0 : *target;
        ec_app_post_command(EC_FILE_SVN_COMPARE_FILES);
        cui_request_wakeup(ui, 0);
    }
    cui_context_menu_end(ui);
}

void ec_doc_tabs(cui_ctx *ui, ec_app *a) {
    if (!ec_layout_tabs_native(&a->prefs.layout)) {
        ec_layout_tabs(ui, a);
        ec_tab_compare_menu(ui, a, NULL, a->count);
        return;
    }
    a->tab_rows.count = 0;                          /* the interface library's strip is one row: no row to go to */
    static cui_doc_tab tabs[EC_TABS_MAX];
    static char titles[EC_TABS_MAX][EC_PATH_MAX + 32];
    int count = a->count < EC_TABS_MAX ? a->count : EC_TABS_MAX, selected = a->active < 0 ? 0 : a->active;
    cui_doc_tabs_result r;
    if (count <= 0) return;
    for (int i = 0; i < count; i++) {
        snprintf(titles[i], sizeof titles[i], "%s##%d", a->docs[i].doc.name ? a->docs[i].doc.name : "Untitled", i);   /* the key after ## tells two tabs with one name apart */
        tabs[i].title = titles[i];
        tabs[i].icon = NULL;
        tabs[i].tooltip = a->docs[i].doc.path ? a->docs[i].doc.path : "Not saved yet";
        tabs[i].dirty = a->docs[i].doc.modified;
    }
    cui_row(ui, .gap = 4, .pad_x = 6, .pad_y = 3, .align = CUI_ALIGN_CENTER) {
        ec_project_tab_menu(ui, a);
        r = cui_doc_tabs(ui, "docs", tabs, count, &selected);
        if (cui_icon_button(ui, CUI_ICON_PLUS, .tooltip = "New document", .shortcut = "Ctrl+N")) ec_app_post_command(EC_FILE_NEW_TEXT);
    }
    ec_tab_compare_menu(ui, a, tabs, count);
    if (r.changed && selected >= 0 && selected < a->count) ec_app_activate(a, selected);
    if (r.close >= 0 && r.close < a->count) ec_app_close_tab(a, r.close);
    if (r.move_from >= 0 && r.move_to >= 0 && r.move_from < a->count && r.move_to < a->count && r.move_from != r.move_to)
        ec_app_move_tab(a, r.move_from, r.move_to);
}

/* ------------------------------------------------------ the status bar ---- */
void ec_status_bar(cui_ctx *ui, ec_app *a) {
    char buf[96];
    ec_document *d = ec_shown(a);
    cui_status_bar(ui, "status") {
        cui_status_bar_text(ui, a->status);
        cui_status_bar_spacer(ui);
        if (a->record.on) cui_status_bar_item(ui, "REC", .tone = CUI_TONE_DANGER, .tooltip = "Keystrokes are being recorded (Tools > Record > Record Keystrokes)");
        if (d) {
            uint32_t cp = 0;
            size_t bytes = d->doc.len;
            snprintf(buf, sizeof buf, "Ln %lu, Col %lu", (unsigned long)(ec_view_caret_line(&d->view) + 1),
                     (unsigned long)(ec_view_caret_col(&d->view) + 1));
            cui_status_bar_item(ui, buf, .tooltip = "The line and the column of the caret");
            snprintf(buf, sizeof buf, "%lu", (unsigned long)ec_doc_line_count(&d->doc));
            cui_status_bar_item(ui, buf, .tooltip = "Lines");
            if (!ec_view_virtual_cells(&d->view) && d->view.caret < d->doc.len) ec_doc_decode(&d->doc, d->view.caret, &cp);
            snprintf(buf, sizeof buf, "%04lX", (unsigned long)cp);
            cui_status_bar_item(ui, buf, .tooltip = "The code of the character at the caret");
            cui_status_bar_item(ui, ec_eol_name(d->doc.eol), .tooltip = "The line breaks of the document");
            cui_status_bar_item(ui, ec_enc_name(d->doc.enc), .tooltip = "The encoding the document is saved as");
            cui_status_bar_item(ui, d->view.overtype ? "OVR" : "INS", .tooltip = "Insert or overtype (Insert)");
            if (d->doc.read_only) cui_status_bar_item(ui, "READ", .tone = CUI_TONE_DANGER, .tooltip = "The document is read only");
            if (bytes < 1024) snprintf(buf, sizeof buf, "%lu bytes", (unsigned long)bytes);
            else if (bytes < 1024 * 1024) snprintf(buf, sizeof buf, "%lu KB", (unsigned long)(bytes / 1024));
            else snprintf(buf, sizeof buf, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
            if (a->prefs.layout.status_file_size) cui_status_bar_item(ui, buf, .tooltip = "The size of the text");
            {                                   /* the file type: the syntax the document is coloured with */
                size_t n;
                const ec_file_type *types = ec_file_types(&n);
                cui_status_bar_item(ui, d->file_type >= 0 && d->file_type < (int)n ? types[d->file_type].name : "Text",
                                    .tooltip = "The file type (Document > File Type > Change File Type)");
            }
        }
    }
}
