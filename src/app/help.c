#include "app/app.h"

#include <stdio.h>

static const char ec_issues[] = "https://github.com/dreamsxin/editcraft/issues";

static const struct {
    const char *title, *text;
} ec_topics[] = {
    { "Files and workspace", "Use File > Open to open a document, File > Save to write it, and Window > Window List (F11) to switch among open documents. Preferences > File controls which documents are restored on startup. Files with unsaved changes are confirmed before closing." },
    { "Editing and selections", "Use Edit > Select for word, line and document selections. Edit > Select > Column Select lets you select a rectangle. Use Document > Word-wrap Options for wrapping, or Tab/Indent to configure the file type's indentation." },
    { "Search and replace", "Open Search > Find (Ctrl+F) or Replace (Ctrl+H). F3 goes to the next occurrence. Find in Files (Ctrl+Shift+F) searches a folder and lists matches in Output Window. Open a result to jump to that line." },
    { "File types and encoding", "Use Document > File Type to change the syntax of the current document. Customize extensions and syntax in Tools > Preferences > Settings & Syntax. Reload As reads the disk file in the chosen encoding. Convert Encoding changes the encoding for the next save." },
    { "Keyboard shortcuts", "Menu items show the active shortcut where available. Help > Keyboard Map shows the assigned keys and modifier combinations. Use Tools > Preferences > Keyboard to assign a shortcut or restore its default." },
    { "Watching files and clipboard", "Document > Log File Watch follows external changes to the current file and preserves unsaved edits. Document > Monitor Clipboard appends newly copied text to the active writable document while enabled. Switch either off from the same menu." },
};

static void ec__start_pick(ec_help *h) {
    h->picking = true;
    h->pick_down = h->pick_click = h->pick_cancel = false;
    h->context_menu = -1;
    h->context_command = EC_CMD_NONE;
}

/* Capture before CUI aggregates presses. Even a single down event can move
 * the caret. Only remember the request here, and resolve it in the frame. */
bool ec_help_input(cui_ctx *ui, const cui_input_event *ev, ec_app *a) {
    ec_help *h = &a->help;
    if (!h->picking) {
        /* A shortcut and the following click can arrive in one input batch.
         * Leave the shortcut itself to the normal command queue. */
        if (ev->kind == CUI_INPUT_KEY && ev->down && !a->menu_open && !a->dialog_open && !h->open &&
            (ev->key == CUI_KEY_F1 || a->prefs.shortcuts[EC_HELP_CONTEXT][0]) &&
            ec_shortcut_lookup(&a->prefs, ev->mods, ev->key) == EC_HELP_CONTEXT)
            ec__start_pick(h);
        return false;
    }
    if (ev->kind == CUI_INPUT_FOCUS) {
        if (!ev->focused) h->pick_cancel = true;
        return false;
    }
    if (ev->kind == CUI_INPUT_MOUSE_BUTTON) {
        if (ev->button != CUI_MOUSE_LEFT) {
            if (ev->down) h->pick_cancel = true;
        } else if (ev->down && !h->pick_down && !h->pick_click && !h->context_command) {
            h->pick_down = true;
            h->pick_at = cui_mouse_pos(ui);
        } else if (!ev->down && h->pick_down) {
            h->pick_down = false;
            h->pick_click = true;
        }
        return true;
    }
    if (ev->kind == CUI_INPUT_KEY && ev->down && ev->key != CUI_KEY_NONE) {
        if (ev->key == CUI_KEY_ESCAPE) h->pick_cancel = true;
        else if (!h->pick_down && !h->pick_click && !h->context_command) {
            int cmd = ec_shortcut_lookup(&a->prefs, ev->mods, ev->key);
            if (cmd != EC_HELP_CONTEXT) h->context_command = cmd;
        }
        return true;
    }
    /* Let releases clear held keys and let pointer movement update mouse_pos. */
    return ev->kind == CUI_INPUT_TEXT || ev->kind == CUI_INPUT_SCROLL;
}

void ec_help_open(ec_app *a, int command) {
    ec_help *h = &a->help;
    if (command != EC_HELP_CONTEXT) h->picking = false;
    else if (!h->picking) ec__start_pick(h);
    h->command = command;
    h->topic = 0;
    h->mods = 0;
    h->key = CUI_KEY_NONE;
    h->generation++;
    h->open = true;
}

void ec_help_pending(ec_app *a) {
    if (!a->help.open) a->help.picking = false; /* a queued shortcut may have been declined */
    if (!a->help.open_issue_tracker) return;
    a->help.open_issue_tracker = false;
    if (!cui_app_open_url(ec_issues)) ec_app_statusf(a, "Could not open the issue tracker in your browser.");
}

static void ec__topics(cui_ctx *ui, ec_help *h) {
    const char *titles[sizeof ec_topics / sizeof *ec_topics];
    int count = (int)(sizeof ec_topics / sizeof *ec_topics);
    for (int i = 0; i < count; i++) titles[i] = ec_topics[i].title;
    cui_select(ui, "topic", titles, count, &h->topic, .label = "Topic", .width = CUI_FILL);
    cui_text(ui, ec_topics[h->topic].text);
}

/* Enumerate the bindings actually used by the input hook, including keys that
 * the drawn keyboard cannot display. A user binding takes the place of its
 * command's defaults, including secondary keys and platform aliases. */
static int ec__bindings(const ec_app *a, cui_keymap_binding *out) {
    int overrides[16][CUI_KEY_COUNT] = {0};
    int count = 0;
    for (int cmd = EC_CMD_NONE + 1; cmd < EC_CMD_COUNT; cmd++) {
        int mods, key;
        if (a->prefs.shortcuts[cmd][0] && ec_command_parse_key(a->prefs.shortcuts[cmd], &mods, &key) && !overrides[mods][key])
            overrides[mods][key] = cmd;
    }
    for (int mods = 0; mods < 16; mods++) {
        for (int key = 1; key < CUI_KEY_COUNT; key++) {
            int cmd = overrides[mods][key];
            if (!cmd) {
                cmd = ec_command_lookup(mods, key);
                if (a->prefs.shortcuts[cmd][0]) continue;
            }
            const ec_command *info = ec_command_info(cmd);
            const char *label = info->label;
            if (cmd >= EC_TOOLS_USER_TOOLS && cmd <= EC_TOOLS_USER_TOOL_20)
                label = ec_user_tools_label(a, cmd - EC_TOOLS_USER_TOOLS);
            if (info->ready && label && *label)
                out[count++] = (cui_keymap_binding){ {mods, (cui_key)key}, label, info->kind };
        }
    }
    return count;
}

static void ec__keymap(cui_ctx *ui, ec_app *a) {
    static const char *const categories[] = { "General", "Editing", "View and document" };
    cui_keymap_binding bindings[16 * CUI_KEY_COUNT];
    int rows[16 * CUI_KEY_COUNT], shown = 0, first, last;
    ec_help *h = &a->help;
    int count = ec__bindings(a, bindings);
    cui_keymap_result map = cui_keymap(ui, "keyboard", bindings, count, .width = CUI_FILL,
                                     .categories = categories, .category_count = 3, .mods = &h->mods);
    if (map.clicked != CUI_KEY_NONE) h->key = map.clicked == h->key ? CUI_KEY_NONE : map.clicked;
    if (h->key != CUI_KEY_NONE) {
        cui_row(ui, .gap = 8) {
            cui_label(ui, cui_key_name(h->key));
            if (cui_button(ui, "Show all shortcuts")) h->key = CUI_KEY_NONE;
        }
    }
    for (int i = 0; i < count; i++)
        if (h->key == CUI_KEY_NONE || bindings[i].combo.key == h->key) rows[shown++] = i;
    if (!shown) cui_text(ui, "No shortcuts are assigned to this key.", .color = CUI_COLOR_TEXT_MUTED);
    cui_virtual_list_begin(ui, "shortcuts", shown, 26, CUI_PX(126), &first, &last);
    for (int i = first; i >= 0 && i < last && i < shown; i++) {
        const cui_keymap_binding *binding = &bindings[rows[i]];
        int mods = binding->combo.mods;
        char label[140];
        snprintf(label, sizeof label, "%s%s%s%s%s   %s", mods & CUI_MOD_CTRL ? "Ctrl+" : "",
                 mods & CUI_MOD_ALT ? "Alt+" : "", mods & CUI_MOD_SHIFT ? "Shift+" : "",
                 mods & CUI_MOD_SUPER ? (CUI_MOD_PRIMARY == CUI_MOD_SUPER ? "Cmd+" : "Win+") : "",
                 cui_key_name(binding->combo.key), binding->action);
        cui_text(ui, label, .nowrap = true);
    }
    cui_virtual_list_end(ui);
}

static bool ec__hit(cui_ctx *ui, const char *id, cui_vec2 p) {
    cui_rect r = cui_get_rect(ui, cui_make_id(ui, id));
    return p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h;
}

/* Icon buttons use the tooltip as the scope and the icon as the inner ID.
 * Save All has a visible label, so it is an ordinary button instead. */
static int ec__standard_target(cui_ctx *ui, cui_vec2 p) {
    static const struct { const char *tip, *icon; int cmd; } buttons[] = {
        { "New", CUI_ICON_FILE, EC_FILE_NEW_TEXT }, { "Open", CUI_ICON_FOLDER_OPEN, EC_FILE_OPEN },
        { "Save", CUI_ICON_SAVE, EC_FILE_SAVE }, { "Undo", CUI_ICON_UNDO_2, EC_EDIT_UNDO },
        { "Redo", CUI_ICON_REDO_2, EC_EDIT_REDO }, { "Cut", CUI_ICON_SCISSORS, EC_EDIT_CUT },
        { "Copy", CUI_ICON_COPY, EC_EDIT_COPY }, { "Paste", CUI_ICON_CLIPBOARD, EC_EDIT_PASTE },
        { "Larger font", CUI_ICON_ZOOM_IN, EC_VIEW_FONT_LARGER },
        { "Smaller font", CUI_ICON_ZOOM_OUT, EC_VIEW_FONT_SMALLER }
    };
    cui_push_id(ui, "standard");
    int cmd = ec__hit(ui, "All", p) ? EC_FILE_SAVE_ALL : EC_VIEW_TOOLBAR;
    for (size_t i = 0; i < sizeof buttons / sizeof *buttons; i++) {
        cui_push_id(ui, buttons[i].tip);
        bool hit = ec__hit(ui, buttons[i].icon, p);
        cui_pop_id(ui);
        if (hit) { cmd = buttons[i].cmd; break; }
    }
    cui_pop_id(ui);
    return cmd;
}

/* Test the previous layout, front to back. Never open the live menus: even
 * their dynamic rows can open a file or switch documents immediately. */
static int ec__context_target(cui_ctx *ui, ec_app *a) {
    ec_help *h = &a->help;
    cui_vec2 p = h->pick_at;
    if (a->find_files.show) {
        cui_rect folder = cui_get_rect(ui, cui_make_id(ui, "find files folder"));
        cui_rect find = cui_get_rect(ui, cui_make_id(ui, "Find"));
        if (folder.w && p.x >= folder.x && p.y < find.y + find.h) return EC_SEARCH_FIND_IN_FILES;
    }
    if (a->find.open) {
        cui_rect what = cui_get_rect(ui, cui_make_id(ui, "find what"));
        cui_rect marker = cui_get_rect(ui, cui_make_id(ui, "Set Marker"));
        if (what.w && p.x >= what.x && p.y < marker.y + marker.h)
            return a->find.replace ? EC_SEARCH_REPLACE : EC_SEARCH_FIND;
    }
    if (a->side.show) {
        const char *list = a->side.page == EC_SIDE_CLIPTEXT ? "cliptext entries" :
                           a->side.page == EC_SIDE_FUNCTIONS ? "function entries" : "directory entries";
        cui_rect pages = cui_get_rect(ui, cui_make_id(ui, "side pages"));
        cui_rect rows = cui_get_rect(ui, cui_make_id(ui, list));
        if (ec__hit(ui, "side pages", p) || (p.x >= rows.x && p.x < rows.x + rows.w && p.y >= pages.y && p.y < rows.y + rows.h))
            return a->side.page == EC_SIDE_CLIPTEXT ? EC_VIEW_CLIPTEXT_WINDOW :
                   a->side.page == EC_SIDE_FUNCTIONS ? EC_VIEW_FUNCTION_LIST : EC_VIEW_DIRECTORY_WINDOW;
    }
    if (ec__hit(ui, "menu", p)) {
        cui_push_id(ui, "menu");
        for (int i = 0; i < ec_menu_count; i++) {
            if (ec__hit(ui, ec_menus[i].title, p)) { h->context_menu = i; break; }
        }
        cui_pop_id(ui);
        return h->context_menu < 0 ? EC_HELP_TOPICS : EC_CMD_NONE;
    }
    if (a->show_status_bar && ec__hit(ui, "status", p)) return EC_VIEW_STATUS_BAR;
    if (a->show_tabs && a->count) {
        cui_rect tabs = ec_layout_tabs_native(&a->prefs.layout) ? cui_get_rect(ui, cui_make_id(ui, "docs") ^ 0xD0C7u) :
                                                                cui_get_rect(ui, cui_make_id(ui, "layout document tabs"));
        if (p.y >= tabs.y && p.y < tabs.y + tabs.h) return EC_VIEW_DOCUMENT_TABS;
    }
    if (a->output.show) {
        cui_rect clear = cui_get_rect(ui, cui_make_id(ui, "Clear"));
        if (clear.h && p.y >= clear.y) return EC_VIEW_OUTPUT_WINDOW;
    }
    if (a->print.preview) return EC_FILE_PRINT_PREVIEW;
    if (a->show_toolbar && ec__hit(ui, "standard", p)) return ec__standard_target(ui, p);
    if (a->show_user_toolbar && ec__hit(ui, "user tools", p)) return EC_TOOLS_CONFIGURE_USER_TOOLS;
    if (a->show_browser_toolbar && ec__hit(ui, "browser", p)) return EC_VIEW_BROWSER_TOOLBAR;
    if (ec_html_toolbar_visible(a) && ec__hit(ui, "html", p)) return EC_VIEW_HTML_TOOLBAR;
    if (a->active >= 0 && a->active < a->count) {
        if (a->docs[a->active].hex) return EC_EDIT_HEX_VIEWER;
        if (ec__hit(ui, "editor", p)) return EC_CMD_NONE;
    }
    return EC_HELP_TOPICS;
}

static const char *ec__context_text(int cmd) {
    switch (cmd) {
    case EC_CMD_NONE: return "Click to place the caret or drag to select text. Double-click a word to select it. Use Edit > Select > Column Select for a rectangle, or Search > Go To to jump to a line or column.";
    case EC_FILE_NEW_TEXT: return "Create a blank text document in a new tab. Choose Save to give it a name and a location on disk.";
    case EC_FILE_NEW_HTML: return "Start an HTML document. Use the HTML Toolbar to insert tags and View in Browser to preview the page.";
    case EC_FILE_NEW_TEMPLATE: case EC_FILE_NEW_CONFIGURE_TEMPLATES: return "Start a document from a template. Use Configure Templates to change the files offered under File > New.";
    case EC_FILE_OPEN: return "Choose a file to open in the editor. If its characters look wrong, try Document > Reload As with the original encoding.";
    case EC_FILE_SAVE: return "Write the current document to its file. A new document needs a name and location first. Use Save Copy As to keep the current file name.";
    case EC_FILE_SAVE_ALL: return "Save changes across open documents. Give each untitled document a file name when prompted.";
    case EC_FILE_SAVE_AS: case EC_FILE_SAVE_COPY_AS: return "Save As switches the document to the new file. Save Copy As writes a separate copy and keeps you in the original document.";
    case EC_FILE_CLOSE: case EC_FILE_CLOSE_ALL: case EC_FILE_CLOSE_OTHERS: case EC_WINDOW_CLOSE_ALL: return "Close the selected set of tabs, checking for unsaved changes. Closing a tab does not delete its file.";
    case EC_FILE_SVN_COMPARE_FILES: return "Compare two text documents side by side. Copy a difference in either direction to update the destination tab. You can undo the change there. The file is not saved automatically.";
    case EC_SEARCH_WEB: return "Review the search text before sending it to DuckDuckGo. Confirm to open the search in your browser, or cancel to keep the text local.";
    case EC_FILE_DELETE_FILE: return "Remove the current file from disk after confirmation. Use Close instead if you only want to remove its tab.";
    case EC_FILE_PRINT_PREVIEW: return "Inspect the page layout before printing. Use the preview toolbar to change pages, adjust the zoom or return to editing.";
    case EC_FILE_EXIT: case EC_FILE_EXIT_WITHOUT_WORKSPACE: case EC_FILE_SAVE_EXIT: return "Close the application. Save & Exit saves changes first. Exit without Workspace avoids replacing the saved workspace with the current tabs.";
    case EC_EDIT_UNDO: return "Reverse the last edit in this document. One Undo also reverses an entire Replace All operation.";
    case EC_EDIT_REDO: return "Reapply an edit you undid. Making another edit after Undo starts a new history and discards the redo steps.";
    case EC_EDIT_CUT: return "Move the selection to the clipboard, removing it from the document. Without a selection, Cut can remove the current line unless Copy on Selection Only is on.";
    case EC_EDIT_COPY: return "Copy the selection without removing it. With no selection, Copy can take the current line unless Copy on Selection Only is on.";
    case EC_EDIT_PASTE: return "Insert clipboard text at the caret or replace the selection. For more control, use Edit > Clipboard > Paste with Filter.";
    case EC_EDIT_SELECT_ALL: return "Select the entire document. Typing or pasting will replace the selected text.";
    case EC_EDIT_COLUMN_SELECT: return "Select a rectangular block across lines rather than a continuous range of characters. Press Esc to leave column selection.";
    case EC_EDIT_HEX_VIEWER: return "Inspect the document as bytes, with offsets and character equivalents. Switch off Hex Viewer to edit the text again.";
    case EC_VIEW_TOOLBAR: return "Show or hide the standard toolbar. Its buttons create, open and save files, undo and redo changes, use the clipboard and adjust screen text size.";
    case EC_VIEW_STATUS_BAR: return "Read the caret line and column, line count, character code, line endings and encoding. INS means insert; OVR means overtype. READ marks a read-only document.";
    case EC_VIEW_DOCUMENT_TABS: return "Click a tab to switch documents, drag to reorder or use its close button. A dot marks unsaved changes. Window > Window List also lists the open documents.";
    case EC_VIEW_FONT_LARGER: case EC_VIEW_FONT_SMALLER: return "Change how large text appears in the editor. This does not change the file. Choose Screen Font > Set Font to change the typeface.";
    case EC_VIEW_DIRECTORY_WINDOW: return "Browse folders and open files in the side panel. Set File type to a mask such as *.c and press Enter to filter the list.";
    case EC_VIEW_CLIPTEXT_WINDOW: return "Choose a Cliptext library and insert one of its reusable text snippets into the editor.";
    case EC_VIEW_FUNCTION_LIST: return "Jump to a function in the current document. Document > Function Pattern controls which lines appear in this list.";
    case EC_VIEW_OUTPUT_WINDOW: return "Inspect Find in Files results and output from tools. Open a result with a file and line number to jump there. Clear removes the list, not the files.";
    case EC_VIEW_HTML_TOOLBAR: return "Insert tags around selected text or at the caret. The toolbar is associated with the document's file type.";
    case EC_VIEW_BROWSER_TOOLBAR: return "Choose a numbered browser to preview the document, or use the link button to open the URL at the caret.";
    case EC_SEARCH_FIND: case EC_SEARCH_FIND_NEXT: case EC_SEARCH_FIND_PREVIOUS: return "Search in the current document. Choose Case sensitive, Whole word only or Regular expression to narrow matches. Enter finds the next match; Shift+Enter finds the previous one.";
    case EC_SEARCH_REPLACE: return "Enter the search text and its replacement. Replace changes the selected match; Replace All changes every match in this document in one undo step.";
    case EC_SEARCH_FIND_IN_FILES: return "Enter a search term, folder and file masks. Include sub-folders to search the whole tree. Open a result in Output Window to jump to its line.";
    case EC_DOC_WORD_WRAP: case EC_DOC_WORD_WRAP_OPTIONS: return "Wrap long lines on screen without inserting line breaks into the file. Use Word-wrap Options to choose where lines wrap.";
    case EC_DOC_TAB_INDENT: return "Set tab width and indentation for the file type. Other documents of that type share the setting.";
    case EC_DOC_READ_ONLY: return "Prevent changes in the editor. Turning this off allows editing again but does not grant permission to write a protected file.";
    case EC_DOC_MONITOR_CLIPBOARD: case EC_DOC_LOG_FILE_WATCH: return ec_topics[5].text;
    case EC_TOOLS_PREFERENCES: return "Configure the editor, file types and keyboard shortcuts. Choose Keyboard to reassign a command or restore its default shortcut.";
    case EC_TOOLS_CONFIGURE_USER_TOOLS: case EC_TOOLS_USER_TOOLS: return "Set up external programs, arguments and working directories in Configure User Tools. The active group determines which tools appear on the toolbar.";
    case EC_WINDOW_SPLIT: case EC_WINDOW_NEXT_PANE: case EC_WINDOW_PREV_PANE: return "View two parts of the same document. Switch panes to move the keyboard between views. Both panes share edits.";
    case EC_HELP_TOPICS: return "Browse short local guides to files, editing, search, encoding and shortcuts. Select a topic to read it without opening a browser.";
    case EC_HELP_CONTEXT: return "Choose Context Help, then click a control, choose a menu or press a command shortcut. The explanation replaces the action. Press Esc to cancel.";
    case EC_HELP_KEYBOARD_MAP: return ec_topics[4].text;
    case EC_HELP_FEEDBACK: return "Find the issue tracker address and what to include in a report. Only the Open issue tracker button in Feedback and Support opens the website.";
    case EC_HELP_ABOUT: return "Check the application version before reporting a problem.";
    default: break;
    }
    if (cmd >= EC_EDIT_SUGGEST_DOCUMENT && cmd <= EC_EDIT_SUGGEST_CTAGS) return "Complete the word at the caret using the selected source. Choose a suggestion with the arrow keys, then press Enter to insert it or Esc to cancel.";
    if (cmd >= EC_EDIT_UNDO && cmd <= EC_EDIT_HEX_VIEWER) return ec_topics[1].text;
    if (cmd >= EC_VIEW_TOOLBAR && cmd <= EC_VIEW_IN_BROWSER_4) return "View options change the editor display, not the document text. A check mark beside a switch indicates that it is on.";
    if (cmd >= EC_SEARCH_MARKER_TOGGLE && cmd <= EC_SEARCH_MARKER_LIST) return "Mark lines you want to revisit. Use Marker List to see marked lines, or Next Marker and Previous Marker to move between them.";
    if (cmd >= EC_SEARCH_FIND && cmd <= EC_SEARCH_PREV_FUNCTION) return ec_topics[2].text;
    if (cmd >= EC_DOC_WORD_WRAP && cmd <= EC_DOC_ENC_SYSTEM) return ec_topics[3].text;
    if (cmd >= EC_PROJECT_SELECT && cmd <= EC_PROJECT_FILE) return "A project groups related files. Select the active project, then use Manage Project to add or remove entries. Removing an entry does not delete the file.";
    if (cmd >= EC_TOOLS_RECORD && cmd <= EC_TOOLS_RECORD_VIEW) return "Record a sequence of keystrokes, stop recording and play it back at the caret. Review the recording before repeating edits.";
    if (cmd >= EC_TOOLS_PREFERENCES && cmd <= EC_TOOLS_USER_TOOL_20) return "Use Tools > Preferences to configure the editor, or Configure User Tools to set up external programs and their output.";
    return ec_topics[0].text;
}

/* The chooser is a read-only projection of the command table. Keep the
 * submenu path so identically named commands can be told apart. */
static void ec__context_menu(cui_ctx *ui, ec_help *h) {
    const ec_menu *menu = &ec_menus[h->context_menu];
    const char **names = cui_frame_alloc(ui, sizeof *names * (size_t)menu->count);
    int *commands = cui_frame_alloc(ui, sizeof *commands * (size_t)menu->count);
    const char **parents = cui_frame_alloc(ui, sizeof *parents * (size_t)menu->count);
    int count = 0, selected = 0, depth = 0;
    for (int i = 0; i < menu->count; i++) {
        const ec_menu_row *row = &menu->rows[i];
        if (row->flags & EC_MF_END) { depth--; continue; }
        if (row->flags & EC_MF_SEP) continue;
        const char *name = row->label ? row->label : ec_command_info(row->cmd)->label;
        if (depth) {
            char path[256];
            snprintf(path, sizeof path, "%s > %s", parents[depth - 1], name);
            name = cui_frame_strdup(ui, path);
        }
        if (row->flags & EC_MF_SUB) parents[depth++] = name;
        if (!row->cmd) continue;
        if (h->context_command == row->cmd) selected = count;
        names[count] = name;
        commands[count++] = row->cmd;
    }
    if (!count) return;
    cui_select(ui, "context command", names, count, &selected, .label = menu->title, .width = CUI_FILL, .searchable = count > 12);
    h->context_command = commands[selected];
}

static void ec__context(cui_ctx *ui, ec_app *a) {
    ec_help *h = &a->help;
    if (h->context_menu >= 0) ec__context_menu(ui, h);
    int cmd = h->context_command;
    const ec_command *info = ec_command_info(cmd);
    if (h->context_menu < 0) cui_text(ui, cmd ? info->label : "Text editor", .size = 17);
    if (cmd && !info->ready) cui_text(ui, "This command is not available in this build.");
    else cui_text(ui, ec__context_text(cmd));
    if (cmd) {
        const char *shortcut = ec_shortcut_display(a, cmd);
        int mods, key;
        if (*shortcut && ec_command_parse_key(shortcut, &mods, &key) && ec_shortcut_lookup(&a->prefs, mods, key) == cmd)
            cui_textf(ui, "Shortcut: %s", shortcut);
        else cui_text(ui, "No active shortcut. Assign one in Preferences > Keyboard.", .color = CUI_COLOR_TEXT_MUTED);
    }
    cui_text(ui, "Help only. No command was run.", .color = CUI_COLOR_TEXT_MUTED);
}

void ec_help_dialog(cui_ctx *ui, ec_app *a) {
    ec_help *h = &a->help;
    const char *title = ec_command_info(h->command)->label;
    if (h->prompt && (!h->picking || h->pick_cancel || h->pick_click || h->context_command)) {
        cui_toast_dismiss(ui, h->prompt);
        h->prompt = 0;
    }
    if (h->picking) {
        if (h->pick_cancel) { h->open = h->picking = false; return; }
        if (!h->pick_click && !h->context_command) {
            if (!h->prompt) h->prompt = cui_toast(ui, title, .duration = -1, .tone = CUI_TONE_INFO,
                .description = "Click a control or menu, or press a shortcut for help. Esc cancels.");
            cui_set_cursor(ui, CUI_CURSOR_HAND);
            a->dialog_open = true;
            return;
        }
        if (h->pick_click) h->context_command = ec__context_target(ui, a);
        if (h->context_command) {
            for (int i = 0; i < ec_menu_count && h->context_menu < 0; i++) {
                const ec_menu *menu = &ec_menus[i];
                for (int j = 0; j < menu->count; j++) {
                    if (menu->rows[j].cmd == h->context_command) { h->context_menu = i; break; }
                }
            }
        }
        h->picking = false;
    }
    a->dialog_open = true;
    cui_dialog(ui, title, &h->open, .width = h->command == EC_HELP_KEYBOARD_MAP ? 900 : 540) {
        cui_push_id_int(ui, (int)h->generation);
        if (h->command == EC_HELP_TOPICS) ec__topics(ui, h);
        else if (h->command == EC_HELP_CONTEXT) ec__context(ui, a);
        else if (h->command == EC_HELP_KEYBOARD_MAP) ec__keymap(ui, a);
        else {
            char address[sizeof ec_issues];
            snprintf(address, sizeof address, "%s", ec_issues);
            cui_text(ui, "Search the issue tracker for support. For a bug report, include your EditCraft version, operating system, and the steps to reproduce it.");
            cui_input(ui, "issues", address, sizeof address, .label = "EditCraft issue tracker", .read_only = true, .width = CUI_FILL);
            if (cui_button(ui, "Open issue tracker")) {
                h->open_issue_tracker = true;
                cui_request_wakeup(ui, 0);
            }
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Close", .variant = CUI_BUTTON_PRIMARY)) h->open = false;
        }
        cui_pop_id(ui);
    }
}
