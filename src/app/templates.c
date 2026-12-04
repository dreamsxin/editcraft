/* The registered files are read as text and expanded into a fresh document. */
#include "app/app.h"
#include "app/host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ec_templates_defaults(ec_templates *templates) {
    *templates = (ec_templates){
        .entries = { { "HTML", "starter.html" }, { "C/C++", "starter.cpp" },
                     { "Perl", "starter.pl" }, { "Java", "starter.java" } },
        .count = 4,
    };
}

static bool ec_template_field(const char *text, size_t max) {
    size_t len = strlen(text);
    return len < max && text[strspn(text, " ")] && !strpbrk(text, "\r\n\t") && ec_utf8_valid(text, len);
}

bool ec_template_valid(const ec_template *entry) {
    return ec_template_field(entry->name, sizeof entry->name) && ec_template_field(entry->path, sizeof entry->path);
}

bool ec_template_add(ec_templates *templates, const char *name, const char *path) {
    if (templates->count >= EC_TEMPLATE_MAX || !ec_template_field(name, EC_TEMPLATE_NAME_MAX) ||
        !ec_template_field(path, EC_PATH_MAX)) return false;
    ec_template *entry = &templates->entries[templates->count++];
    snprintf(entry->name, sizeof entry->name, "%s", name);
    snprintf(entry->path, sizeof entry->path, "%s", path);
    return true;
}

/* Absolute paths are taken as written. Relative ones use the user's Syntax
 * directory, then the bundled template directory. */
char *ec_template_resolve(const ec_app *a, const char *path) {
    if (!*path) return NULL;
    if (path[0] == '/'
#ifdef _WIN32
        || path[0] == '\\' || path[1] == ':'
#endif
    ) return ec_host_full_path(path);

    char *folder = a->config_dir && *a->config_dir ? ec_path_join(a->config_dir, "syntax") : NULL;
    char *candidate = folder ? ec_path_join(folder, path) : NULL;
    free(folder);
    if (candidate) {
        FILE *file = ec_host_open_read(candidate);
        if (file) { fclose(file); return candidate; }
        free(candidate);
    }
    char *exe = ec_host_exe_dir();
    folder = exe ? ec_path_join(exe, "assets/templates") : NULL;
    candidate = folder ? ec_path_join(folder, path) : NULL;
    free(folder);
    free(exe);
    return candidate;
}

/* Remove markers in place. A doubled caret quotes one caret. The first
 * hotspot places the caret, and without one it begins at byte zero. */
static size_t ec_template_expand(char *text, size_t len, size_t *caret) {
    size_t written = 0;
    bool marked = false;
    *caret = 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] == '^' && i + 1 < len) {
            if (text[i + 1] == '!') {
                if (!marked) { *caret = written; marked = true; }
                i++;
                continue;
            }
            if (text[i + 1] == '^') i++;
        }
        text[written++] = text[i];
    }
    text[written] = 0;
    return written;
}

bool ec_template_create(ec_app *a, int index) {
    const ec_templates *templates = &a->prefs.templates;
    if (index < 0 || index >= templates->count) return false;
    const ec_template *entry = &templates->entries[index];
    char *path = ec_template_resolve(a, entry->path), error[140];
    ec_doc source;
    ec_doc_init(&source);
    bool resolved = path != NULL;
    bool loaded = resolved && ec_doc_load(&source, path, error, sizeof error);
    free(path);
    if (!loaded) {
        ec_app_statusf(a, "Cannot read template %s. %s", entry->name, resolved ? error : "The path could not be resolved.");
        ec_doc_free(&source);
        return false;
    }
    char *text = ec_doc_slice(&source, 0, source.len);
    bool readable = text && !memchr(text, 0, source.len);
    if (!readable) {
        ec_app_statusf(a, "Template %s must be readable plain text.", entry->name);
        free(text);
        ec_doc_free(&source);
        return false;
    }
    size_t caret, length = ec_template_expand(text, source.len, &caret);
    ec_eol eol = ec_doc_detect_eol(&source);
    int file_type = ec_file_type_of_name(source.name);
    ec_doc_free(&source);

    ec_doc doc;
    ec_doc_init(&doc);
    doc.eol = eol == (ec_eol)-1 ? (ec_eol)a->prefs.eol : eol;
    doc.enc = (ec_enc)a->prefs.encoding;
    bool inserted = !length || ec_doc_insert(&doc, 0, text, length);
    free(text);
    int tab = inserted ? ec_app_new(a) : -1;
    if (tab < 0) {
        ec_doc_free(&doc);
        ec_app_statusf(a, "Could not create the document.");
        return false;
    }
    ec_document *document = &a->docs[tab];
    doc.name = document->doc.name;
    document->doc.name = NULL;
    ec_view_clip_cancel(&document->view);
    ec_view_rows_free(&document->view);           /* the rows were of the old text */
    ec_doc_free(&document->doc);
    document->doc = doc;
    document->serial = ++a->next_document_serial;
    document->function_pattern_override = false;
    ec_lex_cache_free(&document->lex);
    ec_view_column_clear(&document->view);
    ec_view_select(&document->view, caret, caret);
    document->view.top_line = 0;
    document->view.top_row = 0;
    document->view.scroll_x = 0;
    ec_app_set_file_type(a, document, file_type);
    a->editor_focus_request = true;
    ec_app_statusf(a, "Created from template %s.", entry->name);
    return true;
}
