#include "app/app.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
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

static void ec_type_form_load(ec_preferences_dialog *dlg, int index) {
    dlg->custom_selected = index;
    dlg->type_error[0] = 0;
    if (index < 0 || (size_t)index >= dlg->custom_count) {
        dlg->type_name[0] = dlg->type_exts[0] = dlg->type_stx[0] = 0;
        dlg->type_host[0] = dlg->type_comment[0] = 0;
        return;
    }
    snprintf(dlg->type_name, sizeof dlg->type_name, "%s", dlg->custom_types[index].name);
    snprintf(dlg->type_exts, sizeof dlg->type_exts, "%s", dlg->custom_types[index].exts);
    snprintf(dlg->type_stx, sizeof dlg->type_stx, "%s", dlg->custom_types[index].stx);
    snprintf(dlg->type_host, sizeof dlg->type_host, "%s", dlg->custom_types[index].host);
    snprintf(dlg->type_comment, sizeof dlg->type_comment, "%s", dlg->custom_types[index].comment);
}

static void ec_preferences_types(cui_ctx *ui, ec_preferences_dialog *dlg, float list_height) {
    int first = 0, last = -1;
    cui_virtual_list_begin(ui, "custom file types", (int)dlg->custom_count, 28,
                           (cui_size){ CUI_SIZE_FIXED, list_height }, &first, &last);
    for (int i = first; i < last && (size_t)i < dlg->custom_count; i++) {
        cui_push_id_int(ui, i);
        if (cui_list_item(ui, dlg->custom_types[i].name, .selected = dlg->custom_selected == i,
                          .trailing = dlg->custom_types[i].exts)) ec_type_form_load(dlg, i);
        cui_pop_id(ui);
    }
    if (!dlg->custom_count) cui_text(ui, "No custom file types yet. Add one below.", .color = CUI_COLOR_TEXT_MUTED);
    cui_virtual_list_end(ui);
    cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
        cui_input(ui, "custom type name", dlg->type_name, sizeof dlg->type_name, .label = "Name", .width = CUI_FILL);
        cui_input(ui, "custom type extensions", dlg->type_exts, sizeof dlg->type_exts, .label = "Extensions", .placeholder = "foo;bar", .width = CUI_FILL);
    }
    cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
        cui_input(ui, "custom type syntax", dlg->type_stx, sizeof dlg->type_stx, .label = "STX file", .placeholder = "cpp", .width = CUI_FILL);
        cui_input(ui, "custom type host", dlg->type_host, sizeof dlg->type_host, .label = "Host STX", .placeholder = "html", .width = CUI_FILL);
    }
    cui_input(ui, "custom type comment", dlg->type_comment, sizeof dlg->type_comment,
              .label = "Line comment", .placeholder = "//", .width = CUI_FILL);
    cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
        if (cui_button(ui, "New")) ec_type_form_load(dlg, -1);
        if (cui_button(ui, dlg->custom_selected >= 0 ? "Update" : "Add", .variant = CUI_BUTTON_PRIMARY)) {
            ec_custom_file_type candidate[EC_FILE_TYPE_CUSTOM_MAX];
            size_t count = dlg->custom_count;
            int index = dlg->custom_selected;
            if (count) memcpy(candidate, dlg->custom_types, count * sizeof *candidate);
            if (index < 0) {
                if (count == EC_FILE_TYPE_CUSTOM_MAX) {
                    snprintf(dlg->type_error, sizeof dlg->type_error, "The custom file type limit has been reached.");
                } else index = (int)count++;
            }
            if (index >= 0 && index < EC_FILE_TYPE_CUSTOM_MAX) {
                ec_custom_file_type *t = &candidate[index];
                memset(t, 0, sizeof *t);
                snprintf(t->name, sizeof t->name, "%s", dlg->type_name);
                snprintf(t->exts, sizeof t->exts, "%s", dlg->type_exts);
                snprintf(t->stx, sizeof t->stx, "%s", dlg->type_stx);
                snprintf(t->host, sizeof t->host, "%s", dlg->type_host);
                snprintf(t->comment, sizeof t->comment, "%s", dlg->type_comment);
                dlg->type_error[0] = 0;
                if (ec_file_types_validate_custom(candidate, count, dlg->type_error, sizeof dlg->type_error)) {
                    memcpy(dlg->custom_types, candidate, count * sizeof *candidate);
                    dlg->custom_count = count;
                    dlg->custom_selected = index;
                    dlg->custom_dirty = true;
                }
            }
        }
        if (cui_button(ui, "Remove", .disabled = dlg->custom_selected < 0)) {
            if ((size_t)dlg->custom_selected + 1 < dlg->custom_count)
                memmove(&dlg->custom_types[dlg->custom_selected], &dlg->custom_types[dlg->custom_selected + 1],
                        (dlg->custom_count - (size_t)dlg->custom_selected - 1) * sizeof dlg->custom_types[0]);
            dlg->custom_count--;
            ec_type_form_load(dlg, -1);
            dlg->custom_dirty = true;
        }
    }
    cui_text(ui, "STX files are read from EC_SYNTAX_DIR, config/syntax/, then the bundled directory. ACP completion is not implemented yet.",
             .size = 11, .color = CUI_COLOR_TEXT_MUTED);
    if (dlg->type_error[0]) cui_text(ui, dlg->type_error, .color = CUI_COLOR_DANGER);
}

void ec_preferences_open(ec_app *a) {
    ec_preferences_dialog *dlg = &a->preferences;
    dlg->draft = a->prefs;
    dlg->font_size = a->font_size;
    dlg->error[0] = 0;
    dlg->command = EC_CMD_NONE;
    dlg->filter[0] = dlg->shortcut[0] = 0;
    dlg->custom_count = ec_file_types_custom_copy(dlg->custom_types, EC_FILE_TYPE_CUSTOM_MAX);
    dlg->custom_selected = -1;
    dlg->custom_dirty = false;
    dlg->type_error[0] = 0;
    ec_type_form_load(dlg, -1);
    dlg->open = true;
}

void ec_preferences_pending(ec_app *a) {
    ec_preferences_dialog *dlg = &a->preferences;
    if (!dlg->pending) return;
    dlg->pending = false;
    if (dlg->custom_dirty) {
        char (*old_names)[EC_FILE_TYPE_NAME_MAX] = calloc((size_t)a->count, sizeof *old_names);
        size_t count;
        const ec_file_type *types = ec_file_types(&count);
        if (a->count && !old_names) {
            snprintf(dlg->error, sizeof dlg->error, "Not enough memory to update open documents.");
            snprintf(dlg->type_error, sizeof dlg->type_error, "%s", dlg->error);
            dlg->open = true;
            return;
        }
        for (int i = 0; i < a->count; i++) {
            int old = a->docs[i].file_type;
            if (old >= 0 && (size_t)old < count) snprintf(old_names[i], EC_FILE_TYPE_NAME_MAX, "%s", types[old].name);
        }
        if (!ec_file_types_set_custom(dlg->custom_types, dlg->custom_count, dlg->error, sizeof dlg->error)) {
            free(old_names);
            snprintf(dlg->type_error, sizeof dlg->type_error, "%s", dlg->error);
            dlg->open = true;
            return;
        }
        for (int i = 0; i < a->count; i++) {
            int type = old_names[i][0] ? ec_file_type_of_name_exact(old_names[i]) : -1;
            if (type < 0 && a->docs[i].doc.name) type = ec_file_type_of_name(a->docs[i].doc.name);
            ec_lex_cache_free(&a->docs[i].lex);
            ec_app_set_file_type(a, &a->docs[i], type);
        }
        free(old_names);
    }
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
    static const char *pages[] = { "General", "Fonts", "File", "Keyboard", "Settings & Syntax" };
    static const char *eols[] = { "PC (CRLF)", "UNIX (LF)", "Mac (CR)" };
    static const char *encs[] = { "UTF-8", "UTF-8 BOM", "UTF-16 LE", "UTF-16 BE", "ANSI" };
    float height = cui_viewport_size(ui).y;
    float list_height = height < 380 ? 64 : 160;
    float body_height = dlg->page == 4 ? 368 : list_height + 110;
    if (!dlg->open) return;
    a->dialog_open = true;
    cui_dialog(ui, "Preferences", &dlg->open, .width = 600) {
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(body_height), .align = CUI_ALIGN_START, .gap = 16) {
            cui_column(ui, .width = CUI_PX(100), .gap = 4) {
                for (int i = 0; i < 5; i++) if (cui_nav_item(ui, pages[i], .selected = dlg->page == i)) dlg->page = i;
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
                case 4: ec_preferences_types(ui, dlg, height < 500 ? 64 : 96); break;
                }
            }
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) dlg->open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) { dlg->pending = true; dlg->open = false; }
        }
    }
}
