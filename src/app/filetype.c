/* ec_filetype: built-in and user-defined file types, plus their EditPlus STX files. */
#include "app/filetype.h"
#include "app/host.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EC_SYNTAX_CACHE_MAX 32
#define EC_TYPE_CONFIG_MAX 8192

/* The built-in order remains the order shown before user types in the menu. */
static const ec_file_type ec_builtin_types[] = {
    { "Text",           NULL,         NULL,   "txt;log;me;nfo", NULL },
    { "C/C++",          "cpp",        NULL,   "c;h;cpp;hpp;cc;cxx;hxx;hh;ino", "//" },
    { "Java",           "java",       NULL,   "java", "//" },
    { "JavaScript",     "javascript", NULL,   "js;mjs;cjs;jsx;ts;tsx;json", "//" },
    { "Python",         "python",     NULL,   "py;pyw;pyi", "#" },
    { "HTML",           "html",       NULL,   "html;htm;shtml;xhtml", NULL },
    { "XML",            "html",       NULL,   "xml;xsd;xsl;svg;vue;resx", NULL },
    { "CSS",            "css",        NULL,   "css;scss;less", NULL },
    { "PHP",            "php",        "html", "php;phtml", "//" },
    { "SQL",            "sql",        NULL,   "sql", "--" },
    { "Shell Script",   "shell",      NULL,   "sh;bash;zsh;mk", "#" },
    { "MS-DOS Batch",   "batch",      NULL,   "bat;cmd", "REM " },
    { "INI",            "ini",        NULL,   "ini;cfg;inf;reg;properties", ";" },
};

/* These defaults come after the custom entries so existing Go and Rust
 * associations keep taking precedence. */
static const ec_file_type ec_fallback_types[] = {
    { "Go",   "go",   NULL, "go", "//" },
    { "Rust", "rust", NULL, "rs", "//" },
};

typedef struct ec_loaded {
    char *name;
    ec_syntax syntax;
    bool ok;
} ec_loaded;

static ec_loaded ec_loaded_files[EC_SYNTAX_CACHE_MAX];
static size_t ec_nloaded;
static char *ec_config_dir, *ec_exe_dir;
static ec_custom_file_type ec_custom[EC_FILE_TYPE_CUSTOM_MAX];
static size_t ec_ncustom;
typedef char ec_file_type_capacity_check[(sizeof ec_builtin_types / sizeof ec_builtin_types[0] +
                                         sizeof ec_fallback_types / sizeof ec_fallback_types[0] +
                                         EC_FILE_TYPE_CUSTOM_MAX == EC_FILE_TYPE_MAX) ? 1 : -1];
static ec_file_type ec_types[EC_FILE_TYPE_MAX];
static size_t ec_ntypes;

static bool ec_ieq_char(char a, char b) {
    unsigned char x = (unsigned char)a, y = (unsigned char)b;
    if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + ('a' - 'A'));
    if (y >= 'A' && y <= 'Z') y = (unsigned char)(y + ('a' - 'A'));
    return x == y;
}

static bool ec_ieq_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) if (!ec_ieq_char(a[i], b[i])) return false;
    return true;
}

static bool ec_ieq(const char *a, const char *b) {
    size_t an = strlen(a), bn = strlen(b);
    return an == bn && ec_ieq_n(a, b, an);
}

/* ---- Tab/Indent by file type ----
 * Kept by the type's name, so that they stay with a type when the table is
 * made again. A type nothing was said of has the defaults. */
static const ec_tab_indent ec_indent_default = { 4, true, true, '{', '}', ';' };
typedef struct ec_type_indent {
    char name[EC_FILE_TYPE_NAME_MAX];
    ec_tab_indent settings;
} ec_type_indent;
static ec_type_indent ec_indent[EC_FILE_TYPE_MAX];
static size_t ec_nindent;

static int ec_indent_of(const char *name) {
    for (size_t i = 0; i < ec_nindent; i++) if (ec_ieq(ec_indent[i].name, name)) return (int)i;
    return -1;
}

const ec_tab_indent *ec_file_type_tab_indent(int type) {
    size_t n;
    const ec_file_type *types = ec_file_types(&n);
    int at;
    if (type < 0 || type >= (int)n) type = 0;
    at = ec_indent_of(types[type].name);
    return at < 0 ? &ec_indent_default : &ec_indent[at].settings;
}

bool ec_file_type_set_tab_indent(int type, const ec_tab_indent *settings) {
    size_t n;
    const ec_file_type *types = ec_file_types(&n);
    int at;
    if (!settings) return false;
    if (type < 0 || type >= (int)n) type = 0;
    at = ec_indent_of(types[type].name);
    if (at < 0) {
        if (ec_nindent == EC_FILE_TYPE_MAX) return false;
        at = (int)ec_nindent++;
        snprintf(ec_indent[at].name, sizeof ec_indent[at].name, "%s", types[type].name);
    }
    ec_indent[at].settings = *settings;
    return true;
}

/* the settings of the types that are gone are let go with them */
static void ec_indent_prune(void) {
    size_t kept = 0;
    for (size_t i = 0; i < ec_nindent; i++)
        if (ec_file_type_of_name_exact(ec_indent[i].name) >= 0) ec_indent[kept++] = ec_indent[i];
    ec_nindent = kept;
}


static void ec_rebuild_types(void) {
    size_t builtin_count = sizeof ec_builtin_types / sizeof ec_builtin_types[0];
    ec_ntypes = builtin_count;
    memcpy(ec_types, ec_builtin_types, builtin_count * sizeof *ec_types);
    for (size_t i = 0; i < ec_ncustom; i++) {
        ec_types[ec_ntypes++] = (ec_file_type){
            ec_custom[i].name, ec_custom[i].stx[0] ? ec_custom[i].stx : NULL,
            ec_custom[i].host[0] ? ec_custom[i].host : NULL, ec_custom[i].exts,
            ec_custom[i].comment[0] ? ec_custom[i].comment : NULL
        };
    }
    for (size_t i = 0; i < sizeof ec_fallback_types / sizeof ec_fallback_types[0]; i++) {
        const ec_file_type *fallback = &ec_fallback_types[i];
        bool overridden = false;
        for (size_t j = 0; j < ec_ncustom; j++) {
            if (ec_ieq(ec_custom[j].name, fallback->name)) {
                overridden = true;
                break;
            }
        }
        if (!overridden) ec_types[ec_ntypes++] = *fallback;
    }
}

const ec_file_type *ec_file_types(size_t *count) {
    if (!ec_ntypes) ec_rebuild_types();
    if (count) *count = ec_ntypes;
    return ec_types;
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

int ec_file_type_of_name(const char *name) {
    const char *ext = name ? ec_extension(name) : NULL;
    size_t n, count;
    const ec_file_type *types = ec_file_types(&count);
    if (!ext) return -1;
    n = strlen(ext);
    for (size_t i = 0; i < count; i++) if (types[i].exts && ec_ext_has(types[i].exts, ext, n)) return (int)i;
    return -1;
}

int ec_file_type_of_stx(const char *stx) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (!stx) return -1;
    for (size_t i = 0; i < count; i++) if (types[i].stx && ec_ieq(types[i].stx, stx)) return (int)i;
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
    size_t take = ec_ncustom < capacity ? ec_ncustom : capacity;
    if (out && take) memcpy(out, ec_custom, take * sizeof *out);
    return ec_ncustom;
}

static void ec_error(char *err, size_t cap, const char *message) {
    if (err && cap) snprintf(err, cap, "%s", message);
}

static bool ec_plain_field(const char *text, size_t cap, bool allow_empty) {
    const char *end = memchr(text, 0, cap);
    size_t n;
    if (!end) return false;
    n = (size_t)(end - text);
    if (!allow_empty && n == 0) return false;
    for (size_t i = 0; i < n; i++) if ((unsigned char)text[i] < 0x20 || text[i] == 0x7F) return false;
    return ec_utf8_valid(text, n);
}

static bool ec_stx_name(const char *name) {
    if (!*name) return true;
    if (strlen(name) >= EC_FILE_TYPE_STX_MAX || name[0] == '.' || !ec_utf8_valid(name, strlen(name))) return false;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '_' || *p == '-' || *p == '.')) return false;
    return true;
}

static bool ec_extension_field(const char *exts) {
    const char *p = exts;
    if (!*p || strlen(exts) >= EC_FILE_TYPE_EXTS_MAX) return false;
    while (*p) {
        const char *start = p;
        while (*p && *p != ';') p++;
        if (p == start) return false;
        for (const char *q = start; q < p; q++)
            if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') ||
                  (*q >= '0' && *q <= '9') || *q == '_' || *q == '-' || *q == '+' || *q == '#')) return false;
        if (*p) p++;
    }
    return true;
}

static bool ec_extension_conflict(const ec_custom_file_type *types, size_t count, size_t owner,
                                  const char *ext, size_t ext_len) {
    size_t builtin_count = sizeof ec_builtin_types / sizeof *ec_builtin_types;
    for (size_t i = 0; i < builtin_count; i++)
        if (ec_builtin_types[i].exts && ec_ext_has(ec_builtin_types[i].exts, ext, ext_len)) return true;
    for (size_t i = 0; i < count; i++) {
        if (i == owner) continue;
        if (ec_ext_has(types[i].exts, ext, ext_len)) return true;
    }
    return false;
}

static bool ec_custom_valid(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap) {
    if (count > EC_FILE_TYPE_CUSTOM_MAX) { ec_error(err, err_cap, "The custom file type limit has been reached."); return false; }
    for (size_t i = 0; i < count; i++) {
        const ec_custom_file_type *t = &types[i];
        if (!ec_plain_field(t->name, sizeof t->name, false) || t->name[0] == '#' ||
            !ec_plain_field(t->exts, sizeof t->exts, false) ||
            !ec_plain_field(t->stx, sizeof t->stx, true) || !ec_plain_field(t->host, sizeof t->host, true) ||
            !ec_plain_field(t->comment, sizeof t->comment, true) || !ec_extension_field(t->exts) ||
            !ec_stx_name(t->stx) || !ec_stx_name(t->host)) {
            ec_error(err, err_cap, "Enter a name, valid extensions, and STX file names without a path.");
            return false;
        }
        size_t builtin_count = sizeof ec_builtin_types / sizeof *ec_builtin_types;
        for (size_t builtin = 0; builtin < builtin_count; builtin++) {
            if (ec_ieq(t->name, ec_builtin_types[builtin].name)) {
                ec_error(err, err_cap, "That file type name is already in use.");
                return false;
            }
        }
        for (size_t j = 0; j < i; j++) if (ec_ieq(t->name, types[j].name)) {
            ec_error(err, err_cap, "Custom file type names must be unique.");
            return false;
        }
        const char *p = t->exts;
        while (*p) {
            const char *start = p;
            while (*p && *p != ';') p++;
            size_t n = (size_t)(p - start);
            if (ec_extension_conflict(types, count, i, start, n)) {
                ec_error(err, err_cap, "An extension is assigned to another file type.");
                return false;
            }
            /* Reject duplicates within this same entry too. */
            if (ec_ext_has(t->exts, start, n) && strchr(t->exts, ';') && start != t->exts) {
                const char *q = t->exts;
                while (q < start) {
                    const char *prev = q;
                    while (*q && *q != ';') q++;
                    if ((size_t)(q - prev) == n && ec_ieq_n(prev, start, n)) {
                        ec_error(err, err_cap, "An extension is repeated.");
                        return false;
                    }
                    if (*q) q++;
                }
            }
            if (*p) p++;
        }
    }
    return true;
}

static bool ec_type_paths(char *path, size_t path_cap, char *temp, size_t temp_cap) {
    if (!ec_config_dir || !*ec_config_dir || !ec_host_make_dir(ec_config_dir)) return false;
#ifdef _WIN32
    const char sep = '\\';
#else
    const char sep = '/';
#endif
    int n = snprintf(path, path_cap, "%s%cfiletypes.tsv", ec_config_dir, sep);
    if (n < 0 || (size_t)n >= path_cap) return false;
    n = snprintf(temp, temp_cap, "%s.tmp", path);
    return n >= 0 && (size_t)n < temp_cap;
}

static bool ec_custom_load(void) {
    char path[1024], temp[1030], line[1024];
    ec_custom_file_type types[EC_FILE_TYPE_CUSTOM_MAX];
    size_t count = 0;
    FILE *file;
    if (!ec_type_paths(path, sizeof path, temp, sizeof temp)) return false;
    file = ec_host_open_read(path);
    if (!file) return true;    /* first run: built-ins only */
    while (fgets(line, sizeof line, file)) {
        char *fields[5], *p;
        size_t length = strlen(line);
        if (length == sizeof line - 1 && line[length - 1] != '\n') { fclose(file); return false; }
        while (length && (line[length - 1] == '\n' || line[length - 1] == '\r')) line[--length] = 0;
        if (!length || line[0] == '#') continue;
        if (count == EC_FILE_TYPE_CUSTOM_MAX) { fclose(file); return false; }
        fields[0] = line;
        p = line;
        for (size_t i = 1; i < 5; i++) {
            char *tab = strchr(p, '\t');
            if (!tab) { fclose(file); return false; }
            *tab = 0;
            fields[i] = tab + 1;
            p = tab + 1;
        }
        if (strchr(fields[4], '\t')) { fclose(file); return false; }
        ec_custom_file_type *t = &types[count++];
        if (snprintf(t->name, sizeof t->name, "%s", fields[0]) >= (int)sizeof t->name ||
            snprintf(t->exts, sizeof t->exts, "%s", fields[1]) >= (int)sizeof t->exts ||
            snprintf(t->stx, sizeof t->stx, "%s", fields[2]) >= (int)sizeof t->stx ||
            snprintf(t->host, sizeof t->host, "%s", fields[3]) >= (int)sizeof t->host ||
            snprintf(t->comment, sizeof t->comment, "%s", fields[4]) >= (int)sizeof t->comment) {
            fclose(file);
            return false;
        }
    }
    bool read_ok = !ferror(file);
    fclose(file);
    if (!read_ok || !ec_custom_valid(types, count, NULL, 0)) return false;
    memcpy(ec_custom, types, count * sizeof *types);
    ec_ncustom = count;
    return true;
}

bool ec_file_types_validate_custom(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap) {
    if (count && !types) { ec_error(err, err_cap, "No custom file type data was supplied."); return false; }
    if (!ec_custom_valid(types, count, err, err_cap)) return false;
    if (err && err_cap) err[0] = 0;
    return true;
}

bool ec_file_types_set_custom(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap) {
    char path[1024], temp[1030], data[EC_TYPE_CONFIG_MAX];
    size_t used = 0;
    if (count && !types) { ec_error(err, err_cap, "No custom file type data was supplied."); return false; }
    if (!ec_custom_valid(types, count, err, err_cap)) return false;
    used += (size_t)snprintf(data + used, sizeof data - used, "# EditCraft custom file types, version 1\n");
    for (size_t i = 0; i < count; i++) {
        int n = snprintf(data + used, sizeof data - used, "%s\t%s\t%s\t%s\t%s\n",
                         types[i].name, types[i].exts, types[i].stx, types[i].host, types[i].comment);
        if (n < 0 || (size_t)n >= sizeof data - used) { ec_error(err, err_cap, "Custom file type data is too large."); return false; }
        used += (size_t)n;
    }
    if (!ec_type_paths(path, sizeof path, temp, sizeof temp) || !ec_host_publish(path, temp, data, used, true)) {
        ec_error(err, err_cap, "Could not save config/filetypes.tsv.");
        return false;
    }
    if (count) memcpy(ec_custom, types, count * sizeof *types);
    if (count < EC_FILE_TYPE_CUSTOM_MAX) memset(ec_custom + count, 0, (EC_FILE_TYPE_CUSTOM_MAX - count) * sizeof *ec_custom);
    ec_ncustom = count;
    ec_rebuild_types();
    ec_indent_prune();
    ec_file_types_reload();
    if (err && err_cap) err[0] = 0;
    return true;
}

void ec_file_types_init(const char *config_dir, const char *exe_dir) {
    free(ec_config_dir);
    free(ec_exe_dir);
    ec_config_dir = config_dir ? strdup(config_dir) : NULL;
    ec_exe_dir = exe_dir ? strdup(exe_dir) : NULL;
    memset(ec_custom, 0, sizeof ec_custom);
    ec_ncustom = 0;
    ec_rebuild_types();
    ec_file_types_reload();
    (void)ec_custom_load();
    ec_rebuild_types();
}

/* reads a syntax file through the document reader, so that it may be in any encoding a document may use */
static bool ec_read_syntax(const char *path, ec_syntax *s) {
    ec_doc doc;
    char err[160], *text;
    bool ok;
    ec_doc_init(&doc);
    if (!ec_doc_load(&doc, path, err, sizeof err)) { ec_doc_free(&doc); return false; }
    text = ec_doc_slice(&doc, 0, doc.len);
    ec_syntax_init(s);
    ok = text ? ec_syntax_parse(s, text, strlen(text), err, sizeof err) : false;
    if (!ok) ec_syntax_free(s);
    free(text);
    ec_doc_free(&doc);
    return ok;
}

static const ec_syntax *ec_load(const char *name) {
    const char *env;
    char path[1024];
    size_t i;
    ec_loaded *l;
    if (!name) return NULL;
    for (i = 0; i < ec_nloaded; i++) if (ec_ieq(ec_loaded_files[i].name, name)) return ec_loaded_files[i].ok ? &ec_loaded_files[i].syntax : NULL;
    if (ec_nloaded == EC_SYNTAX_CACHE_MAX) return NULL;
    l = &ec_loaded_files[ec_nloaded];
    memset(l, 0, sizeof *l);
    l->name = strdup(name);
    if (!l->name) return NULL;
    ec_nloaded++;
    env = getenv("EC_SYNTAX_DIR");
    if (env && *env) {
        snprintf(path, sizeof path, "%s/%s.stx", env, name);
        if (ec_read_syntax(path, &l->syntax)) l->ok = true;
    }
    if (!l->ok && ec_config_dir) {
        snprintf(path, sizeof path, "%s/syntax/%s.stx", ec_config_dir, name);
        if (ec_read_syntax(path, &l->syntax)) l->ok = true;
    }
    if (!l->ok && ec_exe_dir) {
        snprintf(path, sizeof path, "%s/assets/syntax/%s.stx", ec_exe_dir, name);
        if (ec_read_syntax(path, &l->syntax)) l->ok = true;
    }
    return l->ok ? &l->syntax : NULL;
}

const ec_syntax *ec_file_type_syntax(int type) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (type < 0 || (size_t)type >= count || !types[type].stx) return NULL;
    return ec_load(types[type].stx);
}

const ec_syntax *ec_file_type_host(int type) {
    size_t count;
    const ec_file_type *types = ec_file_types(&count);
    if (type < 0 || (size_t)type >= count || !types[type].host) return NULL;
    return ec_load(types[type].host);
}

void ec_file_types_reload(void) {
    for (size_t i = 0; i < ec_nloaded; i++) {
        free(ec_loaded_files[i].name);
        ec_syntax_free(&ec_loaded_files[i].syntax);
        memset(&ec_loaded_files[i], 0, sizeof ec_loaded_files[i]);
    }
    ec_nloaded = 0;
}
