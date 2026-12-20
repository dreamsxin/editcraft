/* ec_browser: see the header. */
#include "app/app.h"
#include "app/browser.h"
#include "app/host.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *ec_strdup(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

/* The bytes of `path` from `from` as they go into an address: a slash for
 * either separator, and %XX for the characters an address gives a meaning to
 * (the blank, the percent sign, the hash and the question mark) and for
 * control characters. What is not ASCII stays. */
static bool ec__url_bytes(const char *path, size_t from, char *out, size_t cap) {
    size_t at = 0, i, n = strlen(path);
    for (i = from; i < n; i++) {
        unsigned char c = (unsigned char)path[i];
        if (at + 4 >= cap) return false;
        if (c == '\\') out[at++] = '/';
        else if (c == '%' || c == '#' || c == '?' || c <= ' ' || c == 0x7F) {
            if (snprintf(out + at, 4, "%%%02X", c) != 3) return false;
            at += 3;
        } else out[at++] = (char)c;
    }
    out[at] = 0;
    return true;
}

char *ec_browser_file_url(const char *path) {
    size_t n = path ? strlen(path) : 0, at = 7;
    char *url = (char *)malloc(n * 3 + 16);
    if (!url) return NULL;
    memcpy(url, "file://", 8);
    if (*path != '/' && *path != '\\') url[at++] = '/';  /* a drive path has no slash of its own: file:///D:/… */
    if (!ec__url_bytes(path, 0, url + at, n * 3 + 16 - at)) { free(url); return NULL; }
    return url;
}

/* `n` bytes of two paths, the same: Windows does not tell the case of a name, or a slash from a backslash, apart */
static bool ec__same(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (x == '\\') x = '/';
        if (y == '\\') y = '/';
        if (tolower(x) != tolower(y)) return false;
    }
    return true;
}

/* Is `path` the folder `root`, or below it? `offset` then is where what is
 * below it begins in `path`. */
static bool ec__within(const char *root, const char *path, size_t *offset) {
    size_t n = strlen(root);
    while (n > 0 && (root[n - 1] == '/' || root[n - 1] == '\\')) n--;   /* a separator at the end of the root is not part of its name */
    if (!n || strlen(path) < n || !ec__same(root, path, n)) return false;
    if (path[n] && path[n] != '/' && path[n] != '\\') return false;     /* C:\web is not the folder of C:\webster\index.html */
    *offset = path[n] ? n + 1 : n;
    return true;
}

char *ec_browser_address(const ec_app *a, const char *path) {
    const ec_tools_prefs *tools = &a->prefs.tools;
    size_t n = path ? strlen(path) : 0, offset = 0, at, cap = n * 3 + sizeof tools->web_host + 16;
    char *url;
    if (!path) return NULL;
    if (!tools->web_root[0] || !ec__within(tools->web_root, path, &offset)) return ec_browser_file_url(path);
    url = (char *)malloc(cap);
    if (!url) return NULL;
    snprintf(url, cap, "http://%s/", tools->web_host[0] ? tools->web_host : "localhost");
    at = strlen(url);
    if (!ec__url_bytes(path, offset, url + at, cap - at)) { free(url); return NULL; }
    return url;
}

/* A copy of the document is written for the browser: into the program's own
   temporary folder, under a name the document's kind of file has. */
static bool ec__write_copy(ec_app *a, ec_document *d, char *out, size_t cap, char *err, size_t err_cap) {
    const char *name = d->doc.path ? ec_path_name(d->doc.path) : NULL, *dot = name ? strrchr(name, '.') : NULL;
    const char *extension = dot && dot[1] && strlen(dot) < 20 ? dot :
                            d->file_type >= 0 && d->file_type == ec_file_type_builtin_index(EC_FILE_TYPE_HTML) ? ".html" : ".txt";
    char file[64];
    char *text, *joined;
    size_t len = 0, slot;
    bool ok;
    if (!a->browser.folder) a->browser.folder = ec_host_private_temp_dir();
    if (!a->browser.folder) { snprintf(err, err_cap, "A folder for the temporary copy could not be made."); return false; }
    slot = a->browser.copies % EC_BROWSER_COPIES;
    snprintf(file, sizeof file, "preview-%u%s", (unsigned)slot + 1, extension);
    joined = ec_path_join(a->browser.folder, file);
    if (!joined || strlen(joined) >= cap) { free(joined); snprintf(err, err_cap, "The temporary copy has no name that fits."); return false; }
    snprintf(out, cap, "%s", joined);
    free(joined);
    text = ec_saved_text(d, &len);
    if (!text) { snprintf(err, err_cap, "Out of memory."); return false; }
    err[0] = 0;
    ok = ec_doc_save_copy(&d->doc, text, len, out, err, err_cap);
    free(text);
    if (!ok) { if (!err[0]) snprintf(err, err_cap, "The temporary copy could not be written."); return false; }
    free(a->browser.written[slot]);
    a->browser.written[slot] = ec_strdup(out);
    a->browser.copies++;
    return true;
}

void ec_view_in_browser(ec_app *a, int which) {
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    const char *program;
    char copy[EC_PATH_MAX], err[200], *url;
    const char *path;
    if (!d) { ec_app_statusf(a, "No document is open."); return; }
    if (which < 0) which = 0;
    if (which > 3) which = 3;
    program = a->prefs.tools.browser[which];
    if (!a->prefs.tools.temp_file && d->doc.path) {
        if (d->doc.modified && !ec_app_save(a, a->active)) { ec_app_statusf(a, "The document was not saved: nothing is shown."); return; }
        path = d->doc.path;                           /* as EditPlus does: the file is what the browser is given */
    } else {
        if (!ec__write_copy(a, d, copy, sizeof copy, err, sizeof err)) { ec_app_statusf(a, "%s", err); return; }
        path = copy;
    }
    url = ec_browser_address(a, path);
    if (!url) { ec_app_statusf(a, "Out of memory."); return; }
    if (!a->open_in_browser) { ec_app_statusf(a, "There is no browser to show the document in. %s", url); free(url); return; }
    a->open_in_browser(a, program && *program ? program : NULL, url);
    ec_app_statusf(a, "Browser %d shows %s", which + 1, url);
    free(url);
}

void ec_browser_toolbar(cui_ctx *ui, ec_app *a) {
    cui_toolbar(ui, "browser", .style = CUI_TOOLBAR_PLAIN) {
        for (int i = 0; i < 4; i++) {
            char number[8], tip[48];
            int command = EC_VIEW_IN_BROWSER + i;
            const char *key = ec_shortcut_display(a, command);
            snprintf(number, sizeof number, "%d", i + 1);
            snprintf(tip, sizeof tip, "View in Browser %d%s%s%s%s", i + 1, *key ? " (" : "", key, *key ? ")" : "",
                     a->prefs.tools.browser[i][0] ? "" : ": the system's browser");
            if (cui_toolbar_button(ui, CUI_ICON_GLOBE, .label = number, .tooltip = tip)) ec_app_post_command(command);
        }
        cui_toolbar_separator(ui);
        if (cui_toolbar_button(ui, CUI_ICON_LINK, .tooltip = "Go to URL", .shortcut = ec_shortcut_display(a, EC_SEARCH_GO_URL)))
            ec_app_post_command(EC_SEARCH_GO_URL);
    }
}

void ec_browser_free(ec_app *a) {
    for (int i = 0; i < EC_BROWSER_COPIES; i++) {
        if (a->browser.written[i]) ec_host_remove(a->browser.written[i]);
        free(a->browser.written[i]);
    }
    if (a->browser.folder) ec_host_remove_dir(a->browser.folder);   /* what another program still has open stays */
    free(a->browser.folder);
    memset(&a->browser, 0, sizeof a->browser);
}
