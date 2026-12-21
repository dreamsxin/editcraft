#include "app/layout.h"
#include "app/app.h"

#include <string.h>

static const char layout_section[] = "layout";

ec_layout_prefs ec_layout_defaults(void) {
    return (ec_layout_prefs){
        .side_panel = EC_LAYOUT_SIDE_LEFT,
        .document_tabs = EC_LAYOUT_TABS_BOTTOM,
        .tab_min_rows = 1, .tab_max_rows = 1,
        .tab_min_chars = EC_LAYOUT_TAB_CHARS_MIN, .tab_max_chars = 28,
        .line_number_min_digits = 1, .status_file_size = true
    };
}

static void ec_layout_set_width_fields(ec_layout_draft *draft, const ec_layout_prefs *prefs) {
    snprintf(draft->min_chars, sizeof draft->min_chars, "%d", prefs->tab_min_chars);
    snprintf(draft->max_chars, sizeof draft->max_chars, "%d", prefs->tab_max_chars);
}

void ec_layout_draft_open(ec_layout_draft *draft, const ec_layout_prefs *prefs) {
    draft->value = *prefs;
    snprintf(draft->min_rows, sizeof draft->min_rows, "%d", prefs->tab_min_rows);
    snprintf(draft->max_rows, sizeof draft->max_rows, "%d", prefs->tab_max_rows);
    ec_layout_set_width_fields(draft, prefs);
    snprintf(draft->line_digits, sizeof draft->line_digits, "%d", prefs->line_number_min_digits);
    draft->error[0] = 0;
}

static bool ec_layout_number(const char *text, int min, int max, int *out) {
    int value = 0;
    text += strspn(text, " \t");
    if (*text < '0' || *text > '9') return false;
    do {
        value = value * 10 + (*text++ - '0');
        if (value > max) return false;
    } while (*text >= '0' && *text <= '9');
    if (value < min || text[strspn(text, " \t")]) return false;
    *out = value;
    return true;
}

bool ec_layout_draft_apply(ec_layout_draft *draft, ec_layout_prefs *prefs) {
    ec_layout_prefs value = draft->value;
    if ((value.side_panel != EC_LAYOUT_SIDE_LEFT && value.side_panel != EC_LAYOUT_SIDE_RIGHT) ||
        (value.document_tabs != EC_LAYOUT_TABS_BOTTOM && value.document_tabs != EC_LAYOUT_TABS_TOP)) {
        snprintf(draft->error, sizeof draft->error, "Choose a location for both the Side Panel and Document Tabs.");
    } else if (!ec_layout_number(draft->min_rows, 1, EC_LAYOUT_TAB_ROWS_MAX, &value.tab_min_rows) ||
               !ec_layout_number(draft->max_rows, 1, EC_LAYOUT_TAB_ROWS_MAX, &value.tab_max_rows) ||
               value.tab_min_rows > value.tab_max_rows) {
        snprintf(draft->error, sizeof draft->error,
                 "Enter row counts from 1 to %d with the minimum at or below the maximum.", EC_LAYOUT_TAB_ROWS_MAX);
    } else if (!ec_layout_number(draft->min_chars, EC_LAYOUT_TAB_CHARS_MIN, EC_LAYOUT_TAB_CHARS_MAX, &value.tab_min_chars) ||
               !ec_layout_number(draft->max_chars, EC_LAYOUT_TAB_CHARS_MIN, EC_LAYOUT_TAB_CHARS_MAX, &value.tab_max_chars) ||
               value.tab_min_chars > value.tab_max_chars) {
        snprintf(draft->error, sizeof draft->error,
                 "Enter button sizes from %d to %d with the minimum at or below the maximum.",
                 EC_LAYOUT_TAB_CHARS_MIN, EC_LAYOUT_TAB_CHARS_MAX);
    } else if (!ec_layout_number(draft->line_digits, 1, EC_LAYOUT_LINE_DIGITS_MAX, &value.line_number_min_digits)) {
        snprintf(draft->error, sizeof draft->error, "Enter a minimum line number width from 1 to %d digits.",
                 EC_LAYOUT_LINE_DIGITS_MAX);
    } else {
        draft->error[0] = 0;
        *prefs = value;
        return true;
    }
    return false;
}

void ec_layout_page(cui_ctx *ui, ec_layout_draft *draft) {
    static const char *side_positions[] = { "Left", "Right" };
    static const char *tab_positions[] = { "Bottom", "Top" };
    int edited = 0;
    cui_push_id(ui, layout_section);
    cui_row(ui, .width = CUI_FILL, .gap = 6) {
        cui_select(ui, "side panel location", side_positions, 2, &draft->value.side_panel,
                   .label = "Side Panel location", .width = CUI_FILL);
        cui_select(ui, "document tabs location", tab_positions, 2, &draft->value.document_tabs,
                   .label = "Document Tabs location", .width = CUI_FILL);
    }
    cui_row(ui, .width = CUI_FILL, .gap = 6) {
        edited |= cui_input(ui, "tab minimum rows", draft->min_rows, sizeof draft->min_rows,
                            .label = "Minimum rows", .size = CUI_SIZE_SM, .width = CUI_FILL);
        edited |= cui_input(ui, "tab maximum rows", draft->max_rows, sizeof draft->max_rows,
                            .label = "Maximum rows", .size = CUI_SIZE_SM, .width = CUI_FILL);
    }
    cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_END) {
        edited |= cui_input(ui, "tab minimum width", draft->min_chars, sizeof draft->min_chars,
                            .label = "Minimum button size", .suffix = "chars", .size = CUI_SIZE_SM, .width = CUI_FILL);
        edited |= cui_input(ui, "tab maximum width", draft->max_chars, sizeof draft->max_chars,
                            .label = "Maximum button size", .suffix = "chars", .size = CUI_SIZE_SM, .width = CUI_FILL);
        if (cui_button(ui, "Default Size", .size = CUI_SIZE_SM)) {
            ec_layout_prefs defaults = ec_layout_defaults();
            ec_layout_set_width_fields(draft, &defaults);
            edited |= CUI_CHANGED;
        }
    }
    edited |= cui_input(ui, "line number digits", draft->line_digits, sizeof draft->line_digits,
                        .label = "Min. line number digits", .size = CUI_SIZE_SM, .width = CUI_FILL);
    cui_checkbox(ui, "Different color for active button text", &draft->value.active_tab_color);
    cui_checkbox(ui, "Show full path in the title bar", &draft->value.title_full_path);
    cui_checkbox(ui, "Show file size on the Status Bar", &draft->value.status_file_size);
    if (edited & CUI_CHANGED) draft->error[0] = 0;
    if (draft->error[0]) cui_text(ui, draft->error, .color = CUI_COLOR_DANGER);
    cui_pop_id(ui);
}

static bool ec_layout_option(const char *text, const char *first, const char *second, int *out) {
    text += strspn(text, " \t");
    size_t len = strcspn(text, " \t");
    if (text[len + strspn(text + len, " \t")]) return false;
    if (len == strlen(first) && strncmp(text, first, len) == 0) *out = 0;
    else if (len == strlen(second) && strncmp(text, second, len) == 0) *out = 1;
    else return false;
    return true;
}

static bool ec_layout_flag(const char *text, bool *out) {
    int value;
    if (!ec_layout_option(text, "0", "1", &value)) return false;
    *out = value != 0;
    return true;
}

bool ec_layout_read_key(ec_layout_prefs *prefs, const char *key, const char *value) {
    if (strcmp(key, "side_panel") == 0)
        return ec_layout_option(value, "left", "right", &prefs->side_panel);
    if (strcmp(key, "document_tabs") == 0)
        return ec_layout_option(value, "bottom", "top", &prefs->document_tabs);
    if (strcmp(key, "tab_min_rows") == 0)
        return ec_layout_number(value, 1, EC_LAYOUT_TAB_ROWS_MAX, &prefs->tab_min_rows);
    if (strcmp(key, "tab_max_rows") == 0)
        return ec_layout_number(value, 1, EC_LAYOUT_TAB_ROWS_MAX, &prefs->tab_max_rows);
    if (strcmp(key, "tab_min_chars") == 0)
        return ec_layout_number(value, EC_LAYOUT_TAB_CHARS_MIN, EC_LAYOUT_TAB_CHARS_MAX, &prefs->tab_min_chars);
    if (strcmp(key, "tab_max_chars") == 0)
        return ec_layout_number(value, EC_LAYOUT_TAB_CHARS_MIN, EC_LAYOUT_TAB_CHARS_MAX, &prefs->tab_max_chars);
    if (strcmp(key, "line_number_min_digits") == 0)
        return ec_layout_number(value, 1, EC_LAYOUT_LINE_DIGITS_MAX, &prefs->line_number_min_digits);
    if (strcmp(key, "active_tab_color") == 0) return ec_layout_flag(value, &prefs->active_tab_color);
    if (strcmp(key, "title_full_path") == 0) return ec_layout_flag(value, &prefs->title_full_path);
    if (strcmp(key, "status_file_size") == 0) return ec_layout_flag(value, &prefs->status_file_size);
    return false;
}

void ec_layout_finish_read(ec_layout_prefs *prefs) {
    ec_layout_prefs defaults = ec_layout_defaults();
    if (prefs->tab_min_rows > prefs->tab_max_rows) {
        prefs->tab_min_rows = defaults.tab_min_rows;
        prefs->tab_max_rows = defaults.tab_max_rows;
    }
    if (prefs->tab_min_chars > prefs->tab_max_chars) {
        prefs->tab_min_chars = defaults.tab_min_chars;
        prefs->tab_max_chars = defaults.tab_max_chars;
    }
}

bool ec_layout_write_ini(FILE *f, const ec_layout_prefs *prefs) {
    return fprintf(f, "\n[%s]\nside_panel=%s\ndocument_tabs=%s\ntab_min_rows=%d\ntab_max_rows=%d\n"
                   "tab_min_chars=%d\ntab_max_chars=%d\nline_number_min_digits=%d\n"
                   "active_tab_color=%d\ntitle_full_path=%d\nstatus_file_size=%d\n",
                   layout_section, prefs->side_panel == EC_LAYOUT_SIDE_RIGHT ? "right" : "left",
                   prefs->document_tabs == EC_LAYOUT_TABS_TOP ? "top" : "bottom",
                   prefs->tab_min_rows, prefs->tab_max_rows, prefs->tab_min_chars, prefs->tab_max_chars,
                   prefs->line_number_min_digits, prefs->active_tab_color, prefs->title_full_path,
                   prefs->status_file_size) >= 0;
}

float ec_layout_tab_width(const ec_layout_prefs *prefs, float text_width, float char_width, float chrome_width) {
    float min = (float)prefs->tab_min_chars * char_width, max = (float)prefs->tab_max_chars * char_width;
    if (text_width < min) text_width = min;
    if (text_width > max) text_width = max;
    return text_width + chrome_width;
}

int ec_layout_tab_rows(const ec_layout_prefs *prefs, const float *widths, int count,
                       float available_width, float gap, int row_limit, int row_ends[EC_LAYOUT_TAB_ROWS_MAX]) {
    int max_rows = prefs->tab_max_rows;
    if (row_limit > 0 && row_limit < max_rows) max_rows = row_limit;
    if (max_rows < 1) max_rows = 1;
    if (max_rows > EC_LAYOUT_TAB_ROWS_MAX) max_rows = EC_LAYOUT_TAB_ROWS_MAX;
    int min_rows = prefs->tab_min_rows < max_rows ? prefs->tab_min_rows : max_rows;
    int rows = 1, start = 0;
    float used = 0.0f;
    for (int i = 0; i < count && rows < max_rows; i++) {
        if (i > start && used + gap + widths[i] > available_width) {
            row_ends[rows++ - 1] = i;
            start = i;
            used = 0.0f;
        }
        used += (i > start ? gap : 0.0f) + widths[i];
    }
    row_ends[rows - 1] = count;
    /* Split the fullest populated row until the requested minimum is met.
     * Reserve empty rows only when there are fewer documents than rows. */
    while (rows < min_rows) {
        int split = -1, longest = 1;
        start = 0;
        for (int i = 0; i < rows; i++) {
            int length = row_ends[i] - start;
            if (length > longest) { split = i; longest = length; }
            start = row_ends[i];
        }
        if (split < 0) row_ends[rows] = count;
        else {
            memmove(row_ends + split + 1, row_ends + split, (size_t)(rows - split) * sizeof *row_ends);
            row_ends[split] -= longest / 2;
        }
        rows++;
    }
    return rows;
}

bool ec_layout_tabs_native(const ec_layout_prefs *prefs) {
    ec_layout_prefs defaults = ec_layout_defaults();
    return prefs->tab_min_rows == defaults.tab_min_rows && prefs->tab_max_rows == defaults.tab_max_rows &&
           prefs->tab_min_chars == defaults.tab_min_chars && prefs->tab_max_chars == defaults.tab_max_chars &&
           prefs->active_tab_color == defaults.active_tab_color;
}

#define EC_TAB_GAP 4.0f
#define EC_TAB_PAD 6.0f
#define EC_TAB_TEXT_PAD 8.0f

typedef struct ec_tab_strip {
    int page, last_start;
    float last_width;
    uint64_t last_active, drag_serial;
    cui_vec2 drag_start;
    bool dragging;
} ec_tab_strip;

typedef struct ec_tab_paint {
    const char *name;
    cui_id id;
    float size, text_height;
    bool active, accent, hover, drop;
} ec_tab_paint;

static void ec_paint_tab(cui_ctx *ui, cui_rect r, void *user) {
    static const char ellipsis[] = "\xe2\x80\xa6";
    ec_tab_paint *tab = user;
    const cui_corners corners = CUI_CORNERS(5);
    cui_color fg = tab->active && tab->accent ? CUI_COLOR_ACCENT_STRONG : CUI_COLOR_FOREGROUND;
    if (tab->active || tab->hover || tab->drop)
        cui_draw_rect(ui, r, corners, tab->active ? CUI_COLOR_SURFACE : CUI_COLOR_HOVER);
    if (tab->active || tab->drop || cui_focus_visible(ui, tab->id))
        cui_draw_rect_border(ui, r, corners, (cui_color){0},
                             tab->drop || cui_focus_visible(ui, tab->id) ? CUI_COLOR_ACCENT : CUI_COLOR_BORDER, 1);
    float w = r.w - 2 * EC_TAB_TEXT_PAD;
    if (w <= 0 || !tab->name) return;
    cui_vec2 pos = { r.x + EC_TAB_TEXT_PAD, r.y + (r.h - tab->text_height) * 0.5f };
    size_t n = strlen(tab->name);
    float text_w = cui_measure_text(ui, CUI_FONT_BODY, tab->size, tab->name, (int)n).width;
    cui_push_clip(ui, r);
    if (text_w > w) {
        float ellipsis_w = cui_measure_text(ui, CUI_FONT_BODY, tab->size, ellipsis, -1).width;
        /* Search byte offsets, measuring only complete UTF-8 prefixes. */
        size_t low = 0, high = n;
        while (low + 1 < high) {
            size_t mid = low + (high - low) / 2;
            size_t end = ec_utf8_prev(tab->name, mid + 1);
            float prefix_w = cui_measure_text(ui, CUI_FONT_BODY, tab->size, tab->name, (int)end).width;
            if (prefix_w + ellipsis_w <= w) low = mid;
            else high = mid;
        }
        n = ec_utf8_prev(tab->name, low + 1);
        text_w = cui_measure_text(ui, CUI_FONT_BODY, tab->size, tab->name, (int)n).width;
        if (ellipsis_w <= w)
            cui_draw_text(ui, CUI_FONT_BODY, tab->size, (cui_vec2){ pos.x + text_w, pos.y }, fg, ellipsis, -1);
    }
    if (n) cui_draw_text(ui, CUI_FONT_BODY, tab->size, pos, fg, tab->name, (int)n);
    cui_pop_clip(ui);
}

static const char *ec_tab_name(const ec_document *d) { return d->doc.name ? d->doc.name : "Untitled"; }

/* This also accepts a single tab wider than the viewport. The renderer caps
 * the width of that tab for just this viewport so its close button fits. */
static int ec_tab_page_end(const float *widths, int start, int end, float available) {
    int i = start + 1;
    if (i >= end) return end;
    float used = widths[start];
    for (; i < end && used + EC_TAB_GAP + widths[i] <= available; i++)
        used += EC_TAB_GAP + widths[i];
    return i;
}

void ec_layout_tabs(cui_ctx *ui, ec_app *a) {
    const char *strip_id = "layout document tabs";
    const ec_layout_prefs *prefs = &a->prefs.layout;
    ec_tab_strip *s = cui_state(ui, cui_make_id(ui, strip_id), sizeof *s);
    cui_vec2 viewport = cui_viewport_size(ui);
    cui_theme *theme = cui_theme_get(ui);
    float size = theme->text_sm * theme->font_scale, height = theme->control_sm + 2;
    cui_text_metrics metric = cui_measure_text(ui, CUI_FONT_BODY, size, "0", 1);
    const float chrome = 2 * EC_TAB_TEXT_PAD + theme->control_sm;
    const float rail = theme->control_sm + EC_TAB_GAP;
    const float gap = EC_TAB_GAP;
    int count = a->count, row_ends[EC_LAYOUT_TAB_ROWS_MAX];
    int activate = -1, close = -1, drop = -1, drag_from = -1;
    uint64_t active_serial = a->active >= 0 && a->active < count ? a->docs[a->active].serial : 0;
    bool pressed = cui_mouse_clicked(ui, CUI_MOUSE_LEFT), down = cui_mouse_down(ui, CUI_MOUSE_LEFT);
    bool middle = cui_mouse_clicked(ui, CUI_MOUSE_MIDDLE);
    cui_vec2 mouse = cui_mouse_pos(ui);
    /* Keep room for the editor and its other chrome on short windows. */
    int row_limit = (int)((viewport.y * 0.48f - EC_TAB_PAD) / (height + gap));
    if (row_limit < 1) row_limit = 1;
    float width = viewport.x - 2 * EC_TAB_PAD - rail - theme->control_md - gap;
    float *widths = count ? cui_frame_alloc(ui, (size_t)count * sizeof *widths) : NULL;
    if (count && !widths) return;
    for (int i = 0; i < count; i++) {
        float text_w = cui_measure_text(ui, CUI_FONT_BODY, size, ec_tab_name(&a->docs[i]), -1).width;
        widths[i] = ec_layout_tab_width(prefs, text_w, metric.width, chrome);
        if (s->drag_serial == a->docs[i].serial) drag_from = i;
    }
    int rows = ec_layout_tab_rows(prefs, widths, count, width, gap, row_limit, row_ends);
    int last_start = rows > 1 ? row_ends[rows - 2] : 0;
    bool overflow = ec_tab_page_end(widths, last_start, count, width) < count;
    if (overflow) {
        width -= 2 * rail;
        rows = ec_layout_tab_rows(prefs, widths, count, width, gap, row_limit, row_ends);
        last_start = rows > 1 ? row_ends[rows - 2] : 0;
    }
    /* Earlier rows stay in place. Only the last row pages, and external
     * activation (Ctrl+Tab, open file, etc.) reveals the new active tab. */
    int pages = 0, page_start = last_start, page_end = count;
    bool reveal_active = active_serial != s->last_active || last_start != s->last_start || width != s->last_width;
    for (int start = last_start; start < count; ) {
        int end = ec_tab_page_end(widths, start, count, width);
        if (pages <= s->page) { page_start = start; page_end = end; }
        if (reveal_active && a->active >= start && a->active < end) {
            s->page = pages;
            page_start = start;
            page_end = end;
        }
        pages++;
        start = end;
    }
    if (s->page >= pages) s->page = pages > 0 ? pages - 1 : 0;
    s->last_active = active_serial;
    s->last_start = last_start;
    s->last_width = width;
    ec_window_tabs_laid_out(a, rows, row_ends, page_start, page_end);   /* Window > Others > Next Document Row goes by them */
    if (drag_from >= 0) {
        float dx = mouse.x - s->drag_start.x, dy = mouse.y - s->drag_start.y;
        if (dx * dx + dy * dy > 25) s->dragging = true;
    } else {
        s->drag_serial = 0;
        s->dragging = false;
    }

    cui_row(ui, .id = strip_id, .width = CUI_FILL, .gap = gap, .pad_x = EC_TAB_PAD, .pad_y = 3, .align = CUI_ALIGN_START) {
        ec_project_tab_menu(ui, a);
        cui_column(ui, .width = CUI_FILL, .gap = gap) {
            for (int row = 0, start = 0; row < rows; start = row_ends[row++]) {
                int first = row + 1 == rows ? page_start : start;
                int end = row + 1 == rows ? page_end : row_ends[row];
                cui_row(ui, .width = CUI_FILL, .height = CUI_PX(height), .gap = gap, .align = CUI_ALIGN_CENTER, .clip = true) {
                    for (int i = first; i < end; i++) {
                        ec_document *d = &a->docs[i];
                        char tab_id[40];
                        snprintf(tab_id, sizeof tab_id, "doc-tab-%llu", (unsigned long long)d->serial);
                        cui_id id = cui_make_id(ui, tab_id);
                        cui_rect prev = cui_get_rect(ui, id);
                        /* CUI's normal hover is limited to the held canvas.
                         * A drop target can also be another tab under the drag. */
                        bool inside = prev.w > 0 && mouse.x >= prev.x && mouse.x < prev.x + prev.w &&
                                      mouse.y >= prev.y && mouse.y < prev.y + prev.h;
                        bool target = inside && s->dragging && drag_from >= 0 && drag_from != i;
                        float tab_width = widths[i] < width ? widths[i] : width;
                        float label_width = tab_width - theme->control_sm;
                        if (label_width < 1) label_width = 1;
                        cui_row(ui, .width = CUI_PX(label_width + theme->control_sm), .height = CUI_PX(height),
                                .align = CUI_ALIGN_CENTER) {
                            ec_tab_paint paint = {
                                .name = cui_frame_strdup(ui, ec_tab_name(d)), .id = id, .size = size,
                                .text_height = metric.height, .active = i == a->active,
                                .accent = prefs->active_tab_color, .hover = inside, .drop = target
                            };
                            const cui_canvas_opts options = { .focusable = true };
                            cui_canvas_result tab = cui_canvas_ex(ui, tab_id, CUI_PX(label_width), CUI_PX(height),
                                                                   ec_paint_tab, &paint, sizeof paint, &options);
                            if (tab.hovered && !s->dragging) cui_set_cursor(ui, CUI_CURSOR_HAND);
                            cui_tooltip(ui, d->doc.path ? d->doc.path : "Not saved yet");
                            if (tab.hovered && pressed) {
                                s->drag_serial = d->serial;
                                s->drag_start = mouse;
                                s->dragging = false;
                            }
                            if (tab.clicked && !s->dragging) activate = i;
                            if (tab.hovered && middle) close = i;
                            if (target) drop = i;
                            cui_push_id(ui, tab_id);
                            if (cui_icon_button(ui, d->doc.modified ? CUI_ICON_CIRCLE_DOT : CUI_ICON_X, .size = CUI_SIZE_SM,
                                                .tooltip = d->doc.modified ? "Close modified document" : "Close document") ||
                                (middle && cui_last_hovered(ui))) close = i;
                            cui_pop_id(ui);
                        }
                    }
                }
            }
        }
        cui_row(ui, .height = CUI_PX(height), .gap = gap, .align = CUI_ALIGN_CENTER) {
            if (overflow) {
                if (cui_icon_button(ui, CUI_ICON_CHEVRON_LEFT, .size = CUI_SIZE_SM, .tooltip = "Previous document tabs",
                                    .disabled = s->page == 0)) s->page--;
                if (cui_icon_button(ui, CUI_ICON_CHEVRON_RIGHT, .size = CUI_SIZE_SM, .tooltip = "More document tabs",
                                    .disabled = s->page + 1 >= pages)) s->page++;
            }
            if (cui_icon_button(ui, CUI_ICON_PLUS, .size = CUI_SIZE_SM, .tooltip = "New document", .shortcut = "Ctrl+N"))
                ec_app_post_command(EC_FILE_NEW_TEXT);
        }
    }
    if (s->dragging) cui_set_cursor(ui, CUI_CURSOR_MOVE);
    if (!down && !pressed) {
        bool move = s->dragging && drag_from >= 0 && drop >= 0;
        s->drag_serial = 0;
        s->dragging = false;
        if (move) {
            ec_app_move_tab(a, drag_from, drop);
            /* The same active serial may have landed on a different page. */
            s->last_active = 0;
            cui_request_wakeup(ui, 0);
            return;
        }
    }
    if (close >= 0) ec_app_close_tab(a, close);
    else if (activate >= 0) ec_app_activate(a, activate);
}
