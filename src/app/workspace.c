#include "app/app.h"
#include "app/host.h"
#include <cui/cui_icons.h>

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EC_OUTPUT_LIMIT 20000
#define EC_LIST_HEIGHT 144
#define EC_FILE_DEPTH 64

static char *ec_copy_span(const char *s, size_t n) {
    char *copy = malloc(n + 1);
    if (copy) { memcpy(copy, s, n); copy[n] = 0; }
    return copy;
}

static bool ec_sep(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

const char *ec_path_name(const char *path) {
    const char *name = path;
    for (; *path; path++) if (ec_sep(*path)) name = path + 1;
    return name;
}

char *ec_path_join(const char *folder, const char *name) {
    size_t n = strlen(folder), m = strlen(name);
    char *path = malloc(n + m + 2);
    if (!path) return NULL;
    memcpy(path, folder, n);
    if (n && !ec_sep(path[n - 1])) {
#ifdef _WIN32
        path[n++] = '\\';
#else
        path[n++] = '/';
#endif
    }
    memcpy(path + n, name, m + 1);
    return path;
}

char *ec_path_parent(const char *path) {
    size_t n = strlen(path), root = 1;
#ifdef _WIN32
    if (n >= 3 && path[1] == ':') root = 3;
    else if (n > 2 && ec_sep(path[0]) && ec_sep(path[1])) {
        root = 2;
        while (path[root] && !ec_sep(path[root])) root++;
        if (path[root]) root++;
        while (path[root] && !ec_sep(path[root])) root++;
        if (path[root]) root++;
    }
#endif
    while (n > root && ec_sep(path[n - 1])) n--;
    while (n > root && !ec_sep(path[n - 1])) n--;
    while (n > root && ec_sep(path[n - 1])) n--;
    if (strlen(path) <= root) return NULL;
    return ec_copy_span(path, n);
}

/* ASCII case folding for patterns; '?' advances by one UTF-8 character. */
static bool ec_glob(const char *name, const char *pattern, const char *end) {
    const char *star = NULL, *retry = NULL;
    size_t length = strlen(name), pos = 0;
    while (pos < length) {
        if (pattern < end && *pattern == '*') { star = ++pattern; retry = name + pos; }
        else if (pattern < end && *pattern == '?') { pattern++; pos = ec_utf8_next(name, length, pos); }
        else if (pattern < end && tolower((unsigned char)*pattern) == tolower((unsigned char)name[pos])) { pattern++; pos++; }
        else if (star && (size_t)(retry - name) < length) {
            pos = ec_utf8_next(name, length, (size_t)(retry - name));
            retry = name + pos;
            pattern = star;
        } else return false;
    }
    while (pattern < end && *pattern == '*') pattern++;
    return pattern == end;
}

/* A list of semicolon-separated values with optional surrounding spaces. */
static const char *ec_list_token(const char **list, const char **end) {
    const char *start = *list, *sep = strchr(start, ';');
    *end = sep ? sep : start + strlen(start);
    *list = sep ? sep + 1 : *end;
    while (start < *end && isspace((unsigned char)*start)) start++;
    while (*end > start && isspace((unsigned char)(*end)[-1])) (*end)--;
    return start;
}

bool ec_name_matches(const char *name, const char *masks) {
    bool empty = true;
    while (*masks) {
        const char *end, *start = ec_list_token(&masks, &end);
        if (start == end) continue;
        empty = false;
        if ((end - start == 3 && memcmp(start, "*.*", 3) == 0) || ec_glob(name, start, end)) return true;
    }
    return empty;
}

static bool ec_excluded(const char *name, const char *patterns) {
    while (*patterns) {
        const char *end, *start = ec_list_token(&patterns, &end);
        size_t n = (size_t)(end - start);
        if (!n) continue;
        for (const char *p = name; *p; p++) {
            size_t i = 0;
            while (i < n && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)start[i])) i++;
            if (i == n) return true;
        }
    }
    return false;
}

static bool ec_number(const char **input, int *out) {
    const char *p = *input;
    int n = 0;
    while (*p >= '0' && *p <= '9') {
        int digit = *p++ - '0';
        if (n > (INT_MAX - digit) / 10) return false;
        n = 10 * n + digit;
    }
    if (n == 0) return false;
    *input = p;
    *out = n;
    return true;
}

bool ec_output_parse(const char *text, ec_location *out) {
    while (*text == ' ' || *text == '\t') text++;
    for (const char *mark = text; *mark && *mark != '\r' && *mark != '\n'; mark++) {
        const char *p = mark + 1, *start = text, *end = mark;
        int line, column = 1;
        if ((*mark != '(' && *mark != ':') || !ec_number(&p, &line)) continue;
        if (*mark == '(') {
            if (*p == ',') {
                p++;
                while (*p == ' ') p++;
                if (!ec_number(&p, &column)) continue;
            }
            if (*p++ != ')') continue;
            if (*p && *p != ':' && !isspace((unsigned char)*p)) continue;
        } else {
            if (*p == ':' && p[1] >= '0' && p[1] <= '9') {
                p++;
                if (!ec_number(&p, &column)) continue;
            }
            if (*p && *p != ':' && *p != '\r' && *p != '\n') continue;
        }
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
        if (end > start + 1 && *start == '"' && end[-1] == '"') { start++; end--; }
        if (end == start || (size_t)(end - start) >= sizeof out->path) continue;
        memcpy(out->path, start, (size_t)(end - start));
        out->path[end - start] = 0;
        out->line = line;
        out->column = column;
        return true;
    }
    return false;
}

void ec_row_list_reset(ec_row_list *list) {
    *list = (ec_row_list){ .selected = -1, .last_click = -1 };
}

bool ec_row_list_has_input(cui_ctx *ui, const ec_row_list *list) {
    return list->owner && cui_component_has_input(ui, list->owner);
}

typedef struct ec_row_paint {
    const char *label, *detail;
    cui_color foreground;
    bool selected;
} ec_row_paint;

static void ec_paint_row(cui_ctx *ui, cui_rect r, void *user) {
    const ec_row_paint *row = user;
    float width = row->detail ? r.w * 0.45f : r.w;
    if (row->selected) cui_draw_rect(ui, r, CUI_CORNERS(3), CUI_COLOR_ACCENT_SUBTLE);
    cui_push_clip(ui, (cui_rect){ r.x, r.y, width, r.h });
    cui_draw_text(ui, CUI_FONT_BODY, 12, (cui_vec2){ r.x + 8, r.y + 4 }, row->foreground.a ? row->foreground : CUI_COLOR_FOREGROUND, row->label, -1);
    cui_pop_clip(ui);
    if (row->detail) {
        cui_push_clip(ui, (cui_rect){ r.x + width, r.y, r.w - width, r.h });
        cui_draw_text(ui, CUI_FONT_MONO, 12, (cui_vec2){ r.x + width + 8, r.y + 4 }, row->foreground.a ? row->foreground : CUI_COLOR_TEXT_MUTED, row->detail, -1);
        cui_pop_clip(ui);
    }
}

static bool ec_row_list_colored(cui_ctx *ui, ec_row_list *list, int index, const char *label, const char *detail, cui_color fg) {
    cui_canvas_result row;
    cui_id id;
    bool activate = false;
    ec_row_paint paint = { cui_frame_strdup(ui, label), detail ? cui_frame_strdup(ui, detail) : NULL,
                           fg, index == list->selected };
    cui_push_id_int(ui, index);
    id = cui_make_id(ui, "entry");
    row = cui_canvas_ex(ui, "entry", CUI_FILL, (cui_size){ CUI_SIZE_FIXED, EC_LIST_ROW }, ec_paint_row, &paint,
                        sizeof paint, &(cui_canvas_opts){ .focusable = true, .component_input = true });
    cui_pop_id(ui);
    if (row.clicked) {
        double now = cui_time(ui);
        activate = list->last_click == index && now - list->click_time < 0.45;
        list->selected = index;
        list->last_click = activate ? -1 : index;
        list->click_time = now;
        list->focus = true;
    }
    if (list->focus && list->selected == index) {
        list->owner = id;
        if (cui_component_has_input(ui, id)) list->focus = false;
        else cui_request_component_focus(ui, id);
    } else if (!list->focus && cui_component_has_input(ui, id) && list->owner != id) {
        list->selected = index;       /* Tab navigated to a row */
        list->owner = id;
    }
    return activate;
}

bool ec_row_list_item(cui_ctx *ui, ec_row_list *list, int index, const char *label, const char *detail) {
    return ec_row_list_colored(ui, list, index, label, detail, CUI_TRANSPARENT);
}

void ec_row_list_scroll(cui_ctx *ui, ec_row_list *list, const char *id, float height) {
    if (!list->scroll || list->selected < 0) return;
    cui_scroll_to(ui, id, (float)list->selected * EC_LIST_ROW - height * 0.5f);
    list->scroll = false;
}

void ec_output_clear(ec_output *out) {
    for (int i = 0; i < out->count; i++) { free(out->rows[i].path); free(out->rows[i].text); }
    free(out->rows);
    out->rows = NULL;
    out->count = out->cap = 0;
    out->summary[0] = 0;
    out->reset_scroll = true;
    ec_row_list_reset(&out->list);
}

static bool ec_output_add(ec_output *out, const char *path, int line, int column, const char *text,
                          size_t len, bool exact_byte, size_t byte_column) {
    ec_output_row row = { NULL, NULL, line, column, byte_column, exact_byte };
    if (out->count >= EC_OUTPUT_LIMIT) return false;
    if (out->count == out->cap) {
        int cap = out->cap ? out->cap * 2 : 64;
        ec_output_row *rows = realloc(out->rows, (size_t)cap * sizeof *rows);
        if (!rows) return false;
        out->rows = rows;
        out->cap = cap;
    }
    if (len > 480) {
        len = 480;
        while (len && ((unsigned char)text[len] & 0xC0) == 0x80) len--;
    }
    row.text = ec_copy_span(text, len);
    if (path) row.path = ec_copy_span(path, strlen(path));
    if (!row.text || (path && !row.path)) { free(row.path); free(row.text); return false; }
    for (size_t i = 0; i < len; i++) if ((unsigned char)row.text[i] < 32) row.text[i] = ' ';
    out->rows[out->count++] = row;
    return true;
}

bool ec_output_append(ec_output *out, const char *text) {
    ec_location location;
    if (ec_output_parse(text, &location))
        return ec_output_add(out, location.path, location.line, location.column, text, strlen(text), false, 0);
    return ec_output_add(out, NULL, 0, 0, text, strlen(text), false, 0);
}

typedef struct ec_scan {
    ec_app *app;
    ec_matcher matcher;
    size_t files, skipped;
    bool stopped;
} ec_scan;

typedef struct ec_scan_dir { ec_scan *scan; const char *folder; int depth; } ec_scan_dir;

static void ec_scan_file(ec_scan *scan, const char *path) {
    ec_app *a = scan->app;
    ec_doc doc;
    ec_view view;
    char *text;
    ec_doc_init(&doc);
    if (!ec_doc_load(&doc, path, NULL, 0)) { scan->skipped++; ec_doc_free(&doc); return; }
    text = ec_doc_slice(&doc, 0, doc.len);
    if (!text || memchr(text, 0, doc.len)) { scan->skipped++; free(text); ec_doc_free(&doc); return; }
    scan->files++;
    ec_view_init(&view, &doc);
    for (size_t line = 0, count = ec_doc_line_count(&doc); line < count && !scan->stopped; line++) {
        size_t start = ec_doc_line_start(&doc, line), length = ec_view_line_len(&view, line);
        size_t from = 0, pos, match;
        while (ec_search_text(&scan->matcher, text + start, length, from, &pos, &match, NULL, NULL, 0)) {
            int col = ec_view_col(&view, start + pos);
            if (!ec_output_add(&a->output, path, (int)line + 1, col + 1, text + start, length, true, pos)) {
                scan->stopped = true;
                break;
            }
            if (!a->find_files.duplicates || pos >= length) break;
            from = match ? pos + match : ec_utf8_next(text + start, length, pos);
        }
    }
    free(text);
    ec_doc_free(&doc);
}

static bool ec_scan_entry(const char *name, bool directory, void *user) {
    const ec_scan_dir *here = user;
    ec_scan *scan = here->scan;
    const ec_find_files *f = &scan->app->find_files;
    char *path;
    if (ec_excluded(name, f->exclude)) return true;
    if (directory ? !f->recurse : !ec_name_matches(name, f->masks)) return true;
    path = ec_path_join(here->folder, name);
    if (!path) { scan->stopped = true; return false; }
    if (directory) {
        ec_scan_dir next = { scan, path, here->depth + 1 };
        if (next.depth == EC_FILE_DEPTH || !ec_host_list(path, ec_scan_entry, &next)) scan->skipped++;
    } else ec_scan_file(scan, path);
    free(path);
    return !scan->stopped;
}

static void ec_scan_folders(ec_app *a) {
    ec_find_files *f = &a->find_files;
    ec_scan scan = { .app = a };
    const char *list = f->folders;
    int opened = 0;
    if (!ec_matcher_init(&scan.matcher, f->what, strlen(f->what), f->case_sensitive, f->whole_word, f->regex)) {
        snprintf(f->error, sizeof f->error, "%s", f->what[0] ? scan.matcher.error : "Enter a search string.");
        return;
    }
    ec_output_clear(&a->output);
    while (*list && !scan.stopped) {
        const char *end, *start = ec_list_token(&list, &end);
        char *token, *folder;
        if (end == start) continue;
        token = ec_copy_span(start, (size_t)(end - start));
        folder = token ? ec_host_full_path(token) : NULL;
        free(token);
        if (folder) {
            ec_scan_dir root = { &scan, folder, 0 };
            if (ec_host_list(folder, ec_scan_entry, &root)) opened++;
            else scan.skipped++;
            free(folder);
        } else scan.skipped++;
    }
    if (!opened && !scan.files) {
        snprintf(f->error, sizeof f->error, "Enter a readable folder.");
        snprintf(a->output.summary, sizeof a->output.summary, "%s", f->error);
        return;
    }
    snprintf(a->output.summary, sizeof a->output.summary, "%d results in %zu files searched%s%s%zu skipped",
             a->output.count, scan.files, scan.stopped ? " (results limited)" : "", "  |  ", scan.skipped);
    f->show = false;
    a->output.show = true;
    a->output.list.selected = a->output.count ? 0 : -1;
}

static bool ec_jump_location(ec_app *a, const ec_output_row *row) {
    ec_document *d;
    size_t line, pos;
    char *full;
    int existing = -1;
    if (!row->path) return false;
    full = ec_host_full_path(row->path);
    for (int i = 0; i < a->count; i++) {
        const char *path = a->docs[i].doc.path;
        if (path && ec_host_filechange_same_path(path, full ? full : row->path)) { existing = i; break; }
    }
    if (existing >= 0) ec_app_activate(a, existing);
    else if (!ec_app_open(a, full ? full : row->path)) { free(full); return false; }
    free(full);
    a->output.list.owner = 0;
    a->editor_focus_request = true;
    if (!row->line) return true;                   /* a path alone keeps the saved caret */
    d = &a->docs[a->active];
    line = (size_t)(row->line - 1);
    if (line >= ec_doc_line_count(&d->doc)) line = ec_doc_line_count(&d->doc) - 1;
    pos = ec_view_pos_at(&d->view, line, row->column - 1);
    if (row->exact_byte && row->byte_column <= ec_view_line_len(&d->view, line)) {
        size_t byte = ec_doc_line_start(&d->doc, line) + row->byte_column;
        if (((unsigned char)ec_doc_char(&d->doc, byte) & 0xC0) != 0x80) pos = byte;
    }
    ec_view_select(&d->view, pos, pos);
    ec_view_center(&d->view);
    return true;
}

static bool ec_output_jump(ec_app *a, int index) {
    return index >= 0 && index < a->output.count && ec_jump_location(a, &a->output.rows[index]);
}

bool ec_go_to_file(ec_app *a, bool output_focused) {
    if (output_focused) return ec_output_jump(a, a->output.list.selected);
    if (a->active < 0 || a->active >= a->count) return false;
    ec_document *d = &a->docs[a->active];
    ec_view *v = &d->view;
    size_t start, end;
    ec_view_sel(v, &start, &end);
    bool selected = start != end;
    if (!selected) {
        size_t line = ec_view_caret_line(v);
        start = ec_doc_line_start(v->doc, line);
        end = start + ec_view_line_len(v, line);
    }
    while (start < end && isspace((unsigned char)ec_doc_char(v->doc, start))) start++;
    while (end > start && isspace((unsigned char)ec_doc_char(v->doc, end - 1))) end--;
    char *text = ec_doc_slice(v->doc, start, end);
    if (!text) return false;
    ec_location loc = { 0 };
    ec_output_row row = { 0 };
    char *relative = NULL;
    bool ok = false;
    if (!*text || strlen(text) != end - start || strpbrk(text, "\r\n")) goto invalid;
    if (ec_output_parse(text, &loc)) {
        row.path = loc.path;
        row.line = loc.line;
        row.column = loc.column;
    } else {
        if (!selected) goto invalid;
        row.path = text;
        if (end - start >= 2 && text[0] == '"' && text[end - start - 1] == '"') {
            row.path++;
            text[end - start - 1] = 0;
        }
        if (!*row.path) goto invalid;
    }
    bool absolute = ec_sep(row.path[0]);
#ifdef _WIN32
    if (row.path[1] == ':') absolute = true;
#endif
    if (!absolute && d->doc.path && !d->remote) {
        const char *name = ec_path_name(d->doc.path);
        char *parent = ec_copy_span(d->doc.path, (size_t)(name - d->doc.path));
        relative = parent ? ec_path_join(parent, row.path) : NULL;
        free(parent);
        if (!relative) goto done;
        row.path = relative;
    }
    ok = ec_jump_location(a, &row);
    goto done;
invalid:
    ec_app_statusf(a, "Select a file name or place the caret on an output line with a file and line number.");
done:
    free(relative);
    free(text);
    return ok;
}

void ec_workspace_pending(ec_app *a) {
    if (a->find_files.pending) {
        a->find_files.pending = false;
        a->find_files.error[0] = 0;
        ec_scan_folders(a);
    }
    if (a->output_jump >= 0) {
        ec_output_jump(a, a->output_jump);
        a->output_jump = -1;
    }
}

void ec_workspace_init(ec_app *a) {
    ec_row_list_reset(&a->output.list);
    a->output_jump = -1;
    a->find_files.recurse = true;
    snprintf(a->find_files.masks, sizeof a->find_files.masks, "*.*");
}

void ec_find_files_open(ec_app *a, const char *folder) {
    ec_find_files *f = &a->find_files;
    if (folder) snprintf(f->folders, sizeof f->folders, "%s", folder);
    else if (!f->folders[0]) {
        const char *path = a->active >= 0 ? a->docs[a->active].doc.path : NULL;
        char *full = path ? ec_host_full_path(path) : NULL;
        char *parent = full ? ec_path_parent(full) : NULL;
        if (!parent) parent = ec_host_full_path(".");
        snprintf(f->folders, sizeof f->folders, "%s", parent ? parent : ".");
        free(parent);
        free(full);
    }
    if (!f->what[0]) snprintf(f->what, sizeof f->what, "%s", a->find.what);
    a->find.open = false;
    f->show = f->focus = true;
    f->focus_generation++;
}

void ec_find_files_panel(cui_ctx *ui, ec_app *a) {
    ec_find_files *f = &a->find_files;
    int input = 0;
    if (!f->show) return;
    cui_column(ui, .width = CUI_PX(436), .bg = CUI_COLOR_SURFACE_RAISED, .border = 1, .radius = 6,
               .pad = 12, .gap = 8, .elevation = CUI_ELEVATION_FLOATING) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_BETWEEN) {
            cui_text(ui, "Find in Files", .size = 15);
            if (cui_icon_button(ui, CUI_ICON_X, .tooltip = "Close (Esc)")) f->show = false;
        }
        /* CUI applies autofocus when an input's state is first created. */
        cui_push_id_int(ui, (int)f->focus_generation);
        input |= cui_input(ui, "find files what", f->what, sizeof f->what, .label = "Find What", .autofocus = f->focus, .width = CUI_FILL);
        cui_pop_id(ui);
        input |= cui_input(ui, "find files folder", f->folders, sizeof f->folders, .label = "Folder", .width = CUI_FILL);
        cui_row(ui, .gap = 8) {
            input |= cui_input(ui, "find files masks", f->masks, sizeof f->masks, .label = "File type", .placeholder = "*.c;*.h", .width = CUI_FILL);
            input |= cui_input(ui, "find files exclude", f->exclude, sizeof f->exclude, .label = "Exclude", .placeholder = ".git;build", .width = CUI_FILL);
        }
        cui_row(ui, .gap = 10) {
            cui_checkbox(ui, "Case sensitive", &f->case_sensitive);
            cui_checkbox(ui, "Whole word only", &f->whole_word);
            cui_checkbox(ui, "Regular expression", &f->regex);
        }
        cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_BETWEEN) {
            cui_checkbox(ui, "Include sub-folders", &f->recurse);
            cui_checkbox(ui, "Show duplicated lines", &f->duplicates);
            if (cui_button(ui, "Find", .variant = CUI_BUTTON_PRIMARY)) f->pending = true;
        }
        if (input & CUI_CHANGED) f->error[0] = 0;
        if (input & CUI_SUBMITTED) f->pending = true;
        if (f->error[0]) cui_label(ui, f->error);
    }
    f->focus = false;
}

void ec_output_panel(cui_ctx *ui, ec_app *a) {
    ec_output *out = &a->output;
    int first = 0, last = -1;
    if (!out->show) return;
    ec_color_pair colors = ec_colors_resolve(&a->prefs.colors, cui_get_theme_mode(ui), EC_COLOR_OUTPUT_WINDOW,
                                            (ec_color_pair){ CUI_TRANSPARENT, CUI_COLOR_SURFACE_RAISED });
    cui_column(ui, .width = CUI_FILL, .bg = colors.background, .border = 1, .pad = 6, .gap = 4) {
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, "Output Window", .size = 15);
            cui_box(ui, .width = CUI_FILL) {
                if (out->summary[0]) cui_text(ui, out->summary, .nowrap = true, .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            }
            if (a->git_cli.job && !a->git_cli.open && cui_button(ui, "Stop Git", .size = CUI_SIZE_SM)) {
                a->git_cli.stop = true;
                cui_request_wakeup(ui, 0);
            }
            if (a->user_tools.job && cui_button(ui, "Stop", .size = CUI_SIZE_SM)) ec_user_tools_stop(a);
            if (cui_button(ui, "Clear", .size = CUI_SIZE_SM, .disabled = !out->count)) {
                a->output_jump = -1;
                ec_output_clear(out);
            }
            if (cui_icon_button(ui, CUI_ICON_X, .tooltip = "Hide Output Window")) out->show = false;
        }
        if (!out->count) {
            cui_column(ui, .width = CUI_FILL, .height = CUI_PX(EC_LIST_HEIGHT), .pad = 6) {
                cui_text(ui, a->user_tools.job ? "Waiting for output..." : out->summary[0] ? "No output." : "Search results and user tool output appear here.", .color = CUI_COLOR_TEXT_MUTED);
            }
        } else {
            if (out->reset_scroll) { cui_scroll_to(ui, "output rows", 0); out->reset_scroll = false; }
            ec_row_list_scroll(ui, &out->list, "output rows", EC_LIST_HEIGHT);
            cui_virtual_list_begin(ui, "output rows", out->count, EC_LIST_ROW, (cui_size){ CUI_SIZE_FIXED, EC_LIST_HEIGHT }, &first, &last);
            for (int i = first; i >= 0 && i < last && i < out->count; i++) {
                const ec_output_row *row = &out->rows[i];
                char label[EC_PATH_MAX + 64];
                if (row->path) {
                    const char *name = strlen(row->path) > 54 ? ec_path_name(row->path) : row->path;
                    snprintf(label, sizeof label, "%s:%d:%d", name, row->line, row->column);
                }
                if (ec_row_list_colored(ui, &out->list, i, row->path ? label : row->text, row->path ? row->text : NULL, colors.foreground))
                    a->output_jump = i;
                if (row->path && cui_last_hovered(ui)) cui_tooltip(ui, row->path);
            }
            cui_virtual_list_end(ui);
        }
    }
}
