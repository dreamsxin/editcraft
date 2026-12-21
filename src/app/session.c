/* ec_session: what the app remembers between runs. INI files in the
 * configuration directory:
 *
 *   session.ini  [window] where the window was, and what was shown
 *                [files]  the documents that were open, with the caret and the first line
 *                [recent] the recent files, most recent first, with where the caret was
 *   recover/     for each document that had changes: a copy of its text, and
 *                session.ini, the [recover] list that says which copy is whose
 *
 * A document with changes gets a copy of its text under recover/. The next
 * run opens that document from the copy, marked as changed. So closing the
 * window with its X or with Alt+F4, which the app does not get to ask about,
 * loses nothing. Pure C99 and the C file library. */
#include "app/app.h"
#include "app/workspace_session.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define EC_DIR_SEP '\\'
#else
#define EC_DIR_SEP '/'
#endif

#define EC_SESSION_FILES 64
#define EC_FIELD_MAX 16
#define EC_WORKSPACE_INI_MAX (1024L * 1024L)
#define EC_FILE_ENTRY_FORMAT "%d.path=%s\n%d.anchor=%zu\n%d.caret=%zu\n%d.top=%zu\n"

static char *ec_strdup(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

/* A whole file, NUL terminated, or NULL after any read error. */
static char *ec_slurp(const char *path, size_t *len, long limit) {
    FILE *f = ec_host_open_read(path);
    long size;
    char *text;
    *len = 0;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || size > limit || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    text = (char *)malloc((size_t)size + 1);
    if (!text) { fclose(f); return NULL; }
    *len = fread(text, 1, (size_t)size, f);
    bool ok = *len == (size_t)size && !ferror(f) && fgetc(f) == EOF && !ferror(f);
    if (fclose(f) != 0) ok = false;
    if (!ok) { free(text); return NULL; }
    text[*len] = 0;
    return text;
}

/* a place in a document: both ends of the selection and the first line shown */
typedef struct { size_t anchor, caret, top; } ec_place;

static void ec_put_place(ec_view *v, ec_place place) {
    if (place.anchor > v->doc->len) place.anchor = v->doc->len;
    if (place.caret > v->doc->len) place.caret = v->doc->len;
    ec_view_select(v, place.anchor, place.caret);
    v->top_line = place.top;
}

/* ------------------------------------------------------------ reading ---- */
typedef struct { char *data, *pos, *section, *key, *value; size_t len; } ec_ini;

static bool ec_ini_open(ec_ini *ini, const char *path, long limit) {
    size_t len;
    char *data = ec_slurp(path, &len, limit);
    if (!data) return false;
    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) {
        memmove(data, data + 3, len - 2);               /* past a byte order mark */
        len -= 3;
    }
    ini->data = ini->pos = data;
    ini->len = len;
    ini->section = ini->key = ini->value = "";
    return true;
}

static void ec_ini_close(ec_ini *ini) { free(ini->data); }

/* 0 at the end, 1 for a key, 2 for a section, -1 for a malformed line.
 * Values keep their spaces: a path may begin or end with a space. */
static int ec_ini_next(ec_ini *ini) {
    while (*ini->pos) {
        char *p = ini->pos;
        char *newline = strchr(p, '\n');
        char *end = newline ? newline : p + strlen(p);
        ini->pos = newline ? newline + 1 : end;
        if (end > p && end[-1] == '\r') end--;
        *end = 0;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == ';' || *p == '#') continue;
        ini->key = ini->value = "";
        if (*p == '[') {
            char *close = strchr(p, ']');
            if (!close) return -1;
            for (end = close + 1; *end == ' ' || *end == '\t'; end++) {}
            if (*end && *end != ';' && *end != '#') return -1;
            *close = 0;
            ini->section = p + 1;
            return 2;
        }
        end = strchr(p, '=');
        if (!end) return -1;
        ini->value = end + 1;              /* a path may hold more equals signs */
        while (end > p && (end[-1] == ' ' || end[-1] == '\t')) end--;
        *end = 0;
        ini->key = p;
        return *p ? 1 : -1;
    }
    return 0;
}

static long ec_long(const char *s, long fallback) {
    char *end;
    long value = strtol(s, &end, 10);
    return end != s ? value : fallback;
}

static bool ec_parse_size(const char *s, size_t *out, bool strict) {
    char *end;
    unsigned long long value;
    while (*s == ' ' || *s == '\t') s++;
    if (*s < '0' || *s > '9') return false;
    errno = 0;
    value = strtoull(s, &end, 10);
    if (errno == ERANGE || value > SIZE_MAX) return false;
    while (*end == ' ' || *end == '\t') end++;
    if (strict && *end) return false;
    *out = (size_t)value;
    return true;
}

static size_t ec_size(const char *s) {
    size_t value = 0;
    ec_parse_size(s, &value, false);
    return value;
}

/* "12.caret" gives 12 and "caret"; "12" gives 12 and "path". */
static int ec_key_index(const char *key, char *field) {
    int index = 0;
    while (*key >= '0' && *key <= '9') {
        int digit = *key++ - '0';
        if (index > (INT_MAX - digit) / 10) return 0;
        index = index * 10 + digit;
    }
    if (!*key) snprintf(field, EC_FIELD_MAX, "path");
    else if (*key == '.' && key[1] && strlen(key + 1) < EC_FIELD_MAX)
        snprintf(field, EC_FIELD_MAX, "%s", key + 1);
    else return 0;
    return index;
}

static bool ec_read_file_field(ec_workspace_entry *entry, const char *field, const char *value, bool strict) {
    if (strcmp(field, "path") == 0) {
        if (strict && (strpbrk(value, "\r\n") || !ec_utf8_valid(value, strlen(value)))) return false;
        char *path = ec_strdup(value);
        if (!path) return false;
        free(entry->path);
        entry->path = path;
    } else if (strcmp(field, "anchor") == 0) return ec_parse_size(value, &entry->anchor, strict);
    else if (strcmp(field, "caret") == 0) return ec_parse_size(value, &entry->caret, strict);
    else if (strcmp(field, "top") == 0) return ec_parse_size(value, &entry->top, strict);
    return true;
}

void ec_workspace_snapshot_free(ec_workspace_snapshot *snapshot) {
    for (int i = 0; i < snapshot->count; i++) free(snapshot->files[i].path);
    snapshot->count = 0;
}

/* Parse before opening or closing any files. In a startup session, only
 * [files] and the active document in [window] participate in workspace reload. */
bool ec_workspace_snapshot_read(ec_workspace_snapshot *snapshot, const char *path, bool startup_session) {
    ec_ini ini;
    bool files_seen = false, ok = true;
    bool entries_seen[EC_WORKSPACE_FILES] = { 0 };
    int row;
    memset(snapshot, 0, sizeof *snapshot);
    snapshot->active = -1;
    if (!ec_ini_open(&ini, path, EC_WORKSPACE_INI_MAX)) return false;
    if (memchr(ini.data, 0, ini.len) || (!startup_session && !ec_utf8_valid(ini.data, ini.len))) {
        ec_ini_close(&ini);
        return false;
    }
    while (ok && (row = ec_ini_next(&ini)) != 0) {
        if (row < 0) {
            if (!startup_session || strcmp(ini.section, "files") == 0) ok = false;
            continue;
        }
        if (strcmp(ini.section, "files") == 0) {
            files_seen = true;
            if (row == 2) continue;
            char field[EC_FIELD_MAX];
            int index = ec_key_index(ini.key, field);
            if (index < 1 || index > EC_WORKSPACE_FILES) { ok = false; break; }
            if (index > snapshot->count) snapshot->count = index;
            entries_seen[index - 1] = true;
            ok = ec_read_file_field(&snapshot->files[index - 1], field, ini.value, true);
        } else if (strcmp(ini.section, startup_session ? "window" : "workspace") == 0 &&
                   row == 1 && strcmp(ini.key, "active") == 0) {
            size_t active;
            if (strcmp(ini.value, "-1") == 0) snapshot->active = -1;
            else if (ec_parse_size(ini.value, &active, true) && active < EC_WORKSPACE_FILES) snapshot->active = (int)active;
            else if (!startup_session) ok = false;       /* old sessions recorded the active tab even past the saved file limit */
        } else if (!startup_session && strcmp(ini.section, "window") == 0 &&
                   row == 1 && strcmp(ini.key, "active") == 0 && snapshot->active < 0) {
            size_t active;
            if (ec_parse_size(ini.value, &active, true) && active < EC_WORKSPACE_FILES) snapshot->active = (int)active;
        }
    }
    ec_ini_close(&ini);
    for (int i = 0; ok && i < snapshot->count; i++) {
        if (entries_seen[i] && !snapshot->files[i].path) ok = false;
    }
    if (ok && files_seen) return true;
    ec_workspace_snapshot_free(snapshot);
    return false;
}

static bool ec_flag(const char *value, bool fallback) { return *value ? *value != '0' : fallback; }

typedef struct { char *path, *name, *file; ec_place place; } ec_entry;

static void ec_free_entries(ec_entry *entries, int count) {
    for (int i = 0; i < count; i++) {
        free(entries[i].path);
        free(entries[i].name);
        free(entries[i].file);
    }
}

/* read recover/session.ini: the documents that had changes, and their copies */
static void ec_read_recover(ec_app *a, ec_entry *recover, int *count) {
    ec_ini ini;
    char path[EC_PATH_MAX];
    *count = 0;
    snprintf(path, sizeof path, "%s%crecover%csession.ini", a->config_dir, EC_DIR_SEP, EC_DIR_SEP);
    if (!ec_ini_open(&ini, path, LONG_MAX)) return;
    while (ec_ini_next(&ini)) {
        char field[EC_FIELD_MAX];
        int index;
        ec_entry *e;
        if (strcmp(ini.section, "recover") != 0) continue;
        index = ec_key_index(ini.key, field);
        if (index < 1 || index > EC_SESSION_FILES) continue;
        e = &recover[index - 1];
        if (index > *count) *count = index;
        if (strcmp(field, "path") == 0) { free(e->path); e->path = ec_strdup(ini.value); }
        else if (strcmp(field, "name") == 0) { free(e->name); e->name = ec_strdup(ini.value); }
        else if (strcmp(field, "file") == 0) { free(e->file); e->file = ec_strdup(ini.value); }
    }
    ec_ini_close(&ini);
}

/* open the text of a copy as a document: changed, with the name and the place it had */
static void ec_open_copy(ec_app *a, const ec_entry *e, const char *text, size_t len) {
    ec_document *d;
    int number = 0;
    if (!ec_app_open_text(a, e->path && *e->path ? e->path : NULL, text, len)) return;
    d = &a->docs[a->active];
    ec_doc_invalidate_saved(&d->doc);
    d->doc.modified = true;
    ec_put_place(&d->view, e->place);
    if (!d->doc.path && e->name) {                      /* a document that had no name keeps the one it was given */
        char *name = ec_strdup(e->name);
        if (name) { free(d->doc.name); d->doc.name = name; }
        if (e->name && sscanf(e->name, "Untitled %d", &number) == 1 && number > a->untitled_no) a->untitled_no = number;
    }
}

bool ec_session_load(ec_app *a) {
    ec_ini ini;
    char path[EC_PATH_MAX];
    ec_workspace_entry files[EC_SESSION_FILES] = { 0 };
    ec_entry recover[EC_SESSION_FILES] = { 0 };
    int count = 0, recover_count = 0, active = -1;
    long size;
    if (!a->config_dir) return false;
    snprintf(path, sizeof path, "%s%csession.ini", a->config_dir, EC_DIR_SEP);
    ec_colors_settings_load(&a->prefs.colors, a->config_dir);
    if (!ec_ini_open(&ini, path, LONG_MAX)) return false;
    char project_ini[EC_PATH_MAX] = "";
    bool templates_seen = false;
    int row;
    while ((row = ec_ini_next(&ini)) != 0) {
        if (!strcmp(ini.section, "spell")) {
            ec_spell_options *o = &a->prefs.spell;
            if (row != 1) continue;
            if (!strcmp(ini.key, "ignore_urls")) o->ignore_urls = ec_flag(ini.value, o->ignore_urls);
            else if (!strcmp(ini.key, "ignore_caps")) o->ignore_caps = ec_flag(ini.value, o->ignore_caps);
            else if (!strcmp(ini.key, "ignore_mixed")) o->ignore_mixed = ec_flag(ini.value, o->ignore_mixed);
            else if (!strcmp(ini.key, "skip_html")) o->skip_html = ec_flag(ini.value, o->skip_html);
            else if (!strcmp(ini.key, "latin_only")) o->latin_only = ec_flag(ini.value, o->latin_only);
#ifdef _WIN32
            else if (!strcmp(ini.key, "system")) o->system = ec_flag(ini.value, o->system);
#endif
            else if ((!strcmp(ini.key, "language1") || !strcmp(ini.key, "language2")) &&
                     strlen(ini.value) < sizeof o->language[0] && !strchr(ini.value, '\r'))
                strcpy(o->language[ini.key[8] - '1'], ini.value);
            continue;
        }
        if (!strcmp(ini.section, "ctags")) {
            if (row == 1) ec_tags_read(&a->tags, ini.key, ini.value);
            continue;
        }
        if (strcmp(ini.section, "projects") == 0) {
            if (row == 1 && !strcmp(ini.key, "file")) ec_projects_register(&a->projects, ini.value);
            else if (row == 1 && !strcmp(ini.key, "active") && strlen(ini.value) < sizeof project_ini)
                snprintf(project_ini, sizeof project_ini, "%s", ini.value);
            continue;
        }
        if (strcmp(ini.section, "cliptext") == 0) {
            if (row == 1 && strcmp(ini.key, "library") == 0) ec_cliptext_register(&a->cliptext, ini.value);
            else if (row == 1 && strcmp(ini.key, "active") == 0 && strlen(ini.value) < sizeof a->cliptext.restore_path)
                snprintf(a->cliptext.restore_path, sizeof a->cliptext.restore_path, "%s", ini.value);
            continue;
        }
        if (strcmp(ini.section, "templates") == 0) {
            if (!templates_seen) {
                a->prefs.templates.count = 0;
                templates_seen = true;
            }
            if (row == 1 && strcmp(ini.key, "entry") == 0) {
                char *entry_path = strchr(ini.value, '\t');
                if (entry_path) {
                    *entry_path++ = 0;
                    ec_template_add(&a->prefs.templates, ini.value, entry_path);
                }
            }
            continue;
        }
        char field[EC_FIELD_MAX];
        int index;
        if (strcmp(ini.section, "layout") == 0) {
            if (row == 1) ec_layout_read_key(&a->prefs.layout, ini.key, ini.value);
        } else if (strcmp(ini.section, "window") == 0) {
            if (strcmp(ini.key, "x") == 0) a->placement.x = (int)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "y") == 0) a->placement.y = (int)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "width") == 0) a->placement.width = (int)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "height") == 0) a->placement.height = (int)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "state") == 0) a->placement.state = (cui_window_state)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "has_position") == 0) a->placement.has_position = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "toolbar") == 0) a->show_toolbar = ec_flag(ini.value, a->show_toolbar);
            else if (strcmp(ini.key, "user_toolbar") == 0) a->show_user_toolbar = ec_flag(ini.value, a->show_user_toolbar);
            else if (strcmp(ini.key, "browser_toolbar") == 0) a->show_browser_toolbar = ec_flag(ini.value, a->show_browser_toolbar);
            else if (strcmp(ini.key, "status_bar") == 0) a->show_status_bar = ec_flag(ini.value, a->show_status_bar);
            else if (strcmp(ini.key, "tabs") == 0) a->show_tabs = ec_flag(ini.value, a->show_tabs);
            else if (strcmp(ini.key, "line_numbers") == 0) a->show_line_numbers = ec_flag(ini.value, a->show_line_numbers);
            else if (strcmp(ini.key, "ruler") == 0) a->show_ruler = ec_flag(ini.value, a->show_ruler);
            else if (strcmp(ini.key, "white_space") == 0) {   /* the marks shown: 1 tabs, 2 spaces, 4 line breaks */
                long marks = ec_long(ini.value, 0);
                a->show_ws_tabs = (marks & 1) != 0;
                a->show_ws_spaces = (marks & 2) != 0;
                a->show_ws_break = (marks & 4) != 0;
            }
            else if (strcmp(ini.key, "virtual_space") == 0) a->allow_virtual_space = ec_flag(ini.value, a->allow_virtual_space);
            /* the switches of the Edit and View menus */
            else if (strcmp(ini.key, "quick_insert") == 0) a->quick_insert = ec_flag(ini.value, a->quick_insert);
            else if (strcmp(ini.key, "extend_number") == 0) a->extend_number = ec_flag(ini.value, a->extend_number);
            else if (strcmp(ini.key, "navigation") == 0) a->navigation.enabled = ec_flag(ini.value, a->navigation.enabled);
            else if (strcmp(ini.key, "lock_insert") == 0) a->lock_insert = ec_flag(ini.value, a->lock_insert);
            else if (strcmp(ini.key, "drag_drop") == 0) a->allow_drag_drop = ec_flag(ini.value, a->allow_drag_drop);
            else if (strcmp(ini.key, "copy_on_mouse_select") == 0) a->copy_on_mouse_select = ec_flag(ini.value, a->copy_on_mouse_select);
            else if (strcmp(ini.key, "paste_on_right_click") == 0) a->paste_on_right_click = ec_flag(ini.value, a->paste_on_right_click);
            else if (strcmp(ini.key, "copy_on_selection_only") == 0) a->copy_on_selection_only = ec_flag(ini.value, a->copy_on_selection_only);
            else if (strcmp(ini.key, "url_highlight") == 0) a->show_url = ec_flag(ini.value, a->show_url);
            else if (strcmp(ini.key, "word_highlight") == 0) a->show_word = ec_flag(ini.value, a->show_word);
            else if (strcmp(ini.key, "indent_guide") == 0) a->show_indent_guide = ec_flag(ini.value, a->show_indent_guide);
            else if (strcmp(ini.key, "code_folding") == 0) a->folding = ec_flag(ini.value, a->folding);
            else if (strcmp(ini.key, "zoom_wheel") == 0) a->zoom_ctrl_wheel = ec_flag(ini.value, a->zoom_ctrl_wheel);
            else if (strcmp(ini.key, "cursor_indicator") == 0) a->show_cursor_indicator = ec_flag(ini.value, a->show_cursor_indicator);
            else if (strcmp(ini.key, "always_on_top") == 0) a->always_on_top = ec_flag(ini.value, a->always_on_top);
            else if (strcmp(ini.key, "tray_icon") == 0) a->tray_icon = ec_flag(ini.value, a->tray_icon);
            else if (strcmp(ini.key, "scroll_sync") == 0) a->scroll_sync = ec_flag(ini.value, a->scroll_sync);
            else if (strcmp(ini.key, "active") == 0) active = (int)ec_long(ini.value, -1);
            else if (strcmp(ini.key, "font_size") == 0) {
                size = ec_long(ini.value, 13);
                if (size >= 6 && size <= 72) a->font_size = (float)size;
            }
            else if (strcmp(ini.key, "font_file") == 0 && strlen(ini.value) < sizeof a->font_file) {
                snprintf(a->font_file, sizeof a->font_file, "%s", ini.value);   /* loaded once the interface library has its context */
            }
            /* printing: the printer's own font, and the printer the pages were last made for */
            else if (strcmp(ini.key, "printer_font_size") == 0) {
                size = ec_long(ini.value, 13);
                if (size >= 6 && size <= 72) a->printer_font_size = (float)size;
            }
            else if (strcmp(ini.key, "printer_font_file") == 0 && strlen(ini.value) < sizeof a->printer_font_file) {
                snprintf(a->printer_font_file, sizeof a->printer_font_file, "%s", ini.value);
            }
            else if (strcmp(ini.key, "printer") == 0 && strlen(ini.value) < sizeof a->print.printer_name) {
                snprintf(a->print.printer_name, sizeof a->print.printer_name, "%s", ini.value);
            }
        } else if (strcmp(ini.section, "preferences") == 0) {
            if (!strcmp(ini.key, "vcs")) {
                a->vcs.git = !strcmp(ini.value, "tortoisegit");
                a->vcs.cli = !a->vcs.git && strcmp(ini.value, "tortoisesvn") != 0;
            }
            else if (strcmp(ini.key, "check_save") == 0) a->prefs.file_changes.check_save = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "check_activate") == 0) a->prefs.file_changes.check_activate = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "lock_check") == 0) a->prefs.file_changes.lock_check = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "auto_reload") == 0) a->prefs.file_changes.auto_reload = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "check_delete") == 0) a->prefs.file_changes.check_delete = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "fixed_column_paste") == 0) a->fixed_column_paste = ec_flag(ini.value, a->fixed_column_paste);
            /* the Tools page */
            else if (strncmp(ini.key, "browser", 7) == 0 && ini.key[7] >= '1' && ini.key[7] <= '4' && ini.key[8] == 0) {
                char *slot = a->prefs.tools.browser[ini.key[7] - '1'];
                if (strlen(ini.value) < sizeof a->prefs.tools.browser[0]) snprintf(slot, sizeof a->prefs.tools.browser[0], "%s", ini.value);
            }
            else if (strcmp(ini.key, "browser_temp_file") == 0) a->prefs.tools.temp_file = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "web_root") == 0 && strlen(ini.value) < sizeof a->prefs.tools.web_root) snprintf(a->prefs.tools.web_root, sizeof a->prefs.tools.web_root, "%s", ini.value);
            else if (strcmp(ini.key, "web_host") == 0 && strlen(ini.value) < sizeof a->prefs.tools.web_host) snprintf(a->prefs.tools.web_host, sizeof a->prefs.tools.web_host, "%s", ini.value);
            /* the Print page */
            else if (strncmp(ini.key, "print_margin_", 13) == 0 && ini.key[13] >= '0' && ini.key[13] <= '3' && ini.key[14] == 0) {
                long margin = ec_long(ini.value, 20);
                if (margin >= 0 && margin <= 100) a->prefs.print.margin[ini.key[13] - '0'] = (int)margin;
            }
            else if (strcmp(ini.key, "print_draw_margin") == 0) a->prefs.print.draw_margin = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "print_header") == 0 && strlen(ini.value) < sizeof a->prefs.print.header) snprintf(a->prefs.print.header, sizeof a->prefs.print.header, "%s", ini.value);
            else if (strcmp(ini.key, "print_footer") == 0 && strlen(ini.value) < sizeof a->prefs.print.footer) snprintf(a->prefs.print.footer, sizeof a->prefs.print.footer, "%s", ini.value);
            else if (strcmp(ini.key, "print_first_page") == 0) {
                long page = ec_long(ini.value, 1);
                if (page >= 1 && page <= 999999) a->prefs.print.first_page = (int)page;
            }
            else if (strcmp(ini.key, "print_separate_line") == 0) a->prefs.print.separate_line = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "print_ignore_header") == 0) a->prefs.print.ignore_header = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "print_ignore_color") == 0) a->prefs.print.ignore_color = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "print_always_wrap") == 0) a->prefs.print.always_wrap = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "print_hide_numbers") == 0) a->prefs.print.hide_numbers = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "printer_mirror") == 0) a->prefs.print.mirror = ec_flag(ini.value, true);
            else if (strcmp(ini.key, "retain_function_filter") == 0) a->functions.retain_filter = ec_flag(ini.value, false);
            else if (strncmp(ini.key, "date", 4) == 0) {   /* Edit > Insert: each command's Use default system format, and its own format when it has one */
                char key[24];
                for (int i = 0; i < EC_DT_COMMANDS; i++) {
                    snprintf(key, sizeof key, "date%d_format", i);
                    if (strcmp(ini.key, key) == 0 && strlen(ini.value) < sizeof a->date_format[0]) snprintf(a->date_format[i], sizeof a->date_format[i], "%s", ini.value);
                    snprintf(key, sizeof key, "date%d_default", i);
                    if (strcmp(ini.key, key) == 0) a->date_default[i] = ec_flag(ini.value, true);
                }
            }
            else if (!strcmp(ini.key, "toolbar_items")) ec_toolbar_read(&a->prefs.toolbar, ini.value);
            else if (!strcmp(ini.key, "restore_place")) a->prefs.restore_place = ec_flag(ini.value, true);
            else if (!strcmp(ini.key, "smart_home")) a->prefs.smart_home = ec_flag(ini.value, true);
            else if (!strcmp(ini.key, "recent_limit")) {
                long limit = ec_long(ini.value, EC_RECENT_MAX);
                if (limit >= 0 && limit <= EC_RECENT_MAX) a->prefs.recent_limit = (int)limit;
            }
            else if (strcmp(ini.key, "reload_files") == 0) a->prefs.reload_files = ec_flag(ini.value, true);
            else if (strcmp(ini.key, "reload_buffers") == 0) a->prefs.reload_buffers = ec_flag(ini.value, true);
            else if (strcmp(ini.key, "create_document") == 0) a->prefs.create_document = ec_flag(ini.value, true);
            else if (strcmp(ini.key, "line_spacing") == 0) {
                size = ec_long(ini.value, 100);
                if (size >= 100 && size <= 200) a->prefs.line_spacing = (double)size;
            } else if (strcmp(ini.key, "default_eol") == 0) {
                size = ec_long(ini.value, -1);
                if (size >= EC_EOL_CRLF && size <= EC_EOL_CR) a->prefs.eol = (int)size;
            } else if (strcmp(ini.key, "default_encoding") == 0) {
                size = ec_long(ini.value, -1);
                if (size >= EC_ENC_UTF8 && (size <= EC_ENC_UTF16BE || (size == EC_ENC_SYSTEM && ec_io_has_system_codec())))
                    a->prefs.encoding = (int)size;
            }
        } else if (strcmp(ini.section, "function_patterns") == 0 && strcmp(ini.key, "type") == 0) {
            char *flag = strchr(ini.value, '\t');
            if (!flag) continue;
            *flag++ = 0;
            if ((flag[0] == '0' || flag[0] == '1') && flag[1] == '\t')
                ec_function_profile_set(&a->prefs, ini.value, flag + 2, flag[0] == '1', NULL, 0);
        } else if (strcmp(ini.section, "keyboard") == 0) {
            for (int cmd = EC_CMD_NONE + 1; cmd < EC_CMD_COUNT; cmd++) {
                if (strcmp(ec_command_info(cmd)->id, ini.key) != 0) continue;
                ec_shortcut_set(&a->prefs, cmd, ini.value, NULL, 0);
                break;
            }
        } else if (strcmp(ini.section, "files") == 0 || strcmp(ini.section, "recent") == 0) {
            bool recent = ini.section[0] == 'r';
            index = ec_key_index(ini.key, field);
            if (index < 1 || index > (recent ? EC_RECENT_MAX : EC_SESSION_FILES)) continue;
            if (recent) {
                if (index > a->recent_count) {           /* the list keeps its order: the gaps come first */
                    for (int k = a->recent_count; k < index; k++) a->recent[k] = NULL;
                    a->recent_count = index;
                }
                if (strcmp(field, "path") == 0) { free(a->recent[index - 1]); a->recent[index - 1] = ec_strdup(ini.value); }
                else if (strcmp(field, "anchor") == 0) a->recent_anchor[index - 1] = ec_size(ini.value);
                else if (strcmp(field, "caret") == 0) a->recent_caret[index - 1] = ec_size(ini.value);
                else if (strcmp(field, "top") == 0) a->recent_top[index - 1] = ec_size(ini.value);
            } else {
                if (index > count) count = index;
                ec_read_file_field(&files[index - 1], field, ini.value, false);
            }
        }
    }
    ec_ini_close(&ini);
    for (int i = 0; i < a->count; i++) {
        ec_view *v = &a->docs[i].view;
        ec_view_set_virtual_space(v, a->allow_virtual_space);
        v->fixed_column_paste = a->fixed_column_paste;
    }
    ec_layout_finish_read(&a->prefs.layout);
    ec_app_trim_recent(a);
    if (a->prefs.reload_buffers) ec_read_recover(a, recover, &recover_count);

    /* the documents that were open, in their order */
    for (int i = 0; i < count; i++) {
        ec_workspace_entry *e = &files[i];
        ec_place place = { e->anchor, e->caret, e->top };
        char *copy = NULL;
        size_t len = 0;
        if (!e->path || !*e->path) continue;
        for (int k = 0; k < recover_count && !copy; k++)    /* one that had changes comes back from its copy */
            if (recover[k].file && recover[k].path && e->path && strcmp(recover[k].path, e->path) == 0) {
                char file[EC_PATH_MAX];
                snprintf(file, sizeof file, "%s%crecover%c%s", a->config_dir, EC_DIR_SEP, EC_DIR_SEP, recover[k].file);
                copy = ec_slurp(file, &len, LONG_MAX);
                free(recover[k].file);                      /* used: it is not a document without a name */
                recover[k].file = NULL;
            }
        if (copy) {
            ec_entry named = { .path = e->path, .place = place };
            ec_open_copy(a, &named, copy, len);
            free(copy);
        } else if (a->prefs.reload_files && ec_app_open(a, e->path)) ec_put_place(&a->docs[a->active].view, place);
    }
    for (int k = 0; k < recover_count; k++) {              /* the documents without a name that had changes */
        ec_entry *e = &recover[k];
        char file[EC_PATH_MAX];
        char *text;
        size_t len;
        if (!e->file || (e->path && *e->path)) continue;
        snprintf(file, sizeof file, "%s%crecover%c%s", a->config_dir, EC_DIR_SEP, EC_DIR_SEP, e->file);
        text = ec_slurp(file, &len, LONG_MAX);
        if (text) { ec_open_copy(a, e, text, len); free(text); }
    }
    ec_app_activate(a, active);
    if (a->active >= 0 && a->docs[a->active].doc.modified)
        ec_app_statusf(a, "Back as you left it: the documents with changes have not been saved.");
    for (int i = 0; i < count; i++) free(files[i].path);
    ec_free_entries(recover, recover_count);
    ec_projects_start(a, *project_ini ? project_ini : NULL, NULL, false);
    return a->count > 0;
}

/* ------------------------------------------------------------ writing ---- */
/* The new text goes next to the real file first, then takes its place: a
 * file is never left half written if the program dies in the middle. */
static FILE *ec_begin(const char *path, char *temp, size_t cap) {
    int n = snprintf(temp, cap, "%s.tmp", path);
    return n >= 0 && (size_t)n < cap ? ec_host_open_write(temp) : NULL;
}

static bool ec_finish(FILE *f, const char *path, const char *temp) {
    bool ok = !ferror(f);
    if (fclose(f) != 0) ok = false;
    if (ok) ok = ec_host_replace(temp, path);
    if (!ok) ec_host_remove(temp);
    return ok;
}

static const char *ec_text(const char *s) { return s ? s : ""; }

bool ec_workspace_snapshot_write(const ec_app *a, const char *path) {
    int count = 0, active = -1, index = 0;
    char temp[EC_PATH_MAX + 16];
    for (int i = 0; i < a->count; i++) {
        if (!a->docs[i].doc.path || a->docs[i].remote) continue;
        if (i == a->active) active = count;
        count++;
    }
    if (count > EC_WORKSPACE_FILES) return false;
    int n = snprintf(temp, sizeof temp, "%s.workspace.tmp", path);
    if (n < 0 || (size_t)n >= sizeof temp) return false;
    size_t cap = 128 + (size_t)count * (EC_PATH_MAX + 128);
    char *data = malloc(cap);
    if (!data) return false;
    size_t len = (size_t)snprintf(data, cap, "; EditCraft workspace\n[workspace]\nactive=%d\n\n[files]\n", active);
    bool ok = true;
    for (int i = 0; i < a->count && ok; i++) {
        const ec_document *d = &a->docs[i];
        if (!d->doc.path || d->remote) continue;   /* the local copy of a remote file is no file of a workspace */
        char *full = ec_host_full_path(d->doc.path);
        const char *name = full ? full : d->doc.path;
        size_t bytes = strlen(name);
        int id = ++index;
        ok = bytes < EC_PATH_MAX && !strpbrk(name, "\r\n") && ec_utf8_valid(name, bytes);
        if (ok) {
            n = snprintf(data + len, cap - len, EC_FILE_ENTRY_FORMAT, id, name, id, d->view.anchor, id, d->view.caret, id, d->view.top_line);
            ok = n >= 0 && (size_t)n < cap - len;
            if (ok) len += (size_t)n;
        }
        free(full);
    }
    if (ok) ok = ec_host_publish(path, temp, data, len, true);
    free(data);
    return ok;
}

bool ec_session_save(ec_app *a) {
    char path[EC_PATH_MAX], temp[EC_PATH_MAX], recover_dir[EC_PATH_MAX];
    FILE *f, *r;
    int changed = 0;
    if (a->skip_session) return true;               /* File > Exit without Workspace: the session stays as it was */
    if (!a->config_dir) return false;
    if (!ec_host_make_dir(a->config_dir)) return false;
    int n = snprintf(recover_dir, sizeof recover_dir, "%s%crecover", a->config_dir, EC_DIR_SEP);
    if (n < 0 || (size_t)n >= sizeof recover_dir || !ec_host_make_dir(recover_dir)) return false;

    n = snprintf(path, sizeof path, "%s%csession.ini", a->config_dir, EC_DIR_SEP);
    if (n < 0 || (size_t)n >= sizeof path) return false;
    f = ec_begin(path, temp, sizeof temp);
    if (!f) return false;
    fprintf(f, "; EditCraft writes this file when it closes, and reads it when it starts\n[window]\n");
    fprintf(f, "x=%d\ny=%d\nwidth=%d\nheight=%d\nstate=%d\nhas_position=%d\n", a->placement.x, a->placement.y,
            a->placement.width, a->placement.height, (int)a->placement.state, a->placement.has_position ? 1 : 0);
    /* the documents [files] keeps, in their order: a file of the server is not among them, its local copy goes when the program ends */
    int kept = 0, kept_active = -1;
    for (int i = 0; i < a->count; i++) {
        if (a->docs[i].remote) continue;
        if (i == a->active) kept_active = kept;
        kept++;
    }
    fprintf(f, "toolbar=%d\nstatus_bar=%d\ntabs=%d\nline_numbers=%d\nruler=%d\nzoom_wheel=%d\nfont_size=%d\nactive=%d\n",
            a->show_toolbar ? 1 : 0, a->show_status_bar ? 1 : 0, a->show_tabs ? 1 : 0, a->show_line_numbers ? 1 : 0,
            a->show_ruler ? 1 : 0, a->zoom_ctrl_wheel ? 1 : 0, (int)(a->font_size + 0.5f), kept_active);
    fprintf(f, "virtual_space=%d\nuser_toolbar=%d\nbrowser_toolbar=%d\n", a->allow_virtual_space ? 1 : 0, a->show_user_toolbar ? 1 : 0,
            a->show_browser_toolbar ? 1 : 0);
    fprintf(f, "quick_insert=%d\n", a->quick_insert ? 1 : 0);
    fprintf(f, "extend_number=%d\nnavigation=%d\n", a->extend_number ? 1 : 0, a->navigation.enabled ? 1 : 0);
    fprintf(f, "lock_insert=%d\ndrag_drop=%d\ncopy_on_mouse_select=%d\npaste_on_right_click=%d\ncopy_on_selection_only=%d\n",
            a->lock_insert ? 1 : 0, a->allow_drag_drop ? 1 : 0, a->copy_on_mouse_select ? 1 : 0, a->paste_on_right_click ? 1 : 0,
            a->copy_on_selection_only ? 1 : 0);
    fprintf(f, "url_highlight=%d\nword_highlight=%d\nindent_guide=%d\ncode_folding=%d\n", a->show_url ? 1 : 0, a->show_word ? 1 : 0, a->show_indent_guide ? 1 : 0,
            a->folding ? 1 : 0);
    fprintf(f, "cursor_indicator=%d\nalways_on_top=%d\ntray_icon=%d\nscroll_sync=%d\n", a->show_cursor_indicator ? 1 : 0, a->always_on_top ? 1 : 0,
            a->tray_icon ? 1 : 0, a->scroll_sync ? 1 : 0);
    if (a->font_file[0]) fprintf(f, "font_file=%s\n", a->font_file);
    fprintf(f, "printer_font_size=%d\n", (int)(a->printer_font_size + 0.5f));
    if (a->printer_font_file[0]) fprintf(f, "printer_font_file=%s\n", a->printer_font_file);
    if (a->print.printer_name[0]) fprintf(f, "printer=%s\n", a->print.printer_name);
    fprintf(f, "white_space=%d\n", (a->show_ws_tabs ? 1 : 0) | (a->show_ws_spaces ? 2 : 0) | (a->show_ws_break ? 4 : 0));
    fprintf(f, "\n[preferences]\nreload_files=%d\nreload_buffers=%d\ncreate_document=%d\nline_spacing=%.0f\ndefault_eol=%d\ndefault_encoding=%d\n",
            a->prefs.reload_files, a->prefs.reload_buffers, a->prefs.create_document,
            a->prefs.line_spacing, a->prefs.eol, a->prefs.encoding);
    ec_toolbar_write(&a->prefs.toolbar, f);
    fprintf(f, "restore_place=%d\nsmart_home=%d\nrecent_limit=%d\n", a->prefs.restore_place, a->prefs.smart_home, a->prefs.recent_limit);
    fprintf(f, "vcs=%s\n", a->vcs.cli ? "git" : a->vcs.git ? "tortoisegit" : "tortoisesvn");
    fprintf(f, "fixed_column_paste=%d\n", a->fixed_column_paste ? 1 : 0);
    for (int i = 0; i < 4; i++) if (a->prefs.tools.browser[i][0]) fprintf(f, "browser%d=%s\n", i + 1, a->prefs.tools.browser[i]);   /* the Tools page */
    fprintf(f, "browser_temp_file=%d\nweb_root=%s\nweb_host=%s\n", a->prefs.tools.temp_file ? 1 : 0, a->prefs.tools.web_root, a->prefs.tools.web_host);
    fprintf(f, "retain_function_filter=%d\n", a->functions.retain_filter ? 1 : 0);
    fprintf(f, "check_save=%d\n", a->prefs.file_changes.check_save ? 1 : 0);
    fprintf(f, "check_activate=%d\n", a->prefs.file_changes.check_activate ? 1 : 0);
    fprintf(f, "lock_check=%d\n", a->prefs.file_changes.lock_check ? 1 : 0);
    fprintf(f, "auto_reload=%d\n", a->prefs.file_changes.auto_reload ? 1 : 0);
    fprintf(f, "check_delete=%d\n", a->prefs.file_changes.check_delete ? 1 : 0);
    {   /* the Print page */
        const ec_print_prefs *print = &a->prefs.print;
        for (int i = 0; i < 4; i++) fprintf(f, "print_margin_%d=%d\n", i, print->margin[i]);
        fprintf(f, "print_draw_margin=%d\nprint_header=%s\nprint_footer=%s\nprint_first_page=%d\n", print->draw_margin ? 1 : 0, print->header, print->footer,
                print->first_page);
        fprintf(f, "print_separate_line=%d\nprint_ignore_header=%d\nprint_ignore_color=%d\nprint_always_wrap=%d\nprint_hide_numbers=%d\nprinter_mirror=%d\n",
                print->separate_line ? 1 : 0, print->ignore_header ? 1 : 0, print->ignore_color ? 1 : 0, print->always_wrap ? 1 : 0,
                print->hide_numbers ? 1 : 0, print->mirror ? 1 : 0);
    }
    for (int i = 0; i < EC_DT_COMMANDS; i++) {
        fprintf(f, "date%d_default=%d\n", i, a->date_default[i] ? 1 : 0);
        if (a->date_format[i][0]) fprintf(f, "date%d_format=%s\n", i, a->date_format[i]);   /* kept even while the system's format is used: it is what the field holds when that is turned off */
    }
    if (a->prefs.function_profile_count) {
        fprintf(f, "\n[function_patterns]\n");
        for (size_t i = 0; i < a->prefs.function_profile_count; i++) {
            const ec_function_profile *profile = &a->prefs.function_profiles[i];
            fprintf(f, "type=%s\t%d\t%s\n", profile->name, profile->partial ? 1 : 0, profile->pattern);
        }
    }
    const ec_spell_options *spell = &a->prefs.spell;
    fprintf(f, "\n[spell]\nignore_urls=%d\nignore_caps=%d\nignore_mixed=%d\nskip_html=%d\nlatin_only=%d\nsystem=%d\n",
            spell->ignore_urls, spell->ignore_caps, spell->ignore_mixed, spell->skip_html, spell->latin_only, spell->system);
    for (int i = 0; i < 2; i++) if (!strpbrk(spell->language[i], "\r\n")) fprintf(f, "language%d=%s\n", i + 1, spell->language[i]);
    ec_tags_write(&a->tags, f);
    if (a->projects.book.count && a->projects.count) {
        fprintf(f, "\n[projects]\nactive=%s\n", a->projects.book.path);
        for (int i = 0; i < a->projects.count; i++) fprintf(f, "file=%s\n", a->projects.ini[i]);
    }
    if (a->cliptext.count) {
        const ec_cliptext *clips = &a->cliptext;
        const char *active_path = clips->restore_path;
        if (clips->initialized) active_path = clips->active >= 0 ? clips->libraries[clips->active] : "";
        fprintf(f, "\n[cliptext]\nactive=%s\n", active_path);
        for (int i = 0; i < clips->count; i++) fprintf(f, "library=%s\n", clips->libraries[i]);
    }
    fprintf(f, "\n[templates]\n");
    for (int i = 0; i < a->prefs.templates.count; i++) {
        const ec_template *entry = &a->prefs.templates.entries[i];
        fprintf(f, "entry=%s\t%s\n", entry->name, entry->path);
    }
    fprintf(f, "\n[keyboard]\n");
    for (int cmd = EC_CMD_NONE + 1; cmd < EC_CMD_COUNT; cmd++) {
        if (a->prefs.shortcuts[cmd][0]) fprintf(f, "%s=%s\n", ec_command_info(cmd)->id, a->prefs.shortcuts[cmd]);
    }
    fprintf(f, "\n[files]\n");
    for (int i = 0, id = 0; i < a->count && id < EC_SESSION_FILES; i++) {
        const ec_document *d = &a->docs[i];
        if (d->remote) continue;
        id++;
        fprintf(f, EC_FILE_ENTRY_FORMAT, id, ec_text(d->doc.path), id, d->view.anchor, id, d->view.caret, id, d->view.top_line);
    }
    fprintf(f, "\n[recent]\n");
    for (int i = 0; i < a->recent_count; i++) {
        int id = i + 1;
        fprintf(f, EC_FILE_ENTRY_FORMAT, id, ec_text(a->recent[i]), id, a->recent_anchor[i], id, a->recent_caret[i], id, a->recent_top[i]);
    }
    if (!ec_layout_write_ini(f, &a->prefs.layout)) { fclose(f); ec_host_remove(temp); return false; }
    if (!ec_finish(f, path, temp)) return false;

    /* the documents with changes: a copy of the text of each, and the list of the copies */
    n = snprintf(path, sizeof path, "%s%csession.ini", recover_dir, EC_DIR_SEP);
    if (n < 0 || (size_t)n >= sizeof path) return false;
    r = ec_begin(path, temp, sizeof temp);
    if (!r) return false;
    fprintf(r, "; The documents that had changes when EditCraft last closed\n[recover]\n");
    for (int i = 0; !a->exit_discard_dirty && i < a->count && changed < EC_SESSION_FILES; i++) {
        const ec_document *d = &a->docs[i];
        char copy[EC_PATH_MAX];
        char *text;
        FILE *out;
        int number;
        if (!d->doc.modified || d->doc.len == 0) continue;
        number = ++changed;
        n = snprintf(copy, sizeof copy, "%s%c%d.txt", recover_dir, EC_DIR_SEP, number);
        if (n < 0 || (size_t)n >= sizeof copy) { changed--; continue; }
        out = ec_host_open_write(copy);
        if (!out) { changed--; continue; }
        text = ec_doc_slice(&d->doc, 0, d->doc.len);
        bool ok = text && fwrite(text, 1, d->doc.len, out) == d->doc.len;
        free(text);
        if (fclose(out) != 0) ok = false;
        if (!ok) { ec_host_remove(copy); changed--; continue; }
        /* a file of the server comes back as a document without a name, under the name it has there */
        fprintf(r, "%d.path=%s\n%d.name=%s\n%d.file=%d.txt\n", number, d->remote ? "" : ec_text(d->doc.path), number, ec_text(d->doc.name), number, number);
    }
    return ec_finish(r, path, temp);
}
