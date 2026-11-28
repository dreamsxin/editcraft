/* ec_filetype: see the header. */
#include "app/filetype.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The types that come with the program. The order is the order of the menu. */
static const ec_file_type ec_types[] = {
    { "Text",           NULL,        NULL,   "txt;log;me;nfo", NULL },
    { "C/C++",          "cpp",       NULL,   "c;h;cpp;hpp;cc;cxx;hxx;hh;ino", "//" },
    { "Java",           "java",      NULL,   "java", "//" },
    { "JavaScript",     "javascript", NULL,   "js;mjs;cjs;jsx;ts;tsx;json", "//" },
    { "Python",         "python",    NULL,   "py;pyw;pyi", "#" },
    { "HTML",           "html",      NULL,   "html;htm;shtml;xhtml", NULL },
    { "XML",            "html",      NULL,   "xml;xsd;xsl;svg;vue;resx", NULL },
    { "CSS",            "css",       NULL,   "css;scss;less", NULL },
    { "PHP",            "php",       "html", "php;phtml", "//" },
    { "SQL",            "sql",       NULL,   "sql", "--" },
    { "Shell Script",   "shell",     NULL,   "sh;bash;zsh;mk", "#" },
    { "MS-DOS Batch",   "batch",     NULL,   "bat;cmd", "REM " },
    { "INI",            "ini",       NULL,   "ini;cfg;inf;reg;properties", ";" },
};

typedef struct ec_loaded {
    char *name;              /* the syntax file it came from */
    ec_syntax syntax;
    bool ok;                 /* it loaded; a file that did not is not tried again until a reload */
} ec_loaded;

static ec_loaded ec_loaded_files[32];
static size_t ec_nloaded;
static char *ec_config_dir, *ec_exe_dir;

const ec_file_type *ec_file_types(size_t *count) {
    if (count) *count = sizeof ec_types / sizeof ec_types[0];
    return ec_types;
}

/* the extension `dot` and `s` (m bytes), the same whatever their case */
static bool ec_ieq(const char *dot, const char *s, size_t m) {
    for (size_t k = 0; k < m; k++) {
        char a = dot[k], b = s[k];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return false;
    }
    return true;
}

static bool ec_ext_is(const char *dot, const char *exts) {
    size_t n = strlen(dot);
    for (const char *e = exts; *e; ) {
        const char *s = e;
        size_t m;
        while (*e && *e != ';') e++;
        m = (size_t)(e - s);
        if (m == n && ec_ieq(dot, s, n)) return true;
        if (*e) e++;
    }
    return false;
}

int ec_file_type_of_name(const char *name) {
    const char *dot = NULL, *base = name;
    size_t n, i;
    if (!name) return -1;
    for (const char *s = name; *s; s++) {
        if (*s == '.') dot = s + 1;
        if (*s == '/' || *s == '\\') base = s + 1;
    }
    if (dot && base > dot) dot = NULL;          /* the dot was in the directory's name */
    if (!dot || !*dot) return -1;
    n = sizeof ec_types / sizeof ec_types[0];
    for (i = 0; i < n; i++) {
        if (ec_types[i].exts && ec_ext_is(dot, ec_types[i].exts)) return (int)i;
    }
    return -1;
}

int ec_file_type_of_stx(const char *stx) {
    size_t n = sizeof ec_types / sizeof ec_types[0];
    for (size_t i = 0; i < n; i++) {
        if (ec_types[i].stx && strcmp(ec_types[i].stx, stx) == 0) return (int)i;
    }
    return -1;
}

void ec_file_types_init(const char *config_dir, const char *exe_dir) {
    free(ec_config_dir);
    free(ec_exe_dir);
    ec_config_dir = config_dir ? strdup(config_dir) : NULL;
    ec_exe_dir = exe_dir ? strdup(exe_dir) : NULL;
}

/* reads a syntax file through the document reader, so that it may be in any
 * encoding a document may be in */
static bool ec_read_syntax(const char *path, ec_syntax *s) {
    ec_doc doc;
    char err[160], *text;
    bool ok;
    ec_doc_init(&doc);
    if (!ec_doc_load(&doc, path, err, sizeof err)) {
        ec_doc_free(&doc);
        return false;
    }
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
    for (i = 0; i < ec_nloaded; i++) {
        if (strcmp(ec_loaded_files[i].name, name) == 0) return ec_loaded_files[i].ok ? &ec_loaded_files[i].syntax : NULL;
    }
    if (ec_nloaded == sizeof ec_loaded_files / sizeof ec_loaded_files[0]) return NULL;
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
    size_t n;
    const ec_file_type *t = ec_file_types(&n);
    if (type < 0 || (size_t)type >= n || !t[type].stx) return NULL;
    return ec_load(t[type].stx);
}

const ec_syntax *ec_file_type_host(int type) {
    size_t n;
    const ec_file_type *t = ec_file_types(&n);
    if (type < 0 || (size_t)type >= n || !t[type].host) return NULL;
    return ec_load(t[type].host);
}

void ec_file_types_reload(void) {
    for (size_t i = 0; i < ec_nloaded; i++) {
        free(ec_loaded_files[i].name);
        ec_syntax_free(&ec_loaded_files[i].syntax);
    }
    ec_nloaded = 0;
}
