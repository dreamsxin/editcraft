#include "app/app.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

const char *ec_shortcut_display(const ec_app *a, int command) {
    if (command > EC_CMD_NONE && command < EC_CMD_COUNT && a->prefs.shortcuts[command][0])
        return a->prefs.shortcuts[command];
    return ec_command_key(command);
}

int ec_shortcut_lookup(const ec_preferences *p, int mods, int key) {
    int fallback = ec_command_lookup(mods, key);
    for (int cmd = EC_CMD_NONE + 1; cmd < EC_CMD_COUNT; cmd++) {
        int m, k;
        if (!p->shortcuts[cmd][0]) continue;
        if (ec_command_parse_key(p->shortcuts[cmd], &m, &k) && m == mods && k == key) return cmd;
    }
    return fallback != EC_CMD_NONE && p->shortcuts[fallback][0] ? EC_CMD_NONE : fallback;
}

bool ec_shortcut_set(ec_preferences *p, int command, const char *text, char *error, size_t cap) {
    int mods, key, conflict;
    if (!ec_command_info(command)->ready) return false;
    if (!text[0]) { p->shortcuts[command][0] = 0; return true; }
    if (strlen(text) >= EC_SHORTCUT_MAX || !ec_command_parse_key(text, &mods, &key) ||
        (!(mods & (CUI_MOD_CTRL | CUI_MOD_ALT | CUI_MOD_SUPER)) && !(key >= CUI_KEY_F1 && key <= CUI_KEY_F12))) {
        if (error) snprintf(error, cap, "Use a function key or a shortcut such as Ctrl+Shift+F.");
        return false;
    }
    conflict = ec_command_lookup(mods, key);  /* leave default bindings available for Reset */
    if (conflict == EC_CMD_NONE) conflict = ec_shortcut_lookup(p, mods, key);
    if (conflict != EC_CMD_NONE && conflict != command) {
        if (error) snprintf(error, cap, "This shortcut is assigned to %s.", ec_command_info(conflict)->label);
        return false;
    }
    snprintf(p->shortcuts[command], EC_SHORTCUT_MAX, "%s", text);
    return true;
}

void ec_preferences_open(ec_app *a) {
    ec_preferences_dialog *dlg = &a->preferences;
    dlg->draft = a->prefs;
    dlg->font_size = a->font_size;
    dlg->error[0] = 0;
    dlg->command = EC_CMD_NONE;
    dlg->filter[0] = dlg->shortcut[0] = 0;
    dlg->open = true;
}

void ec_preferences_pending(ec_app *a) {
    ec_preferences_dialog *dlg = &a->preferences;
    if (!dlg->pending) return;
    dlg->pending = false;
    a->prefs = dlg->draft;
    a->font_size = (float)dlg->font_size;
    a->editor_focus_request = true;
}

static bool ec_contains_label(const char *label, const char *needle) {
    if (!needle[0]) return true;
    for (; *label; label++) {
        size_t i = 0;
        while (needle[i] && label[i] && tolower((unsigned char)needle[i]) == tolower((unsigned char)label[i])) i++;
        if (!needle[i]) return true;
    }
    return false;
}

static void ec_preferences_keyboard(cui_ctx *ui, ec_preferences_dialog *dlg, float list_height) {
    int entries[EC_CMD_COUNT], count = 0, first, last;
    int search = cui_search(ui, "filter commands", dlg->filter, sizeof dlg->filter, .placeholder = "Filter commands", .width = CUI_FILL);
    if (search & CUI_CHANGED) cui_scroll_to(ui, "shortcut commands", 0);
    for (int cmd = EC_CMD_NONE + 1; cmd < EC_CMD_COUNT; cmd++) {
        const ec_command *info = ec_command_info(cmd);
        if (info->ready && ec_contains_label(info->label, dlg->filter)) entries[count++] = cmd;
    }
    if (!count) cui_text(ui, "No matching commands.", .color = CUI_COLOR_TEXT_MUTED);
    cui_virtual_list_begin(ui, "shortcut commands", count, 32, (cui_size){ CUI_SIZE_FIXED, list_height }, &first, &last);
    for (int i = first; i < last; i++) {
        int cmd = entries[i];
        const char *key = dlg->draft.shortcuts[cmd][0] ? dlg->draft.shortcuts[cmd] : ec_command_key(cmd);
        cui_push_id_int(ui, cmd);
        if (cui_list_item(ui, ec_command_info(cmd)->label, .selected = dlg->command == cmd, .trailing = key)) {
            dlg->command = cmd;
            snprintf(dlg->shortcut, sizeof dlg->shortcut, "%s", key);
            dlg->error[0] = 0;
        }
        cui_pop_id(ui);
    }
    cui_virtual_list_end(ui);
    cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
        cui_input(ui, "shortcut", dlg->shortcut, sizeof dlg->shortcut, .placeholder = "Ctrl+Shift+F", .width = CUI_FILL,
                  .disabled = dlg->command == EC_CMD_NONE, .size = CUI_SIZE_SM);
        if (cui_button(ui, "Assign", .size = CUI_SIZE_SM, .disabled = dlg->command == EC_CMD_NONE || !dlg->shortcut[0])) {
            dlg->error[0] = 0;
            ec_shortcut_set(&dlg->draft, dlg->command, dlg->shortcut, dlg->error, sizeof dlg->error);
        }
        if (cui_button(ui, "Reset", .size = CUI_SIZE_SM, .disabled = dlg->command == EC_CMD_NONE)) {
            dlg->error[0] = 0;
            ec_shortcut_set(&dlg->draft, dlg->command, "", NULL, 0);
            snprintf(dlg->shortcut, sizeof dlg->shortcut, "%s", ec_command_key(dlg->command));
        }
    }
    if (dlg->error[0]) cui_text(ui, dlg->error, .color = CUI_COLOR_TEXT_MUTED);
}

void ec_preferences_panel(cui_ctx *ui, ec_app *a) {
    ec_preferences_dialog *dlg = &a->preferences;
    static const char *pages[] = { "General", "Fonts", "File", "Keyboard" };
    static const char *eols[] = { "PC (CRLF)", "UNIX (LF)", "Mac (CR)" };
    static const char *encs[] = { "UTF-8", "UTF-8 BOM", "UTF-16 LE", "UTF-16 BE", "ANSI" };
    float height = cui_viewport_size(ui).y;
    float list_height = height < 380 ? 64 : 160;
    float body_height = list_height + 110;
    if (!dlg->open) return;
    a->dialog_open = true;
    cui_dialog(ui, "Preferences", &dlg->open, .width = 600) {
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(body_height), .align = CUI_ALIGN_START, .gap = 16) {
            cui_column(ui, .width = CUI_PX(100), .gap = 4) {
                for (int i = 0; i < 4; i++) if (cui_nav_item(ui, pages[i], .selected = dlg->page == i)) dlg->page = i;
            }
            cui_column(ui, .width = CUI_FILL, .gap = 8) {
                switch (dlg->page) {
                case 0:
                    cui_checkbox(ui, "Reload working files on startup", &dlg->draft.reload_files);
                    cui_checkbox(ui, "Reload unsaved buffers", &dlg->draft.reload_buffers);
                    cui_checkbox(ui, "Create new document on startup", &dlg->draft.create_document);
                    break;
                case 1:
                    cui_text(ui, "Edit Window", .size = 15);
                    cui_number(ui, "editor font size", &dlg->font_size, 6, 72, .label = "Size", .suffix = "pt", .width = CUI_FILL);
                    cui_number(ui, "editor line spacing", &dlg->draft.line_spacing, 100, 200, .label = "Line space", .suffix = "%", .step = 5, .width = CUI_FILL);
                    break;
                case 2:
                    cui_select(ui, "default eol", eols, 3, &dlg->draft.eol, .label = "Create new file as", .width = CUI_FILL);
                    cui_select(ui, "default encoding", encs, ec_io_has_system_codec() ? 5 : 4, &dlg->draft.encoding,
                               .label = "Default encoding", .width = CUI_FILL);
                    break;
                case 3: ec_preferences_keyboard(ui, dlg, list_height); break;
                }
            }
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) dlg->open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) { dlg->pending = true; dlg->open = false; }
        }
    }
}
