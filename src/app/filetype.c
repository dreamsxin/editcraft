/* File type associations, persistent Settings & Syntax profiles, and STX/ACP resources. */
#include "app/filetype.h"
#include "app/acp.h"
#include "app/host.h"
#include "app/workspace.h"

#include <cui/cui.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The indexes are persisted. Append new built-ins without renumbering these. */
static const ec_file_type ec_builtin_types[EC_FILE_TYPE_BUILTIN_MAX] = {
    { "Text",         NULL,         NULL,   "txt;log;me;nfo", NULL, NULL },
    { "C/C++",        "cpp",        NULL,   "c;h;cpp;hpp;cc;cxx;hxx;hh;ino", "//", "cpp" },
    { "Java",         "java",       NULL,   "java", "//", "java" },
    { "JavaScript",   "javascript", NULL,   "js;mjs;cjs;jsx;ts;tsx;json", "//", NULL },
    { "Python",       "python",     NULL,   "py;pyw;pyi", "#", NULL },
    { "HTML",         "html",       NULL,   "html;htm;shtml;xhtml", NULL, NULL },
    { "XML",          "html",       NULL,   "xml;xsd;xsl;svg;vue;resx", NULL, NULL },
    { "CSS",          "css",        NULL,   "css;scss;less", NULL, NULL },
    { "PHP",          "php",        "html", "php;phtml", "//", NULL },
    { "SQL",          "sql",        NULL,   "sql", "--", NULL },
    { "Shell Script", "shell",      NULL,   "sh;bash;zsh;mk", "#", NULL },
    { "MS-DOS Batch", "batch",      NULL,   "bat;cmd", "REM ", NULL },
    { "INI",          "ini",        NULL,   "ini;cfg;inf;reg;properties", ";", NULL },
    { "Go",           "go",         NULL,   "go", "//", NULL },
    { "Rust",         "rust",       NULL,   "rs", "//", NULL },
};

enum { EC_FIRST_FALLBACK = 13, EC_RESOURCE_CACHE_MAX = 3 * EC_FILE_TYPE_MAX };
#define EC_TYPE_TSV_HEADER_V2 "# EditCraft file types, version 2"
#define EC_TYPE_TSV_HEADER "# EditCraft file types, version 3"
/* Keep v3 rows readable by older builds. This optional comment applies to the preceding row. */
#define EC_TYPE_TSV_EXPLORER "# Associate in Explorer"
#define EC_TYPE_TSV_LINE_MAX (3 * EC_FILE_TYPE_PATH_MAX + 1024 + EC_FILE_TYPE_GLOB_MAX + EC_FILE_TYPE_FIRST_LINE_REGEX_MAX)

/* Document > Tab/Indent is a runtime override. The Preferences draft displays
 * saved defaults, so saving unrelated preferences cannot make it permanent. */
typedef struct ec_type_indent {
    char name[EC_FILE_TYPE_NAME_MAX];
    ec_tab_indent settings;
    int builtin;
} ec_type_indent;

static ec_type_profiles ec_profiles;
static ec_file_type ec_types[EC_FILE_TYPE_MAX];
static size_t ec_profile_index[EC_FILE_TYPE_MAX], ec_ntypes;
static ec_type_indent ec_indent[EC_FILE_TYPE_MAX];
static size_t ec_nindent;

/* Document > Column Marker is a runtime override too, for the same reason. */
typedef struct ec_type_markers {
    char name[EC_FILE_TYPE_NAME_MAX];
    int columns[EC_TYPE_MARKER_MAX];
    bool show;
    int builtin;
} ec_type_markers;

static ec_type_markers ec_markers[EC_FILE_TYPE_MAX];
static size_t ec_nmarkers;
static char *ec_config_dir, *ec_syntax_dir, *ec_exe_dir;

typedef enum ec_resource_kind { EC_RESOURCE_STX, EC_RESOURCE_ACP } ec_resource_kind;
typedef struct ec_resource {
    char *name;
    ec_resource_kind kind;
    bool ok;
    ec_syntax syntax;
    char *text;
    size_t length;
} ec_resource;
static ec_resource ec_resources[EC_RESOURCE_CACHE_MAX];
static size_t ec_nresources;

static bool ec_ieq_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + ('a' - 'A'));
        if (y >= 'A' && y <= 'Z') y = (unsigned char)(y + ('a' - 'A'));
        if (x != y) return false;
    }
    return true;
}

static bool ec_ieq(const char *a, const char *b) {
    size_t n = strlen(a);
    return strlen(b) == n && ec_ieq_n(a, b, n);
}

static void ec_error(char *err, size_t cap, const char *message) {
    if (err && cap) snprintf(err, cap, "%s", message);
}

void ec_type_profile_init(ec_type_profile *profile) {
    memset(profile, 0, sizeof *profile);
    profile->builtin = -1;
    profile->options.indent = (ec_tab_indent){ 4, true, true, '{', '}', ';' };
    profile->options.wrap_method = EC_WRAP_WINDOW;
    profile->options.wrap_col = 80;
    profile->options.default_encoding = EC_TYPE_ENCODING_INHERIT;
}

static void ec_profiles_defaults(ec_type_profiles *profiles) {
    memset(profiles, 0, sizeof *profiles);
    profiles->count = EC_FILE_TYPE_BUILTIN_MAX;
    for (int i = 0; i < EC_FILE_TYPE_BUILTIN_MAX; i++) {
        const ec_file_type *type = &ec_builtin_types[i];
        ec_type_profile *profile = &profiles->types[i];
        ec_custom_file_type *fields = &profile->fields;
        ec_type_profile_init(profile);
        profile->builtin = i;
        profile->options.common_files = true;
        snprintf(fields->name, sizeof fields->name, "%s", type->name);
        snprintf(fields->exts, sizeof fields->exts, "%s", type->exts);
        if (type->stx) snprintf(fields->stx, sizeof fields->stx, "%s", type->stx);
        if (type->host) snprintf(fields->host, sizeof fields->host, "%s", type->host);
        if (type->comment) snprintf(fields->comment, sizeof fields->comment, "%s", type->comment);
        if (type->acp) snprintf(fields->acp, sizeof fields->acp, "%s", type->acp);
    }
}

static bool ec_type_shadowed(const ec_type_profiles *profiles, const ec_type_profile *profile) {
    if (profile->builtin < EC_FIRST_FALLBACK) return false;
    for (size_t i = 0; i < profiles->count; i++) {
        const ec_type_profile *other = &profiles->types[i];
        if (other->builtin < 0 && ec_ieq(other->fields.name, profile->fields.name)) return true;
    }
    return false;
}

static void ec_append_type(size_t i) {
    const ec_custom_file_type *t = &ec_profiles.types[i].fields;
    ec_profile_index[ec_ntypes] = i;
    ec_types[ec_ntypes++] = (ec_file_type){
        t->name, t->stx[0] ? t->stx : NULL, t->host[0] ? t->host : NULL,
        t->exts, t->comment[0] ? t->comment : NULL, t->acp[0] ? t->acp : NULL
    };
}

static void ec_rebuild_types(void) {
    ec_ntypes = 0;
    /* Untyped documents are shown as Text by callers that use index zero. */
    for (size_t i = 0; i < ec_profiles.count; i++)
        if (ec_profiles.types[i].builtin == EC_FILE_TYPE_TEXT) ec_append_type(i);
    for (size_t i = 0; i < ec_profiles.count; i++) {
        const ec_type_profile *profile = &ec_profiles.types[i];
        if (profile->builtin != EC_FILE_TYPE_TEXT && !ec_type_shadowed(&ec_profiles, profile)) ec_append_type(i);
    }
}

const ec_file_type *ec_file_types(size_t *count) {
    if (!ec_ntypes) {
        ec_profiles_defaults(&ec_profiles);
        ec_rebuild_types();
    }
    if (count) *count = ec_ntypes;
    return ec_types;
}

void ec_file_types_profiles_copy(ec_type_profiles *out) {
    ec_file_types(NULL);
    *out = ec_profiles;
}

static const ec_type_profile *ec_profile_at(int type) {
    ec_file_types(NULL);
    if (type < 0 || (size_t)type >= ec_ntypes) type = 0;
    return &ec_profiles.types[ec_profile_index[type]];
}

int ec_file_type_builtin_id(int type) {
    ec_file_types(NULL);
    return type >= 0 && (size_t)type < ec_ntypes ? ec_profile_at(type)->builtin : -1;
}

int ec_file_type_builtin_index(int builtin) {
    ec_file_types(NULL);
    if (builtin < 0) return -1;
    for (size_t i = 0; i < ec_ntypes; i++)
        if (ec_profiles.types[ec_profile_index[i]].builtin == builtin) return (int)i;
    return -1;
}

const ec_type_options *ec_file_type_options(int type) {
    return &ec_profile_at(type)->options;
}

ec_enc ec_file_type_default_encoding(int type, ec_enc fallback) {
    int encoding = ec_file_type_options(type)->default_encoding;
    if (encoding == EC_TYPE_ENCODING_INHERIT || (encoding == EC_ENC_SYSTEM && !ec_io_has_system_codec())) return fallback;
    return (ec_enc)encoding;
}

bool ec_file_type_trim_on_save(int type) {
    return ec_file_type_options(type)->trim_trailing_spaces;
}

static ec_type_indent *ec_find_indent(const ec_type_profile *profile) {
    for (size_t i = 0; i < ec_nindent; i++) {
        ec_type_indent *entry = &ec_indent[i];
        if (entry->builtin == profile->builtin && (entry->builtin >= 0 || ec_ieq(entry->name, profile->fields.name)))
            return entry;
    }
    return NULL;
}

const ec_tab_indent *ec_file_type_tab_indent(int type) {
    const ec_type_profile *profile = ec_profile_at(type);
    const ec_type_indent *entry = ec_find_indent(profile);
    return entry ? &entry->settings : &profile->options.indent;
}

static bool ec_indent_char(char ch) {
    return !ch || ((unsigned char)ch >= 32 && (unsigned char)ch < 127);
}

static bool ec_indent_valid(const ec_tab_indent *settings) {
    return settings->tab_size >= 1 && settings->tab_size <= 64 &&
           ec_indent_char(settings->indent_open) && ec_indent_char(settings->indent_close) &&
           ec_indent_char(settings->end_statement);
}

bool ec_file_type_set_tab_indent(int type, const ec_tab_indent *settings) {
    const ec_type_profile *profile = ec_profile_at(type);
    ec_type_indent *entry = ec_find_indent(profile);
    if (!settings || !ec_indent_valid(settings)) return false;
    if (!entry) {
        if (ec_nindent == EC_FILE_TYPE_MAX) return false;
        entry = &ec_indent[ec_nindent++];
        entry->builtin = profile->builtin;
        snprintf(entry->name, sizeof entry->name, "%s", profile->fields.name);
    }
    entry->settings = *settings;
    return true;
}

static ec_type_markers *ec_find_markers(const ec_type_profile *profile) {
    for (size_t i = 0; i < ec_nmarkers; i++) {
        ec_type_markers *entry = &ec_markers[i];
        if (entry->builtin == profile->builtin && (entry->builtin >= 0 || ec_ieq(entry->name, profile->fields.name)))
            return entry;
    }
    return NULL;
}

const int *ec_file_type_column_markers(int type, bool *show) {
    const ec_type_profile *profile = ec_profile_at(type);
    const ec_type_markers *entry = ec_find_markers(profile);
    if (show) *show = entry ? entry->show : profile->options.show_markers;
    return entry ? entry->columns : profile->options.markers;
}

bool ec_file_type_set_column_markers(int type, const int *columns, bool show) {
    const ec_type_profile *profile = ec_profile_at(type);
    ec_type_markers *entry = ec_find_markers(profile);
    if (!columns) return false;
    for (int i = 0; i < EC_TYPE_MARKER_MAX; i++)
        if (columns[i] < 0 || columns[i] > EC_TYPE_COLUMN_MAX) return false;
    if (!entry) {
        if (ec_nmarkers == EC_FILE_TYPE_MAX) return false;
        entry = &ec_markers[ec_nmarkers++];
        entry->builtin = profile->builtin;
        snprintf(entry->name, sizeof entry->name, "%s", profile->fields.name);
    }
    memcpy(entry->columns, columns, sizeof entry->columns);
    entry->show = show;
    return true;
}

/* The extension after the final dot, regardless of directory separator/case. */
static const char *ec_extension(const char *name) {
    const char *base = name, *dot = NULL;
    for (const char *p = name; *p; p++) {
        if (*p == '/' || *p == '\\') { base = p + 1; dot = NULL; }
        else if (*p == '.') dot = p + 1;
    }
    return dot && dot > base && *dot ? dot : NULL;
}

static bool ec_ext_has(const char *exts, const char *ext, size_t n) {
    const char *p = exts;
    while (*p) {
        const char *start = p;
        while (*p && *p != ';') p++;
        if ((size_t)(p - start) == n && ec_ieq_n(start, ext, n)) return true;
        if (*p) p++;
    }
    return false;
}

static int ec_type_for_extension(const ec_file_type *types, size_t count, const char *ext, size_t length) {
    int fallback = -1;
    for (size_t i = 0; i < count; i++) {
        if (!ec_ext_has(types[i].exts, ext, length)) continue;
        if (ec_profile_at((int)i)->builtin < EC_FIRST_FALLBACK) return (int)i;
        if (fallback < 0) fallback = (int)i;
    }
    return fallback;
}

int ec_file_type_of_name(const char *name) {
    if (!name || !*name) return -1;
    const char *ext = ec_extension(name);
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (ext) {
        int type = ec_type_for_extension(types, count, ext, strlen(ext));
        if (type >= 0) return type;
    }
    const char *base = ec_path_name(name);
    if (*base) {
        for (size_t i = 0; i < count; i++) {
            const char *glob = ec_profile_at((int)i)->fields.filename_glob;
            if (*glob && ec_name_matches(base, glob)) return (int)i;
        }
    }
    return -1;
}

enum { EC_TYPE_FIRST_LINE_MAX = 4096 };

int ec_file_type_detect(const char *name, const ec_doc *doc) {
    int type = ec_file_type_of_name(name);
    if (type >= 0 || !doc || !doc->len) return type;
    size_t length = ec_doc_line_end(doc, 0) - (size_t)ec_doc_line_term(doc, 0);
    /* Skip overlong lines so '$' never matches a truncated prefix. */
    if (length > EC_TYPE_FIRST_LINE_MAX) return -1;
    size_t count;
    ec_file_types(&count);
    char *line = NULL;
    for (size_t i = 0; i < count; i++) {
        const char *regex = ec_profile_at((int)i)->fields.first_line_regex;
        if (!*regex) continue;
        if (!line) line = ec_doc_slice(doc, 0, length);
        if (!line) break;
        if (cui_regex_search(regex, 0, line, (int)length, 0, NULL, NULL) > 0) {
            type = (int)i;
            break;
        }
    }
    free(line);
    return type;
}

static size_t ec_file_types_extension_filter(char *out, size_t cap, bool explorer) {
    char filter[EC_FILE_TYPE_EXT_LIST_CAP] = "";
    size_t count, used = 0;
    const ec_file_type *types = ec_file_types(&count);
    for (size_t i = 0; i < count; i++) {
        const ec_type_options *options = ec_file_type_options((int)i);
        if (!(explorer ? options->associate_in_explorer : options->common_files)) continue;
        for (const char *p = types[i].exts; *p;) {
            const char *start = p;
            while (*p && *p != ';') p++;
            size_t length = (size_t)(p - start);
            if ((!explorer || ec_type_for_extension(types, count, start, length) == (int)i) &&
                !ec_ext_has(filter, start, length)) {
                if (used) filter[used++] = ';';
                memcpy(filter + used, start, length);
                used += length;
                filter[used] = 0;
            }
            if (*p) p++;
        }
    }
    if (out && cap) {
        if (used < cap) memcpy(out, filter, used + 1);
        else *out = 0;
    }
    return used;
}

size_t ec_file_types_common_filter(char *out, size_t cap) {
    return ec_file_types_extension_filter(out, cap, false);
}

size_t ec_file_types_explorer_extensions(char *out, size_t cap) {
    return ec_file_types_extension_filter(out, cap, true);
}

static bool ec_has_suffix(const char *name, const char *suffix) {
    size_t n = strlen(name), s = strlen(suffix);
    return n >= s && ec_ieq_n(name + n - s, suffix, s);
}

static bool ec_resource_explicit(const char *name) {
    return strchr(name, '/') || strchr(name, '\\') || (name[0] && name[1] == ':');
}

static bool ec_resource_absolute(const char *name) {
    if (name[0] == '/') return true;
#ifdef _WIN32
    return name[0] == '\\' || (name[0] && name[1] == ':' && (name[2] == '\\' || name[2] == '/'));
#else
    return false;
#endif
}

static bool ec_resource_eq(const char *a, const char *b) {
#ifdef _WIN32
    return ec_ieq(a, b);
#else
    return ec_resource_explicit(a) || ec_resource_explicit(b) ? strcmp(a, b) == 0 : ec_ieq(a, b);
#endif
}

static bool ec_stx_alias(const char *a, const char *b) {
    size_t an = strlen(a), bn = strlen(b);
    if (ec_resource_explicit(a) || ec_resource_explicit(b)) return ec_resource_eq(a, b);
    if (ec_has_suffix(a, ".stx")) an -= sizeof ".stx" - 1;
    if (ec_has_suffix(b, ".stx")) bn -= sizeof ".stx" - 1;
    return an == bn && ec_ieq_n(a, b, an);
}

int ec_file_type_of_stx(const char *stx) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (!stx) return -1;
    for (size_t i = 0; i < count; i++) if (types[i].stx && ec_stx_alias(types[i].stx, stx)) return (int)i;
    return -1;
}

int ec_file_type_of_name_exact(const char *name) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (!name) return -1;
    for (size_t i = 0; i < count; i++) if (ec_ieq(types[i].name, name)) return (int)i;
    return -1;
}

size_t ec_file_types_custom_copy(ec_custom_file_type *out, size_t capacity) {
    size_t count = 0;
    ec_file_types(NULL);
    for (size_t i = 0; i < ec_profiles.count; i++) {
        if (ec_profiles.types[i].builtin >= 0) continue;
        if (out && count < capacity) out[count] = ec_profiles.types[i].fields;
        count++;
    }
    return count;
}

static bool ec_plain_field(const char *text, size_t cap, bool allow_empty) {
    const char *end = memchr(text, 0, cap);
    if (!end || (!allow_empty && end == text)) return false;
    for (const char *p = text; p < end; p++) if ((unsigned char)*p < 0x20 || *p == 0x7f) return false;
    return ec_utf8_valid(text, (size_t)(end - text));
}

static bool ec_resource_field(const char *name, size_t cap) {
    if (!ec_plain_field(name, cap, true)) return false;
    if (!*name) return true;
    size_t len = strlen(name);
    if (name[len - 1] == '/' || name[len - 1] == '\\') return false;
#ifdef _WIN32
    const char *p = strncmp(name, "\\\\?\\", 4) == 0 ? name + 4 : name;
    if (*p && p[1] == ':') {
        char drive = *p;
        if (!((drive >= 'a' && drive <= 'z') || (drive >= 'A' && drive <= 'Z')) ||
            (p[2] != '/' && p[2] != '\\')) return false;
        p += 2;
    }
    if (strpbrk(p, "<>:\"|?*")) return false;
#endif
    const char *base = name;
    for (const char *segment = name; *segment; segment++) if (*segment == '/' || *segment == '\\') base = segment + 1;
    return strcmp(base, ".") != 0 && strcmp(base, "..") != 0;
}

static bool ec_extension_field(const char *exts) {
    const char *p = exts;
    while (*p) {
        const char *start = p;
        while (*p && *p != ';') {
            char c = *p++;
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '+' || c == '#')) return false;
        }
        if (start == p) return false;
        for (const char *q = exts; q < start;) {
            const char *end = strchr(q, ';');
            size_t length = (size_t)(p - start);
            if ((size_t)(end - q) == length && ec_ieq_n(q, start, length)) return false;
            q = end + 1;
        }
        if (*p) p++;
    }
    return true;
}

static bool ec_type_options_valid(const ec_type_options *o) {
    if (!ec_indent_valid(&o->indent) || (o->wrap_method != EC_WRAP_WINDOW && o->wrap_method != EC_WRAP_COLUMN) ||
        o->wrap_col < 1 || o->wrap_col > EC_TYPE_COLUMN_MAX) return false;
    for (size_t i = 0; i < EC_TYPE_MARKER_MAX; i++)
        if (o->markers[i] < 0 || o->markers[i] > EC_TYPE_COLUMN_MAX) return false;
    for (size_t i = 0; i < EC_TYPE_SYNTAX_COLOR_COUNT; i++)
        if (o->colors[i].rgb > 0xffffff) return false;
    return true;
}

static bool ec_extensions_overlap(const char *a, const char *b) {
    while (*a) {
        const char *start = a;
        while (*a && *a != ';') a++;
        if (ec_ext_has(b, start, (size_t)(a - start))) return true;
        if (*a) a++;
    }
    return false;
}

bool ec_file_types_validate_profiles(const ec_type_profiles *profiles, char *err, size_t err_cap) {
    bool builtin_seen[EC_FILE_TYPE_BUILTIN_MAX] = { false };
    if (!profiles || profiles->count < EC_FILE_TYPE_BUILTIN_MAX || profiles->count > EC_FILE_TYPE_MAX) {
        ec_error(err, err_cap, "Keep the built-in file types and add up to 17 custom file types.");
        return false;
    }
    for (size_t i = 0; i < profiles->count; i++) {
        const ec_type_profile *p = &profiles->types[i];
        const ec_custom_file_type *t = &p->fields;
        if (p->builtin < -1 || p->builtin >= EC_FILE_TYPE_BUILTIN_MAX || (p->builtin >= 0 && builtin_seen[p->builtin])) {
            ec_error(err, err_cap, "Each built-in file type must appear once.");
            return false;
        }
        if (p->builtin >= 0) builtin_seen[p->builtin] = true;
        if (!ec_plain_field(t->name, sizeof t->name, false) || t->name[0] == '#' ||
            !ec_plain_field(t->exts, sizeof t->exts, true) || !ec_extension_field(t->exts) ||
            !ec_plain_field(t->comment, sizeof t->comment, true)) {
            ec_error(err, err_cap, "Enter a name and use unique, semicolon-separated extensions if needed.");
            return false;
        }
        if (!ec_plain_field(t->filename_glob, sizeof t->filename_glob, true) ||
            (*t->filename_glob && (strpbrk(t->filename_glob, "/\\;") ||
                                   !t->filename_glob[strspn(t->filename_glob, " ")]))) {
            ec_error(err, err_cap, "Enter a single additional file name or wildcard, without a directory.");
            return false;
        }
        if (!ec_plain_field(t->first_line_regex, sizeof t->first_line_regex, true) ||
            (*t->first_line_regex && cui_regex_search(t->first_line_regex, 0, "", 0, 0, NULL, NULL) < 0)) {
            ec_error(err, err_cap, "Enter a valid regular expression for First line of file.");
            return false;
        }
        if (p->options.default_encoding < EC_TYPE_ENCODING_INHERIT || p->options.default_encoding > EC_ENC_SYSTEM) {
            ec_error(err, err_cap, "Select a supported default encoding.");
            return false;
        }
        if (!ec_resource_field(t->stx, sizeof t->stx) || !ec_resource_field(t->host, sizeof t->host) ||
            !ec_resource_field(t->acp, sizeof t->acp)) {
            ec_error(err, err_cap, "Enter a file name or a valid path for the STX or ACP resource.");
            return false;
        }
        if (!ec_type_options_valid(&p->options)) {
            ec_error(err, err_cap, "Check the word wrap, indentation, column marker, or syntax color settings.");
            return false;
        }
        for (size_t j = 0; j < i; j++) {
            const ec_type_profile *other = &profiles->types[j];
            /* Legacy Go/Rust custom associations can shadow the later built-ins. */
            if ((p->builtin >= EC_FIRST_FALLBACK && other->builtin < 0) ||
                (other->builtin >= EC_FIRST_FALLBACK && p->builtin < 0)) continue;
            if (ec_ieq(t->name, other->fields.name)) {
                ec_error(err, err_cap, "That file type name is already in use.");
                return false;
            }
            if (ec_extensions_overlap(t->exts, other->fields.exts)) {
                ec_error(err, err_cap, "An extension is assigned to another file type.");
                return false;
            }
        }
    }
    for (size_t i = 0; i < EC_FILE_TYPE_BUILTIN_MAX; i++) {
        if (!builtin_seen[i]) {
            ec_error(err, err_cap, "Each built-in file type must appear once.");
            return false;
        }
    }
    ec_error(err, err_cap, "");
    return true;
}

static bool ec_number(const char **p, long low, long high, long *value) {
    char *end;
    errno = 0;
    long n = strtol(*p, &end, 10);
    if (end == *p || errno == ERANGE || n < low || n > high || (*end && *end != ' ')) return false;
    *p = end;
    *value = n;
    return true;
}

static bool ec_options_decode(ec_type_options *o, const char *p, int version) {
    long v[11], n;
    for (size_t i = 0; i < sizeof v / sizeof *v; i++)
        if (!ec_number(&p, 0, EC_TYPE_COLUMN_MAX, &v[i])) return false;
    if (v[1] > 1 || v[2] > 1 || v[3] > 127 || v[4] > 127 || v[5] > 127 ||
        v[7] > 1 || v[8] > 1 || v[10] > 1) return false;
    o->indent = (ec_tab_indent){ (int)v[0], v[1] != 0, v[2] != 0, (char)v[3], (char)v[4], (char)v[5] };
    o->wrap_method = (ec_wrap)v[6];
    o->wrap_on = v[7] != 0;
    o->wrap_save = v[8] != 0;
    o->wrap_col = (int)v[9];
    o->show_markers = v[10] != 0;
    for (size_t i = 0; i < EC_TYPE_MARKER_MAX; i++) {
        if (!ec_number(&p, 0, EC_TYPE_COLUMN_MAX, &n)) return false;
        o->markers[i] = (int)n;
    }
    for (size_t i = 0; i < EC_TYPE_SYNTAX_COLOR_COUNT; i++) {
        if (!ec_number(&p, 0, 0x1ffffff, &n)) return false;
        o->colors[i].enabled = n >= 0x1000000;
        o->colors[i].rgb = (uint32_t)n & 0xffffffu;
    }
    if (version >= 3) {
        if (!ec_number(&p, EC_TYPE_ENCODING_INHERIT, EC_ENC_SYSTEM, &n)) return false;
        o->default_encoding = (int)n;
        if (!ec_number(&p, 0, 1, &n)) return false;
        o->trim_trailing_spaces = n != 0;
        if (!ec_number(&p, 0, 1, &n)) return false;
        o->common_files = n != 0;
    }
    return !*p;
}

static bool ec_fields_read(ec_custom_file_type *t, char **f, bool has_acp) {
    return snprintf(t->name, sizeof t->name, "%s", f[0]) < (int)sizeof t->name &&
           snprintf(t->exts, sizeof t->exts, "%s", f[1]) < (int)sizeof t->exts &&
           snprintf(t->stx, sizeof t->stx, "%s", f[2]) < (int)sizeof t->stx &&
           snprintf(t->host, sizeof t->host, "%s", f[3]) < (int)sizeof t->host &&
           snprintf(t->comment, sizeof t->comment, "%s", f[4]) < (int)sizeof t->comment &&
           (!has_acp || snprintf(t->acp, sizeof t->acp, "%s", f[5]) < (int)sizeof t->acp);
}

static ec_type_profile *ec_insert_custom(ec_type_profiles *profiles, size_t at) {
    ec_type_profile *p = &profiles->types[at];
    memmove(p + 1, p, (profiles->count - at) * sizeof *p);
    profiles->count++;
    ec_type_profile_init(p);
    return p;
}

static bool ec_profiles_read(FILE *file, ec_type_profiles *profiles) {
    char line[EC_TYPE_TSV_LINE_MAX];
    int version = 1;
    bool have_rows = false, first = true;
    ec_profiles_defaults(profiles);
    while (fgets(line, sizeof line, file)) {
        char *fields[10], *p = line;
        size_t length = strlen(line), fields_count;
        if (length == sizeof line - 1 && line[length - 1] != '\n') return false;
        if (first && length >= 3 && memcmp(line, "\xef\xbb\xbf", 3) == 0) {
            memmove(line, line + 3, length - 2);     /* including NUL */
            length -= 3;
        }
        first = false;
        while (length && (line[length - 1] == '\n' || line[length - 1] == '\r')) line[--length] = 0;
        if (!length) continue;
        if (line[0] == '#') {
            if (!have_rows && (strcmp(line, EC_TYPE_TSV_HEADER) == 0 || strcmp(line, EC_TYPE_TSV_HEADER_V2) == 0)) {
                version = strcmp(line, EC_TYPE_TSV_HEADER) == 0 ? 3 : 2;
                profiles->count = 0;
            } else if (version == 3 && have_rows && strcmp(line, EC_TYPE_TSV_EXPLORER) == 0) {
                profiles->types[profiles->count - 1].options.associate_in_explorer = true;
            }
            continue;
        }
        if (profiles->count == EC_FILE_TYPE_MAX) return false;
        have_rows = true;
        fields_count = version == 3 ? 10 : version == 2 ? 8 : 5;
        for (size_t i = 0; i < fields_count; i++) {
            fields[i] = p;
            char *tab = strchr(p, '\t');
            if ((i + 1 < fields_count) != (tab != NULL)) return false;
            if (tab) { *tab = 0; p = tab + 1; }
        }
        if (version >= 2) {
            const char *id = fields[0];
            long builtin;
            ec_type_profile *profile = &profiles->types[profiles->count++];
            ec_type_profile_init(profile);
            if (!ec_number(&id, -1, EC_FILE_TYPE_BUILTIN_MAX - 1, &builtin) || *id ||
                !ec_fields_read(&profile->fields, fields + 1, true) ||
                !ec_options_decode(&profile->options, fields[7], version)) return false;
            profile->builtin = (int)builtin;
            if (version == 2) profile->options.common_files = builtin >= 0;
            else if (snprintf(profile->fields.filename_glob, sizeof profile->fields.filename_glob, "%s", fields[8]) >=
                     (int)sizeof profile->fields.filename_glob ||
                     snprintf(profile->fields.first_line_regex, sizeof profile->fields.first_line_regex, "%s", fields[9]) >=
                     (int)sizeof profile->fields.first_line_regex) return false;
        } else {
            /* Legacy files contain only custom rows, ahead of Go and Rust. */
            size_t at = profiles->count - (EC_FILE_TYPE_BUILTIN_MAX - EC_FIRST_FALLBACK);
            if (!ec_fields_read(&ec_insert_custom(profiles, at)->fields, fields, false)) return false;
        }
    }
    return !ferror(file) && ec_file_types_validate_profiles(profiles, NULL, 0);
}

static bool ec_append_number(char *data, size_t size, size_t *used, unsigned value) {
    int n = snprintf(data + *used, size - *used, " %u", value);
    if (n < 0 || (size_t)n >= size - *used) return false;
    *used += (size_t)n;
    return true;
}

static bool ec_profiles_encode(const ec_type_profiles *profiles, char *data, size_t size, size_t *used) {
    int n = snprintf(data, size, "%s\n", EC_TYPE_TSV_HEADER);
    if (n < 0 || (size_t)n >= size) return false;
    *used = (size_t)n;
    for (size_t i = 0; i < profiles->count; i++) {
        const ec_type_profile *profile = &profiles->types[i];
        const ec_custom_file_type *t = &profile->fields;
        const ec_type_options *o = &profile->options;
        const ec_tab_indent *s = &o->indent;
        n = snprintf(data + *used, size - *used, "%d\t%s\t%s\t%s\t%s\t%s\t%s\t%d %d %d %u %u %u %d %d %d %d %d",
                     profile->builtin, t->name, t->exts, t->stx, t->host, t->comment, t->acp,
                     s->tab_size, s->insert_spaces, s->auto_indent, (unsigned char)s->indent_open,
                     (unsigned char)s->indent_close, (unsigned char)s->end_statement, (int)o->wrap_method,
                     o->wrap_on, o->wrap_save, o->wrap_col, o->show_markers);
        if (n < 0 || (size_t)n >= size - *used) return false;
        *used += (size_t)n;
        for (size_t j = 0; j < EC_TYPE_MARKER_MAX; j++)
            if (!ec_append_number(data, size, used, (unsigned)o->markers[j])) return false;
        for (size_t j = 0; j < EC_TYPE_SYNTAX_COLOR_COUNT; j++) {
            unsigned color = (unsigned)o->colors[j].rgb;
            if (o->colors[j].enabled) color |= 0x1000000u;
            if (!ec_append_number(data, size, used, color)) return false;
        }
        n = snprintf(data + *used, size - *used, " %d %d %d\t%s\t%s\n%s",
                     o->default_encoding, o->trim_trailing_spaces, o->common_files,
                     t->filename_glob, t->first_line_regex,
                     o->associate_in_explorer ? EC_TYPE_TSV_EXPLORER "\n" : "");
        if (n < 0 || (size_t)n >= size - *used) return false;
        *used += (size_t)n;
    }
    return true;
}

static bool ec_profiles_write(const ec_type_profiles *profiles) {
    size_t size = (profiles->count + 1) * EC_TYPE_TSV_LINE_MAX, used;
    char *data = malloc(size);
    char *path = ec_config_dir ? ec_path_join(ec_config_dir, "filetypes.tsv") : NULL;
    char *temp = ec_config_dir ? ec_path_join(ec_config_dir, "filetypes.tsv.tmp") : NULL;
    bool ok = data && path && temp && *ec_config_dir && ec_host_make_dir(ec_config_dir) &&
              ec_profiles_encode(profiles, data, size, &used) && ec_host_publish(path, temp, data, used, true);
    free(data);
    free(path);
    free(temp);
    return ok;
}

static bool ec_indent_same(const ec_tab_indent *a, const ec_tab_indent *b) {
    return a->tab_size == b->tab_size && a->insert_spaces == b->insert_spaces && a->auto_indent == b->auto_indent &&
           a->indent_open == b->indent_open && a->indent_close == b->indent_close && a->end_statement == b->end_statement;
}

static const ec_type_profile *ec_find_profile(const ec_type_profiles *profiles, const int builtin, const char *name) {
    for (size_t i = 0; i < profiles->count; i++) {
        const ec_type_profile *p = &profiles->types[i];
        if (p->builtin == builtin && (builtin >= 0 || ec_ieq(p->fields.name, name))) return p;
    }
    return NULL;
}

static bool ec_markers_same(const ec_type_options *a, const ec_type_options *b) {
    if (a->show_markers != b->show_markers) return false;
    return memcmp(a->markers, b->markers, sizeof a->markers) == 0;
}

static void ec_keep_runtime_indent(const ec_type_profiles *profiles) {
    size_t kept = 0;
    for (size_t i = 0; i < ec_nindent; i++) {
        const ec_type_profile *old = ec_find_profile(&ec_profiles, ec_indent[i].builtin, ec_indent[i].name);
        const ec_type_profile *next = ec_find_profile(profiles, ec_indent[i].builtin, ec_indent[i].name);
        if (old && next && ec_indent_same(&old->options.indent, &next->options.indent)) ec_indent[kept++] = ec_indent[i];
    }
    ec_nindent = kept;
}

/* An override is kept only while the saved default it was made from is still
 * the default: a column the Settings & Syntax page sets is meant. */
static void ec_keep_runtime_markers(const ec_type_profiles *profiles) {
    size_t kept = 0;
    for (size_t i = 0; i < ec_nmarkers; i++) {
        const ec_type_profile *old = ec_find_profile(&ec_profiles, ec_markers[i].builtin, ec_markers[i].name);
        const ec_type_profile *next = ec_find_profile(profiles, ec_markers[i].builtin, ec_markers[i].name);
        if (old && next && ec_markers_same(&old->options, &next->options)) ec_markers[kept++] = ec_markers[i];
    }
    ec_nmarkers = kept;
}

static void ec_resources_clear(void) {
    ec_acp_refresh();
    for (size_t i = 0; i < ec_nresources; i++) {
        free(ec_resources[i].name);
        free(ec_resources[i].text);
        ec_syntax_free(&ec_resources[i].syntax);
    }
    ec_nresources = 0;
}

bool ec_file_types_set_profiles(const ec_type_profiles *profiles, char *err, size_t err_cap) {
    if (!ec_file_types_validate_profiles(profiles, err, err_cap)) return false;
    if (!ec_profiles_write(profiles)) {
        ec_error(err, err_cap, "Could not save filetypes.tsv in the INI file directory.");
        return false;
    }
    ec_keep_runtime_indent(profiles);
    ec_keep_runtime_markers(profiles);
    ec_profiles = *profiles;
    ec_rebuild_types();
    ec_resources_clear();
    return true;
}

static ec_type_profiles *ec_custom_draft(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap) {
    if (count > EC_FILE_TYPE_CUSTOM_MAX || (count && !types)) {
        ec_error(err, err_cap, "Enter up to 17 custom file types.");
        return NULL;
    }
    ec_type_profiles *draft = calloc(1, sizeof *draft);
    if (!draft) {
        ec_error(err, err_cap, "Could not allocate the file type settings.");
        return NULL;
    }
    ec_file_types(NULL);
    for (size_t i = 0; i < ec_profiles.count; i++) {
        if (ec_profiles.types[i].builtin >= 0) draft->types[draft->count++] = ec_profiles.types[i];
    }
    size_t at = 0;
    while (at < draft->count && draft->types[at].builtin < EC_FIRST_FALLBACK) at++;
    for (size_t i = 0; i < count; i++) {
        ec_type_profile *p = ec_insert_custom(draft, at++);
        p->fields = types[i];
        if (!memchr(p->fields.name, 0, sizeof p->fields.name)) continue;
        for (size_t j = 0; j < ec_profiles.count; j++) {
            const ec_type_profile *old = &ec_profiles.types[j];
            if (old->builtin < 0 && ec_ieq(p->fields.name, old->fields.name)) p->options = old->options;
        }
    }
    return draft;
}

bool ec_file_types_validate_custom(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap) {
    ec_type_profiles *draft = ec_custom_draft(types, count, err, err_cap);
    bool ok = draft && ec_file_types_validate_profiles(draft, err, err_cap);
    free(draft);
    return ok;
}

bool ec_file_types_set_custom(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap) {
    ec_type_profiles *draft = ec_custom_draft(types, count, err, err_cap);
    bool ok = draft && ec_file_types_set_profiles(draft, err, err_cap);
    free(draft);
    return ok;
}

void ec_file_types_init(const char *config_dir, const char *exe_dir) {
    char *syntax_dir = config_dir ? ec_path_join(config_dir, "syntax") : NULL;
    ec_file_types_init_paths(config_dir, syntax_dir, exe_dir);
    free(syntax_dir);
}

void ec_file_types_init_paths(const char *config_dir, const char *syntax_dir, const char *exe_dir) {
    free(ec_config_dir);
    free(ec_syntax_dir);
    free(ec_exe_dir);
    ec_config_dir = config_dir ? strdup(config_dir) : NULL;
    ec_syntax_dir = syntax_dir ? strdup(syntax_dir) : NULL;
    ec_exe_dir = exe_dir ? strdup(exe_dir) : NULL;
    ec_nindent = 0;
    ec_nmarkers = 0;
    ec_resources_clear();
    ec_profiles_defaults(&ec_profiles);
    char *path = ec_config_dir ? ec_path_join(ec_config_dir, "filetypes.tsv") : NULL;
    FILE *file = path ? ec_host_open_read(path) : NULL;
    if (file) {
        ec_type_profiles *draft = malloc(sizeof *draft);
        if (draft && ec_profiles_read(file, draft)) ec_profiles = *draft;
        free(draft);
        fclose(file);
    }
    free(path);
    ec_rebuild_types();
}

/* Use the document decoder for UTF-8 BOM, UTF-16, and system encodings. */
static bool ec_resource_read(const char *path, ec_resource *resource) {
    if (!path) return false;
    ec_doc doc;
    char err[160];
    ec_doc_init(&doc);
    bool ok = ec_doc_load(&doc, path, err, sizeof err);
    char *text = ok ? ec_doc_slice(&doc, 0, doc.len) : NULL;
    if (text && resource->kind == EC_RESOURCE_ACP) {
        resource->text = text;
        resource->length = doc.len;
    } else if (text) {
        ec_syntax_init(&resource->syntax);
        ok = ec_syntax_parse(&resource->syntax, text, doc.len, err, sizeof err);
        if (!ok) ec_syntax_free(&resource->syntax);
        free(text);
    } else ok = false;
    ec_doc_free(&doc);
    return ok;
}

static bool ec_resource_read_in(const char *folder, const char *name, ec_resource *resource) {
    if (!folder || !*folder) return false;
    char *path = ec_path_join(folder, name);
    bool ok = ec_resource_read(path, resource);
    free(path);
    return ok;
}

static bool ec_resource_resolve(const char *name, ec_resource *resource) {
    if (ec_resource_absolute(name)) return ec_resource_read(name, resource);
    if (ec_resource_explicit(name)) return ec_resource_read_in(ec_syntax_dir, name, resource);
    const char *suffix = resource->kind == EC_RESOURCE_STX ? ".stx" : ".acp";
    char file[EC_FILE_TYPE_PATH_MAX + sizeof ".stx"];
    snprintf(file, sizeof file, "%s%s", name, ec_has_suffix(name, suffix) ? "" : suffix);
    if (ec_resource_read_in(getenv("EC_SYNTAX_DIR"), file, resource)) return true;
    char *my_files = ec_syntax_dir ? ec_path_join(ec_syntax_dir, "MyFiles") : NULL;
    bool ok = ec_resource_read_in(my_files, file, resource);
    free(my_files);
    if (ok || ec_resource_read_in(ec_syntax_dir, file, resource)) return true;
    char *assets = ec_exe_dir ? ec_path_join(ec_exe_dir, "assets/syntax") : NULL;
    ok = ec_resource_read_in(assets, file, resource);
    free(assets);
    return ok;
}

static const ec_resource *ec_resource_load(const char *name, ec_resource_kind kind) {
    if (!name) return NULL;
    for (size_t i = 0; i < ec_nresources; i++) {
        const ec_resource *r = &ec_resources[i];
        if (r->kind == kind && ec_resource_eq(r->name, name)) return r->ok ? r : NULL;
    }
    if (ec_nresources == EC_RESOURCE_CACHE_MAX) return NULL;
    ec_resource *r = &ec_resources[ec_nresources];
    memset(r, 0, sizeof *r);
    r->name = strdup(name);
    if (!r->name) return NULL;
    ec_nresources++;
    r->kind = kind;
    r->ok = ec_resource_resolve(name, r);
    return r->ok ? r : NULL;
}

const ec_syntax *ec_file_type_syntax(int type) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (type < 0 || (size_t)type >= count) return NULL;
    const ec_resource *r = ec_resource_load(types[type].stx, EC_RESOURCE_STX);
    return r ? &r->syntax : NULL;
}

const ec_syntax *ec_file_type_host(int type) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (type < 0 || (size_t)type >= count) return NULL;
    const ec_resource *r = ec_resource_load(types[type].host, EC_RESOURCE_STX);
    return r ? &r->syntax : NULL;
}

const char *ec_file_type_acp(int type, size_t *length) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    const ec_resource *r = type >= 0 && (size_t)type < count ? ec_resource_load(types[type].acp, EC_RESOURCE_ACP) : NULL;
    if (length) *length = r ? r->length : 0;
    return r ? r->text : NULL;
}

void ec_file_types_reload(void) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    ec_resources_clear();
    for (size_t i = 0; i < count; i++) {
        ec_resource_load(types[i].stx, EC_RESOURCE_STX);
        ec_resource_load(types[i].host, EC_RESOURCE_STX);
        ec_resource_load(types[i].acp, EC_RESOURCE_ACP);
    }
}
