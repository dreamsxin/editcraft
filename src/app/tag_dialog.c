/* Search > Ctags. Both dialogs edit a private copy, including the current
 * category. Native file selection and publishing run at the next frame start. */
#include "app/app.h"
#include "app/filechanges.h"
#include "app/tags.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TAG_ADD = 1, TAG_RENAME };
enum { TAG_PICK = 1, TAG_TOOLS, TAG_COMMIT };

static void select_category(ec_tags *t, int row) {
    t->draft->active = t->row = row;
    t->file = t->draft->categories[row].count ? 0 : -1;
    t->error[0] = 0;
}

static void close_dialog(ec_app *a) {
    ec_tags *t = &a->tags;
    free(t->draft);
    t->draft = NULL;
    t->open = false;
    t->action = t->naming = 0;
    a->editor_focus_request = true;
}

void ec_tag_dialog_open(ec_app *a, int cmd) {
    ec_tags *t = &a->tags;
    if (t->open) return;
    if (!t->config || !(t->draft = malloc(sizeof *t->draft))) {
        ec_app_statusf(a, "Could not open the Ctags configuration.");
        return;
    }
    *t->draft = *t->config;
    select_category(t, t->draft->active);
    t->dialog = cmd;
    t->generation++;
    t->open = true;
}

void ec_tag_dialog_pending(ec_app *a) {
    ec_tags *t = &a->tags;
    int action = t->action;
    if (!t->open || !action) return;
    t->action = 0;
    t->error[0] = 0;
    if (action == TAG_COMMIT) {
        if (ec_tags_commit(a, t->draft, t->error, sizeof t->error)) close_dialog(a);
    } else if (action == TAG_TOOLS) {
        ec_user_tools_open(a);
        if (!a->user_tools.open) snprintf(t->error, sizeof t->error, "Could not open User Tools.");
    } else if (action == TAG_PICK) {
        ec_tag_category *c = &t->draft->categories[t->row];
        char path[EC_PATH_MAX] = "";
        if (c->count >= EC_TAG_FILES || !a->pick_file || !a->pick_file(a, false, path, sizeof path) || !path[0]) return;
        for (int i = 0; i < c->count; i++) {
            if (ec_host_filechange_same_path(c->files[i], path)) {
                t->file = i;
                snprintf(t->error, sizeof t->error, "This tag file is already in the category.");
                return;
            }
        }
        t->file = c->count++;
        snprintf(c->files[t->file], sizeof c->files[t->file], "%s", path);
    }
}

static void accept_name(ec_tags *t) {
    ec_tag_config *d = t->draft;
    bool renaming = t->naming == TAG_RENAME;
    if (!t->name[strspn(t->name, " \t")] || strpbrk(t->name, "\r\n\t")) {
        snprintf(t->error, sizeof t->error, "Enter a single-line category name.");
        return;
    }
    for (int i = 0; i < d->count; i++) {
        if (renaming && i == t->row) continue;
        if (!strcmp(t->name, d->categories[i].name)) {
            snprintf(t->error, sizeof t->error, "This category name is already in use.");
            return;
        }
    }
    if (!renaming) {
        ec_tag_category *c = &d->categories[d->count++];
        memset(c, 0, sizeof *c);
        c->tool = -1;
        select_category(t, d->count - 1);
    }
    ec_tag_category *c = &d->categories[t->row];
    snprintf(c->name, sizeof c->name, "%s", t->name);
    t->error[0] = 0;
    t->naming = 0;
}

static void name_form(cui_ctx *ui, ec_tags *t) {
    int flags = cui_input(ui, "tag name", t->name, sizeof t->name, .width = CUI_FILL,
                          .label = t->naming == TAG_ADD ? "Add Category" : "Rename",
                          .autofocus = true, .select_all = true);
    if (t->error[0]) cui_text(ui, t->error, .color = CUI_COLOR_DANGER);
    cui_dialog_footer(ui) {
        if (cui_button(ui, "Cancel##name")) { t->naming = 0; t->error[0] = 0; }
        if (cui_button(ui, "OK##name", .variant = CUI_BUTTON_PRIMARY) || (flags & CUI_SUBMITTED)) accept_name(t);
    }
}

static void category_buttons(cui_ctx *ui, ec_tags *t) {
    ec_tag_config *d = t->draft;
    cui_row(ui, .width = CUI_FILL, .wrap = true, .gap = 4) {
        if (cui_button(ui, "Add Category", .size = CUI_SIZE_SM, .disabled = d->count >= EC_TAG_CATEGORIES)) t->naming = TAG_ADD;
        if (cui_button(ui, "Remove", .size = CUI_SIZE_SM, .disabled = t->row == 0)) {
            ec_tag_category *c = &d->categories[t->row];
            d->count--;
            memmove(c, c + 1, (size_t)(d->count - t->row) * sizeof *c);
            select_category(t, t->row < d->count ? t->row : d->count - 1);
        }
        if (cui_button(ui, "Rename", .size = CUI_SIZE_SM)) t->naming = TAG_RENAME;
    }
    if (t->naming) {
        t->generation++;
        t->error[0] = 0;
        snprintf(t->name, sizeof t->name, "%s", t->naming == TAG_ADD ? "" : d->categories[t->row].name);
    }
}

/* Show the selected row after opening, adding or navigating. Leave the wheel
 * alone until the selection changes again. */
static void tag_list(cui_ctx *ui, ec_tags *t, bool files, float height, bool submit) {
    const ec_tag_category *c = &t->draft->categories[t->row];
    int first, last, count = files ? c->count : t->draft->count;
    int selected = files ? t->file : t->row;
    const char *id = files ? "tag files" : "tag categories";
    int *shown = cui_state(ui, cui_make_id(ui, files ? "shown file" : "shown category"), sizeof *shown);
    if (*shown != selected + 1) {
        cui_scroll_to(ui, id, ((float)selected + 0.5f) * 38 - height * 0.5f);
        *shown = selected + 1;
    }
    cui_text(ui, files ? "Tag files" : "Categories", .font = CUI_FONT_MEDIUM);
    cui_column(ui, .width = CUI_FILL, .border = 1, .radius = 6, .pad = 2) {
        if (!count) {
            cui_column(ui, .width = CUI_FILL, .height = CUI_PX(height), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
                cui_text(ui, "No tag files", .color = CUI_COLOR_TEXT_MUTED);
            }
        } else {
            cui_virtual_list_begin(ui, id, count, 38, CUI_PX(height), &first, &last);
            for (int i = first; i < last; i++) {
                const char *name = files ? c->files[i] : t->draft->categories[i].name;
                /* Different directories often contain files with the same basename. */
                if (files) cui_push_id_int(ui, i);
                if (cui_list_item(ui, files ? ec_path_name(name) : name, .selected = i == selected,
                                  .icon = files ? CUI_ICON_FILE : NULL) && !submit && i != selected) {
                    if (files) t->file = i;
                    else select_category(t, i);
                }
                if (cui_last_hovered(ui)) cui_tooltip(ui, name);
                if (files) cui_pop_id(ui);
            }
            cui_virtual_list_end(ui);
        }
    }
}

static void command_field(cui_ctx *ui, ec_app *a, ec_tag_category *c) {
    const char *names[EC_TOOLS_PER_GROUP + 1] = { "(None)" };
    int count = ec_user_tools_count(a), index = 0;
    for (int i = 0; i < count; i++) names[i + 1] = ec_user_tools_label(a, i);
    /* A slot can now belong to another group or a different tool. */
    if (c->group == ec_user_tools_active_group(a) && c->tool >= 0 && c->tool < count &&
        !strcmp(c->command_name, names[c->tool + 1])) index = c->tool + 1;
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_END) {
        if (cui_select(ui, "tag command", names, count + 1, &index, .label = "Command", .width = CUI_FILL)) {
            c->tool = index - 1;
            c->group = ec_user_tools_active_group(a);
            snprintf(c->command_name, sizeof c->command_name, "%s", index ? names[index] : "");
        }
        if (cui_button(ui, "Configure")) a->tags.action = TAG_TOOLS;
    }
}

static void configure(cui_ctx *ui, ec_app *a, cui_vec2 size) {
    ec_tags *t = &a->tags;
    bool narrow = size.x < 730;
    float body = fmaxf(80, fminf(410, size.y - 220 - (t->error[0] ? 54 : 0)));
    float height = narrow ? 114 : fmaxf(114, body - 258);
    cui_scroll(ui, .id = "tag form", .width = CUI_FILL, .height = CUI_PX(body), .gap = 10, .pad = 4) {
        cui_box(ui, .dir = narrow ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .align = CUI_ALIGN_START, .gap = 16) {
            cui_column(ui, .width = CUI_FILL, .gap = 6) {
                tag_list(ui, t, false, height, false);
                category_buttons(ui, t);
            }
            cui_column(ui, .width = CUI_FILL, .gap = 6) {
                ec_tag_category *c = &t->draft->categories[t->row];
                tag_list(ui, t, true, height, false);
                cui_row(ui, .width = CUI_FILL, .wrap = true, .gap = 4) {
                    if (cui_button(ui, "Add File", .size = CUI_SIZE_SM, .disabled = !a->pick_file || c->count >= EC_TAG_FILES))
                        t->action = TAG_PICK;
                    if (cui_button(ui, "Remove File", .size = CUI_SIZE_SM, .disabled = t->file < 0)) {
                        c->count--;
                        memmove(c->files + t->file, c->files + t->file + 1, (size_t)(c->count - t->file) * sizeof c->files[0]);
                        if (t->file == c->count) t->file--;
                        t->error[0] = 0;
                    }
                }
            }
        }
        ec_tag_category *c = &t->draft->categories[t->row];
        char empty[1] = "";
        cui_input(ui, "tag path", t->file < 0 ? empty : c->files[t->file], t->file < 0 ? sizeof empty : sizeof c->files[0],
                  .read_only = true, .width = CUI_FILL, .placeholder = "Select a tag file to view its path");
        command_field(ui, a, c);
        cui_checkbox(ui, "Include ctags", &t->draft->include);
    }
}

static bool select_form(cui_ctx *ui, ec_tags *t, float height) {
    int row = t->row;
    bool submit = cui_key_pressed(ui, CUI_KEY_ENTER);
    if (cui_key_pressed(ui, CUI_KEY_UP)) row--;
    if (cui_key_pressed(ui, CUI_KEY_DOWN)) row++;
    if (cui_key_pressed(ui, CUI_KEY_HOME)) row = 0;
    if (cui_key_pressed(ui, CUI_KEY_END)) row = t->draft->count - 1;
    if (row >= 0 && row < t->draft->count && row != t->row) select_category(t, row);
    tag_list(ui, t, false, fmaxf(76, fminf(228, height - 260)), submit);
    return submit;
}

void ec_tag_dialog(cui_ctx *ui, ec_app *a) {
    ec_tags *t = &a->tags;
    if (!t->open) return;
    a->dialog_open = true;
    /* Keep the draft while User Tools is editing its own configuration. */
    if (ec_user_tools_dialog_open(a) || a->user_tools.commit) return;
    bool naming = t->naming != 0, select = t->dialog == EC_SEARCH_CTAGS_CATEGORY;
    cui_dialog(ui, ec_command_info(t->dialog)->label, &t->open, .width = naming || select ? 440 : 760) {
        cui_push_id_int(ui, (int)t->generation);
        if (naming) name_form(ui, t);
        else {
            bool submit = false;
            cui_vec2 size = cui_viewport_size(ui);
            if (select) submit = select_form(ui, t, size.y);
            else configure(ui, a, size);
            if (t->error[0]) cui_text(ui, t->error, .color = CUI_COLOR_DANGER);
            cui_dialog_footer(ui) {
                if (cui_button(ui, "Cancel")) t->open = false;
                if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY) || submit) t->action = TAG_COMMIT;
            }
        }
        cui_pop_id(ui);
    }
    if (!t->open) close_dialog(a);
    if (!t->open || t->action || naming != (t->naming != 0)) cui_request_wakeup(ui, 0);
}
