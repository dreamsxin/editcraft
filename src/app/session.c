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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define EC_DIR_SEP '\\'
#include <direct.h>
#else
#define EC_DIR_SEP '/'
#include <sys/stat.h>
#endif

#define EC_SESSION_FILES 64
#define EC_FIELD_MAX 16

static char *ec_strdup(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

static void ec_make_dir(const char *path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0700);
#endif
}

/* a whole file, NUL terminated; NULL when it cannot be read */
static char *ec_slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    long size;
    char *text;
    *len = 0;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    text = (char *)malloc((size_t)size + 1);
    if (!text) { fclose(f); return NULL; }
    *len = fread(text, 1, (size_t)size, f);
    fclose(f);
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
typedef struct { char *data, *pos, *section, *key, *value; } ec_ini;

static bool ec_ini_open(ec_ini *ini, const char *path) {
    size_t len;
    char *data = ec_slurp(path, &len);
    if (!data) return false;
    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) {
        memmove(data, data + 3, len - 2);               /* past a byte order mark */
    }
    ini->data = ini->pos = data;
    ini->section = ini->key = ini->value = "";
    return true;
}

static void ec_ini_close(ec_ini *ini) { free(ini->data); }

/* the next line: 0 at the end, 1 for `key = value`, 2 for a `[section]`.
 * Blank lines and those that start with a semicolon are passed over. The
 * strings point into the file's text and stay valid until the next call. */
static int ec_ini_next(ec_ini *ini) {
    char *p = ini->pos;
    while (p && *p) {
        size_t n;
        char *end = strchr(p, '\n');
        ini->pos = end ? end + 1 : p + strlen(p);
        n = end ? (size_t)(end - p) : strlen(p);
        if (n && p[n - 1] == '\r') n--;
        p[n] = 0;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == ';') { p = ini->pos; continue; }
        if (*p == '[') {
            char *close = strchr(p, ']');
            ini->section = p + 1;
            ini->key = ini->value = "";
            if (close) *close = 0;
            return 2;
        }
        ini->key = p;
        ini->value = strchr(p, '=');
        if (ini->value) *ini->value++ = 0;              /* the first equals sign: a path may hold more of them */
        else ini->value = p + n;
        return 1;
    }
    return 0;
}

static long ec_long(const char *s, long fallback) {
    char *end;
    long value = strtol(s, &end, 10);
    return end != s ? value : fallback;
}

static size_t ec_size(const char *s) {
    long value = ec_long(s, 0);
    return value > 0 ? (size_t)value : 0;
}

/* "12.caret" gives 12 and "caret"; "12" gives 12 and "path"; 0 when it is neither */
static int ec_key_index(const char *key, char *field) {
    int index = 0, used = 0;
    if (sscanf(key, "%d.%15[a-z]%n", &index, field, &used) == 2 && key[used] == 0) return index > 0 ? index : 0;
    snprintf(field, EC_FIELD_MAX, "path");
    return sscanf(key, "%d", &index) == 1 && index > 0 ? index : 0;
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
    if (!ec_ini_open(&ini, path)) return;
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
    ec_entry files[EC_SESSION_FILES] = { 0 }, recover[EC_SESSION_FILES] = { 0 };
    int count = 0, recover_count = 0, active = -1;
    long size;
    if (!a->config_dir) return false;
    snprintf(path, sizeof path, "%s%csession.ini", a->config_dir, EC_DIR_SEP);
    if (!ec_ini_open(&ini, path)) return false;
    bool templates_seen = false;
    int row;
    while ((row = ec_ini_next(&ini)) != 0) {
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
        ec_entry *e;
        if (strcmp(ini.section, "window") == 0) {
            if (strcmp(ini.key, "x") == 0) a->placement.x = (int)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "y") == 0) a->placement.y = (int)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "width") == 0) a->placement.width = (int)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "height") == 0) a->placement.height = (int)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "state") == 0) a->placement.state = (cui_window_state)ec_long(ini.value, 0);
            else if (strcmp(ini.key, "has_position") == 0) a->placement.has_position = ec_flag(ini.value, false);
            else if (strcmp(ini.key, "toolbar") == 0) a->show_toolbar = ec_flag(ini.value, a->show_toolbar);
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
            else if (strcmp(ini.key, "zoom_wheel") == 0) a->zoom_ctrl_wheel = ec_flag(ini.value, a->zoom_ctrl_wheel);
            else if (strcmp(ini.key, "active") == 0) active = (int)ec_long(ini.value, -1);
            else if (strcmp(ini.key, "font_size") == 0) {
                size = ec_long(ini.value, 13);
                if (size >= 6 && size <= 72) a->font_size = (float)size;
            }
            else if (strcmp(ini.key, "font_file") == 0 && strlen(ini.value) < sizeof a->font_file) {
                snprintf(a->font_file, sizeof a->font_file, "%s", ini.value);   /* loaded once the interface library has its context */
            }
        } else if (strcmp(ini.section, "preferences") == 0) {
            if (strcmp(ini.key, "fixed_column_paste") == 0) a->fixed_column_paste = ec_flag(ini.value, a->fixed_column_paste);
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
            if (index < 1 || index > EC_SESSION_FILES) continue;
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
                e = &files[index - 1];
                if (index > count) count = index;
                if (strcmp(field, "path") == 0) { free(e->path); e->path = ec_strdup(ini.value); }
                else if (strcmp(field, "anchor") == 0) e->place.anchor = ec_size(ini.value);
                else if (strcmp(field, "caret") == 0) e->place.caret = ec_size(ini.value);
                else if (strcmp(field, "top") == 0) e->place.top = ec_size(ini.value);
            }
        }
    }
    ec_ini_close(&ini);
    for (int i = 0; i < a->count; i++) {
        ec_view *v = &a->docs[i].view;
        ec_view_set_virtual_space(v, a->allow_virtual_space);
        v->fixed_column_paste = a->fixed_column_paste;
    }
    if (a->prefs.reload_buffers) ec_read_recover(a, recover, &recover_count);

    /* the documents that were open, in their order */
    for (int i = 0; i < count; i++) {
        ec_entry *e = &files[i];
        char *copy = NULL;
        size_t len = 0;
        if (!e->path || !*e->path) continue;
        for (int k = 0; k < recover_count && !copy; k++)    /* one that had changes comes back from its copy */
            if (recover[k].file && recover[k].path && e->path && strcmp(recover[k].path, e->path) == 0) {
                char file[EC_PATH_MAX];
                snprintf(file, sizeof file, "%s%crecover%c%s", a->config_dir, EC_DIR_SEP, EC_DIR_SEP, recover[k].file);
                copy = ec_slurp(file, &len);
                free(recover[k].file);                      /* used: it is not a document without a name */
                recover[k].file = NULL;
            }
        if (copy) {
            ec_open_copy(a, e, copy, len);
            free(copy);
        } else if (a->prefs.reload_files && ec_app_open(a, e->path)) ec_put_place(&a->docs[a->active].view, e->place);
    }
    for (int k = 0; k < recover_count; k++) {              /* the documents without a name that had changes */
        ec_entry *e = &recover[k];
        char file[EC_PATH_MAX];
        char *text;
        size_t len;
        if (!e->file || (e->path && *e->path)) continue;
        snprintf(file, sizeof file, "%s%crecover%c%s", a->config_dir, EC_DIR_SEP, EC_DIR_SEP, e->file);
        text = ec_slurp(file, &len);
        if (text) { ec_open_copy(a, e, text, len); free(text); }
    }
    ec_app_activate(a, active);
    if (a->active >= 0 && a->docs[a->active].doc.modified)
        ec_app_statusf(a, "Back as you left it: the documents with changes have not been saved.");
    ec_free_entries(files, count);
    ec_free_entries(recover, recover_count);
    return a->count > 0;
}

/* ------------------------------------------------------------ writing ---- */
/* The new text goes next to the real file first, then takes its place: a
 * file is never left half written if the program dies in the middle. */
static FILE *ec_begin(const char *path, char *temp, size_t cap) {
    snprintf(temp, cap, "%s.tmp", path);
    return fopen(temp, "wb");
}

static bool ec_finish(FILE *f, const char *path, const char *temp) {
    if (!f || fclose(f) != 0) return false;
    remove(path);
    return rename(temp, path) == 0;
}

static const char *ec_text(const char *s) { return s ? s : ""; }

bool ec_session_save(ec_app *a) {
    char path[EC_PATH_MAX], temp[EC_PATH_MAX], recover_dir[EC_PATH_MAX];
    FILE *f, *r;
    int changed = 0;
    if (a->skip_session) return true;               /* File > Exit without Workspace: the session stays as it was */
    if (!a->config_dir) return false;
    ec_make_dir(a->config_dir);
    snprintf(recover_dir, sizeof recover_dir, "%s%crecover", a->config_dir, EC_DIR_SEP);
    ec_make_dir(recover_dir);

    snprintf(path, sizeof path, "%s%csession.ini", a->config_dir, EC_DIR_SEP);
    f = ec_begin(path, temp, sizeof temp);
    if (!f) return false;
    fprintf(f, "; EditCraft writes this file when it closes, and reads it when it starts\n[window]\n");
    fprintf(f, "x=%d\ny=%d\nwidth=%d\nheight=%d\nstate=%d\nhas_position=%d\n", a->placement.x, a->placement.y,
            a->placement.width, a->placement.height, (int)a->placement.state, a->placement.has_position ? 1 : 0);
    fprintf(f, "toolbar=%d\nstatus_bar=%d\ntabs=%d\nline_numbers=%d\nruler=%d\nzoom_wheel=%d\nfont_size=%d\nactive=%d\n",
            a->show_toolbar ? 1 : 0, a->show_status_bar ? 1 : 0, a->show_tabs ? 1 : 0, a->show_line_numbers ? 1 : 0,
            a->show_ruler ? 1 : 0, a->zoom_ctrl_wheel ? 1 : 0, (int)(a->font_size + 0.5f), a->active);
    fprintf(f, "virtual_space=%d\n", a->allow_virtual_space ? 1 : 0);
    if (a->font_file[0]) fprintf(f, "font_file=%s\n", a->font_file);
    fprintf(f, "white_space=%d\n", (a->show_ws_tabs ? 1 : 0) | (a->show_ws_spaces ? 2 : 0) | (a->show_ws_break ? 4 : 0));
    fprintf(f, "\n[preferences]\nreload_files=%d\nreload_buffers=%d\ncreate_document=%d\nline_spacing=%.0f\ndefault_eol=%d\ndefault_encoding=%d\n",
            a->prefs.reload_files, a->prefs.reload_buffers, a->prefs.create_document,
            a->prefs.line_spacing, a->prefs.eol, a->prefs.encoding);
    fprintf(f, "fixed_column_paste=%d\n", a->fixed_column_paste ? 1 : 0);
    fprintf(f, "retain_function_filter=%d\n", a->functions.retain_filter ? 1 : 0);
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
    for (int i = 0; i < a->count && i < EC_SESSION_FILES; i++) {
        const ec_document *d = &a->docs[i];
        fprintf(f, "%d.path=%s\n%d.anchor=%lu\n%d.caret=%lu\n%d.top=%lu\n", i + 1, ec_text(d->doc.path), i + 1,
                (unsigned long)d->view.anchor, i + 1, (unsigned long)d->view.caret, i + 1, (unsigned long)d->view.top_line);
    }
    fprintf(f, "\n[recent]\n");
    for (int i = 0; i < a->recent_count; i++) {
        fprintf(f, "%d.path=%s\n%d.anchor=%lu\n%d.caret=%lu\n%d.top=%lu\n", i + 1, ec_text(a->recent[i]), i + 1,
                (unsigned long)a->recent_anchor[i], i + 1, (unsigned long)a->recent_caret[i], i + 1, (unsigned long)a->recent_top[i]);
    }
    if (!ec_finish(f, path, temp)) return false;

    /* the documents with changes: a copy of the text of each, and the list of the copies */
    snprintf(path, sizeof path, "%s%csession.ini", recover_dir, EC_DIR_SEP);
    r = ec_begin(path, temp, sizeof temp);
    if (!r) return false;
    fprintf(r, "; The documents that had changes when EditCraft last closed\n[recover]\n");
    for (int i = 0; i < a->count && changed < EC_SESSION_FILES; i++) {
        const ec_document *d = &a->docs[i];
        char copy[EC_PATH_MAX];
        char *text;
        FILE *out;
        int number;
        if (!d->doc.modified || d->doc.len == 0) continue;
        number = ++changed;
        snprintf(copy, sizeof copy, "%s%c%d.txt", recover_dir, EC_DIR_SEP, number);
        out = fopen(copy, "wb");
        if (!out) { changed--; continue; }
        text = ec_doc_slice(&d->doc, 0, d->doc.len);
        if (text) fwrite(text, 1, d->doc.len, out);
        free(text);
        fclose(out);
        fprintf(r, "%d.path=%s\n%d.name=%s\n%d.file=%d.txt\n", number, ec_text(d->doc.path), number, ec_text(d->doc.name), number, number);
    }
    return ec_finish(r, path, temp);
}
