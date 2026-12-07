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

void ec_help_open(ec_app *a, int command) {
    ec_help *h = &a->help;
    h->command = command;
    h->topic = 0;
    h->mods = 0;
    h->key = CUI_KEY_NONE;
    h->generation++;
    h->open = true;
}

void ec_help_pending(ec_app *a) {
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

void ec_help_dialog(cui_ctx *ui, ec_app *a) {
    ec_help *h = &a->help;
    const char *title = ec_command_info(h->command)->label;
    a->dialog_open = true;
    cui_dialog(ui, title, &h->open, .width = h->command == EC_HELP_KEYBOARD_MAP ? 900 : 540) {
        cui_push_id_int(ui, (int)h->generation);
        if (h->command == EC_HELP_TOPICS) ec__topics(ui, h);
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
