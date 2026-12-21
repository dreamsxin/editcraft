#include "app/app.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EC_TOOL_ARG_MAX 128
#define EC_TOOL_ARG_BYTES  (128u * 1024u)
#define EC_TOOL_ROWS_MAX 10000
#define EC_TOOL_PATTERN_GROUPS (CUI_REGEX_GROUPS - 1)

/* Values are stored in user-tools.cfg. Append new values rather than reordering. */
enum { ET_RUN, ET_CAPTURE, ET_NEW_DOCUMENT, ET_FILTER, ET_HIDDEN, ET_CLOSE };
enum { ET_REPLACE, ET_INSERT, ET_OUTPUT, ET_COPY };
enum { ET_SAVE_NONE, ET_SAVE_CURRENT, ET_SAVE_ALL };
enum { ET_UTF8, ET_UTF16, ET_ANSI };
enum { ET_PROGRAM, ET_HELP, ET_HTML_HELP };
static const char *const ec_tool_record_names[] = { "tool", "help", "html-help" };

/* Indices are stored in user-tools.cfg. */
static const char *const ec_tool_icon_names[] = { "Number", "Terminal", "Run", "Filter", "Debug", "Settings" };
static const char *const ec_tool_icons[] = { NULL, CUI_ICON_TERMINAL, CUI_ICON_PLAY, CUI_ICON_FILTER, CUI_ICON_BUG, CUI_ICON_SETTINGS };
#define EC_TOOL_ICONS ((int)(sizeof ec_tool_icons / sizeof ec_tool_icons[0]))

typedef struct ec_tool_entry {
    char label[96], command[EC_PATH_MAX], args[2048], cwd[EC_PATH_MAX], pattern[256];
    char pre_command[EC_PATH_MAX], pre_args[2048];
    int kind, action, filter, save, path_tag, line_tag, col_tag, icon;
} ec_tool_entry;

typedef struct ec_tool_group {
    char name[96];
    int count;
    ec_tool_entry entries[EC_TOOLS_PER_GROUP];
} ec_tool_group;

/* The public group range is exclusively for menus, shortcuts and projects. */
enum { ET_OPEN_GROUP = EC_TOOL_GROUPS, ET_SAVE_GROUP, ET_GROUP_COUNT };

static const char *ec_tool_group_record(int group) {
    return group == ET_OPEN_GROUP ? "auto-open" : group == ET_SAVE_GROUP ? "auto-save" : "group";
}

struct ec_tool_config {
    int active;
    ec_tool_group groups[ET_GROUP_COUNT];
};

typedef struct ec_tool_buffer {
    char *text;
    size_t len, cap;
    bool limited;
} ec_tool_buffer;

typedef struct ec_tool_args {
    char *items[EC_TOOL_ARG_MAX + 2];
    int count, encoding;
    size_t bytes;
    bool prompt, window, copy;
} ec_tool_args;

struct ec_tool_job {
    ec_tool_process *process;
    struct ec_tool_job *next;
    ec_tool_entry entry;
    char *cwd, *input, *copy_text;
    size_t input_size;
    ec_tool_args args;
    ec_tool_mode mode;
    ec_tool_buffer out, err;
    uint64_t serial, edit_seq;
    size_t replace_start, replace_end, caret, anchor;
    int encoding;
    bool stopped, prerunning;
};

static bool ec_tool_add(ec_tool_buffer *b, const char *text, size_t len, size_t max) {
    if (b->limited || len > max - b->len) { b->limited = true; return false; }
    size_t need = b->len + len + 1;
    if (need > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 64;
        if (cap < need) cap = need;
        char *p = realloc(b->text, cap);
        if (!p) { b->limited = true; return false; }
        b->text = p;
        b->cap = cap;
    }
    memcpy(b->text + b->len, text, len);
    b->len += len;
    b->text[b->len] = 0;
    return true;
}

static int ec_tool_number(const char *text, int max) {
    int n = 0;
    if (!*text) return -1;
    while (*text) {
        int digit = *text++ - '0';
        if (digit < 0 || digit > 9 || digit > max || n > (max - digit) / 10) return -1;
        n = n * 10 + digit;
    }
    return n;
}

static bool ec_tool_field(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap || strpbrk(src, "\t\r\n") || !ec_utf8_valid(src, n)) return false;
    if (dst != src) memcpy(dst, src, n + 1);
    return true;
}

static void ec_tool_defaults(ec_tool_config *c) {
    memset(c, 0, sizeof *c);
    for (int i = 0; i < EC_TOOL_GROUPS; i++) snprintf(c->groups[i].name, sizeof c->groups[i].name, "Group %d", i + 1);
    strcpy(c->groups[ET_OPEN_GROUP].name, "On Open");
    strcpy(c->groups[ET_SAVE_GROUP].name, "On Save");
}

static void ec_tool_program_defaults(ec_tool_entry *t) {
    t->args[0] = t->cwd[0] = t->pattern[0] = t->pre_command[0] = t->pre_args[0] = 0;
    t->action = ET_CAPTURE;
    t->filter = ET_REPLACE;
    t->save = ET_SAVE_NONE;
    t->path_tag = 1;
    t->line_tag = 2;
    t->col_tag = 0;
}

static bool ec_tool_read_config(ec_tool_config *c, FILE *file) {
    char line[8192];
    int group = -1, version = 0;
    while (fgets(line, sizeof line, file)) {
        char *end = strchr(line, '\n');
        if (!end) return false;
        if (end > line && end[-1] == '\r') end--;
        *end = 0;
        char *fields[15] = { line };
        int n = 1;
        for (char *p = line; *p; p++) {
            if (*p != '\t') continue;
            if (n == (int)(sizeof fields / sizeof fields[0])) return false;
            *p = 0;
            fields[n++] = p + 1;
        }
        if (!version) {
            if (n != 2) return false;
            if (strcmp(fields[0], "EditCraft.UserTools.1") == 0) version = 1;
            else if (strcmp(fields[0], "EditCraft.UserTools.2") == 0) version = 2;
            else if (strcmp(fields[0], "EditCraft.UserTools.3") == 0) version = 3;
            else if (strcmp(fields[0], "EditCraft.UserTools.4") == 0) version = 4;
            else return false;
            c->active = ec_tool_number(fields[1], EC_TOOL_GROUPS - 1);
            if (c->active < 0) return false;
        } else if (n == 2) {
            /* A missing or reordered header must never turn a manual tool into an automatic one. */
            if (++group >= (version < 4 ? EC_TOOL_GROUPS : ET_GROUP_COUNT) ||
                strcmp(fields[0], ec_tool_group_record(group)) != 0 || !fields[1][0] ||
                !ec_tool_field(c->groups[group].name, sizeof c->groups[group].name, fields[1])) return false;
        } else {
            int kind = ET_PROGRAM;
            while (kind <= ET_HTML_HELP && strcmp(fields[0], ec_tool_record_names[kind]) != 0) kind++;
            if (group < 0 || kind > ET_HTML_HELP) return false;
            bool program = kind == ET_PROGRAM;
            if (program && n != (version == 1 ? 12 : 15)) return false;
            if (!program && (version < 3 || n != 4)) return false;
            ec_tool_group *g = &c->groups[group];
            if (g->count >= EC_TOOLS_PER_GROUP) return false;
            ec_tool_entry *t = &g->entries[g->count++];
            t->kind = kind;
            if (!fields[1][0] || !fields[2][0] ||
                !ec_tool_field(t->label, sizeof t->label, fields[1]) ||
                !ec_tool_field(t->command, sizeof t->command, fields[2])) return false;
            if (kind != ET_PROGRAM) {
                t->icon = ec_tool_number(fields[3], EC_TOOL_ICONS - 1);
                if (t->icon < 0) return false;
                ec_tool_program_defaults(t);
                continue;
            }
            if (!ec_tool_field(t->args, sizeof t->args, fields[3]) ||
                !ec_tool_field(t->cwd, sizeof t->cwd, fields[4]) ||
                !ec_tool_field(t->pattern, sizeof t->pattern, fields[5])) return false;
            t->action = ec_tool_number(fields[6], ET_CLOSE);
            t->filter = ec_tool_number(fields[7], ET_COPY);
            t->save = ec_tool_number(fields[8], ET_SAVE_ALL);
            t->path_tag = ec_tool_number(fields[9], EC_SEARCH_GROUPS);
            t->line_tag = ec_tool_number(fields[10], EC_SEARCH_GROUPS);
            t->col_tag = ec_tool_number(fields[11], EC_SEARCH_GROUPS);
            if (t->action < 0 || t->filter < 0 || t->save < 0 || t->path_tag < 1 || t->line_tag < 1 || t->col_tag < 0) return false;
            if (version >= 2) {
                t->icon = ec_tool_number(fields[14], EC_TOOL_ICONS - 1);
                if (t->icon < 0 || !ec_tool_field(t->pre_command, sizeof t->pre_command, fields[12]) ||
                    !ec_tool_field(t->pre_args, sizeof t->pre_args, fields[13])) return false;
            }
        }
    }
    return version && group == (version < 4 ? EC_TOOL_GROUPS : ET_GROUP_COUNT) - 1 && !ferror(file);
}

static bool ec_tool_save_config(const ec_app *a, const ec_tool_config *c) {
    if (!a->config_dir || !*a->config_dir) return true; /* a session without a configuration directory */
    ec_tool_buffer b = { 0 };
    char line[8192];
    int len = snprintf(line, sizeof line, "EditCraft.UserTools.4\t%d\n", c->active);
    ec_tool_add(&b, line, (size_t)len, EC_TOOL_OUTPUT_MAX);
    for (int i = 0; i < ET_GROUP_COUNT; i++) {
        const ec_tool_group *g = &c->groups[i];
        len = snprintf(line, sizeof line, "%s\t%s\n", ec_tool_group_record(i), g->name);
        ec_tool_add(&b, line, (size_t)len, EC_TOOL_OUTPUT_MAX);
        for (int j = 0; j < g->count; j++) {
            const ec_tool_entry *t = &g->entries[j];
            if (t->kind == ET_PROGRAM)
                len = snprintf(line, sizeof line, "tool\t%s\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%s\t%s\t%d\n",
                               t->label, t->command, t->args, t->cwd, t->pattern, t->action, t->filter, t->save,
                               t->path_tag, t->line_tag, t->col_tag, t->pre_command, t->pre_args, t->icon);
            else
                len = snprintf(line, sizeof line, "%s\t%s\t%s\t%d\n",
                               ec_tool_record_names[t->kind], t->label, t->command, t->icon);
            if (len < 0 || (size_t)len >= sizeof line) { b.limited = true; break; }
            ec_tool_add(&b, line, (size_t)len, EC_TOOL_OUTPUT_MAX);
        }
    }
    char *path = ec_path_join(a->config_dir, "user-tools.cfg");
    char stage[96];
    static unsigned sequence;
    snprintf(stage, sizeof stage, "user-tools.cfg.%lu.%u.tmp", (unsigned long)time(NULL), ++sequence);
    char *tmp = ec_path_join(a->config_dir, stage);
    bool ok = path && tmp && !b.limited && ec_host_make_dir(a->config_dir) && ec_host_publish(path, tmp, b.text, b.len, true);
    free(path); free(tmp); free(b.text);
    return ok;
}

void ec_user_tools_init(ec_app *a) {
    ec_user_tools *u = &a->user_tools;
    u->request = -1;
    u->auto_enabled = false;
    u->auto_serial = 0;
    /* CUI hands native paths to ShellExecuteW, open or xdg-open. Its POSIX
     * opener is detached, so success there reports dispatch, not viewer exit. */
    if (!u->open_help_file) u->open_help_file = cui_app_open_url;
    u->config = malloc(sizeof *u->config);
    if (!u->config) return;
    ec_tool_defaults(u->config);
    if (!a->config_dir || !*a->config_dir) return;
    char *path = ec_path_join(a->config_dir, "user-tools.cfg");
    FILE *file = path ? ec_host_open_read(path) : NULL;
    free(path);
    if (file) {
        if (!ec_tool_read_config(u->config, file)) {
            ec_tool_defaults(u->config);
            ec_app_statusf(a, "Could not read User Tools configuration.");
        }
        fclose(file);
    }
}

static void ec_tool_free_args(ec_tool_args *args) {
    for (int i = 1; i < args->count; i++) free(args->items[i]);
    *args = (ec_tool_args){ .count = 1 };
}

static void ec_tool_free_job(ec_tool_job *job) {
    if (!job) return;
    ec_tool_host_free(job->process);
    ec_tool_free_args(&job->args);
    free(job->copy_text); free(job->input); free(job->cwd);
    free(job->out.text); free(job->err.text); free(job);
}

void ec_user_tools_free(ec_app *a) {
    ec_user_tools *u = &a->user_tools;
    if (u->job) ec_tool_host_stop(u->job->process);
    ec_tool_free_job(u->job);
    while (u->background) {
        ec_tool_job *job = u->background;
        u->background = job->next;
        ec_tool_free_job(job);
    }
    free(u->draft); free(u->config);
    *u = (ec_user_tools){ .request = -1 };
}

int ec_user_tools_active_group(const ec_app *a) {
    return a->user_tools.config ? a->user_tools.config->active : 0;
}

const char *ec_user_tools_group_name(const ec_app *a, int index) {
    static const char *fallback[] = { "Group 1", "Group 2", "Group 3", "Group 4", "Group 5",
                                      "Group 6", "Group 7", "Group 8", "Group 9", "Group 10" };
    if (index < 0 || index >= EC_TOOL_GROUPS) return NULL;
    return a->user_tools.config ? a->user_tools.config->groups[index].name : fallback[index];
}

static const ec_tool_group *ec_tool_active(const ec_app *a) {
    const ec_tool_config *c = a->user_tools.config;
    return c ? &c->groups[c->active] : NULL;
}

int ec_user_tools_count(const ec_app *a) {
    const ec_tool_group *g = ec_tool_active(a);
    return g ? g->count : 0;
}

static const ec_tool_entry *ec_tool_at(const ec_app *a, int index) {
    const ec_tool_group *g = ec_tool_active(a);
    return g && index >= 0 && index < g->count ? &g->entries[index] : NULL;
}

const char *ec_user_tools_label(const ec_app *a, int index) {
    const ec_tool_entry *entry = ec_tool_at(a, index);
    return entry ? entry->label : NULL;
}

const char *ec_user_tools_icon(const ec_app *a, int index) {
    const ec_tool_entry *entry = ec_tool_at(a, index);
    return entry ? ec_tool_icons[entry->icon] : NULL;
}

void ec_user_tools_select(ec_app *a, int index) {
    ec_tool_config *c = a->user_tools.config;
    if (!c || index < 0 || index >= EC_TOOL_GROUPS || index == c->active) return;
    int previous = c->active;
    c->active = index;
    if (!ec_tool_save_config(a, c)) {
        c->active = previous;
        ec_app_statusf(a, "Could not save the selected User Tool Group.");
    } else ec_app_statusf(a, "User Tool Groups: %s", c->groups[index].name);
}

/* The argument template supplies all argument boundaries. Macro text is appended
 * verbatim after those boundaries have been recognized and is never rescanned. */
typedef struct ec_tool_context {
    const ec_app *a;
    ec_document *doc;
    char *file, *dir, *app_dir;
    char *selection;
    size_t sel_len;
    bool have_selection, column;
} ec_tool_context;

static bool ec_tool_is(const char *key, size_t n, const char *macro) {
    return n == strlen(macro) && memcmp(key, macro, n) == 0;
}

static const char *ec_tool_no_drive(const char *path) {
#ifdef _WIN32
    if (path[0] && path[1] == ':') return path + 2;
#endif
    return path;
}

static bool ec_tool_selection(ec_tool_context *ctx) {
    if (ctx->selection || !ctx->doc) return true;
    ec_view *view = &ctx->doc->view;
    size_t first, last;
    int left, right;
    ctx->column = ec_view_column_range(view, &first, &left, &last, &right);
    if (ctx->column) {
        ctx->have_selection = true;
        ctx->selection = ec_view_column_text(view, &ctx->sel_len);
    } else {
        ec_view_sel(view, &first, &last);
        ctx->sel_len = last - first;
        ctx->have_selection = first != last;
        ctx->selection = ec_doc_slice(&ctx->doc->doc, first, last);
    }
    return ctx->selection != NULL;
}

static bool ec_tool_expand(ec_tool_context *ctx, ec_tool_args *args, ec_tool_buffer *b,
                           const char *key, size_t n, char *error, size_t cap) {
    const ec_user_tools *u = &ctx->a->user_tools;
    const char *value = NULL;
    char digits[48], *owned = NULL;
    size_t take = SIZE_MAX;
    ec_document *d = ctx->doc;
    const char *file = ctx->file ? ctx->file : "";
    const char *dir = ctx->dir ? ctx->dir : "";
    const char *name = ec_path_name(file);
    const char *dot = strrchr(name, '.');
    if (dot == name) dot = NULL;
    if (ec_tool_is(key, n, "FilePath")) value = file;
    else if (ec_tool_is(key, n, "FileDir")) value = dir;
    else if (ec_tool_is(key, n, "DirWin")) value = ctx->a->side.folder;
    else if (ec_tool_is(key, n, "FileName")) value = name;
    else if (ec_tool_is(key, n, "FileNameNoExt")) { value = name; if (dot) take = (size_t)(dot - name); }
    else if (ec_tool_is(key, n, "FileExt")) value = dot ? dot + 1 : "";
    else if (ec_tool_is(key, n, "FilePathNoDrv")) value = ec_tool_no_drive(file);
    else if (ec_tool_is(key, n, "FileDirNoDrv")) value = ec_tool_no_drive(dir);
    else if (ec_tool_is(key, n, "ProjectName")) {
        const ec_project *project = ec_projects_active(ctx->a);
        value = project ? project->name : "";
    } else if (ec_tool_is(key, n, "ProjectDir")) {
        owned = ec_projects_directory(ctx->a);
        if (!owned) { snprintf(error, cap, "Could not resolve the project directory."); return false; }
        value = owned;
    }
    else if (ec_tool_is(key, n, "AppDir")) value = ctx->app_dir ? ctx->app_dir : "";
    else if (ec_tool_is(key, n, "CurLine") || ec_tool_is(key, n, "CurCol")) {
        if (!d) value = "";
        else {
            size_t at = ec_tool_is(key, n, "CurLine") ? ec_view_caret_line(&d->view) : (size_t)ec_view_caret_col(&d->view);
            snprintf(digits, sizeof digits, "%zu", at + 1);
            value = digits;
        }
    } else if (ec_tool_is(key, n, "CurSel")) {
        if (!ec_tool_selection(ctx)) return false;
        if (ctx->selection && memchr(ctx->selection, 0, ctx->sel_len)) {
            snprintf(error, cap, "A selection containing NUL cannot be passed in Argument.");
            return false;
        }
        value = ctx->selection ? ctx->selection : "";
    } else if (ec_tool_is(key, n, "CurLineText") || ec_tool_is(key, n, "CurWord")) {
        if (!d) value = "";
        else {
            size_t from, to;
            if (ec_tool_is(key, n, "CurLineText")) {
                size_t line = ec_view_caret_line(&d->view);
                from = ec_doc_line_start(&d->doc, line);
                to = ec_doc_line_end(&d->doc, line) - (size_t)ec_doc_line_term(&d->doc, line);
            } else {
                /* Selection reporting must stay off the live view and undo log. */
                ec_doc doc = d->doc;
                doc.undo = NULL;
                ec_view view;
                ec_view_init(&view, &doc);
                view.caret = d->view.caret;
                ec_view_select_word(&view);
                ec_view_sel(&view, &from, &to);
            }
            owned = ec_doc_slice(&d->doc, from, to);
            if (!owned) return false;
            if (memchr(owned, 0, to - from)) {
                snprintf(error, cap, "Text containing NUL cannot be passed in Argument.");
                free(owned);
                return false;
            }
            value = owned;
        }
    } else if (ec_tool_is(key, n, "Prompt")) { args->prompt = true; value = u->prompt; }
    else if (ec_tool_is(key, n, "WindowList")) {
        args->window = true;
        owned = u->has_window ? ec_host_full_path(u->window_path) : NULL;
        value = owned ? owned : u->window_path;
    }
    else if (ec_tool_is(key, n, "Copy")) { args->copy = true; return true; }
    else if (ec_tool_is(key, n, "UTF8") || ec_tool_is(key, n, "UTF8Stdin")) { args->encoding = ET_UTF8; return true; }
    else if (ec_tool_is(key, n, "Unicode")) { args->encoding = ET_UTF16; return true; }
    else if (ec_tool_is(key, n, "Ansi")) { args->encoding = ET_ANSI; return true; }
    else {
        snprintf(error, cap, "Unsupported argument macro: $(%.*s)", (int)n, key);
        return false;
    }
    bool ok = ec_tool_add(b, value, take == SIZE_MAX ? strlen(value) : take, EC_TOOL_ARG_BYTES);
    free(owned);
    return ok;
}

static bool ec_tool_tokens(ec_tool_context *ctx, ec_tool_args *args, const char *text, bool directory,
                           char **path, char *error, size_t cap) {
    while (*text || directory) {
        ec_tool_buffer token = { 0 };
        bool quoted = false, keep = directory;
        if (!directory && (*text == ' ' || *text == '\t')) { text++; continue; }
        while (*text && (directory || quoted || (*text != ' ' && *text != '\t'))) {
            if (!directory && *text == '"') { quoted = !quoted; keep = true; text++; continue; }
            if (!directory && *text == '\\') {
                const char *end = text;
                while (*end == '\\') end++;
                if (*end == '"') {
                    size_t n = (size_t)(end - text);
                    if (!ec_tool_add(&token, text, n / 2, EC_TOOL_ARG_BYTES)) break;
                    keep = true;
                    if (n % 2) {
                        if (!ec_tool_add(&token, end, 1, EC_TOOL_ARG_BYTES)) break;
                    } else quoted = !quoted;
                    text = end + 1;
                    continue;
                }
            }
            if (*text == '$' && text[1] == '$') {
                if (!ec_tool_add(&token, text, 1, EC_TOOL_ARG_BYTES)) break;
                text += 2;
                keep = true;
                continue;
            }
            if (*text == '$' && text[1] == '(') {
                const char *end = strchr(text + 2, ')');
                if (!end) { snprintf(error, cap, "Close each argument macro with ')'."); free(token.text); return false; }
                if (!ec_tool_expand(ctx, args, &token, text + 2, (size_t)(end - text - 2), error, cap)) {
                    free(token.text);
                    return false;
                }
                keep = keep || token.text != NULL;
                text = end + 1;
                continue;
            }
            if (!ec_tool_add(&token, text++, 1, EC_TOOL_ARG_BYTES)) break;
            keep = true;
        }
        if (quoted || token.limited || (!directory && args->count >= EC_TOOL_ARG_MAX + 1) || token.len > EC_TOOL_ARG_BYTES - args->bytes) {
            snprintf(error, cap, "%s", quoted && !token.limited ? "Close each argument's double quotes." : "The expanded arguments are too large.");
            free(token.text);
            return false;
        }
        if (keep) {
            if (!token.text && !ec_tool_add(&token, "", 0, EC_TOOL_ARG_BYTES)) return false;
            if (directory) { *path = token.text; return true; }
            args->bytes += token.len;
            args->items[args->count++] = token.text;
        }
    }
    return true;
}

static void ec_tool_free_context(ec_tool_context *ctx) {
    free(ctx->file); free(ctx->dir); free(ctx->app_dir); free(ctx->selection);
}

static void ec_tool_context_path(ec_tool_context *ctx) {
    if (ctx->doc && ctx->doc->doc.path) {
        ctx->file = ec_host_full_path(ctx->doc->doc.path);
        if (ctx->file) ctx->dir = ec_path_parent(ctx->file);
    }
}

static bool ec_tool_expand_launch(ec_tool_context *ctx, const ec_tool_entry *entry,
                                  ec_tool_args *args, ec_tool_args *pre, char **directory,
                                  bool *pre_error, char *error, size_t cap) {
    if (!ec_tool_tokens(ctx, args, entry->args, false, NULL, error, cap) ||
        !ec_tool_tokens(ctx, args, entry->cwd, true, directory, error, cap)) return false;
    if (entry->pre_command[0] && !ec_tool_tokens(ctx, pre, entry->pre_args, false, NULL, error, cap)) {
        *pre_error = true;
        return false;
    }
    return true;
}

static char *ec_tool_utf16(const char *text, size_t len, bool decode, size_t *size) {
    ec_tool_buffer out = { 0 };
    if (decode) {
        bool big_endian = len >= 2 && memcmp(text, "\xfe\xff", 2) == 0;
        size_t i = len >= 2 && (big_endian || memcmp(text, "\xff\xfe", 2) == 0) ? 2 : 0;
        for (; i + 1 < len; i += 2) {
            const unsigned char *b = (const unsigned char *)text + i;
            uint32_t cp = (uint32_t)b[big_endian] | ((uint32_t)b[!big_endian] << 8);
            if (cp >= 0xd800 && cp <= 0xdbff && i + 3 < len) {
                uint32_t tail = (uint32_t)b[2 + big_endian] | ((uint32_t)b[2 + !big_endian] << 8);
                if (tail < 0xdc00 || tail > 0xdfff) break;
                cp = 0x10000u + ((cp - 0xd800u) << 10) + tail - 0xdc00u;
                i += 2;
            }
            if (cp >= 0xd800 && cp <= 0xdfff) break;
            char bytes[4];
            int n = ec_utf8_encode(bytes, cp);
            if (!ec_tool_add(&out, bytes, (size_t)n, EC_TOOL_OUTPUT_MAX)) break;
        }
        if (i != len) { free(out.text); return NULL; }
    } else {
        for (size_t i = 0; i < len;) {
            uint32_t cp;
            int n = ec_utf8_decode(text, len, i, &cp);
            if (n < 1) { free(out.text); return NULL; }
            char bytes[4];
            size_t count = 2;
            if (cp > 0xffff) {
                cp -= 0x10000u;
                uint32_t lead = 0xd800u + (cp >> 10);
                bytes[0] = (char)lead;
                bytes[1] = (char)(lead >> 8);
                cp = 0xdc00u + (cp & 0x3ffu);
                count = 4;
            }
            bytes[count - 2] = (char)cp;
            bytes[count - 1] = (char)(cp >> 8);
            if (!ec_tool_add(&out, bytes, count, EC_TOOL_OUTPUT_MAX)) { free(out.text); return NULL; }
            i += (size_t)n;
        }
    }
    if (!ec_tool_add(&out, "", 0, EC_TOOL_OUTPUT_MAX)) { free(out.text); return NULL; }
    *size = out.len;
    return out.text;
}

static char *ec_tool_convert(const char *text, size_t len, int encoding, bool decode, size_t *size) {
    if (!text) text = "";
    if (encoding == ET_UTF16) return ec_tool_utf16(text, len, decode, size);
    if (encoding == ET_ANSI) return ec_tool_host_ansi(text, len, decode, size);
    ec_tool_buffer b = { 0 };
    if (!ec_tool_add(&b, text, len, EC_TOOL_OUTPUT_MAX)) return NULL;
    *size = len;
    return b.text;
}

static bool ec_tool_full_path(const char *path) {
#ifdef _WIN32
    return (path[0] && path[1] == ':' && (path[2] == '\\' || path[2] == '/')) ||
           ((path[0] == '\\' || path[0] == '/') && (path[1] == '\\' || path[1] == '/'));
#else
    return path[0] == '/';
#endif
}

static const char *ec_tool_help_extension(int kind) {
    return kind == ET_HELP ? ".hlp" : ".chm";
}

/* Shell handlers take a native absolute path. On Windows accept drive-rooted
 * paths, excluding UNC, device paths and alternate data streams. */
static bool ec_tool_help_path(const ec_tool_entry *t) {
    const char *path = t->command;
    if (!ec_tool_full_path(path)) return false;
#ifdef _WIN32
    const char drive = path[0];
    if (!((drive >= 'A' && drive <= 'Z') || (drive >= 'a' && drive <= 'z')) ||
        path[1] != ':' || strchr(path + 2, ':')) return false;
#endif
    const char *ext = strrchr(ec_path_name(path), '.');
    if (!ext || strlen(ext) != 4) return false;
    const char *expected = ec_tool_help_extension(t->kind);
    for (int i = 1; i < 4; i++) if (tolower((unsigned char)ext[i]) != expected[i]) return false;
    return true;
}

static bool ec_tool_location(const ec_tool_entry *t, const char *text, ec_location *loc) {
    if (!t->pattern[0]) {
        if (ec_output_parse(text, loc)) return true;
        /* Perl reports e.g. "syntax error at script.pl line 15, near ...". */
        const char *at = strstr(text, " at ");
        const char *line = at ? strstr(at + 4, " line ") : NULL;
        if (!line || line == at + 4 || (size_t)(line - at - 4) >= sizeof loc->path) return false;
        const char *end = line + 6;
        while (*end >= '0' && *end <= '9') end++;
        size_t digits = (size_t)(end - line - 6);
        char number[24];
        if (!digits || digits >= sizeof number) return false;
        memcpy(number, line + 6, digits); number[digits] = 0;
        loc->line = ec_tool_number(number, INT_MAX);
        loc->column = 1;
        size_t n = (size_t)(line - at - 4);
        memcpy(loc->path, at + 4, n); loc->path[n] = 0;
        return loc->line > 0;
    }
    cui_regex_match match;
    if (cui_regex_search(t->pattern, 0, text, (int)strlen(text), 0, &match, NULL) <= 0) return false;
    const int tags[] = { t->path_tag, t->line_tag, t->col_tag };
    loc->column = 1;
    for (int i = 0; i < 3; i++) {
        if (!tags[i]) continue;
        if (tags[i] > match.groups) return false;
        int from = match.group_start[tags[i]], to = match.group_end[tags[i]];
        if (i == 2 && from < 0) continue;
        if (from < 0 || to <= from || (size_t)(to - from) >= sizeof loc->path) return false;
        size_t n = (size_t)(to - from);
        if (i == 0) { memcpy(loc->path, text + from, n); loc->path[n] = 0; }
        else {
            char number[24];
            if (n >= sizeof number) return false;
            memcpy(number, text + from, n); number[n] = 0;
            int value = ec_tool_number(number, INT_MAX);
            if (value < 1) return false;
            if (i == 1) loc->line = value;
            else loc->column = value;
        }
    }
    return true;
}

static bool ec_tool_append_rows(ec_output *out, const ec_tool_job *job, char *text, size_t len) {
    const ec_tool_entry *t = &job->entry;
    for (size_t i = 0; i < len;) {
        size_t start = i;
        while (i < len && text[i] != '\r' && text[i] != '\n') { if (!text[i]) text[i] = ' '; i++; }
        bool crlf = i + 1 < len && text[i] == '\r' && text[i + 1] == '\n';
        text[i] = 0;
        if (out->count >= EC_TOOL_ROWS_MAX || !ec_output_append(out, text + start)) return false;
        ec_output_row *row = &out->rows[out->count - 1];
        ec_location location;
        free(row->path);
        row->path = NULL;
        if (ec_tool_location(t, text + start, &location)) {
            row->path = ec_tool_full_path(location.path) ? ec_path_join("", location.path) : ec_path_join(job->cwd, location.path);
            if (!row->path) return false;
            row->line = location.line;
            row->column = location.column;
        }
        i += crlf ? 2u : 1u;
    }
    return true;
}

static void ec_tool_receive(void *user, const char *text, size_t bytes, bool diagnostic) {
    ec_tool_job *job = user;
    ec_tool_add(diagnostic ? &job->err : &job->out, text, bytes, EC_TOOL_OUTPUT_MAX);
}

static int ec_tool_doc_index(const ec_app *a, uint64_t serial) {
    for (int i = 0; i < a->count; i++) if (a->docs[i].serial == serial) return i;
    return -1;
}

static size_t ec_tool_rebase(size_t pos, size_t from, size_t to, size_t len) {
    if (pos <= from) return pos;
    if (pos < to) return from + len;
    return pos - (to - from) + len;
}

static bool ec_tool_filter_edit(ec_app *a, const ec_tool_job *job, const char *text, size_t len) {
    int i = ec_tool_doc_index(a, job->serial);
    if (i < 0) return false;
    ec_document *d = &a->docs[i];
    if (d->doc.edit_seq != job->edit_seq || d->doc.read_only) return false;
    size_t from = job->caret, to = job->caret;
    if (job->entry.filter == ET_REPLACE) { from = job->replace_start; to = job->replace_end; }
    if (from == to && !len) return true;
    if (from > d->doc.len || to > d->doc.len) return false;
    ec_sel selection = { d->view.anchor, d->view.caret };
    ec_doc_break_undo(&d->doc);
    if (!ec_doc_replace(&d->doc, from, to - from, text, len)) return false;
    ec_view_column_clear(&d->view);
    if (selection.anchor == job->anchor && selection.caret == job->caret)
        ec_view_select(&d->view, from + len, from + len);
    else ec_view_select(&d->view, ec_tool_rebase(selection.anchor, from, to, len),
                        ec_tool_rebase(selection.caret, from, to, len));
    return true;
}

static void ec_tool_finished(cui_ctx *ui, ec_app *a, ec_tool_job *job, unsigned long code) {
    ec_output *out = &a->output;
    const ec_tool_entry *entry = &job->entry;
    size_t size = 0, err_size = 0;
    char *text = ec_tool_convert(job->out.text, job->out.len, job->encoding, true, &size);
    char *stderr_text = job->err.len ? ec_tool_convert(job->err.text, job->err.len, job->encoding, true, &err_size) : NULL;
    bool limited = job->out.limited || job->err.limited;
    bool valid = text && !memchr(text, 0, size) && ec_utf8_valid(text, size);
    const char *note = job->stopped ? "Stopped" : limited ? "Output limit reached" : !valid ? "Output is not valid text in the selected encoding" : "";
    bool show = job->prerunning || entry->action == ET_CAPTURE || (entry->action == ET_FILTER && entry->filter == ET_OUTPUT) ||
                code || limited || !valid || job->stopped;
    if (!show && entry->action == ET_NEW_DOCUMENT) {
        if (!ec_app_open_text(a, NULL, text, size)) { note = "Could not open a new document"; show = true; }
        else a->docs[a->active].doc.modified = size != 0;
    } else if (!show && entry->action == ET_FILTER) {
        if (entry->filter == ET_COPY) cui_set_clipboard_text(ui, text);
        else if (!ec_tool_filter_edit(a, job, text, size)) { note = "Could not apply the filter to the original document"; show = true; }
    }
    if (show || job->err.len) {
        ec_output_clear(out);
        a->output_jump = -1;
        out->show = true;
        if (stderr_text && ec_utf8_valid(stderr_text, err_size) && !ec_tool_append_rows(out, job, stderr_text, err_size)) limited = true;
        if (show && text && ec_utf8_valid(text, size) && !ec_tool_append_rows(out, job, text, size)) limited = true;
        out->list.selected = out->count ? 0 : -1;
    }
    if (!*note && limited) note = "Output limit reached";
    char summary[192];
    snprintf(summary, sizeof summary, "%s%s | Exit code %lu%s%s", entry->label,
             job->prerunning ? " | Pre-run" : "", code, *note ? " | " : "", note);
    if (show || job->err.len || entry->pre_command[0])
        snprintf(out->summary, sizeof out->summary, "%s", summary);
    ec_app_statusf(a, "%s", summary);
    free(text); free(stderr_text);
}

void ec_user_tools_run(ec_app *a, int index) {
    ec_user_tools *u = &a->user_tools;
    if (index < 0 || index >= ec_user_tools_count(a)) { ec_app_statusf(a, "No User Tool in this slot."); return; }
    if (u->request >= 0) { ec_app_statusf(a, "A User Tool is waiting to start."); return; }
    u->request = index;
    u->request_group = ec_user_tools_active_group(a);
    u->request_serial = a->active >= 0 ? a->docs[a->active].serial : 0;
    u->prompt[0] = u->window_path[0] = 0;
    u->has_prompt = u->has_window = false;
    u->generation++;
}

static bool ec_tool_program(const char *command, char *error, size_t cap) {
    if (!ec_tool_full_path(command)) {
        snprintf(error, cap, "Command must be a full executable path.");
        return false;
    }
#ifdef _WIN32
    const char *name = ec_path_name(command);
    size_t n = strlen(name);
    if ((n >= 4 && (_stricmp(name + n - 4, ".cmd") == 0 || _stricmp(name + n - 4, ".bat") == 0)) ||
        _stricmp(name, "cmd.exe") == 0 || _stricmp(name, "cmd") == 0) {
        snprintf(error, cap, "Choose an executable that accepts arguments directly.");
        return false;
    }
#endif
    return true;
}

static ec_tool_process *ec_tool_spawn(const char *command, ec_tool_args *args, const char *cwd,
                                      ec_tool_mode mode, const char *input, size_t size, char *error, size_t cap) {
    args->items[0] = (char *)command;
    ec_tool_process *process = ec_tool_host_start((const char *const *)args->items, cwd, mode, input, size, error, cap);
    args->items[0] = NULL;
    return process;
}

static void ec_tool_progress(ec_app *a, const ec_tool_job *job) {
    bool visible = job->entry.pre_command[0] || job->entry.action == ET_CAPTURE ||
                   (job->entry.action == ET_FILTER && job->entry.filter == ET_OUTPUT);
    const char *phase = job->prerunning ? "Pre-run for" : "Running";
    if (visible) {
        ec_output_clear(&a->output);
        a->output_jump = -1;
        a->output.show = true;
        snprintf(a->output.summary, sizeof a->output.summary, "%s %s…", phase, job->entry.label);
    }
    ec_app_statusf(a, "%s %s…", phase, job->entry.label);
}

static bool ec_tool_launch_main(cui_ctx *ui, ec_app *a, ec_tool_job *job, char *error, size_t cap) {
    if (job->copy_text) cui_set_clipboard_text(ui, job->copy_text);
    job->process = ec_tool_spawn(job->entry.command, &job->args, job->cwd, job->mode,
                                 job->input, job->input_size, error, cap);
    ec_tool_free_args(&job->args);
    free(job->input); job->input = NULL;
    free(job->copy_text); job->copy_text = NULL;
    if (!job->process) return false;
    ec_tool_progress(a, job);
    return true;
}

static void ec_tool_launch_error(ec_app *a, const ec_tool_entry *entry, bool pre, const char *error) {
    char message[256];
    snprintf(message, sizeof message, "%s%s | %s", entry->label, pre ? " | Pre-run" : "",
             *error ? error : "Could not prepare the User Tool.");
    ec_app_statusf(a, "%s", message);
    if (entry->pre_command[0]) {
        ec_output_clear(&a->output);
        a->output_jump = -1;
        a->output.show = true;
        snprintf(a->output.summary, sizeof a->output.summary, "%s", message);
    }
}

static void ec_tool_open_help(ec_app *a, const ec_tool_entry *entry) {
    const char *ext = ec_tool_help_extension(entry->kind);
    const char *error = NULL;
    const char *path = entry->command;
    ec_host_stamp stamp;
#ifdef _WIN32
    char native[EC_PATH_MAX];
    size_t n = strlen(path);
    for (size_t i = 0; i <= n; i++) native[i] = path[i] == '/' ? '\\' : path[i];
    path = native;
#endif
    if (!ec_tool_help_path(entry)) error = "Expected a full local help file path.";
    else if (!ec_host_file_stamp(path, &stamp)) error = "The help file is missing or is not a regular file.";
    else if (!a->user_tools.open_help_file || !a->user_tools.open_help_file(path))
        error = "Could not open with the system default viewer.";
    if (error) ec_app_statusf(a, "%s | %s (%s)", entry->label, error, ext);
    else ec_app_statusf(a, "%s | Requested the system default viewer (%s).", entry->label, ext);
}

static bool ec_tool_start(cui_ctx *ui, ec_app *a, const ec_tool_entry *entry) {
    if (entry->kind != ET_PROGRAM) {
        ec_tool_open_help(a, entry);
        return false;
    }
    ec_user_tools *u = &a->user_tools;
    bool capture = entry->action == ET_CAPTURE || entry->action == ET_NEW_DOCUMENT || entry->action == ET_FILTER;
    bool has_pre = entry->pre_command[0] != 0;
    if ((capture || has_pre) && u->job) { ec_app_statusf(a, "Wait for the running User Tool or stop it first."); return false; }
    int index = ec_tool_doc_index(a, u->request_serial);
    ec_tool_context ctx = { .a = a, .doc = index >= 0 ? &a->docs[index] : NULL };
    ec_tool_args args = { .count = 1 }, pre = { .count = 1 };
    ec_tool_job *job = NULL;
    char *directory = NULL;
    char error[192] = "";
    bool awaiting = false, pre_error = false;
    if (u->request_serial && !ctx.doc) { snprintf(error, sizeof error, "The original document was closed."); goto done; }
    if (!ec_tool_program(entry->command, error, sizeof error)) goto done;
    if (has_pre && !ec_tool_program(entry->pre_command, error, sizeof error)) { pre_error = true; goto done; }
    ec_tool_context_path(&ctx);
    ctx.app_dir = ec_host_exe_dir();
    if (!ec_tool_expand_launch(&ctx, entry, &args, &pre, &directory, &pre_error, error, sizeof error)) goto done;
    if ((args.prompt || pre.prompt) && !u->has_prompt) {
        u->prompt_open = true;
        awaiting = true;
        goto done;
    }
    if ((args.window || pre.window) && !u->has_window) {
        u->window_index = a->active;
        u->window_open = true;
        awaiting = true;
        goto done;
    }
#ifndef _WIN32
    if (args.encoding == ET_ANSI || pre.encoding == ET_ANSI) {
        snprintf(error, sizeof error, "$(Ansi) uses the Windows system code page.");
        pre_error = pre.encoding == ET_ANSI;
        goto done;
    }
#endif
    if (entry->save != ET_SAVE_NONE) {
        for (int i = 0; i < a->count; i++) {
            if (entry->save == ET_SAVE_CURRENT && i != index) continue;
            if (a->docs[i].doc.modified && !ec_app_save(a, i)) goto cleanup;
        }
        if (ctx.doc && ctx.doc->doc.path && !ctx.file) {
            /* Save As supplied the file name for both stages' macros. */
            free(directory); directory = NULL;
            ec_tool_free_args(&args);
            ec_tool_free_args(&pre);
            ec_tool_context_path(&ctx);
            if (!ec_tool_expand_launch(&ctx, entry, &args, &pre, &directory, &pre_error, error, sizeof error)) goto done;
        }
    }
    job = calloc(1, sizeof *job);
    if (!job) goto done;
    job->entry = *entry;
    job->encoding = args.encoding;
    job->cwd = ec_host_full_path(directory && *directory ? directory : ".");
    if (!job->cwd) { snprintf(error, sizeof error, "Invalid Initial directory."); goto done; }
    job->mode = entry->action == ET_HIDDEN ? EC_TOOL_HIDDEN : capture ? EC_TOOL_CAPTURE : EC_TOOL_RUN;
    if (entry->action == ET_FILTER) {
        if (!ctx.doc) { snprintf(error, sizeof error, "A text filter requires an open document."); goto done; }
        if (!ec_tool_selection(&ctx)) goto done;
        if (entry->filter <= ET_INSERT && (ctx.doc->doc.read_only || ctx.column)) {
            snprintf(error, sizeof error, "Replace and Insert require an editable document and a regular selection or caret.");
            goto done;
        }
        size_t len = ctx.have_selection ? ctx.sel_len : ctx.doc->doc.len;
        if (len > EC_TOOL_OUTPUT_MAX) { snprintf(error, sizeof error, "Filter input exceeds 4 MiB."); goto done; }
        char *whole = ctx.have_selection ? NULL : ec_doc_slice(&ctx.doc->doc, 0, len);
        if (!ctx.have_selection && !whole) goto done;
        job->input = ec_tool_convert(ctx.have_selection ? ctx.selection : whole, len, args.encoding, false, &job->input_size);
        free(whole);
        if (!job->input || job->input_size > EC_TOOL_OUTPUT_MAX) { snprintf(error, sizeof error, "Could not encode filter input."); goto done; }
        job->serial = ctx.doc->serial;
        job->edit_seq = ctx.doc->doc.edit_seq;
        job->caret = ctx.doc->view.caret;
        job->anchor = ctx.doc->view.anchor;
        ec_view_sel(&ctx.doc->view, &job->replace_start, &job->replace_end);
        if (!ctx.have_selection) { job->replace_start = 0; job->replace_end = ctx.doc->doc.len; }
        job->mode = EC_TOOL_FILTER;
    }
    if (args.copy || pre.copy) {
        if (!ec_tool_selection(&ctx)) goto done;
        if (ctx.selection && memchr(ctx.selection, 0, ctx.sel_len)) {
            snprintf(error, sizeof error, "A selection containing NUL cannot be copied as text.");
            goto done;
        }
        if (pre.copy && ctx.selection) cui_set_clipboard_text(ui, ctx.selection);
        if (args.copy) { job->copy_text = ctx.selection; ctx.selection = NULL; }
    }
    /* Capture the main invocation once against the same document context as
     * the prerequisite. The child can finish after a tab switch or edit. */
    job->args = args;
    args = (ec_tool_args){ .count = 1 };
    if (has_pre) {
        job->process = ec_tool_spawn(entry->pre_command, &pre, job->cwd, EC_TOOL_CAPTURE, NULL, 0, error, sizeof error);
        if (!job->process) { pre_error = true; goto done; }
        job->prerunning = true;
        job->encoding = pre.encoding;
        ec_tool_progress(a, job);
    } else if (!ec_tool_launch_main(ui, a, job, error, sizeof error)) goto done;
    if (capture || has_pre) u->job = job;
    else {
        job->next = u->background;
        u->background = job;
    }
    job = NULL;
    goto cleanup;
done:
    if (!awaiting) ec_tool_launch_error(a, entry, pre_error, error);
cleanup:
    free(directory);
    ec_tool_free_args(&args);
    ec_tool_free_args(&pre);
    ec_tool_free_context(&ctx);
    ec_tool_free_job(job);
    return awaiting;
}

static bool ec_tool_continue(cui_ctx *ui, ec_app *a, ec_tool_job *job, unsigned long code) {
    if (!job->prerunning || code || job->stopped) {
        ec_tool_finished(ui, a, job, code);
        return false;
    }
    ec_tool_host_free(job->process);
    job->process = NULL;
    /* Successful prerequisite output is separate from the main tool's output. */
    free(job->out.text); job->out = (ec_tool_buffer){ 0 };
    free(job->err.text); job->err = (ec_tool_buffer){ 0 };
    job->prerunning = false;
    job->encoding = job->args.encoding;
    char error[192] = "";
    if (ec_tool_launch_main(ui, a, job, error, sizeof error)) return true;
    ec_tool_launch_error(a, &job->entry, false, error);
    return false;
}

void ec_user_tools_toggle_auto(ec_app *a) {
    ec_user_tools *u = &a->user_tools;
    if (!u->config) return;
    if (!u->auto_enabled && (a->record.playing || a->record.injecting)) {
        ec_app_statusf(a, "Playback cannot enable Auto Run Groups.");
        return;
    }
    u->auto_enabled = !u->auto_enabled;
    u->auto_serial = 0;
    ec_app_statusf(a, "%s", u->auto_enabled ? "Auto Run Groups enabled for this session." : "Auto Run Groups disabled.");
}

void ec_user_tools_event(cui_ctx *ui, ec_app *a, int index, bool saved) {
    ec_user_tools *u = &a->user_tools;
    int group = saved ? ET_SAVE_GROUP : ET_OPEN_GROUP;
    if (!u->auto_enabled || !u->config || !u->config->groups[group].count) return;
    if (index < 0 || index >= a->count || !a->docs[index].doc.path || a->docs[index].remote) return;
    /* A manual tool's Save Current/All runs while its request is still set.
     * Drop nested saves and overlapping events, never replay them later. */
    if (u->request >= 0 || u->job || u->background || u->auto_serial || u->open || u->commit ||
        a->record.playing || a->ask == EC_ASK_EXIT) {
        ec_app_statusf(a, "Auto Run skipped: conflicting operation or User Tool already active.");
        return;
    }
    u->auto_group = group;
    u->auto_serial = a->docs[index].serial;
    u->auto_next = 0;
    if (ui) cui_request_wakeup(ui, 0);
}

/* Only literal invocations from the in-memory user configuration. Never
 * inherit the workspace directory or expand project, document or input macros.
 * As with manual tools the user must trust the named program and its options. */
static const char *ec_tool_auto_unsupported(const ec_tool_entry *t) {
    if (t->kind != ET_PROGRAM || t->action != ET_CAPTURE) return "requires a Program with Capture output";
    if (t->save != ET_SAVE_NONE) return "Save must be None";
    if (t->pre_command[0] || t->pre_args[0]) return "Pre-run is not supported";
    if (t->cwd[0]) return "leave Initial directory empty";
    if (strstr(t->args, "$(") || strstr(t->command, "$(")) return "macros are not supported";
    if (!ec_tool_full_path(t->command)) return "requires a full executable path";
#ifdef _WIN32
    const char *ext = strrchr(ec_path_name(t->command), '.');
    if (!isalpha((unsigned char)t->command[0]) || t->command[1] != ':' || strchr(t->command + 2, ':') ||
        !ext || _stricmp(ext, ".exe") != 0) return "requires a drive-rooted .exe path";
#endif
    return NULL;
}

static void ec_tool_auto_pending(cui_ctx *ui, ec_app *a) {
    ec_user_tools *u = &a->user_tools;
    if (!u->auto_serial || u->job) return;
    int index = ec_tool_doc_index(a, u->auto_serial);
    if (!u->auto_enabled || u->request >= 0 || u->background || u->open || u->commit ||
        index < 0 || a->docs[index].remote || !a->docs[index].doc.path || a->ask == EC_ASK_EXIT || a->record.playing) {
        u->auto_serial = 0;
        ec_app_statusf(a, "Auto Run skipped: document closed or conflicting operation.");
        return;
    }
    const ec_tool_group *g = &u->config->groups[u->auto_group];
    while (u->auto_next < g->count) {
        const ec_tool_entry *t = &g->entries[u->auto_next++];
        const char *reason = ec_tool_auto_unsupported(t);
        char error[192] = "";
        if (!reason && !ec_tool_program(t->command, error, sizeof error)) reason = error;
        if (!reason && ec_host_filechange_same_path(t->command, a->docs[index].doc.path)) reason = "document is the executable";
        if (reason) {
            ec_app_statusf(a, "Auto Run skipped %s: %s.", t->label, reason);
            continue;
        }
        /* Use the normal capture process, Stop and output handling, without
         * entering the manual launcher's save, prompt or filter paths. */
        ec_tool_context ctx = { .a = a };
        ec_tool_job *job = calloc(1, sizeof *job);
        if (job) {
            job->entry = *t;
            job->mode = EC_TOOL_CAPTURE;
            job->cwd = ec_path_parent(t->command);
            job->args.count = 1;
            if (job->cwd && ec_tool_tokens(&ctx, &job->args, t->args, false, NULL, error, sizeof error) &&
                ec_tool_launch_main(ui, a, job, error, sizeof error)) {
                u->job = job;
                return;
            }
            ec_tool_free_job(job);
        }
        ec_tool_launch_error(a, t, false, error);
        break;
    }
    u->auto_serial = 0;
}

void ec_user_tools_stop(ec_app *a) {
    a->user_tools.auto_serial = 0;
    if (a->user_tools.job) a->user_tools.stop_pending = true;
}

void ec_user_tools_pending(cui_ctx *ui, ec_app *a) {
    ec_user_tools *u = &a->user_tools;
    unsigned long code;
    if (u->stop_pending) {
        u->stop_pending = false;
        if (u->job) {
            u->job->stopped = true;
            ec_tool_host_stop(u->job->process);
        }
    }
    if (u->job && ec_tool_host_poll(u->job->process, ec_tool_receive, u->job, &code) &&
        !ec_tool_continue(ui, a, u->job, code)) {
        if (code || u->job->stopped) u->auto_serial = 0;
        ec_tool_free_job(u->job);
        u->job = NULL;
    }
    ec_tool_job **link = &u->background;
    while (*link) {
        ec_tool_job *job = *link;
        if (ec_tool_host_poll(job->process, NULL, NULL, &code)) {
            ec_app_statusf(a, "%s | Exit code %lu", job->entry.label, code);
            *link = job->next;
            ec_tool_free_job(job);
        } else link = &job->next;
    }
    if (u->commit) {
        u->commit = false;
        if (ec_tool_save_config(a, u->draft)) {
            /* Keep the in-memory Help entries identical to their saved form. */
            for (int i = 0; i < ET_GROUP_COUNT; i++) {
                ec_tool_group *g = &u->draft->groups[i];
                for (int j = 0; j < g->count; j++)
                    if (g->entries[j].kind != ET_PROGRAM) ec_tool_program_defaults(&g->entries[j]);
            }
            ec_tool_config *old = u->config;
            u->config = u->draft;
            u->draft = old;
            /* Approval never carries over to a replacement configuration. */
            bool enabled = u->auto_enabled;
            u->auto_enabled = false;
            u->auto_serial = 0;
            ec_app_statusf(a, "%s", enabled ? "User Tools updated. Enable Auto Run Groups again to approve the changes." : "User Tools updated.");
        } else {
            snprintf(u->error, sizeof u->error, "Could not save the User Tools configuration.");
            u->open = true;
        }
    }
    if (u->browse) {
        u->browse = false;
        if (u->open && u->entry >= 0) {
            ec_tool_entry *t = &u->draft->groups[u->group].entries[u->entry];
            char path[EC_PATH_MAX] = "";
            bool picked;
            if (!u->pre_open && t->kind != ET_PROGRAM) {
                const char *title = t->kind == ET_HELP ? "Help file" : "HTML help";
                picked = cui_app_file_dialog(NULL, &(cui_file_dialog_opts){
                    .kind = CUI_FILE_OPEN, .title = title, .filter_name = title,
                    .filter = ec_tool_help_extension(t->kind) + 1,
                }, path, sizeof path);
            } else picked = a->pick_file && a->pick_file(a, false, path, sizeof path);
            if (picked && path[0]) {
                char *command = u->pre_open ? t->pre_command : t->command;
                snprintf(command, EC_PATH_MAX, "%s", path);
                u->generation++;
            }
        }
    }
    ec_tool_auto_pending(ui, a);
    if (u->request >= 0 && !u->prompt_open && !u->window_open) {
        const ec_tool_group *g = &u->config->groups[u->request_group];
        if (u->request >= g->count || !ec_tool_start(ui, a, &g->entries[u->request])) u->request = -1;
    }
    if (u->job) cui_request_wakeup(ui, 0.05f);
    else if (u->background) cui_request_wakeup(ui, 0.25f);
}

void ec_user_tools_open(ec_app *a) {
    ec_user_tools *u = &a->user_tools;
    if (!u->config || u->commit || u->prompt_open || u->window_open) return;
    if (!u->draft) u->draft = malloc(sizeof *u->draft);
    if (!u->draft) { ec_app_statusf(a, "Out of memory opening User Tools."); return; }
    *u->draft = *u->config;
    u->group = u->config->active;
    u->entry = u->draft->groups[u->group].count ? 0 : -1;
    u->open = true;
    u->pattern_open = u->pre_open = false;
    u->error[0] = 0;
    u->generation++;
}

bool ec_user_tools_dialog_open(const ec_app *a) {
    const ec_user_tools *u = &a->user_tools;
    return u->open || u->prompt_open || u->window_open;
}

static bool ec_tool_validate(ec_user_tools *u) {
    for (int i = 0; i < ET_GROUP_COUNT; i++) {
        ec_tool_group *g = &u->draft->groups[i];
        if (!g->name[0] || !ec_tool_field(g->name, sizeof g->name, g->name)) {
            u->group = i;
            u->entry = g->count ? 0 : -1;
            snprintf(u->error, sizeof u->error, "Enter a Group Name for group %d.", i + 1);
            return false;
        }
        for (int j = 0; j < g->count; j++) {
            ec_tool_entry *t = &g->entries[j];
            bool program = t->kind == ET_PROGRAM;
            if (!t->label[0] || !(program ? ec_tool_full_path(t->command) : ec_tool_help_path(t)) ||
                !ec_tool_field(t->label, sizeof t->label, t->label) ||
                !ec_tool_field(t->command, sizeof t->command, t->command)) {
                u->group = i;
                u->entry = j;
                if (program)
                    snprintf(u->error, sizeof u->error, "Tool %d needs Menu text and a full executable path. Use single-line fields.", j + 1);
                else
                    snprintf(u->error, sizeof u->error, "Tool %d needs Menu text and a full local %s file path.",
                             j + 1, ec_tool_help_extension(t->kind));
                return false;
            }
            if (i >= EC_TOOL_GROUPS) {
                const char *reason = ec_tool_auto_unsupported(t);
                if (reason || !ec_tool_program(t->command, u->error, sizeof u->error)) {
                    u->group = i;
                    u->entry = j;
                    if (reason) snprintf(u->error, sizeof u->error, "Auto Run tool %d: %s.", j + 1, reason);
                    return false;
                }
            }
            if (!program) continue;
            if (!ec_tool_field(t->args, sizeof t->args, t->args) || !ec_tool_field(t->cwd, sizeof t->cwd, t->cwd) ||
                !ec_tool_field(t->pattern, sizeof t->pattern, t->pattern)) {
                u->group = i;
                u->entry = j;
                snprintf(u->error, sizeof u->error, "Tool %d needs Menu text and a full executable path. Use single-line fields.", j + 1);
                return false;
            }
            if ((t->pre_command[0] && !ec_tool_full_path(t->pre_command)) ||
                !ec_tool_field(t->pre_command, sizeof t->pre_command, t->pre_command) ||
                !ec_tool_field(t->pre_args, sizeof t->pre_args, t->pre_args)) {
                u->group = i;
                u->entry = j;
                u->pre_open = true;
                snprintf(u->error, sizeof u->error, "Enter the full executable path for Pre-run. Use single-line fields.");
                return false;
            }
            if (t->pattern[0]) {
                const char *error = NULL;
                if (cui_regex_search(t->pattern, 0, "", 0, 0, NULL, &error) < 0) {
                    u->group = i;
                    u->entry = j;
                    u->pattern_open = true;
                    snprintf(u->error, sizeof u->error, "Output Pattern: %s", error ? error : "Invalid regular expression.");
                    return false;
                }
            }
        }
    }
    return true;
}

static void ec_tool_pattern_fields(cui_ctx *ui, ec_user_tools *u, ec_tool_entry *t) {
    static const char *const choices[] = { "Pattern templates", "Default", "GCC / Java", "GCC with column", "Microsoft with column", "Perl" };
    static const struct { const char *expression; int column; } patterns[] = {
        { "", 0 }, { "^([A-Za-z]:[^:]+|[^:]+):([0-9]+):", 0 }, { "^([A-Za-z]:[^:]+|[^:]+):([0-9]+):([0-9]+):", 3 },
        { "^(.+)\\(([0-9]+),[ ]*([0-9]+)\\)", 3 }, { " at (.+) line ([0-9]+)", 0 },
    };
    int choice = 0;
    if (cui_select(ui, "tool output preset", choices, (int)(sizeof choices / sizeof choices[0]), &choice,
                   .width = CUI_FILL) && choice > 0) {
        snprintf(t->pattern, sizeof t->pattern, "%s", patterns[choice - 1].expression);
        t->path_tag = 1;
        t->line_tag = 2;
        t->col_tag = patterns[choice - 1].column;
        u->error[0] = 0;
        u->generation++;
    }
    cui_input(ui, "tool output regex", t->pattern, sizeof t->pattern, .label = "Regular expression", .width = CUI_FILL,
              .placeholder = "Default output pattern");
    cui_text(ui, "Regular expression tags", .size = 13);
    cui_row(ui, .width = CUI_FILL, .gap = 6) {
        double path = t->path_tag, line = t->line_tag, col = t->col_tag;
        cui_number(ui, "tool file tag", &path, 1, EC_TOOL_PATTERN_GROUPS, .label = "File name", .step = 1, .width = CUI_FILL);
        cui_number(ui, "tool line tag", &line, 1, EC_TOOL_PATTERN_GROUPS, .label = "Line number", .step = 1, .width = CUI_FILL);
        cui_number(ui, "tool col tag", &col, 0, EC_TOOL_PATTERN_GROUPS, .label = "Column number", .step = 1, .width = CUI_FILL);
        t->path_tag = (int)path; t->line_tag = (int)line; t->col_tag = (int)col;
    }
    cui_text(ui, "Use 0 when the pattern has no column tag.", .size = 11, .color = CUI_COLOR_TEXT_MUTED);
}

static void ec_tool_config_dialog(cui_ctx *ui, ec_app *a) {
    ec_user_tools *u = &a->user_tools;
    static const char *kinds[] = { "Program", "Help file", "HTML help" };
    static const char *actions[] = { "Run", "Capture output", "Capture output (new document)",
                                      "Run as text filter", "Run Hidden", "Close window when exit" };
    static const char *filters[] = { "Replace", "Insert", "Output Window", "Copy Result" };
    static const char *saves[] = { "None", "Current file", "All files" };
    static const char *macros[] = { "Insert macro", "$(FilePath)", "$(FileDir)", "$(DirWin)", "$(FileName)",
        "$(FileNameNoExt)", "$(FileExt)", "$(FilePathNoDrv)", "$(FileDirNoDrv)", "$(AppDir)",
        "$(CurLine)", "$(CurCol)", "$(CurSel)", "$(CurWord)", "$(CurLineText)", "$(Copy)",
        "$(Prompt)", "$(WindowList)", "$(Unicode)", "$(UTF8)"
#ifdef _WIN32
        , "$(Ansi)"
#endif
    };
    if (!u->open) return;
    const char *names[EC_TOOL_GROUPS];
    for (int i = 0; i < EC_TOOL_GROUPS; i++) names[i] = u->draft->groups[i].name;
    cui_dialog(ui, "User Tools", &u->open, .width = 580) {
        cui_push_id_int(ui, (int)u->generation);
        ec_tool_group *g = &u->draft->groups[u->group];
        if (u->pre_open && u->entry >= 0) {
            ec_tool_entry *t = &g->entries[u->entry];
            cui_text(ui, "Pre-run", .size = 15);
            cui_text(ui, "Runs before the main command. Leave Command blank to disable.", .size = 11);
            cui_row(ui, .width = CUI_FILL, .gap = 4, .align = CUI_ALIGN_END) {
                cui_input(ui, "pre-run command", t->pre_command, sizeof t->pre_command, .label = "Command", .width = CUI_FILL);
                if (cui_button(ui, "Browse", .disabled = !a->pick_file)) {
                    u->browse = true;
                    cui_request_wakeup(ui, 0);
                }
            }
            cui_input(ui, "pre-run argument", t->pre_args, sizeof t->pre_args, .label = "Argument", .width = CUI_FILL,
                      .placeholder = "$(FilePath)");
            if (u->error[0]) cui_text(ui, u->error, .color = CUI_COLOR_DANGER);
            cui_dialog_footer(ui) {
                if (cui_button(ui, "Clear", .disabled = !t->pre_command[0] && !t->pre_args[0])) {
                    t->pre_command[0] = t->pre_args[0] = 0;
                    u->generation++;
                    u->error[0] = 0;
                }
                if (cui_button(ui, "Back", .variant = CUI_BUTTON_PRIMARY)) {
                    u->pre_open = false;
                    u->error[0] = 0;
                    u->generation++;
                }
            }
        } else if (u->pattern_open && u->entry >= 0) {
            ec_tool_entry *t = &g->entries[u->entry];
            cui_text(ui, "Output Pattern", .size = 15);
            ec_tool_pattern_fields(ui, u, t);
            if (u->error[0]) cui_text(ui, u->error, .color = CUI_COLOR_DANGER);
            cui_dialog_footer(ui) {
                if (cui_button(ui, "Back", .variant = CUI_BUTTON_PRIMARY)) {
                    u->pattern_open = false;
                    u->error[0] = 0;
                    u->generation++;
                }
            }
        } else {
            cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_START) {
                cui_column(ui, .width = CUI_PX(174), .gap = 4) {
                    static const char *const triggers[] = { "Manual", "Auto Run: Open", "Auto Run: Save" };
                    int group = u->group;
                    int trigger = group == ET_OPEN_GROUP ? 1 : group == ET_SAVE_GROUP ? 2 : 0;
                    if (cui_select(ui, "tool trigger", triggers, 3, &trigger, .label = "User Tool Groups", .width = CUI_FILL))
                        group = trigger == 1 ? ET_OPEN_GROUP : trigger == 2 ? ET_SAVE_GROUP : u->draft->active;
                    if (group < EC_TOOL_GROUPS)
                        cui_select(ui, "tool group", names, EC_TOOL_GROUPS, &group, .width = CUI_FILL);
                    if (group != u->group) {
                        u->group = group;
                        g = &u->draft->groups[group];
                        u->entry = g->count ? 0 : -1;
                        u->generation++;
                        u->error[0] = 0;
                    }
                    cui_push_id_int(ui, u->group);
                    cui_input(ui, "tool group name", g->name, sizeof g->name, .label = "Group Name", .width = CUI_FILL);
                    int first = 0, last = 0;
                    const float row_height = 38, height = cui_viewport_size(ui).y < 480 ? 90.0f : 160.0f;
                    cui_virtual_list_begin(ui, "user tools list", g->count, row_height, CUI_PX(height), &first, &last);
                    for (int i = first; i < last; i++) {
                        cui_push_id_int(ui, i);
                        if (cui_list_item(ui, g->entries[i].label[0] ? g->entries[i].label : "(Unnamed tool)", .selected = u->entry == i)) {
                            u->entry = i;
                            u->error[0] = 0;
                        }
                        cui_pop_id(ui);
                    }
                    cui_virtual_list_end(ui);
                    bool scroll = false;
                    cui_row(ui, .gap = 4) {
                        if (cui_button(ui, "Add", .disabled = g->count >= EC_TOOLS_PER_GROUP)) {
                            u->entry = g->count++;
                            g->entries[u->entry] = (ec_tool_entry){ .label = "New tool" };
                            ec_tool_program_defaults(&g->entries[u->entry]);
                            u->generation++;
                            scroll = true;
                        }
                        if (cui_button(ui, "Remove", .disabled = u->entry < 0) && u->entry >= 0) {
                            g->count--;
                            memmove(&g->entries[u->entry], &g->entries[u->entry + 1],
                                    (size_t)(g->count - u->entry) * sizeof g->entries[0]);
                            if (u->entry >= g->count) u->entry = g->count - 1;
                            u->generation++;
                        }
                    }
                    cui_row(ui, .gap = 4) {
                        bool up = cui_button(ui, "Up", .disabled = u->entry <= 0);
                        bool down = cui_button(ui, "Down", .disabled = u->entry < 0 || u->entry >= g->count - 1);
                        if ((up && u->entry > 0) || (down && u->entry >= 0 && u->entry < g->count - 1)) {
                            int target = u->entry + (up ? -1 : 1);
                            ec_tool_entry swap = g->entries[target];
                            g->entries[target] = g->entries[u->entry];
                            g->entries[u->entry] = swap;
                            u->entry = target;
                            u->generation++;
                            scroll = true;
                        }
                    }
                    if (scroll) cui_scroll_to(ui, "user tools list", (float)u->entry * row_height - height * 0.5f);
                    cui_pop_id(ui);
                }
                cui_column(ui, .width = CUI_FILL, .gap = 4) {
                    if (u->entry < 0) cui_text(ui, "Add a tool to this group.", .color = CUI_COLOR_TEXT_MUTED);
                    else {
                        ec_tool_entry *t = &g->entries[u->entry];
                        bool automatic = u->group >= EC_TOOL_GROUPS;
                        cui_push_id_int(ui, u->entry);
                        cui_row(ui, .width = CUI_FILL, .gap = 4) {
                            cui_input(ui, "tool menu text", t->label, sizeof t->label, .label = "Menu text", .width = CUI_FILL);
                            if (cui_select(ui, "tool type", kinds, (int)(sizeof kinds / sizeof kinds[0]), &t->kind,
                                           .disabled = automatic && t->kind == ET_PROGRAM,
                                           .label = "Type", .width = CUI_PX(122))) u->error[0] = 0;
                        }
                        bool program = t->kind == ET_PROGRAM;
                        cui_row(ui, .width = CUI_FILL, .gap = 4, .align = CUI_ALIGN_END) {
                            cui_input(ui, "tool command", t->command, sizeof t->command, .label = "Command", .width = CUI_FILL,
                                      .placeholder = program ? NULL : ec_tool_help_extension(t->kind));
                            if (cui_button(ui, "Browse", .disabled = program && !a->pick_file)) {
                                u->browse = true;
                                cui_request_wakeup(ui, 0);
                            }
                        }
                        if (program) {
                            cui_input(ui, "tool argument", t->args, sizeof t->args, .label = "Argument", .width = CUI_FILL,
                                      .placeholder = automatic ? "Literal arguments only" : "$(FilePath) $(CurLine)");
                            int insert = 0;
                            if (automatic) cui_text(ui, "Trusted programs only. Enable each session via Tools.", .size = 11);
                            else if (cui_select(ui, "tool macro", macros, (int)(sizeof macros / sizeof macros[0]), &insert,
                                           .width = CUI_PX(134)) && insert > 0) {
                                size_t len = strlen(t->args), extra = strlen(macros[insert]);
                                if (len + extra + 1 < sizeof t->args) {
                                    if (len && t->args[len - 1] != ' ') t->args[len++] = ' ';
                                    memcpy(t->args + len, macros[insert], extra + 1);
                                    u->generation++;
                                }
                            }
                            cui_input(ui, "tool initial directory", t->cwd, sizeof t->cwd, .label = "Initial directory", .width = CUI_FILL,
                                      .read_only = automatic && !t->cwd[0], .placeholder = automatic ? "Program folder (leave blank)" : "$(FileDir)");
                            cui_row(ui, .width = CUI_FILL, .gap = 4) {
                                cui_select(ui, "tool action", actions, (int)(sizeof actions / sizeof actions[0]), &t->action,
                                           .disabled = automatic && t->action == ET_CAPTURE, .label = "Action", .width = CUI_FILL);
                                cui_select(ui, "tool save", saves, (int)(sizeof saves / sizeof saves[0]), &t->save,
                                           .disabled = automatic && t->save == ET_SAVE_NONE, .label = "Save", .width = CUI_FILL);
                            }
                            if (t->action == ET_FILTER)
                                cui_select(ui, "tool filter output", filters, (int)(sizeof filters / sizeof filters[0]), &t->filter, .label = "Filter output", .width = CUI_FILL);
                        }
                        cui_row(ui, .width = CUI_FILL, .gap = 4, .align = CUI_ALIGN_END) {
                            if (program && cui_button(ui, "Pre-run", .disabled = automatic && !t->pre_command[0] && !t->pre_args[0])) {
                                u->pre_open = true;
                                u->error[0] = 0;
                                u->generation++;
                            }
                            if (program && cui_button(ui, "Output Pattern", .disabled = t->action != ET_CAPTURE &&
                                           t->action != ET_NEW_DOCUMENT && t->action != ET_FILTER && !t->pre_command[0])) {
                                u->pattern_open = true;
                                u->error[0] = 0;
                                u->generation++;
                            }
                            cui_select(ui, "tool icon", ec_tool_icon_names, EC_TOOL_ICONS, &t->icon, .label = "Icon",
                                       .icons = ec_tool_icons, .width = CUI_FILL);
                        }
                        cui_pop_id(ui);
                    }
                }
            }
            if (u->error[0]) cui_text(ui, u->error, .color = CUI_COLOR_DANGER);
            cui_dialog_footer(ui) {
                if (cui_button(ui, "Cancel")) u->open = false;
                if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) {
                    if (ec_tool_validate(u)) {
                        u->open = false;
                        u->commit = true;
                        cui_request_wakeup(ui, 0);
                    } else u->generation++;
                }
            }
        }
        cui_pop_id(ui);
    }
}

static void ec_tool_prompt_dialog(cui_ctx *ui, ec_app *a) {
    ec_user_tools *u = &a->user_tools;
    const ec_tool_entry *t = &u->config->groups[u->request_group].entries[u->request];
    cui_dialog(ui, "Argument", &u->prompt_open, .width = 460) {
        cui_push_id_int(ui, (int)u->generation);
        int input = cui_input(ui, "tool argument prompt", u->prompt, sizeof u->prompt, .label = t->label,
                              .width = CUI_FILL, .autofocus = true, .select_all = true);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) u->prompt_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY) || (input & CUI_SUBMITTED)) {
                u->has_prompt = true;
                u->prompt_open = false;
                cui_request_wakeup(ui, 0);
            }
        }
        cui_pop_id(ui);
    }
    if (!u->prompt_open && !u->has_prompt) u->request = -1;
}

static void ec_tool_window_dialog(cui_ctx *ui, ec_app *a) {
    ec_user_tools *u = &a->user_tools;
    cui_dialog(ui, "Window List", &u->window_open, .width = 460) {
        cui_push_id_int(ui, (int)u->generation);
        int first = 0, last = 0;
        cui_virtual_list_begin(ui, "tool window list", a->count, 38, CUI_PX(180), &first, &last);
        for (int i = first; i < last; i++) {
            ec_doc *d = &a->docs[i].doc;
            cui_push_id_int(ui, i);
            if (cui_list_item(ui, d->name ? d->name : "Untitled", .selected = u->window_index == i) && d->path)
                u->window_index = i;
            cui_pop_id(ui);
        }
        cui_virtual_list_end(ui);
        const char *path = u->window_index >= 0 && u->window_index < a->count ? a->docs[u->window_index].doc.path : NULL;
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) u->window_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY, .disabled = !path || strlen(path) >= sizeof u->window_path) && path) {
                snprintf(u->window_path, sizeof u->window_path, "%s", path);
                u->has_window = true;
                u->window_open = false;
                cui_request_wakeup(ui, 0);
            }
        }
        cui_pop_id(ui);
    }
    if (!u->window_open && !u->has_window) u->request = -1;
}

void ec_user_tools_dialogs(cui_ctx *ui, ec_app *a) {
    if (a->user_tools.prompt_open) ec_tool_prompt_dialog(ui, a);
    else if (a->user_tools.window_open) ec_tool_window_dialog(ui, a);
    else ec_tool_config_dialog(ui, a);
}
