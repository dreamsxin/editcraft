/* The standard toolbar. Commands keep their menu identity even when moved,
 * hidden, or chosen from the overflow menu. */
#include "app/toolbar.h"
#include "app/commands.h"

#include <ctype.h>
#include <string.h>

static const ec_toolbar_item standard[] = {
    { EC_FILE_NEW_TEXT }, { EC_FILE_OPEN }, { EC_FILE_SAVE }, { EC_FILE_SAVE_ALL },
    { EC_EDIT_UNDO, false, true }, { EC_EDIT_REDO },
    { EC_EDIT_CUT, false, true }, { EC_EDIT_COPY }, { EC_EDIT_PASTE },
    { EC_VIEW_FONT_LARGER, false, true }, { EC_VIEW_FONT_SMALLER }
};

/* Positive list of single commands suitable for one-click use. In particular,
 * a new menu command, a dynamic submenu, or a user tool cannot become a
 * toolbar action just because an ini file names it. */
static const char *const icons[EC_CMD_COUNT] = {
    [EC_FILE_NEW_TEXT] = CUI_ICON_FILE, [EC_FILE_NEW_HTML] = CUI_ICON_CODE,
    [EC_FILE_OPEN] = CUI_ICON_FOLDER_OPEN, [EC_FILE_OPEN_HEADER] = CUI_ICON_FILE_TEXT,
    [EC_FILE_SAVE] = CUI_ICON_SAVE, [EC_FILE_SAVE_ALL] = CUI_ICON_SAVE,
    [EC_FILE_SAVE_AS] = CUI_ICON_SQUARE_PEN, [EC_FILE_PRINT] = CUI_ICON_PRINTER,
    [EC_FILE_PRINT_PREVIEW] = CUI_ICON_EYE, [EC_FILE_COPY_NAME] = CUI_ICON_LINK,
    [EC_FILE_SVN_COMPARE_FILES] = CUI_ICON_PANEL_LEFT, [EC_FILE_PROPERTIES] = CUI_ICON_INFO,
    [EC_EDIT_UNDO] = CUI_ICON_UNDO_2, [EC_EDIT_REDO] = CUI_ICON_REDO_2,
    [EC_EDIT_CUT] = CUI_ICON_SCISSORS, [EC_EDIT_COPY] = CUI_ICON_COPY,
    [EC_EDIT_PASTE] = CUI_ICON_CLIPBOARD, [EC_EDIT_SELECT_WORD] = CUI_ICON_TYPE,
    [EC_EDIT_SELECT_LINE] = CUI_ICON_ALIGN_LEFT, [EC_EDIT_SELECT_ALL] = CUI_ICON_LIST_CHECKS,
    [EC_EDIT_COLUMN_SELECT] = CUI_ICON_GRID_3X3, [EC_EDIT_COPY_AS_HTML] = CUI_ICON_CODE,
    [EC_EDIT_COPY_URL] = CUI_ICON_LINK, [EC_EDIT_CHARACTER_COUNT] = CUI_ICON_HASH,
    [EC_EDIT_HEX_VIEWER] = CUI_ICON_GRID_3X3,
    [EC_VIEW_CLIPTEXT_WINDOW] = CUI_ICON_CLIPBOARD, [EC_VIEW_OUTPUT_WINDOW] = CUI_ICON_TERMINAL,
    [EC_VIEW_DIRECTORY_WINDOW] = CUI_ICON_FOLDER, [EC_VIEW_FUNCTION_LIST] = CUI_ICON_LIST,
    [EC_VIEW_FONT_LARGER] = CUI_ICON_ZOOM_IN, [EC_VIEW_FONT_SMALLER] = CUI_ICON_ZOOM_OUT,
    [EC_VIEW_SET_FONT] = CUI_ICON_TYPE, [EC_VIEW_SYNTAX_HIGHLIGHTING] = CUI_ICON_PALETTE,
    [EC_VIEW_RULER] = CUI_ICON_GRIP_VERTICAL, [EC_VIEW_LINE_NUMBER] = CUI_ICON_HASH,
    [EC_VIEW_INDENT_GUIDE] = CUI_ICON_ALIGN_LEFT, [EC_VIEW_FOLDING_TOGGLE] = CUI_ICON_CHEVRONS_UP_DOWN,
    [EC_VIEW_FULL_SCREEN] = CUI_ICON_MAXIMIZE_2,
    [EC_SEARCH_FIND] = CUI_ICON_SEARCH, [EC_SEARCH_REPLACE] = CUI_ICON_REPEAT,
    [EC_SEARCH_FIND_NEXT] = CUI_ICON_ARROW_DOWN, [EC_SEARCH_FIND_PREVIOUS] = CUI_ICON_ARROW_UP,
    [EC_SEARCH_FIND_IN_FILES] = CUI_ICON_FOLDER_OPEN, [EC_SEARCH_GO_LINE] = CUI_ICON_MAP_PIN,
    [EC_SEARCH_GO_COLUMN] = CUI_ICON_TARGET, [EC_SEARCH_GO_BACK] = CUI_ICON_ARROW_LEFT,
    [EC_SEARCH_GO_FORWARD] = CUI_ICON_ARROW_RIGHT, [EC_SEARCH_MARKER_TOGGLE] = CUI_ICON_BOOKMARK,
    [EC_SEARCH_MARKER_NEXT] = CUI_ICON_CHEVRON_DOWN, [EC_SEARCH_MARKER_PREV] = CUI_ICON_CHEVRON_UP,
    [EC_SEARCH_MARKER_LIST] = CUI_ICON_LIST, [EC_SEARCH_MATCH_BRACE] = CUI_ICON_CODE,
    [EC_SEARCH_CTAGS_DEFINITION] = CUI_ICON_TAG,
    [EC_DOC_WORD_WRAP] = CUI_ICON_ALIGN_LEFT, [EC_DOC_TAB_INDENT] = CUI_ICON_SLIDERS_HORIZONTAL,
    [EC_TOOLS_PREFERENCES] = CUI_ICON_SETTINGS, [EC_TOOLS_SPELL_CHECK] = CUI_ICON_CHECK_CHECK,
    [EC_TOOLS_SUM] = CUI_ICON_PLUS,
    [EC_WINDOW_NEXT] = CUI_ICON_CHEVRON_RIGHT, [EC_WINDOW_PREV] = CUI_ICON_CHEVRON_LEFT,
    [EC_WINDOW_SPLIT] = CUI_ICON_PANEL_LEFT, [EC_WINDOW_LIST] = CUI_ICON_LAYERS,
    [EC_HELP_TOPICS] = CUI_ICON_CIRCLE_HELP, [EC_HELP_KEYBOARD_MAP] = CUI_ICON_KEYBOARD,
    [EC_HELP_ABOUT] = CUI_ICON_INFO
};

const char *ec_toolbar_icon(int command) {
    return ec_command_info(command)->ready ? icons[command] : NULL;
}

/* These three original tooltips are also part of Context Help's hit IDs. */
const char *ec_toolbar_tip(int command) {
    switch (command) {
    case EC_FILE_NEW_TEXT: return "New";
    case EC_VIEW_FONT_LARGER: return "Larger font";
    case EC_VIEW_FONT_SMALLER: return "Smaller font";
    default: return ec_command_info(command)->label;
    }
}

const ec_toolbar_item *ec_toolbar_items(const ec_toolbar_config *config, int *count) {
    if (config->custom && config->count >= 0 && config->count <= EC_TOOLBAR_MAX) {
        *count = config->count;
        return config->items;
    }
    *count = (int)(sizeof standard / sizeof standard[0]);
    return standard;
}

/* Comma-separated command IDs. '|' starts a group, '!' hides a button.
 * Only publish a complete, valid layout. An empty value is not a request
 * to clear the bar: only the explicit word "none" has that meaning. */
void ec_toolbar_read(ec_toolbar_config *config, const char *value) {
    ec_toolbar_config next = { .custom = true };
    bool seen[EC_CMD_COUNT] = { false };
    if (!value) return;
    if (!strcmp(value, "none")) { *config = next; return; }
    for (;;) {
        if (next.count == EC_TOOLBAR_MAX) return;
        ec_toolbar_item *item = &next.items[next.count];
        if (*value == '|') { item->separator = true; value++; }
        if (*value == '!') { item->hidden = true; value++; }
        size_t len = strcspn(value, ",");
        if (!len) return;
        for (int cmd = 1; cmd < EC_CMD_COUNT; cmd++) {
            if (!ec_toolbar_icon(cmd)) continue;
            const char *id = ec_command_info(cmd)->id;
            if (strlen(id) == len && !memcmp(id, value, len)) { item->command = cmd; break; }
        }
        if (!item->command || seen[item->command]) return;
        seen[item->command] = true;
        next.count++;
        value += len;
        if (!*value) break;
        value++;
    }
    /* Keep a saved factory layout equivalent to a missing preference. */
    if (next.count == (int)(sizeof standard / sizeof standard[0])) {
        int i = 0;
        while (i < next.count && next.items[i].command == standard[i].command && !next.items[i].hidden &&
               next.items[i].separator == standard[i].separator) i++;
        if (i == next.count) next = (ec_toolbar_config){ 0 };
    }
    *config = next;
}

void ec_toolbar_write(const ec_toolbar_config *config, FILE *f) {
    int count;
    const ec_toolbar_item *items = ec_toolbar_items(config, &count);
    fputs("toolbar_items=", f);
    if (!count) fputs("none", f);
    for (int i = 0; i < count; i++) {
        if (i) fputc(',', f);
        if (items[i].separator) fputc('|', f);
        if (items[i].hidden) fputc('!', f);
        fputs(ec_command_info(items[i].command)->id, f);
    }
    fputc('\n', f);
}

void ec_toolbar_page_open(ec_toolbar_draft *draft) {
    *draft = (ec_toolbar_draft){ .generation = draft->generation + 1 };
}

static bool matches(const char *name, const char *filter) {
    for (; *name; name++) {
        size_t i = 0;
        while (filter[i] && name[i] && tolower((unsigned char)name[i]) == tolower((unsigned char)filter[i])) i++;
        if (!filter[i]) return true;
    }
    return false;
}

/* Keep both lists independently scrollable, even when the page itself has
 * to scroll. A selection is revealed only after an edit, never every frame. */
static void button_list(cui_ctx *ui, const char *id, const ec_toolbar_item *items, int count,
                        int *selection, float height) {
    int first, last;
    cui_column(ui, .width = CUI_FILL, .gap = 5) {
        cui_text(ui, id, .font = CUI_FONT_MEDIUM);
        cui_column(ui, .width = CUI_FILL, .pad = 2, .border = 1, .radius = 6) {
            if (!count) {
                cui_column(ui, .width = CUI_FILL, .height = CUI_PX(height), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
                    cui_text(ui, "No items", .color = CUI_COLOR_TEXT_MUTED);
                }
            } else {
                cui_virtual_list_begin(ui, id, count, 38, CUI_PX(height), &first, &last);
                cui_push_id(ui, id);
                for (int i = first; i < last; i++) {
                    int cmd = items[i].command;
                    const char *label = ec_toolbar_tip(cmd);
                    const char *icon = items[i].hidden ? CUI_ICON_EYE_OFF : ec_toolbar_icon(cmd);
                    if (cui_list_item(ui, label, .icon = icon, .selected = i == *selection,
                                      .trailing = items[i].separator ? "|" : NULL)) *selection = i;
                    if (cui_last_hovered(ui)) cui_tooltip(ui, ec_command_info(cmd)->label);
                }
                cui_pop_id(ui);
                cui_virtual_list_end(ui);
            }
        }
    }
}

void ec_toolbar_page(cui_ctx *ui, ec_toolbar_draft *draft, ec_toolbar_config *config, float height) {
    ec_toolbar_item available[EC_CMD_COUNT];
    bool used[EC_CMD_COUNT] = { false };
    int count, n = 0, selected = 0;
    const ec_toolbar_item *items = ec_toolbar_items(config, &count);
    float list_height = height > 230 ? height - 150 : 80;
    cui_push_id_int(ui, (int)draft->generation);
    cui_scroll(ui, .id = "toolbar preferences", .width = CUI_FILL, .height = CUI_PX(height), .gap = 8, .horizontal = true) {
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
            if (cui_search(ui, "toolbar filter", draft->filter, sizeof draft->filter, .width = CUI_FILL,
                           .placeholder = "Filter commands", .size = CUI_SIZE_SM) & CUI_CHANGED) {
                draft->command = EC_CMD_NONE;
                cui_scroll_to(ui, "Commands", 0);
            }
            if (cui_button(ui, "Reset Default", .size = CUI_SIZE_SM, .icon = CUI_ICON_ROTATE_CCW)) {
                *config = (ec_toolbar_config){ 0 };
                items = ec_toolbar_items(config, &count);
                draft->index = draft->command = 0;
                draft->filter[0] = 0;
                cui_scroll_to(ui, "Toolbar", 0);
                cui_scroll_to(ui, "Commands", 0);
            }
        }
        for (int i = 0; i < count; i++) used[items[i].command] = true;
        for (int cmd = 1; cmd < EC_CMD_COUNT; cmd++) {
            if (used[cmd] || !ec_toolbar_icon(cmd)) continue;
            if (!matches(ec_toolbar_tip(cmd), draft->filter) && !matches(ec_command_info(cmd)->label, draft->filter)) continue;
            if (draft->command == cmd) selected = n;
            available[n++] = (ec_toolbar_item){ .command = cmd };
        }
        if (draft->index < 0 || draft->index >= count) draft->index = 0;
        cui_row(ui, .width = CUI_FILL, .gap = 10) {
            button_list(ui, "Commands", available, n, &selected, list_height);
            button_list(ui, "Toolbar", items, count, &draft->index, list_height);
        }
        draft->command = n ? available[selected].command : EC_CMD_NONE;
        int at = draft->index;
        bool add = false, remove_item = false, up = false, down = false;
        cui_row(ui, .width = CUI_FILL, .gap = 6) {
            add = cui_button(ui, "Add", .size = CUI_SIZE_SM, .icon_right = CUI_ICON_ARROW_RIGHT,
                             .disabled = !n || count == EC_TOOLBAR_MAX);
            remove_item = cui_button(ui, "Remove", .size = CUI_SIZE_SM, .icon = CUI_ICON_ARROW_LEFT, .disabled = !count);
            cui_spacer(ui);
            up = cui_button(ui, "Move Up", .size = CUI_SIZE_SM, .icon = CUI_ICON_ARROW_UP, .disabled = at == 0);
            down = cui_button(ui, "Move Down", .size = CUI_SIZE_SM, .icon = CUI_ICON_ARROW_DOWN, .disabled = at + 1 >= count);
        }
        bool show = count && !items[at].hidden, separator = count && items[at].separator;
        bool changed = false;
        cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_CENTER) {
            if (cui_checkbox(ui, "Show button", &show, .disabled = !count)) changed = true;
            if (cui_checkbox(ui, "Separator before", &separator, .disabled = !count)) changed = true;
            cui_spacer(ui);
            char capacity[32];
            snprintf(capacity, sizeof capacity, "%d / %d", count, EC_TOOLBAR_MAX);
            cui_text(ui, capacity, .color = CUI_COLOR_TEXT_MUTED);
        }
        if (add || remove_item || up || down || changed) {
            if (items == standard) {
                *config = (ec_toolbar_config){ .custom = true, .count = count };
                memcpy(config->items, standard, sizeof standard);
            }
            if (add) {
                at = config->count++;
                config->items[at] = available[selected];
                if (selected + 1 < n) draft->command = available[selected + 1].command;
                else draft->command = selected ? available[selected - 1].command : EC_CMD_NONE;
            } else if (remove_item) {
                draft->command = items[at].command;
                int position = 0;
                while (position < n && available[position].command < draft->command) position++;
                cui_scroll_to(ui, "Commands", (position + 0.5f) * 38 - list_height * 0.5f);
                config->count--;
                memmove(config->items + at, config->items + at + 1, (size_t)(config->count - at) * sizeof *items);
                if (at && at == config->count) at--;
            } else if (up || down) {
                int to = at + (up ? -1 : 1);
                ec_toolbar_item temp = config->items[at];
                config->items[at] = config->items[to];
                config->items[to] = temp;
                at = to;
            } else {
                config->items[at].hidden = !show;
                config->items[at].separator = separator;
            }
            draft->index = at;
            if (!changed) cui_scroll_to(ui, "Toolbar", (at + 0.5f) * 38 - list_height * 0.5f);
            cui_request_wakeup(ui, 0);
        }
    }
    cui_pop_id(ui);
}
