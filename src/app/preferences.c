#include "app/app.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *ec_shortcut_display(const ec_app *a, int command) {
    if (command > EC_CMD_NONE && command < EC_CMD_COUNT && a->prefs.shortcuts[command][0])
        return a->prefs.shortcuts[command];
    if (command == EC_FILE_SVN_COMPARE_FILES && ec_shortcut_lookup(&a->prefs, CUI_MOD_CTRL | CUI_MOD_ALT, CUI_KEY_D) != command)
        return "";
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
    /* A custom binding saved before Compare Files gained a default wins. */
    if (conflict == EC_FILE_SVN_COMPARE_FILES) {
        conflict = ec_shortcut_lookup(p, mods, key);
        if (conflict == EC_FILE_SVN_COMPARE_FILES && !p->shortcuts[conflict][0]) conflict = EC_CMD_NONE;
    } else if (conflict == EC_CMD_NONE) conflict = ec_shortcut_lookup(p, mods, key);
    if (conflict != EC_CMD_NONE && conflict != command) {
        if (error) snprintf(error, cap, "This shortcut is assigned to %s.", ec_command_info(conflict)->label);
        return false;
    }
    snprintf(p->shortcuts[command], EC_SHORTCUT_MAX, "%s", text);
    return true;
}

const ec_function_profile *ec_function_profile_get(const ec_preferences *prefs, const char *name) {
    for (size_t i = 0; i < prefs->function_profile_count; i++) {
        if (strcmp(prefs->function_profiles[i].name, name) == 0) return &prefs->function_profiles[i];
    }
    return NULL;
}

static bool ec_function_pattern_valid(const char *pattern, char *error, size_t cap) {
    size_t length = strlen(pattern);
    if (length >= EC_FUNCTION_PATTERN_MAX || strpbrk(pattern, "\r\n") || !ec_utf8_valid(pattern, length)) {
        if (error && cap) snprintf(error, cap, "Enter a single line of UTF-8 text within %d bytes.", EC_FUNCTION_PATTERN_MAX - 1);
        return false;
    }
    ec_matcher matcher;
    if (length && !ec_matcher_init(&matcher, pattern, length, true, false, true)) {
        if (error && cap) snprintf(error, cap, "%s", matcher.error);
        return false;
    }
    return true;
}

bool ec_function_profile_set(ec_preferences *prefs, const char *name, const char *pattern, bool partial,
                             char *error, size_t cap) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    int type = ec_file_type_of_name_exact(name);
    if (type < 0 || (size_t)type >= count) return false;
    name = types[type].name;
    const ec_function_profile *prior = ec_function_profile_get(prefs, name);
    size_t index = prior ? (size_t)(prior - prefs->function_profiles) : prefs->function_profile_count;
    if (error && cap) error[0] = 0;
    if (!pattern) {
        if (prior) {
            prefs->function_profile_count--;
            memmove(&prefs->function_profiles[index], &prefs->function_profiles[index + 1],
                    (prefs->function_profile_count - index) * sizeof prefs->function_profiles[0]);
        }
        return true;
    }

    if (!ec_function_pattern_valid(pattern, error, cap)) return false;
    if (!prior && index == EC_FILE_TYPE_MAX) {
        if (error && cap) snprintf(error, cap, "The file type limit has been reached.");
        return false;
    }
    ec_function_profile *profile = &prefs->function_profiles[index];
    snprintf(profile->name, sizeof profile->name, "%s", name);
    snprintf(profile->pattern, sizeof profile->pattern, "%s", pattern);
    profile->partial = partial;
    if (!prior) prefs->function_profile_count++;
    return true;
}

static int ec_prefs_type_from_origin(const ec_preferences_dialog *dlg, int origin) {
    if (origin < 0) return 0;
    for (size_t i = 0; i < dlg->type_profiles.count; i++) if (dlg->type_origins[i] == origin) return (int)i;
    return 0;
}

static const char *ec_prefs_function_default(const ec_preferences_dialog *dlg, int type) {
    const char *stx = dlg->type_profiles.types[type].fields.stx;
    return ec_function_builtin_pattern(ec_file_type_of_stx(stx));
}

static void ec_preferences_function_load(ec_preferences_dialog *dlg, int type) {
    const ec_function_profile *profile = &dlg->type_functions[type];
    dlg->function_type = type;
    dlg->function_default = !dlg->type_function_set[type];
    dlg->function_partial = !dlg->function_default && profile->partial;
    snprintf(dlg->function_pattern, sizeof dlg->function_pattern, "%s",
             dlg->function_default ? ec_prefs_function_default(dlg, type) : profile->pattern);
    dlg->function_error[0] = 0;
    dlg->function_edit_generation++;
}

static bool ec_preferences_function_store(ec_preferences_dialog *dlg) {
    int type = dlg->function_type;
    bool custom = !dlg->function_default;
    if (custom && !ec_function_pattern_valid(dlg->function_pattern, dlg->function_error, sizeof dlg->function_error)) return false;
    dlg->type_function_set[type] = custom;
    if (custom) {
        ec_function_profile *profile = &dlg->type_functions[type];
        snprintf(profile->pattern, sizeof profile->pattern, "%s", dlg->function_pattern);
        profile->partial = dlg->function_partial;
    }
    return true;
}

static void ec_preferences_functions(cui_ctx *ui, ec_preferences_dialog *dlg) {
    size_t count = dlg->type_profiles.count;
    const char *names[EC_FILE_TYPE_MAX];
    for (size_t i = 0; i < count; i++) names[i] = dlg->type_profiles.types[i].fields.name;
    int type = dlg->function_type;
    if (cui_select(ui, "function file type", names, (int)count, &type, .label = "File type", .width = CUI_FILL) &&
        ec_preferences_function_store(dlg)) ec_preferences_function_load(dlg, type);
    if (cui_checkbox(ui, "Use default", &dlg->function_default)) dlg->function_error[0] = 0;
    cui_push_id_int(ui, (int)dlg->function_edit_generation);
    const char *visible_pattern = dlg->function_default ? ec_prefs_function_default(dlg, dlg->function_type) : dlg->function_pattern;
    char preview[EC_FUNCTION_PATTERN_MAX];
    snprintf(preview, sizeof preview, "%s", visible_pattern);
    if (cui_input(ui, "permanent function pattern", dlg->function_default ? preview : dlg->function_pattern,
                  sizeof dlg->function_pattern, .label = "Function pattern regular expression", .disabled = dlg->function_default,
                  .error = dlg->function_error[0] ? dlg->function_error : NULL, .width = CUI_FILL) & CUI_CHANGED)
        dlg->function_error[0] = 0;
    cui_pop_id(ui);
    cui_checkbox(ui, "Partial display", &dlg->function_partial, .disabled = dlg->function_default);
    if (cui_button(ui, "Back to File Types") && ec_preferences_function_store(dlg)) dlg->function_mode = false;
    cui_text(ui, "An empty custom pattern turns off the Function List for this type.", .size = 11, .color = CUI_COLOR_TEXT_MUTED);
}

static void ec_prefs_sync_custom(ec_preferences_dialog *dlg) {
    dlg->custom_count = 0;
    for (size_t i = 0; i < dlg->type_profiles.count; i++) {
        if (dlg->type_profiles.types[i].builtin < 0)
            dlg->custom_types[dlg->custom_count++] = dlg->type_profiles.types[i].fields;
    }
}

static int ec_prefs_custom_index(const ec_preferences_dialog *dlg, int item) {
    if (item < 0) return -1;
    for (size_t i = 0; i < dlg->type_profiles.count; i++) {
        if (dlg->type_profiles.types[i].builtin < 0 && item-- == 0) return (int)i;
    }
    return -1;
}

static void ec_prefs_type_remove(ec_preferences_dialog *dlg, size_t i) {
    size_t remain = --dlg->type_profiles.count - i;
    memmove(&dlg->type_profiles.types[i], &dlg->type_profiles.types[i + 1], remain * sizeof dlg->type_profiles.types[0]);
    memmove(&dlg->type_origins[i], &dlg->type_origins[i + 1], remain * sizeof dlg->type_origins[0]);
    memmove(&dlg->type_functions[i], &dlg->type_functions[i + 1], remain * sizeof dlg->type_functions[0]);
    memmove(&dlg->type_function_set[i], &dlg->type_function_set[i + 1], remain * sizeof dlg->type_function_set[0]);
}

static void ec_prefs_type_insert(ec_preferences_dialog *dlg, size_t i) {
    size_t remain = dlg->type_profiles.count++ - i;
    memmove(&dlg->type_profiles.types[i + 1], &dlg->type_profiles.types[i], remain * sizeof dlg->type_profiles.types[0]);
    memmove(&dlg->type_origins[i + 1], &dlg->type_origins[i], remain * sizeof dlg->type_origins[0]);
    memmove(&dlg->type_functions[i + 1], &dlg->type_functions[i], remain * sizeof dlg->type_functions[0]);
    memmove(&dlg->type_function_set[i + 1], &dlg->type_function_set[i], remain * sizeof dlg->type_function_set[0]);
    ec_type_profile_init(&dlg->type_profiles.types[i]);
    dlg->type_origins[i] = -1;
    dlg->type_functions[i] = (ec_function_profile){ 0 };
    dlg->type_function_set[i] = false;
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

static void ec_prefs_legacy_type_store(ec_preferences_dialog *dlg) {
    bool add = dlg->custom_selected < 0;
    int index = ec_prefs_custom_index(dlg, dlg->custom_selected);
    if (add) {
        if (dlg->custom_count == EC_FILE_TYPE_CUSTOM_MAX) {
            snprintf(dlg->type_error, sizeof dlg->type_error, "The custom file type limit has been reached.");
            return;
        }
        index = 0;
        while ((size_t)index < dlg->type_profiles.count && dlg->type_profiles.types[index].builtin < EC_FILE_TYPE_GO) index++;
        ec_prefs_type_insert(dlg, (size_t)index);
    }
    if (index < 0) return;
    ec_custom_file_type *fields = &dlg->type_profiles.types[index].fields;
    ec_custom_file_type original = *fields;
    snprintf(fields->name, sizeof fields->name, "%s", dlg->type_name);
    snprintf(fields->exts, sizeof fields->exts, "%s", dlg->type_exts);
    snprintf(fields->stx, sizeof fields->stx, "%s", dlg->type_stx);
    snprintf(fields->host, sizeof fields->host, "%s", dlg->type_host);
    snprintf(fields->comment, sizeof fields->comment, "%s", dlg->type_comment);
    if (!ec_file_types_validate_profiles(&dlg->type_profiles, dlg->type_error, sizeof dlg->type_error)) {
        if (add) ec_prefs_type_remove(dlg, (size_t)index);
        else *fields = original;
        return;
    }
    ec_prefs_sync_custom(dlg);
    if (add) {
        int custom = 0;
        for (int i = 0; i < index; i++) if (dlg->type_profiles.types[i].builtin < 0) custom++;
        dlg->custom_selected = custom;
    }
    dlg->custom_dirty = dlg->profile_dirty = true;
}

static void ec_preferences_types(cui_ctx *ui, ec_app *a, float list_height) {
    ec_preferences_dialog *dlg = &a->preferences;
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
        if (cui_button(ui, dlg->custom_selected >= 0 ? "Update" : "Add", .variant = CUI_BUTTON_PRIMARY))
            ec_prefs_legacy_type_store(dlg);
        if (cui_button(ui, "Remove", .disabled = dlg->custom_selected < 0)) {
            int index = ec_prefs_custom_index(dlg, dlg->custom_selected);
            if (index >= 0) {
                ec_prefs_type_remove(dlg, (size_t)index);
                ec_prefs_sync_custom(dlg);
                ec_type_form_load(dlg, -1);
                dlg->custom_dirty = dlg->profile_dirty = true;
            }
        }
        int active = ec_prefs_type_from_origin(dlg, a->active >= 0 ? a->docs[a->active].file_type : 0);
        int selected = ec_prefs_custom_index(dlg, dlg->custom_selected);
        if (cui_button(ui, "Func Pattern")) {
            ec_preferences_function_load(dlg, selected >= 0 ? selected : active);
            dlg->function_mode = true;
        }
        if (cui_button(ui, "Type Settings")) {
            dlg->type_index = selected >= 0 ? selected : active;
            dlg->type_section = 0;
            dlg->all_types = true;
        }
    }
    if (dlg->type_error[0]) cui_text(ui, dlg->type_error, .color = CUI_COLOR_DANGER);
}

static bool ec_type_number(cui_ctx *ui, const char *label, int *value, int min, int max) {
    double number = *value;
    if (!cui_number(ui, label, &number, min, max, .label = label, .step = 1, .width = CUI_FILL)) return false;
    *value = (int)number;
    return true;
}

static bool ec_type_character(cui_ctx *ui, const char *label, char *value) {
    char text[2] = { *value, 0 };
    if (!(cui_input(ui, label, text, sizeof text, .label = label, .width = CUI_FILL) & CUI_CHANGED)) return false;
    *value = text[0];
    return true;
}

static void ec_prefs_type_move(ec_preferences_dialog *dlg, int target) {
    int index = dlg->type_index;
    ec_type_profile profile = dlg->type_profiles.types[index];
    ec_function_profile function = dlg->type_functions[index];
    bool set = dlg->type_function_set[index];
    int origin = dlg->type_origins[index];
    dlg->type_profiles.types[index] = dlg->type_profiles.types[target];
    dlg->type_functions[index] = dlg->type_functions[target];
    dlg->type_function_set[index] = dlg->type_function_set[target];
    dlg->type_origins[index] = dlg->type_origins[target];
    dlg->type_profiles.types[target] = profile;
    dlg->type_functions[target] = function;
    dlg->type_function_set[target] = set;
    dlg->type_origins[target] = origin;
    dlg->type_index = target;
    dlg->custom_selected = -1;
    dlg->profile_dirty = true;
}

static void ec_preferences_all_types(cui_ctx *ui, ec_preferences_dialog *dlg, float body_height) {
    static const char *sections[] = { "Resources", "Word wrap", "Tab/Indent", "Col Markers", "Syntax Colors", "Advanced" };
    static const char *encodings[] = {
        "Use File preferences", "UTF-8", "UTF-8 BOM", "UTF-16 LE", "UTF-16 BE", "ANSI"
    };
    static const char *methods[] = { "Wrap at window edge", "Wrap after format column number" };
    static const char *syntax_colors[EC_TYPE_SYNTAX_COLOR_COUNT] = {
        "Keyword Group 1", "Keyword Group 2", "Keyword Group 3", "Keyword Group 4", "Keyword Group 5",
        "Keyword Group 6", "Keyword Group 7", "Keyword Group 8", "Keyword Group 9", "Keyword Group 10",
        "Comments", "Strings", "Numbers", "Markup", "Namespace"
    };
    bool changed = false, back = false, function = false;
    cui_row(ui, .gap = 6) {
        back = cui_button(ui, "Back to Custom File Types");
        int index = dlg->type_index;
        if (cui_button(ui, "Up", .disabled = index <= 1)) ec_prefs_type_move(dlg, index - 1);
        if (cui_button(ui, "Down", .disabled = index <= 0 || (size_t)(index + 1) >= dlg->type_profiles.count))
            ec_prefs_type_move(dlg, index + 1);
        function = cui_button(ui, "Func Pattern");
    }
    if (back) {
        ec_prefs_sync_custom(dlg);
        ec_type_form_load(dlg, dlg->custom_selected);
        dlg->all_types = false;
        return;
    }
    if (function) {
        ec_preferences_function_load(dlg, dlg->type_index);
        dlg->function_mode = true;
        return;
    }
    const char *names[EC_FILE_TYPE_MAX];
    for (size_t i = 0; i < dlg->type_profiles.count; i++) names[i] = dlg->type_profiles.types[i].fields.name;
    if (cui_select(ui, "settings file type", names, (int)dlg->type_profiles.count, &dlg->type_index,
                   .label = "File type", .searchable = true, .width = CUI_FILL)) dlg->type_error[0] = 0;
    cui_select(ui, "type settings section", sections, (int)(sizeof sections / sizeof sections[0]), &dlg->type_section,
               .label = "Settings", .width = CUI_FILL);
    ec_type_profile *p = &dlg->type_profiles.types[dlg->type_index];
    ec_type_options *o = &p->options;
    cui_push_id_int(ui, dlg->type_index);
    cui_push_id_int(ui, dlg->type_section);
    cui_scroll(ui, .id = "file type settings", .height = CUI_PX(body_height - 172), .gap = 6) {
        switch (dlg->type_section) {
        case 0: {
            bool can_rename = p->builtin != EC_FILE_TYPE_TEXT;
            int edits = 0;
            cui_row(ui, .gap = 6) {
                edits |= cui_input(ui, "type description", p->fields.name, sizeof p->fields.name,
                                   .label = "Description", .disabled = !can_rename, .width = CUI_FILL);
                edits |= cui_input(ui, "type extensions", p->fields.exts, sizeof p->fields.exts,
                                   .label = "File extensions", .placeholder = "foo;bar", .width = CUI_FILL);
            }
            edits |= cui_input(ui, "type syntax path", p->fields.stx, sizeof p->fields.stx,
                               .label = "Syntax file (STX)", .width = CUI_FILL);
            edits |= cui_input(ui, "type completion path", p->fields.acp, sizeof p->fields.acp,
                               .label = "Auto completion file (ACP)", .width = CUI_FILL);
            edits |= cui_input(ui, "type host path", p->fields.host, sizeof p->fields.host,
                               .label = "Host STX", .width = CUI_FILL);
            edits |= cui_input(ui, "type comment", p->fields.comment, sizeof p->fields.comment,
                               .label = "Line comment", .width = CUI_FILL);
            cui_text(ui, "A relative path starts in the Syntax directory. A bare file name also searches MyFiles and bundled resources.",
                     .size = 11, .color = CUI_COLOR_TEXT_MUTED);
            changed |= (edits & CUI_CHANGED) != 0;
            break;
        }
        case 1: {
            changed |= cui_checkbox(ui, "Enable word wrap", &o->wrap_on);
            changed |= cui_checkbox(ui, "Save wrapped lines with CR/LF", &o->wrap_save);
            int method = o->wrap_method == EC_WRAP_COLUMN;
            if (cui_select(ui, "word wrap method", methods, 2, &method, .label = "Word wrap method", .width = CUI_FILL)) {
                o->wrap_method = method ? EC_WRAP_COLUMN : EC_WRAP_WINDOW;
                changed = true;
            }
            changed |= ec_type_number(ui, "Format column number", &o->wrap_col, 1, EC_TYPE_COLUMN_MAX);
            break;
        }
        case 2:
            changed |= ec_type_number(ui, "Tab size", &o->indent.tab_size, 1, 64);
            changed |= cui_checkbox(ui, "Insert spaces instead of tab", &o->indent.insert_spaces);
            changed |= cui_checkbox(ui, "Enable auto indent", &o->indent.auto_indent);
            cui_row(ui, .gap = 6) {
                changed |= ec_type_character(ui, "Auto indent open", &o->indent.indent_open);
                changed |= ec_type_character(ui, "Auto indent close", &o->indent.indent_close);
                changed |= ec_type_character(ui, "End of statement", &o->indent.end_statement);
            }
            break;
        case 3:
            changed |= cui_checkbox(ui, "Show Column Marker", &o->show_markers);
            cui_text(ui, "Enter 0 to clear a marker.", .size = 11, .color = CUI_COLOR_TEXT_MUTED);
            for (int i = 0; i < EC_TYPE_MARKER_MAX; i += 2) {
                cui_row(ui, .gap = 6) {
                    for (int j = i; j < i + 2; j++) {
                        char label[24];
                        snprintf(label, sizeof label, "Marker %d", j + 1);
                        changed |= ec_type_number(ui, label, &o->markers[j], 0, EC_TYPE_COLUMN_MAX);
                    }
                }
            }
            break;
        case 4: {
            cui_select(ui, "syntax color group", syntax_colors, EC_TYPE_SYNTAX_COLOR_COUNT, &dlg->type_color,
                       .label = "Syntax element", .width = CUI_FILL);
            ec_type_syntax_color *entry = &o->colors[dlg->type_color];
            cui_push_id_int(ui, dlg->type_color);
            changed |= cui_checkbox(ui, "Use custom foreground", &entry->enabled);
            if (entry->enabled) {
                cui_color color = CUI_RGB(entry->rgb);
                if (cui_color_picker(ui, "Syntax foreground", &color)) {
                    entry->rgb = (uint32_t)color.r << 16 | (uint32_t)color.g << 8 | color.b;
                    changed = true;
                }
            }
            cui_pop_id(ui);
            break;
        }
        case 5: {
            cui_row(ui, .gap = 6) {
                changed |= (cui_input(ui, "type filename glob", p->fields.filename_glob, sizeof p->fields.filename_glob,
                                      .label = "An additional file name", .placeholder = "Makefile*", .width = CUI_FILL) & CUI_CHANGED) != 0;
                changed |= (cui_input(ui, "type first line regex", p->fields.first_line_regex, sizeof p->fields.first_line_regex,
                                      .label = "First line of file", .placeholder = "^#!.*python", .width = CUI_FILL) & CUI_CHANGED) != 0;
            }
            int encoding = o->default_encoding + 1;
            int count = ec_io_has_system_codec() || o->default_encoding == EC_ENC_SYSTEM ? 6 : 5;
            if (cui_select(ui, "type default encoding", encodings, count, &encoding,
                           .label = "Default encoding", .width = CUI_FILL)) {
                o->default_encoding = encoding - 1;
                changed = true;
            }
            changed |= cui_checkbox(ui, "Trim trailing spaces on save", &o->trim_trailing_spaces);
            changed |= cui_checkbox(ui, "Add to 'Common Files'", &o->common_files);
            if (dlg->associate_in_explorer) {
                changed |= cui_checkbox(ui, "Associate in Explorer", &o->associate_in_explorer,
                                        .disabled = !*p->fields.exts && !o->associate_in_explorer);
                cui_text(ui, "OK adds EditCraft to Open with for these extensions. Choose defaults in Windows Settings.",
                         .size = 11, .color = CUI_COLOR_TEXT_MUTED);
            }
            break;
        }
        }
    }
    cui_pop_id(ui);
    cui_pop_id(ui);
    if (changed) {
        dlg->profile_dirty = true;
        dlg->type_error[0] = 0;
    }
    if (dlg->type_error[0]) cui_text(ui, dlg->type_error, .color = CUI_COLOR_DANGER);
    else if (dlg->type_section == 5 && dlg->explorer_error[0])
        cui_text(ui, dlg->explorer_error, .color = CUI_COLOR_DANGER);
}

/* the pages of the list at the left, in its order: User tools sends on to the
 * dialog of the user tools. */
enum { EC_PREF_SETTINGS = 4, EC_PREF_TEMPLATES, EC_PREF_COLORS, EC_PREF_LAYOUT, EC_PREF_USER_TOOLS,
       EC_PREF_TOOLS, EC_PREF_PRINT, EC_PREF_SPELL, EC_PREF_TOOLBAR };
enum { EC_TEMPLATE_BROWSE = 1, EC_TEMPLATE_OPEN };

static void ec_template_select(ec_preferences_dialog *dlg, int index) {
    dlg->template_index = index;
    dlg->template_generation++;
    dlg->template_error[0] = 0;
    dlg->template_source_open = false;
}

static void ec_preferences_templates(cui_ctx *ui, ec_preferences_dialog *dlg, float height) {
    ec_templates *templates = &dlg->draft.templates;
    const float row_height = 38; /* matches the single-line cui_list_item height */
    int first, last;
    cui_virtual_list_begin(ui, "templates", templates->count, row_height, CUI_PX(height), &first, &last);
    for (int i = first; i < last; i++) {
        cui_push_id_int(ui, i);
        const char *name = templates->entries[i].name;
        if (cui_list_item(ui, *name ? name : "(Unnamed template)", .selected = dlg->template_index == i))
            ec_template_select(dlg, i);
        cui_pop_id(ui);
    }
    if (!templates->count) cui_text(ui, "No templates registered.", .color = CUI_COLOR_TEXT_MUTED);
    cui_virtual_list_end(ui);
    cui_row(ui, .gap = 6) {
        if (cui_button(ui, "Add", .disabled = templates->count == EC_TEMPLATE_MAX)) {
            int index = templates->count++;
            templates->entries[index] = (ec_template){ .name = "New template" };
            ec_template_select(dlg, index);
            cui_scroll_to(ui, "templates", (float)index * row_height - height * 0.5f);
        }
        int index = dlg->template_index;
        if (cui_button(ui, "Remove", .disabled = index < 0) && index >= 0) {
            templates->count--;
            memmove(&templates->entries[index], &templates->entries[index + 1],
                    (size_t)(templates->count - index) * sizeof templates->entries[0]);
            ec_template_select(dlg, index < templates->count ? index : templates->count - 1);
        }
        index = dlg->template_index;
        bool up = cui_button(ui, "Up", .disabled = index <= 0);
        bool down = cui_button(ui, "Down", .disabled = index < 0 || index + 1 >= templates->count);
        if ((up && index > 0) || (down && index >= 0 && index + 1 < templates->count)) {
            int target = index + (up ? -1 : 1);
            ec_template swap = templates->entries[index];
            templates->entries[index] = templates->entries[target];
            templates->entries[target] = swap;
            ec_template_select(dlg, target);
            cui_scroll_to(ui, "templates", (float)target * row_height - height * 0.5f);
        }
        if (cui_button(ui, "Reset Default")) {
            ec_templates_defaults(templates);
            ec_template_select(dlg, 0);
            cui_scroll_to(ui, "templates", 0);
        }
    }
    if (dlg->template_index >= 0) {
        ec_template *entry = &templates->entries[dlg->template_index];
        cui_push_id_int(ui, (int)dlg->template_generation);
        int edited = cui_input(ui, "template name", entry->name, sizeof entry->name, .label = "Menu text", .width = CUI_FILL);
        edited |= cui_input(ui, "template path", entry->path, sizeof entry->path, .label = "File path", .width = CUI_FILL);
        if (edited & CUI_CHANGED) {
            dlg->template_error[0] = 0;
            dlg->template_source_open = false;
        }
        cui_pop_id(ui);
        cui_row(ui, .gap = 6) {
            if (cui_button(ui, "Browse")) dlg->template_action = EC_TEMPLATE_BROWSE;
            if (cui_button(ui, "Open", .disabled = !entry->path[0])) dlg->template_action = EC_TEMPLATE_OPEN;
        }
    }
    if (dlg->template_error[0]) cui_text(ui, dlg->template_error, .color = CUI_COLOR_DANGER);
    else if (dlg->template_source_open) cui_text(ui, "Template file opened in the editor.", .color = CUI_COLOR_TEXT_MUTED);
}

void ec_preferences_open(ec_app *a) {
    ec_preferences_dialog *dlg = &a->preferences;
    dlg->draft = a->prefs;
    ec_toolbar_page_open(&dlg->toolbar);
    memset(dlg->collapsed, 0, sizeof dlg->collapsed);
    ec_layout_draft_open(&dlg->layout, &a->prefs.layout);
    ec_colors_page_open(&dlg->colors_page);
    dlg->font_size = a->font_size;
    dlg->error[0] = 0;
    dlg->command = EC_CMD_NONE;
    dlg->filter[0] = dlg->shortcut[0] = 0;
    ec_file_types_profiles_copy(&dlg->type_profiles);
    for (size_t i = 0; i < dlg->type_profiles.count; i++) {
        const ec_type_profile *type = &dlg->type_profiles.types[i];
        int origin = type->builtin < 0 ? ec_file_type_of_name_exact(type->fields.name) : ec_file_type_builtin_index(type->builtin);
        dlg->type_origins[i] = origin;
        const ec_function_profile *function = origin >= 0 ? ec_function_profile_get(&a->prefs, type->fields.name) : NULL;
        dlg->type_function_set[i] = function != NULL;
        if (function) dlg->type_functions[i] = *function;
    }
    ec_prefs_sync_custom(dlg);
    dlg->custom_selected = -1;
    dlg->custom_dirty = dlg->profile_dirty = false;
    dlg->function_mode = dlg->all_types = false;
    dlg->type_index = dlg->type_section = dlg->type_color = 0;
    dlg->template_action = 0;
    ec_template_select(dlg, dlg->draft.templates.count ? 0 : -1);
    dlg->type_error[0] = 0;
    ec_type_form_load(dlg, -1);
    for (int i = 0; i < 4; i++) snprintf(dlg->margin[i], sizeof dlg->margin[i], "%d", a->prefs.print.margin[i]);   /* the Print page */
    snprintf(dlg->first_page, sizeof dlg->first_page, "%d", a->prefs.print.first_page);
    dlg->print_error[0] = 0;
    dlg->print_generation++;
    dlg->spell_browse = 0;
    dlg->spell_error[0] = 0;
    dlg->spell_generation++;
    memset(dlg->spell_alternate, 0, sizeof dlg->spell_alternate);
    dlg->reveal_page = true;
    dlg->open = true;
}

/* Permanent Settings goes to the matching type's draft, not a copy of the
 * current tab's temporary overrides. Only OK applies it. */
void ec_preferences_open_type(ec_app *a, int type) {
    ec_preferences_open(a);
    ec_preferences_dialog *dlg = &a->preferences;
    dlg->page = EC_PREF_SETTINGS;
    dlg->type_index = ec_prefs_type_from_origin(dlg, type);
    dlg->all_types = true;
}

void ec_preferences_open_templates(ec_app *a) {
    ec_preferences_open(a);
    a->preferences.page = EC_PREF_TEMPLATES;
}

void ec_preferences_open_layout(ec_app *a) {
    ec_preferences_open(a);
    a->preferences.page = EC_PREF_LAYOUT;
}

void ec_preferences_open_print(ec_app *a) {
    ec_preferences_open(a);
    a->preferences.page = EC_PREF_PRINT;
}

void ec_preferences_open_spell(ec_app *a) {
    ec_preferences_open(a);
    a->preferences.page = EC_PREF_SPELL;
}

static int ec_prefs_live_type(const ec_type_profile *profile) {
    return profile->builtin < 0 ? ec_file_type_of_name_exact(profile->fields.name) : ec_file_type_builtin_index(profile->builtin);
}

static bool ec_prefs_apply_types(ec_app *a, ec_preferences_dialog *dlg) {
    int *old_types = a->count ? malloc((size_t)a->count * sizeof *old_types) : NULL;
    if (a->count && !old_types) {
        snprintf(dlg->type_error, sizeof dlg->type_error, "Not enough memory to update open documents.");
        return false;
    }
    /* Detected types follow new associations. Explicit choices follow their profile. */
    for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        old_types[i] = d->file_type == ec_file_type_detect(d->doc.name, &d->doc) ? -1 : d->file_type;
    }
    if (!ec_file_types_set_profiles(&dlg->type_profiles, dlg->type_error, sizeof dlg->type_error)) {
        free(old_types);
        return false;
    }
    int new_types[EC_FILE_TYPE_MAX];
    for (size_t i = 0; i < EC_FILE_TYPE_MAX; i++) new_types[i] = -1;
    for (size_t i = 0; i < dlg->type_profiles.count; i++) {
        int origin = dlg->type_origins[i];
        if (origin >= 0) new_types[origin] = ec_prefs_live_type(&dlg->type_profiles.types[i]);
    }
    for (int i = 0; i < a->count; i++) {
        ec_document *d = &a->docs[i];
        int old = old_types[i];
        int type = old >= 0 ? new_types[old] : -1;
        if (type < 0) type = ec_file_type_detect(d->doc.name, &d->doc);
        ec_app_set_file_type(a, d, type);
    }
    free(old_types);
    for (size_t i = 0; i < dlg->type_profiles.count; i++) dlg->type_origins[i] = ec_prefs_live_type(&dlg->type_profiles.types[i]);
    dlg->profile_dirty = false;
    return true;
}

static void ec_prefs_apply_function_patterns(ec_preferences_dialog *dlg) {
    dlg->draft.function_profile_count = 0;
    for (size_t i = 0; i < dlg->type_profiles.count; i++) {
        const ec_type_profile *type = &dlg->type_profiles.types[i];
        if (!dlg->type_function_set[i] || ec_prefs_live_type(type) < 0) continue;
        ec_function_profile *function = &dlg->draft.function_profiles[dlg->draft.function_profile_count++];
        *function = dlg->type_functions[i];
        snprintf(function->name, sizeof function->name, "%s", type->fields.name);
    }
}

/* Leave both paths empty for an unconfigured spell checker. The dictionary
 * loader checks availability when Spell Check runs, never in the dialog. */
static bool ec_prefs_spell_source(ec_preferences_dialog *dlg, int index, const char *source) {
    const char *error = NULL;
    size_t n = strlen(source);
    if (!n) return true;
    if (n >= sizeof dlg->draft.spell.language[index] || strpbrk(source, "\r\n") || !ec_utf8_valid(source, n))
        error = "Enter one line of UTF-8 text (up to 511 bytes).";
    else if (dlg->draft.spell.system) {
        if (strspn(source, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") != n ||
            source[0] == '-' || source[n - 1] == '-' || strstr(source, "--"))
            error = "Enter a Windows language tag such as en-US.";
    } else {
#ifdef _WIN32
        bool drive = isalpha((unsigned char)source[0]) && source[1] == ':';
        bool absolute = n >= 3 && ((drive && strchr("/\\", source[2])) ||
                                  (strchr("/\\", source[0]) && strchr("/\\", source[1])));
#else
        bool absolute = source[0] == '/';
#endif
        if (!absolute) error = "Enter an absolute path to a word list.";
    }
    if (error) snprintf(dlg->spell_error, sizeof dlg->spell_error, "Language %d: %s", index + 1, error);
    return !error;
}

void ec_preferences_pending(ec_app *a) {
    ec_preferences_dialog *dlg = &a->preferences;
    if (dlg->open) ec_colors_page_pending(&dlg->colors_page, &dlg->draft.colors, NULL);
    if (dlg->spell_browse) {
        int index = dlg->spell_browse - 1;
        char path[EC_PATH_MAX] = "";
        dlg->spell_browse = 0;
        if (dlg->open && !dlg->draft.spell.system && a->pick_file && a->pick_file(a, false, path, sizeof path) &&
            path[0] && ec_prefs_spell_source(dlg, index, path)) {
            memcpy(dlg->draft.spell.language[index], path, strlen(path) + 1);
            dlg->spell_error[0] = 0;
            dlg->spell_generation++;
        }
    }
    int action = dlg->template_action;
    dlg->template_action = 0;
    if (action && dlg->open && dlg->template_index >= 0 && dlg->template_index < dlg->draft.templates.count) {
        ec_template *entry = &dlg->draft.templates.entries[dlg->template_index];
        if (action == EC_TEMPLATE_BROWSE && a->pick_file) {
            char path[EC_PATH_MAX] = "";
            if (a->pick_file(a, false, path, sizeof path) && path[0]) {
                snprintf(entry->path, sizeof entry->path, "%s", path);
                if (strcmp(entry->name, "New template") == 0 || !entry->name[0]) {
                    const char *name = ec_path_name(path);
                    if (strlen(name) < sizeof entry->name) snprintf(entry->name, sizeof entry->name, "%s", name);
                }
                ec_template_select(dlg, dlg->template_index);
            }
        } else if (action == EC_TEMPLATE_OPEN) {
            char *path = ec_template_resolve(a, entry->path);
            dlg->template_source_open = path && ec_app_open(a, path);
            if (dlg->template_source_open) dlg->template_error[0] = 0;
            else snprintf(dlg->template_error, sizeof dlg->template_error, "Could not open the template file.");
            free(path);
        }
    }
    if (!dlg->pending) return;
    dlg->pending = false;
    bool had_explorer_extensions = dlg->associate_in_explorer && ec_file_types_explorer_extensions(NULL, 0) != 0;
    if (dlg->profile_dirty && !ec_prefs_apply_types(a, dlg)) {
        dlg->open = dlg->reveal_page = true;
        dlg->page = EC_PREF_SETTINGS;
        return;
    }
    if (had_explorer_extensions) dlg->explorer_update_pending = true;
    if (memcmp(&a->prefs.colors, &dlg->draft.colors, sizeof a->prefs.colors) != 0 && a->config_dir &&
        !ec_colors_settings_save(&dlg->draft.colors, a->config_dir)) {
        ec_app_statusf(a, "The color settings could not be saved.");
        dlg->open = dlg->reveal_page = true;
        dlg->page = EC_PREF_COLORS;
        return;
    }
    ec_prefs_apply_function_patterns(dlg);
    a->prefs = dlg->draft;
    ec_app_trim_recent(a);
    dlg->profile_dirty = dlg->custom_dirty = false;
    a->font_size = (float)dlg->font_size;
    a->editor_focus_request = !dlg->open;
    if (dlg->associate_in_explorer) {
        char extensions[EC_FILE_TYPE_EXT_LIST_CAP];
        bool has_extensions = ec_file_types_explorer_extensions(extensions, sizeof extensions) != 0;
        if (has_extensions || dlg->explorer_update_pending) {
            dlg->explorer_error[0] = 0;
            dlg->explorer_update_pending = !dlg->associate_in_explorer(extensions, dlg->explorer_error,
                                                                        sizeof dlg->explorer_error);
            if (dlg->explorer_update_pending) ec_app_statusf(a, "%s", dlg->explorer_error);
        }
    }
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

/* The Print page, as the manual lists it: Margins, Draw margin in preview,
 * Header and footer, Beginning page number, Default, Draw separating line,
 * Ignore header/footer, Ignore text color, Always apply word wrap, Hide line
 * numbers, Printer Setup. */
static void ec_preferences_print(cui_ctx *ui, ec_app *a, float height) {
    ec_preferences_dialog *dlg = &a->preferences;
    ec_print_prefs *print = &dlg->draft.print;
    char font[EC_PATH_MAX + 48];
    cui_push_id_int(ui, (int)dlg->print_generation);
    cui_scroll(ui, .id = "print preferences", .height = CUI_PX(height), .gap = 8) {
        cui_text(ui, "Margins", .size = 15);
        cui_row(ui, .width = CUI_FILL, .gap = 8) {
            cui_input(ui, "left margin", dlg->margin[EC_PRINT_MARGIN_LEFT], sizeof dlg->margin[0], .label = "Left (mm)", .width = CUI_FILL);
            cui_input(ui, "right margin", dlg->margin[EC_PRINT_MARGIN_RIGHT], sizeof dlg->margin[0], .label = "Right (mm)", .width = CUI_FILL);
            cui_input(ui, "top margin", dlg->margin[EC_PRINT_MARGIN_TOP], sizeof dlg->margin[0], .label = "Top (mm)", .width = CUI_FILL);
            cui_input(ui, "bottom margin", dlg->margin[EC_PRINT_MARGIN_BOTTOM], sizeof dlg->margin[0], .label = "Bottom (mm)", .width = CUI_FILL);
        }
        cui_text(ui, "Header and footer", .size = 15);
        cui_input(ui, "header", print->header, sizeof print->header, .label = "Header", .placeholder = "Text, with the macros below", .width = CUI_FILL);
        cui_input(ui, "footer", print->footer, sizeof print->footer, .label = "Footer", .placeholder = "Text, with the macros below", .width = CUI_FILL);
        cui_text(ui, "&f file name    &F full path    &p page    &P pages    &d date    &t time    &s file time stamp", .color = CUI_COLOR_TEXT_MUTED);
        cui_text(ui, "&L left    &C centre (the default)    &R right    && an ampersand", .color = CUI_COLOR_TEXT_MUTED);
        cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_CENTER) {
            cui_input(ui, "beginning page number", dlg->first_page, sizeof dlg->first_page, .label = "Beginning page number", .width = CUI_PX(180));
            if (cui_button(ui, "Default", .size = CUI_SIZE_SM)) {   /* the header and the footer as the program has them at first */
                ec_print_prefs fresh;
                ec_print_prefs_defaults(&fresh);
                snprintf(print->header, sizeof print->header, "%s", fresh.header);
                snprintf(print->footer, sizeof print->footer, "%s", fresh.footer);
            }
        }
        cui_checkbox(ui, "Draw margin in preview", &print->draw_margin);
        cui_checkbox(ui, "Draw separating line", &print->separate_line);
        cui_checkbox(ui, "Ignore header/footer", &print->ignore_header);
        cui_checkbox(ui, "Ignore text color", &print->ignore_color);
        cui_checkbox(ui, "Always apply word wrap", &print->always_wrap);
        cui_checkbox(ui, "Hide line numbers", &print->hide_numbers);
        if (cui_button(ui, "Printer Setup")) a->print.setup_asked = true;   /* the system's dialog, when the next frame begins */
        if (dlg->print_error[0]) cui_text(ui, dlg->print_error, .color = CUI_COLOR_DANGER);
        if (print->mirror) cui_text(ui, "The pages are set in the screen font (View > Printer Font > Mirror Screen Font).", .color = CUI_COLOR_TEXT_MUTED);
        else {
            snprintf(font, sizeof font, "The pages are set in %s, %d pt (View > Printer Font > Set Printer Font).",
                     a->printer_font_file[0] ? a->printer_font_file : "the default font", (int)(a->printer_font_size + 0.5f));
            cui_text(ui, font, .color = CUI_COLOR_TEXT_MUTED);
        }
    }
    cui_pop_id(ui);
}

/* a whole number from `least` to `most`, nothing else on the line */
static bool ec_prefs_number(const char *text, long least, long most, long *out) {
    char *end;
    long n;
    while (*text == ' ' || *text == '\t') text++;
    if (*text == '+' || *text == '-') return false;
    if (!*text) return false;
    n = strtol(text, &end, 10);
    while (*end == ' ' || *end == '\t') end++;
    if (*end || n < least || n > most) return false;
    *out = n;
    return true;
}

/* The numbers of the Print page go into the draft; false, with a word under
 * the page, when a field does not hold what it should */
static bool ec_prefs_print_store(ec_preferences_dialog *dlg) {
    static const char *const names[] = { "left", "right", "top", "bottom" };
    long n;
    for (int i = 0; i < 4; i++) {
        if (!ec_prefs_number(dlg->margin[i], 0, 100, &n)) {
            snprintf(dlg->print_error, sizeof dlg->print_error, "The %s margin is a number of millimetres from 0 to 100.", names[i]);
            return false;
        }
        dlg->draft.print.margin[i] = (int)n;
    }
    if (!ec_prefs_number(dlg->first_page, 1, 999999, &n)) {
        snprintf(dlg->print_error, sizeof dlg->print_error, "The beginning page number is from 1 to 999999.");
        return false;
    }
    dlg->draft.print.first_page = (int)n;
    if (!ec_print_prefs_valid(&dlg->draft.print, dlg->print_error, sizeof dlg->print_error)) return false;
    dlg->print_error[0] = 0;
    return true;
}

static void ec_preferences_spell(cui_ctx *ui, ec_app *a, float height) {
    ec_preferences_dialog *dlg = &a->preferences;
    ec_spell_options *spell = &dlg->draft.spell;
    bool disable_system = false;
#ifndef _WIN32
    disable_system = !spell->system;   /* allow a Windows configuration to switch to word lists */
#endif
    cui_scroll(ui, .id = "spell preferences", .height = CUI_PX(height), .gap = 8) {
        cui_checkbox(ui, "Ignore URLs and E-mail addresses", &spell->ignore_urls);
        cui_checkbox(ui, "Ignore all-caps words", &spell->ignore_caps);
        cui_checkbox(ui, "Ignore mixed case", &spell->ignore_mixed);
        cui_checkbox(ui, "Skip HTML tags", &spell->skip_html);
        cui_checkbox(ui, "Check the Latin alphabet only", &spell->latin_only);
        if (cui_checkbox(ui, "Use system Spell Checker API", &spell->system, .disabled = disable_system)) {
            char saved[sizeof spell->language];
            memcpy(saved, spell->language, sizeof saved);
            memcpy(spell->language, dlg->spell_alternate, sizeof saved);
            memcpy(dlg->spell_alternate, saved, sizeof saved);
            dlg->spell_error[0] = 0;
            dlg->spell_generation++;
        }
        cui_text(ui, spell->system ? "Enter Windows language tags. Language 1 defaults to en-US."
                                   : "Use absolute paths to UTF-8 word lists, one English word per line.",
                 .size = 12, .color = CUI_COLOR_TEXT_MUTED);
        for (int i = 0; i < 2; i++) {
            const char *label = i ? "Language 2" : "Language 1";
            cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_END) {
                cui_push_id_int(ui, (int)dlg->spell_generation);
                if (cui_input(ui, label, spell->language[i], sizeof spell->language[i], .label = label,
                              .placeholder = i ? "Optional" : spell->system ? "en-US" : "Word list path",
                              .width = CUI_FILL) & CUI_CHANGED) dlg->spell_error[0] = 0;
                cui_pop_id(ui);
                if (!spell->system) {
                    cui_push_id(ui, label);
                    if (cui_button(ui, "Browse", .disabled = !a->pick_file)) {
                        dlg->spell_browse = i + 1;
                        cui_request_wakeup(ui, 0);
                    }
                    cui_pop_id(ui);
                }
            }
        }
        if (dlg->spell_error[0]) cui_text(ui, dlg->spell_error, .color = CUI_COLOR_DANGER);
    }
}

/* Display order follows the three Preferences branches. Page IDs stay stable
 * for commands that open a particular page, regardless of collapsed rows. */
typedef struct ec_pref_page { const char *label; int page, group; bool root; } ec_pref_page;
static const ec_pref_page ec_pref_pages[] = {
    { "General", 0, 0, true }, { "Fonts", 1, 0, false }, { "Colors", EC_PREF_COLORS, 0, false },
    { "Print", EC_PREF_PRINT, 0, false }, { "File", 2, 1, true },
    { "Settings & Syntax", EC_PREF_SETTINGS, 1, false }, { "Templates", EC_PREF_TEMPLATES, 1, false },
    { "Tools", EC_PREF_TOOLS, 2, true }, { "User tools", EC_PREF_USER_TOOLS, 2, false },
    { "Keyboard", 3, 2, false }, { "Spell checker", EC_PREF_SPELL, 2, false },
    { "Toolbar", EC_PREF_TOOLBAR, 2, false }, { "Layout", EC_PREF_LAYOUT, 2, false }
};

enum { EC_PAGE_COUNT = sizeof ec_pref_pages / sizeof ec_pref_pages[0] };

typedef struct ec_page_paint {
    const ec_pref_page *item;
    cui_id id;
    bool selected, collapsed, hover;
} ec_page_paint;

/* A compact row can shrink to 21 points on a short display. The disclosure
 * arrow and label have separate actions, even though both select a page. */
static void ec_paint_page(cui_ctx *ui, cui_rect r, void *user) {
    const ec_page_paint *p = user;
    const ec_pref_page *item = p->item;
    cui_color fg = p->selected || item->root ? CUI_COLOR_FOREGROUND : CUI_COLOR_TEXT_SECONDARY;
    cui_font font = item->root || p->selected ? CUI_FONT_MEDIUM : CUI_FONT_BODY;
    float size = cui_theme_get(ui)->text_body * cui_theme_get(ui)->font_scale;
    cui_text_metrics t = cui_measure_text(ui, font, size, item->label, -1);
    if (p->selected || p->hover) cui_draw_rect(ui, r, CUI_CORNERS(5), p->selected ? CUI_COLOR_ACCENT_SUBTLE : CUI_COLOR_HOVER);
    if (cui_focus_visible(ui, p->id)) cui_draw_rect_border(ui, r, CUI_CORNERS(5), CUI_TRANSPARENT, CUI_COLOR_ACCENT, 1);
    if (item->root) cui_draw_icon(ui, p->collapsed ? CUI_ICON_CHEVRON_RIGHT : CUI_ICON_CHEVRON_DOWN,
                                  (cui_rect){r.x + 3, r.y, 20, r.h}, 14, fg);
    cui_draw_text(ui, font, size, (cui_vec2){r.x + (item->root ? 26 : 42), r.y + (r.h - t.height) * 0.5f}, fg, item->label, -1);
}

static void ec_preferences_tree(cui_ctx *ui, ec_preferences_dialog *dlg, float height) {
    int selected = 0, row = 0, selected_row = 0;
    for (int i = 0; i < EC_PAGE_COUNT; i++) if (ec_pref_pages[i].page == dlg->page) selected = i;
    /* The cursor belongs to the selected page, even when keyboard focus is
     * still on the row that was clicked before a sequence of arrow keys. */
    cui_push_id(ui, "categories");
    for (int i = 0; i < EC_PAGE_COUNT; i++) {
        if (cui_focused_id(ui) != cui_make_id(ui, ec_pref_pages[i].label)) continue;
        int step = cui_key_pressed(ui, CUI_KEY_DOWN) ? 1 : cui_key_pressed(ui, CUI_KEY_UP) ? -1 : 0;
        if (step) {
            for (int k = selected + step; k >= 0 && k < EC_PAGE_COUNT; k += step) {
                if (!ec_pref_pages[k].root && dlg->collapsed[ec_pref_pages[k].group]) continue;
                selected = k;
                dlg->page = ec_pref_pages[k].page;
                dlg->reveal_page = true;
                break;
            }
        }
        if (cui_key_pressed(ui, CUI_KEY_LEFT) || cui_key_pressed(ui, CUI_KEY_RIGHT)) {
            int group = ec_pref_pages[selected].group;
            while (selected > 0 && !ec_pref_pages[selected].root) selected--;
            dlg->page = ec_pref_pages[selected].page;
            dlg->collapsed[group] = cui_key_pressed(ui, CUI_KEY_LEFT);
            cui_request_wakeup(ui, 0);
        }
        break;
    }
    cui_pop_id(ui);
    if (dlg->reveal_page && !ec_pref_pages[selected].root) dlg->collapsed[ec_pref_pages[selected].group] = false;
    float size = cui_theme_get(ui)->text_body * cui_theme_get(ui)->font_scale;
    float width = fmaxf(182, ceilf(cui_measure_text(ui, CUI_FONT_MEDIUM, size, "Settings & Syntax", -1).width) + 68);
    float h = fmaxf(ceilf(size + 6), fminf(32, floorf((height - 2) / EC_PAGE_COUNT)));
    cui_box(ui, .width = CUI_PX(width), .height = CUI_PX(height), .border = 1, .border_color = CUI_COLOR_BORDER,
            .radius = 7, .pad = 1, .bg = CUI_COLOR_SURFACE) {
        cui_scroll(ui, .id = "preferences pages", .width = CUI_FILL, .height = CUI_FILL) {
            cui_push_id(ui, "categories");
            for (int i = 0; i < EC_PAGE_COUNT; i++) {
                const ec_pref_page *item = &ec_pref_pages[i];
                bool *fold = &dlg->collapsed[item->group];
                if (!item->root && *fold) continue;
                if (selected == i) selected_row = row;
                cui_id id = cui_make_id(ui, item->label);
                cui_rect r = cui_get_rect(ui, id);
                cui_vec2 m = cui_mouse_pos(ui);
                bool hover = m.x >= r.x && m.x < r.x + r.w && m.y >= r.y && m.y < r.y + r.h;
                ec_page_paint paint = {item, id, selected == i, *fold, hover};
                cui_canvas_result result = cui_canvas_ex(ui, item->label, CUI_FILL, CUI_PX(h), ec_paint_page, &paint, sizeof paint,
                                                         &(cui_canvas_opts){ .focusable = true });
                if (result.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
                if (item->root && result.clicked && result.hovered && result.mouse.x < 24) {
                    *fold = !*fold;
                    if (*fold && ec_pref_pages[selected].group == item->group) dlg->page = item->page;
                    cui_request_wakeup(ui, 0);
                } else if (result.clicked) {
                    dlg->page = item->page;
                    *fold = false;
                    cui_request_wakeup(ui, 0);
                }
                row++;
            }
            cui_pop_id(ui);
        }
        if (dlg->reveal_page) {
            cui_scroll_to(ui, "preferences pages", fmaxf(0, (selected_row + 1) * h - height + 2));
            dlg->reveal_page = false;
        }
    }
}

static void ec_preferences_general(cui_ctx *ui, ec_preferences *prefs) {
    bool compact = cui_viewport_size(ui).y < 550;
    cui_scroll(ui, .id = "general preferences", .height = CUI_FILL, .gap = compact ? 5.0f : 11.0f) {
        cui_text(ui, "Startup", .font = CUI_FONT_MEDIUM, .size = 15);
        cui_checkbox(ui, "Reload working files on startup", &prefs->reload_files);
        cui_checkbox(ui, "Reload unsaved buffers", &prefs->reload_buffers);
        cui_checkbox(ui, "Create new document on startup", &prefs->create_document);
        cui_separator(ui);
        cui_text(ui, "Recent files", .font = CUI_FONT_MEDIUM, .size = 15);
        double limit = prefs->recent_limit;
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_column(ui, .width = CUI_FILL) {
                cui_text(ui, "Number of recent files");
                if (!compact) cui_text(ui, "Set to 0 to clear and disable the list.", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            }
            if (cui_number(ui, "recent file limit", &limit, 0, EC_RECENT_MAX, .width = CUI_PX(110))) prefs->recent_limit = (int)limit;
        }
        if (compact && !prefs->recent_limit) cui_text(ui, "0 clears and disables the list.", .color = CUI_COLOR_WARNING);
        cui_checkbox(ui, "Restore cursor and scroll position", &prefs->restore_place, .disabled = !prefs->recent_limit);
        cui_separator(ui);
        cui_text(ui, "Editing", .font = CUI_FONT_MEDIUM, .size = 15);
        cui_checkbox(ui, "HOME key goes to first non-space character", &prefs->smart_home);
    }
}

void ec_preferences_panel(cui_ctx *ui, ec_app *a) {
    ec_preferences_dialog *dlg = &a->preferences;
    static const char *eols[] = { "PC (CRLF)", "UNIX (LF)", "Mac (CR)" };
    static const char *encs[] = { "UTF-8", "UTF-8 BOM", "UTF-16 LE", "UTF-16 BE", "ANSI" };
    if (!dlg->open) return;
    float height = cui_viewport_size(ui).y;
    float body_height = fminf(420, fmaxf(110, height - 202));
    float list_height = fmaxf(64, body_height - 126);
    a->dialog_open = true;
    cui_dialog(ui, "Preferences", &dlg->open, .width = 760, .draggable = true) {
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(body_height), .align = CUI_ALIGN_START, .gap = 18) {
            ec_preferences_tree(ui, dlg, body_height);
            cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 8) {
                switch (dlg->page) {
                case 0: ec_preferences_general(ui, &dlg->draft); break;
                case 1:
                    cui_scroll(ui, .id = "font preferences", .height = CUI_FILL, .gap = 8) {
                        cui_text(ui, "Edit Window", .size = 15);
                        cui_number(ui, "editor font size", &dlg->font_size, 6, 72, .label = "Size", .suffix = "pt", .width = CUI_FILL);
                        cui_number(ui, "editor line spacing", &dlg->draft.line_spacing, 100, 200, .label = "Line space", .suffix = "%", .step = 5, .width = CUI_FILL);
                        cui_checkbox(ui, "Printer font mirrors screen font", &dlg->draft.print.mirror);
                        if (!dlg->draft.print.mirror) {
                            char font[EC_PATH_MAX + 48];
                            snprintf(font, sizeof font, "Printer font: %s, %d pt", a->printer_font_file[0] ? a->printer_font_file : "the default font",
                                     (int)(a->printer_font_size + 0.5f));
                            cui_text(ui, font, .color = CUI_COLOR_TEXT_MUTED);
                            if (cui_button(ui, "Set Printer Font", .size = CUI_SIZE_SM)) {
                                dlg->open = false;
                                ec_app_post_command(EC_VIEW_PRINTER_FONT);
                                cui_request_wakeup(ui, 0);
                            }
                        }
                    }
                    break;
                case 2:
                    cui_scroll(ui, .id = "file preferences", .height = CUI_PX(body_height), .gap = 8) {
                        cui_select(ui, "default eol", eols, 3, &dlg->draft.eol, .label = "Create new file as", .width = CUI_FILL);
                        cui_select(ui, "default encoding", encs, ec_io_has_system_codec() ? 5 : 4, &dlg->draft.encoding,
                                   .label = "Default encoding", .width = CUI_FILL);
                        cui_checkbox(ui, "Check file modification when saving", &dlg->draft.file_changes.check_save);
                        cui_checkbox(ui, "Check file modification when activated", &dlg->draft.file_changes.check_activate);
                        cui_checkbox(ui, "Lock file when checking modification", &dlg->draft.file_changes.lock_check);
                        cui_checkbox(ui, "Reload modified files automatically", &dlg->draft.file_changes.auto_reload);
                        cui_checkbox(ui, "Check file deletion", &dlg->draft.file_changes.check_delete);
                    }
                    break;
                case 3:
                    cui_scroll(ui, .id = "keyboard preferences", .height = CUI_FILL, .gap = 8) {
                        ec_preferences_keyboard(ui, dlg, list_height);
                    }
                    break;
                case EC_PREF_SETTINGS:
                    cui_scroll(ui, .id = "settings preferences", .height = CUI_FILL, .gap = 8, .horizontal = true) {
                        if (dlg->function_mode) ec_preferences_functions(ui, dlg);
                        else if (dlg->all_types) ec_preferences_all_types(ui, dlg, fmaxf(310, body_height));
                        else ec_preferences_types(ui, a, height < 500 ? 64 : 96);
                    }
                    break;
                case EC_PREF_TEMPLATES:
                    cui_scroll(ui, .id = "template preferences", .height = CUI_FILL, .gap = 8, .horizontal = true) {
                        ec_preferences_templates(ui, dlg, height < 500 ? 64 : 120);
                    }
                    break;
                case EC_PREF_TOOLBAR: ec_toolbar_page(ui, &dlg->toolbar, &dlg->draft.toolbar, body_height); break;
                case EC_PREF_COLORS:
                    cui_scroll(ui, .id = "colors preferences", .height = CUI_FILL) {
                        ec_colors_page_draw(ui, &dlg->colors_page, &dlg->draft.colors);
                    }
                    break;
                case EC_PREF_LAYOUT:
                    cui_scroll(ui, .id = "layout preferences", .height = CUI_FILL) {
                        ec_layout_page(ui, &dlg->layout);
                    }
                    break;
                case EC_PREF_TOOLS:
                    /* the fields of the manual's Tools page that do not belong to a window this program has not */
                    cui_scroll(ui, .id = "tools preferences", .height = CUI_PX(body_height), .gap = 8) {
                        ec_tools_prefs *tools = &dlg->draft.tools;
                        cui_text(ui, "View in Browser", .size = 15);
                        for (int i = 0; i < 4; i++) {
                            char label[24];
                            snprintf(label, sizeof label, "Browser %d", i + 1);
                            cui_push_id_int(ui, i);
                            cui_input(ui, "browser location", tools->browser[i], sizeof tools->browser[i], .label = label,
                                      .placeholder = "The system's default browser", .width = CUI_FILL);
                            cui_pop_id(ui);
                        }
                        cui_checkbox(ui, "Use temporary file in browser preview", &tools->temp_file);
                        cui_text(ui, "Web server", .size = 15);
                        cui_input(ui, "web server root", tools->web_root, sizeof tools->web_root, .label = "Web server root directory", .width = CUI_FILL);
                        cui_input(ui, "web server host", tools->web_host, sizeof tools->web_host, .label = "Web server IP or host name",
                                  .placeholder = "localhost", .width = CUI_FILL);
                    }
                    break;
                case EC_PREF_PRINT: ec_preferences_print(ui, a, body_height); break;
                case EC_PREF_SPELL: ec_preferences_spell(ui, a, body_height); break;
                default:
                    if (cui_button(ui, "Configure User Tools")) {
                        dlg->open = false;
                        ec_app_post_command(EC_TOOLS_CONFIGURE_USER_TOOLS);
                        cui_request_wakeup(ui, 0);
                    }
                    break;
                }
            }
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) dlg->open = false;
            bool apply = cui_button(ui, "Apply");
            bool accept = cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY);
            if (dlg->open && (apply || accept)) {
                int invalid = -1;
                for (int i = 0; i < dlg->draft.templates.count; i++) {
                    if (!ec_template_valid(&dlg->draft.templates.entries[i])) { invalid = i; break; }
                }
                if (invalid >= 0) {
                    dlg->page = EC_PREF_TEMPLATES;
                    ec_template_select(dlg, invalid);
                    snprintf(dlg->template_error, sizeof dlg->template_error, "Enter valid menu text and a file path for each template.");
                } else if (dlg->function_mode && !ec_preferences_function_store(dlg)) dlg->page = EC_PREF_SETTINGS;
                else if (!ec_layout_draft_apply(&dlg->layout, &dlg->draft.layout)) dlg->page = EC_PREF_LAYOUT;
                else if (!ec_prefs_print_store(dlg)) dlg->page = EC_PREF_PRINT;   /* a margin or the page number is not a number: said under the page */
                else if (!ec_prefs_spell_source(dlg, 0, dlg->draft.spell.language[0]) ||
                         !ec_prefs_spell_source(dlg, 1, dlg->draft.spell.language[1])) {
                    dlg->page = EC_PREF_SPELL;
                    dlg->reveal_page = true;
                } else { dlg->pending = true; dlg->open = apply; cui_request_wakeup(ui, 0); }
                if (!dlg->pending) dlg->reveal_page = true;
            }
        }
    }
}
