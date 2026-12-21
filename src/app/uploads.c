#include "app/app.h"
#include "app/uploads.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* FTP > Open Remote, Save As Remote and Disconnect (the last section of the file) */
static void ec_remote_pending(cui_ctx *ui, ec_app *a);
static void ec_remote_dialog(cui_ctx *ui, ec_app *a);
static void ec_remote_stop_everything(ec_app *a, bool freeing);
static void ec_remote_list(ec_app *a);

static void ec_upload_wipe(char *text, size_t len) {
    volatile char *bytes = text;
    while (len--) *bytes++ = 0;
}

static ec_document *ec_upload_document(ec_app *a, uint64_t serial) {
    for (int i = 0; i < a->count; i++) if (a->docs[i].serial == serial) return &a->docs[i];
    return NULL;
}

static void ec_upload_drop_snapshot(ec_upload_file *file) {
    if (file->snapshot && (ec_host_remove(file->snapshot) || !ec_host_exists(file->snapshot))) {
        free(file->snapshot);
        file->snapshot = NULL;
    }
}

static void ec_upload_release_batch(ec_uploads *u) {
    for (size_t i = 0; i < u->count; i++) ec_upload_drop_snapshot(&u->files[i]);
    if (u->temp_dir && ec_host_remove_dir(u->temp_dir)) {
        free(u->temp_dir);
        u->temp_dir = NULL;
    }
    free(u->program);
    u->program = NULL;
}

static void ec_upload_clear_list(ec_uploads *u) {
    ec_upload_release_batch(u);
    for (size_t i = 0; i < u->count; i++) {
        free(u->files[i].snapshot);
        free(u->files[i].name);
        free(u->files[i].path);
    }
    free(u->files);
    free(u->temp_dir);
    u->temp_dir = NULL;
    u->files = NULL;
    u->count = u->next = 0;
    u->start = u->cancel = u->stopping = u->running = u->upload_pressed = false;
    u->error = NULL;
}

void ec_uploads_free(ec_app *a) {
    ec_uploads *u = &a->uploads;
    if (u->child) {
        ec_tool_host_stop(u->child);
        ec_tool_host_free(u->child);
        u->child = NULL;
    }
    ec_remote_stop_everything(a, true);
    ec_upload_clear_list(u);
    ec_upload_wipe(u->account.password, sizeof u->account.password);
    ec_upload_wipe(u->draft.password, sizeof u->draft.password);
    memset(u, 0, sizeof *u);
}

/* A NULL selection means all documents. Entries retain their original names
 * and serials so closing or renaming a tab cannot silently change the batch. */
static void ec_upload_open(ec_app *a, const uint64_t *serials, size_t count) {
    ec_uploads *u = &a->uploads;
    if (u->running || u->open || u->settings_open || u->remote.open) return;
    if (!count || count > INT_MAX) { ec_app_statusf(a, "No files selected for upload."); return; }
    ec_upload_clear_list(u);
    u->files = calloc(count, sizeof *u->files);
    if (!u->files) { ec_app_statusf(a, "Not enough memory to list the upload files."); return; }
    for (size_t i = 0; i < count; i++) {
        ec_document *d = serials ? ec_upload_document(a, serials[i]) : &a->docs[i];
        if (!d) continue;
        ec_upload_file *file = &u->files[u->count++];
        const char *name = d->doc.path ? ec_path_name(d->doc.path) : d->doc.name;
        file->serial = d->serial;
        file->name = ec_path_join("", name ? name : "Untitled");
        file->path = d->doc.path ? ec_path_join("", d->doc.path) : NULL;
        file->included = true;
        if (!file->name || (d->doc.path && !file->path)) {
            ec_upload_clear_list(u);
            ec_app_statusf(a, "Not enough memory to list the upload files.");
            return;
        }
    }
    if (!u->count) { ec_upload_clear_list(u); ec_app_statusf(a, "No files selected for upload."); return; }
    memcpy(u->directory, u->account.directory, sizeof u->directory);
    u->generation++;
    u->open = true;
}

void ec_uploads_open_current(ec_app *a) {
    if (a->active >= 0 && a->active < a->count) {
        uint64_t serial = a->docs[a->active].serial;
        ec_upload_open(a, &serial, 1);
    } else ec_app_statusf(a, "No active file to upload.");
}

void ec_uploads_open_all(ec_app *a) {
    ec_upload_open(a, NULL, (size_t)a->count);
}

void ec_uploads_open_selected(ec_app *a, const uint64_t *serials, size_t count) {
    ec_upload_open(a, serials, serials ? count : 0);
}

void ec_uploads_open_settings(ec_app *a) {
    ec_uploads *u = &a->uploads;
    if (u->settings_open || u->running || u->start || u->remote.child) return;
    u->draft = u->account;
    u->settings_error = NULL;
    u->settings_generation++;
    u->settings_open = true;
}

bool ec_uploads_dialog_open(const ec_app *a) {
    return a->uploads.open || a->uploads.settings_open || a->uploads.remote.open;
}

static bool ec_upload_alnum(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool ec_upload_controls(const char *text) {
    for (const unsigned char *c = (const unsigned char *)text; *c; c++) if (*c < 32 || *c == 127) return true;
    return false;
}

/* Accept a host or bracketed IPv6 literal. The port and directory are separate
 * fields. Reject URL syntax so credentials cannot be submitted via argv. */
static bool ec_upload_host(const char *host) {
    size_t len = strlen(host);
    if (!len) return false;
    if (host[0] == '[' && host[len - 1] == ']') {
        bool colon = false;
        for (size_t i = 1; i + 1 < len; i++) {
            char c = host[i];
            if (c == ':') colon = true;
            else if (c != '.' && !(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f') && !(c >= 'A' && c <= 'F')) return false;
        }
        return colon;
    }
    for (const unsigned char *c = (const unsigned char *)host; *c; c++)
        if (!ec_upload_alnum(*c) && *c != '-' && *c != '.') return false;
    return true;
}

static bool ec_upload_port(const char *port) {
    unsigned long value = 0;
    if (!*port) return true;
    for (; *port; port++) {
        if (*port < '0' || *port > '9') return false;
        value = value * 10 + (unsigned long)(*port - '0');
        if (value > 65535) return false;
    }
    return value != 0;
}

static bool ec_upload_absolute(const char *path) {
#ifdef _WIN32
    return path[0] && ec_upload_alnum((unsigned char)path[0]) && path[1] == ':' && (path[2] == '/' || path[2] == '\\');
#else
    return path[0] == '/';
#endif
}

static bool ec_upload_dot(const char *part, size_t len) {
    return (len == 1 && part[0] == '.') || (len == 2 && part[0] == '.' && part[1] == '.');
}

static bool ec_upload_directory(const char *path) {
    if (ec_upload_controls(path)) return false;
    const char *part = path;
    for (const char *p = path; ; p++) {
        if (*p == '/' || !*p) {
            if (ec_upload_dot(part, (size_t)(p - part))) return false;
            if (!*p) return true;
            part = p + 1;
        }
    }
}

static const char *ec_upload_validate(const ec_ftp_account *account) {
    if (!ec_upload_host(account->server)) return "Enter an FTP server hostname or bracketed IPv6 address.";
    if (!ec_upload_port(account->port)) return "Enter a port from 1 to 65535, or leave it blank.";
    if ((account->password[0] && !account->username[0]) || strchr(account->username, ':') ||
        ec_upload_controls(account->username) || ec_upload_controls(account->password))
        return "Enter a username without colons and credentials without control characters.";
    if (!ec_upload_directory(account->directory)) return "Use a subdirectory without control characters or dot segments.";
    ec_host_stamp stamp;
    if (account->curl_path[0] && (!ec_upload_absolute(account->curl_path) || ec_upload_controls(account->curl_path) ||
                                  !ec_host_file_stamp(account->curl_path, &stamp)))
        return "Choose an existing curl executable by its absolute local path.";
    return NULL;
}

static char *ec_upload_escape_url(char *out, const char *text, size_t len, bool directory) {
    static const char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (ec_upload_alnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || (directory && c == '/')) {
            *out++ = (char)c;
        } else {
            *out++ = '%';
            *out++ = hex[c >> 4];
            *out++ = hex[c & 15];
        }
    }
    *out = 0;
    return out;
}

static char *ec_upload_url(const ec_ftp_account *account, const char *directory, const char *name) {
    size_t dir_len = strlen(directory), name_len = strlen(name);
    while (dir_len > 1 && directory[dir_len - 1] == '/') dir_len--;
    size_t cap = 16 + strlen(account->server) + strlen(account->port) + 3 * (dir_len + name_len);
    char *url = malloc(cap);
    if (!url) return NULL;
    int prefix = snprintf(url, cap, "ftp://%s%s%s/", account->server, account->port[0] ? ":" : "", account->port);
    char *end = ec_upload_escape_url(url + prefix, directory, dir_len, true);
    if (dir_len && end[-1] != '/') *end++ = '/';
    ec_upload_escape_url(end, name, name_len, false);
    return url;
}

static char *ec_upload_config_quote(char *out, const char *value) {
    for (; *value; value++) {
        if (*value == '\\' || *value == '"') *out++ = '\\';
        *out++ = *value;
    }
    return out;
}

static size_t ec_upload_config(char *out, const ec_ftp_account *account) {
    if (!account->username[0]) return 0;
    static const char prefix[] = "user = \"";
    memcpy(out, prefix, sizeof prefix - 1);
    char *end = ec_upload_config_quote(out + sizeof prefix - 1, account->username);
    *end++ = ':';
    end = ec_upload_config_quote(end, account->password);
    *end++ = '"';
    *end++ = '\n';
    return (size_t)(end - out);
}

static void ec_upload_fail(ec_upload_file *file, const char *reason) {
    file->result = EC_UPLOAD_FAILED;
    file->reason = reason;
}

static bool ec_upload_duplicate(const ec_uploads *u, size_t index) {
    for (size_t i = 0; i < u->count; i++) {
        if (i != index && u->files[i].included && u->files[i].path &&
            strcmp(u->files[i].name, u->files[index].name) == 0) return true;
    }
    return false;
}

static void ec_upload_snapshot(ec_app *a, size_t index) {
    ec_uploads *u = &a->uploads;
    ec_upload_file *file = &u->files[index];
    if (!file->path) { ec_upload_fail(file, "Save this file first"); return; }
    ec_document *d = ec_upload_document(a, file->serial);
    if (!d || !d->doc.path || strcmp(d->doc.path, file->path) != 0) {
        ec_upload_fail(file, "Document closed or renamed");
        return;
    }
    if (!file->name[0] || ec_upload_controls(file->name) || ec_upload_dot(file->name, strlen(file->name))) {
        ec_upload_fail(file, "Unsupported FTP filename");
        return;
    }
    if (ec_upload_duplicate(u, index)) { ec_upload_fail(file, "Duplicate destination filename"); return; }
    char name[32];
    snprintf(name, sizeof name, "upload-%d.bin", (int)index);
    file->snapshot = ec_path_join(u->temp_dir, name);
    size_t len = 0;
    char *text = file->snapshot ? ec_saved_text(d, &len) : NULL;
    if (!text) ec_upload_fail(file, "Out of memory preparing file");
    else if (!ec_doc_save_copy(&d->doc, text, len, file->snapshot, NULL, 0))
        ec_upload_fail(file, "Could not write encoded snapshot");
    free(text);
}

static void ec_upload_begin(ec_app *a) {
    ec_uploads *u = &a->uploads;
    u->error = ec_upload_validate(&u->account);
    if (!u->error && !ec_upload_directory(u->directory)) u->error = "Use a subdirectory without control characters or dot segments.";
    if (u->error) return;
    ec_upload_release_batch(u);
    if (u->temp_dir) { u->error = "The previous upload's temporary directory could not be removed."; return; }
    u->program = u->account.curl_path[0] ? ec_path_join("", u->account.curl_path) : ec_host_system_curl();
    if (!u->program) { u->error = "curl was not found. Set the absolute path in FTP Settings."; return; }
    u->temp_dir = ec_host_private_temp_dir();
    if (!u->temp_dir) {
        ec_upload_release_batch(u);
        u->error = "Could not create a private temporary directory for upload.";
        return;
    }
    /* Capture every selected document before launching any subprocess. Edits
     * and tab changes after this frame cannot affect the batch. */
    for (size_t i = 0; i < u->count; i++) {
        ec_upload_file *file = &u->files[i];
        file->result = EC_UPLOAD_READY;
        file->reason = NULL;
        file->curl_code = 0;
        if (file->included) ec_upload_snapshot(a, i);
    }
    u->next = 0;
    u->running = true;
}

static void ec_upload_start_child(ec_uploads *u, ec_upload_file *file) {
    char *url = ec_upload_url(&u->account, u->directory, file->name);
    if (!url) { ec_upload_fail(file, "Out of memory preparing destination"); return; }
    char config[2 * (sizeof u->account.username + sizeof u->account.password) + 16];
    size_t len = ec_upload_config(config, &u->account);
    const char *argv[] = {
        u->program, "--disable", "--silent", "--globoff", "--noproxy", "*", "--proto", "=ftp",
        "--connect-timeout", "15", "--max-time", "300", "--ftp-skip-pasv-ip",
        "--upload-file", file->snapshot, "--url", url, "--config", "-",
        u->account.plain ? NULL : "--ssl-reqd", NULL
    };
    /* Curl and server diagnostics can include credentials or unrelated data.
     * Only the numeric exit status is used. --disable must be argv[1]. */
    u->child = ec_tool_host_start(argv, u->temp_dir, EC_TOOL_FILTER, config, len, NULL, 0);
    ec_upload_wipe(config, sizeof config);
    free(url);
    if (u->child) file->result = EC_UPLOAD_SENDING;
    else ec_upload_fail(file, "Could not start curl");
}

void ec_uploads_pending(cui_ctx *ui, ec_app *a) {
    ec_uploads *u = &a->uploads;
    ec_remote_pending(ui, a);                       /* a listing, a download, or the upload of a Save */
    if (u->start) {
        u->start = false;
        if (u->open && !u->settings_open) ec_upload_begin(a);
    }
    if (!u->running) return;
    if (u->child) {
        unsigned long code = 0;
        if (!ec_tool_host_poll(u->child, NULL, NULL, &code)) {
            if (u->cancel && !u->stopping) {
                ec_tool_host_stop(u->child);
                u->stopping = true;
            }
            cui_request_wakeup(ui, 0.05f);
            return;
        }
        ec_tool_host_free(u->child);
        u->child = NULL;
        ec_upload_file *file = &u->files[u->next++];
        file->curl_code = code;
        file->result = !code ? EC_UPLOAD_OK : u->stopping ? EC_UPLOAD_CANCELED : EC_UPLOAD_FAILED;
        if (file->result == EC_UPLOAD_CANCELED) file->reason = "Canceled (remote file may exist)";
        u->stopping = false;
        ec_upload_drop_snapshot(file);
    }
    for (; u->next < u->count; u->next++) {
        ec_upload_file *file = &u->files[u->next];
        if (!file->included || file->result != EC_UPLOAD_READY) continue;
        if (u->cancel) file->result = EC_UPLOAD_CANCELED;
        else ec_upload_start_child(u, file);
        if (u->child) { cui_request_wakeup(ui, 0.05f); return; }
    }
    u->running = u->cancel = false;
    ec_upload_release_batch(u);
    if (u->temp_dir) u->error = "Could not remove the upload's temporary directory.";
}

static const char *ec_upload_status(const ec_upload_file *file, char *text, size_t cap) {
    if (!file->included) return "Excluded";
    switch (file->result) {
    case EC_UPLOAD_READY: return file->path ? "Ready" : "Save this file first";
    case EC_UPLOAD_SENDING: return "Uploading";
    case EC_UPLOAD_OK: return "Uploaded";
    case EC_UPLOAD_CANCELED: return file->reason ? file->reason : "Canceled";
    case EC_UPLOAD_FAILED:
        if (file->reason) return file->reason;
        switch (file->curl_code) {
        case 6: return "Server could not be found";
        case 7: return "Could not connect to server";
        case 25: return "Server rejected the upload";
        case 28: return "Connection or upload timed out";
        case 35: case 51: case 60: case 64: case 77: return "TLS connection or certificate failed";
        case 67: return "Server rejected the login";
        case 78: return "Remote path was unavailable";
        }
        snprintf(text, cap, "Upload failed (curl %lu)", file->curl_code);
        return text;
    }
    return "";
}

static void ec_ftp_settings_dialog(cui_ctx *ui, ec_uploads *u) {
    ec_ftp_account *draft = &u->draft;
    cui_dialog(ui, "FTP Settings", &u->settings_open, .width = 560) {
        cui_push_id_int(ui, (int)u->settings_generation);
        int changed = cui_input(ui, "upload description", draft->description, sizeof draft->description, .label = "Description", .width = CUI_FILL, .size = CUI_SIZE_SM);
        cui_row(ui, .gap = 8) {
            changed |= cui_input(ui, "upload server", draft->server, sizeof draft->server, .label = "FTP server", .placeholder = "Hostname", .width = CUI_FILL, .size = CUI_SIZE_SM, .autofocus = true, .select_all = true);
            changed |= cui_input(ui, "upload port", draft->port, sizeof draft->port, .label = "Port", .placeholder = "21", .width = (cui_size){ CUI_SIZE_FIXED, 80 }, .size = CUI_SIZE_SM);
        }
        cui_row(ui, .gap = 8) {
            changed |= cui_input(ui, "upload username", draft->username, sizeof draft->username, .label = "Username", .placeholder = "Anonymous", .width = CUI_FILL, .size = CUI_SIZE_SM);
            changed |= cui_input(ui, "upload password", draft->password, sizeof draft->password, .label = "Password", .password = true, .width = CUI_FILL, .size = CUI_SIZE_SM);
        }
        changed |= cui_input(ui, "upload default directory", draft->directory, sizeof draft->directory, .label = "Subdirectory", .placeholder = "Server login directory", .width = CUI_FILL, .size = CUI_SIZE_SM);
        changed |= cui_input(ui, "upload curl", draft->curl_path, sizeof draft->curl_path, .label = "curl executable", .placeholder = "System curl (or enter an absolute local path)", .width = CUI_FILL, .size = CUI_SIZE_SM);
        if (cui_checkbox(ui, "Allow plain FTP without encryption", &draft->plain)) u->settings_error = NULL;
        cui_muted(ui, "Uploads require curl and use verified TLS by default.");
        cui_muted(ui, "Settings and password are kept in memory for this session.");
        if (changed & CUI_CHANGED) u->settings_error = NULL;
        if (u->settings_error) cui_text(ui, u->settings_error, .color = CUI_COLOR_DANGER);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) u->settings_open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) {
                u->settings_error = ec_upload_validate(draft);
                if (!u->settings_error) {
                    u->account = *draft;
                    if (u->open) memcpy(u->directory, draft->directory, sizeof u->directory);
                    else if (u->remote.open && !u->remote.child && !u->remote.count)   /* nothing was listed yet: the dialog follows the account's directory */
                        memcpy(u->remote.directory, draft->directory, sizeof u->remote.directory);
                    u->error = NULL;
                    u->settings_open = false;
                }
            }
        }
        cui_pop_id(ui);
    }
    if (!u->settings_open) {
        ec_upload_wipe(draft->password, sizeof draft->password);
        u->upload_pressed = false;
    }
}

static bool ec_upload_button(cui_ctx *ui, ec_uploads *u, bool disabled) {
    bool click = cui_button(ui, "Upload", .variant = CUI_BUTTON_PRIMARY, .disabled = disabled);
    if (cui_mouse_clicked(ui, CUI_MOUSE_LEFT)) {
        cui_rect rect = cui_get_rect(ui, cui_make_id(ui, "Upload"));
        cui_vec2 mouse = cui_mouse_pos(ui);
        u->upload_pressed = !disabled && mouse.x >= rect.x && mouse.x < rect.x + rect.w &&
                            mouse.y >= rect.y && mouse.y < rect.y + rect.h;
    }
    /* Require a fresh pointer press and let CUI confirm release over the
     * button. Press and release can both arrive in the same frame. */
    if (cui_mouse_down(ui, CUI_MOUSE_LEFT)) return false;
    bool confirmed = !disabled && click && u->upload_pressed;
    u->upload_pressed = false;
    return confirmed;
}

/* the account as the FTP dialogs name it at their top */
static void ec_upload_summary(cui_ctx *ui, const ec_ftp_account *account) {
    char summary[440];
    if (!account->server[0]) {
        cui_text(ui, "Set an FTP server in Settings.");
        return;
    }
    if (account->description[0]) cui_text(ui, account->description, .nowrap = true, .width = CUI_FILL);
    snprintf(summary, sizeof summary, "%s:%s  |  %s", account->server,
             account->port[0] ? account->port : "21", account->plain ? "Plain FTP" : "Verified FTPS");
    cui_text(ui, summary, .nowrap = true, .width = CUI_FILL);
}

void ec_uploads_dialogs(cui_ctx *ui, ec_app *a) {
    ec_uploads *u = &a->uploads;
    if (!ec_uploads_dialog_open(a)) return;
    a->dialog_open = true;
    if (u->settings_open) { ec_ftp_settings_dialog(ui, u); return; }
    if (u->remote.open) { ec_remote_dialog(ui, a); return; }
    bool included = false;
    for (size_t i = 0; i < u->count; i++) if (u->files[i].included) { included = true; break; }
    cui_dialog(ui, "Upload Multiple", &u->open, .width = 600, .persistent = u->running, .no_close_button = u->running,
               .description = "Click a file to include or exclude it from this batch.") {
        cui_push_id_int(ui, (int)u->generation);
        ec_upload_summary(ui, &u->account);
        if (cui_input(ui, "upload directory", u->directory, sizeof u->directory, .label = "Subdirectory", .width = CUI_FILL,
                      .placeholder = "Server login directory", .disabled = u->running) & CUI_CHANGED) u->error = NULL;
        cui_label(ui, "Files to upload");
        int first = 0, last = -1;
        cui_virtual_list_begin(ui, "upload files", (int)u->count, 32, (cui_size){ CUI_SIZE_FIXED, 160 }, &first, &last);
        for (int i = first; i <= last && (size_t)i < u->count; i++) {
            ec_upload_file *file = &u->files[i];
            char status[80];
            cui_push_id_int(ui, i);
            if (cui_list_item(ui, file->name, .selected = file->included, .trailing = ec_upload_status(file, status, sizeof status)) && !u->running)
                file->included = !file->included;
            if (file->path) cui_tooltip(ui, file->path);
            cui_pop_id(ui);
        }
        cui_virtual_list_end(ui);
        if (u->error) cui_text(ui, u->error, .color = CUI_COLOR_DANGER);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Settings", .disabled = u->running)) ec_uploads_open_settings(a);
            if (u->running) {
                if (cui_button(ui, "Cancel Upload", .disabled = u->cancel)) u->cancel = true;
            } else if (cui_button(ui, "Close")) u->open = false;
            if (ec_upload_button(ui, u, u->running || u->settings_open || !included || !u->account.server[0])) u->start = true;
        }
        cui_pop_id(ui);
    }
    if (!u->open) ec_upload_clear_list(u);
    else if (u->start || u->cancel || u->settings_open) cui_request_wakeup(ui, 0);
}

/* --------------------------------------------------------- remote files ---- */
/* A document that is a file on an FTP server is edited as its local copy, in
 * a private folder of this session; File > Save writes the copy and uploads
 * it. Each transfer is a curl process of its own: a listing, a download, an
 * upload. No connection stays open between them. */

enum { EC_REMOTE_LISTING_MAX = 1 << 20 };   /* a listing is not read beyond this */
enum { EC_REMOTE_ADDRESS_MAX = 2400 };      /* room for "ftp://" and the server, the directory and the name, each byte escaped */

/* what curl said by its exit status */
static const char *ec_remote_reason(unsigned long code, char *text, size_t cap) {
    switch (code) {
    case 6: return "the server could not be found";
    case 7: return "could not connect to the server";
    case 9: case 67: return "the server rejected the login";
    case 19: case 78: return "the file is not on the server";
    case 23: return "there was no room for the file on this computer";
    case 25: return "the server rejected the upload";
    case 28: return "the connection or the transfer timed out";
    case 35: case 51: case 60: case 64: case 77: return "the TLS connection or the certificate failed";
    default: break;
    }
    snprintf(text, cap, "curl ended with status %lu", code);
    return text;
}

/* the error of the dialog and of the status line, put together once */
static const char *ec_remote_failed(ec_remote_state *r, const char *what, unsigned long code, char *text, size_t cap) {
    snprintf(r->why, sizeof r->why, "%s: %s.", what, ec_remote_reason(code, text, cap));
    return r->why;
}

/* `len` bytes of what a server sent, as UTF-8 text: as they are when they
 * already are, else read in the code page of this system */
static char *ec_remote_text(const char *s, size_t len) {
    char *copy;
    size_t out = 0;
    if (ec_utf8_valid(s, len)) {
        copy = (char *)malloc(len + 1);
        if (copy) { memcpy(copy, s, len); copy[len] = 0; }
        return copy;
    }
    return ec_tool_host_ansi(s, len, true, &out);
}

/* the next column of a line of a listing: past the blanks, past the word;
 * (size_t)-1 when nothing is left */
static size_t ec_remote_column(const char *line, size_t len, size_t at) {
    while (at < len && line[at] == ' ') at++;
    if (at >= len) return (size_t)-1;
    while (at < len && line[at] != ' ') at++;
    return at;
}

/* One line of the listing of a directory as the server wrote it (what curl
 * prints for a directory): the name of the entry, and whether it is a
 * directory. Unix-style lines have the name after the eighth column,
 * MS-DOS-style ones after the third; a line of any other kind is a name as it
 * stands. NULL for a line that is no entry. */
static char *ec_remote_line(const char *line, size_t len, bool *dir) {
    size_t at = 0, start = 0;
    int columns = 8;
    bool dos;
    *dir = false;
    if (len && line[len - 1] == '\r') len--;
    if (!len) return NULL;
    dos = len >= 6 && line[0] >= '0' && line[0] <= '9' && line[1] >= '0' && line[1] <= '9' && line[2] == '-' &&
          line[3] >= '0' && line[3] <= '9' && line[4] >= '0' && line[4] <= '9' && line[5] == '-';
    if (dos) columns = 3;                             /* 11-13-13  09:23AM       <DIR>          name */
    else *dir = line[0] == 'd';
    for (int i = 0; i < columns; i++) {
        while (at < len && line[at] == ' ') at++;
        start = at;
        at = ec_remote_column(line, len, at);
        if (at == (size_t)-1) {                       /* fewer columns than such a listing has */
            if (strncmp(line, "total ", 6) == 0) return NULL;
            return ec_remote_text(line, len);
        }
        if (dos && i == 2) *dir = at - start == 5 && strncmp(line + start, "<DIR>", 5) == 0;
    }
    while (at < len && line[at] == ' ') at++;
    if (at >= len) return NULL;
    return ec_remote_text(line + at, len - at);
}

static void ec_remote_entries_clear(ec_remote_state *r) {
    for (size_t i = 0; i < r->count; i++) free(r->entry[i].name);
    free(r->entry);
    r->entry = NULL;
    r->count = 0;
    r->selected = -1;
}

static void ec_remote_entries_parse(ec_remote_state *r) {
    const char *p = r->listing ? r->listing : "", *end = p + r->listed;
    ec_remote_entries_clear(r);
    while (p < end) {
        const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
        const char *e = nl ? nl : end;
        bool dir = false;
        char *name = ec_remote_line(p, (size_t)(e - p), &dir);
        ec_remote_entry *more;
        p = nl ? nl + 1 : end;
        if (!name) continue;
        more = strcmp(name, ".") && strcmp(name, "..") && !ec_upload_controls(name)
                   ? (ec_remote_entry *)realloc(r->entry, (r->count + 1) * sizeof *more) : NULL;
        if (more) {
            r->entry = more;
            r->entry[r->count].name = name;
            r->entry[r->count].dir = dir;
            r->count++;
        } else free(name);
    }
}

/* what curl prints of the listing, kept until it has ended */
static void ec_remote_output(void *user, const char *bytes, size_t len, bool diagnostic) {
    ec_remote_state *r = (ec_remote_state *)user;
    if (diagnostic) return;
    if (r->listed + len > EC_REMOTE_LISTING_MAX) len = r->listed < EC_REMOTE_LISTING_MAX ? EC_REMOTE_LISTING_MAX - r->listed : 0;
    if (!len) return;
    if (r->listed + len + 1 > r->listing_cap) {
        size_t cap = r->listing_cap ? r->listing_cap : 4096;
        char *bigger;
        while (cap < r->listed + len + 1) cap *= 2;
        bigger = (char *)realloc(r->listing, cap);
        if (!bigger) return;
        r->listing = bigger;
        r->listing_cap = cap;
    }
    memcpy(r->listing + r->listed, bytes, len);
    r->listed += len;
    r->listing[r->listed] = 0;
}

/* curl as the account names it, or the system's; NULL when there is none */
static char *ec_remote_program(const ec_ftp_account *account) {
    return account->curl_path[0] ? ec_path_join("", account->curl_path) : ec_host_system_curl();
}

/* the private folder of the local copies is there */
static bool ec_remote_folder(ec_app *a) {
    ec_remote_state *r = &a->uploads.remote;
    if (r->folder) return true;
    r->folder = ec_host_private_temp_dir();
    if (!r->folder) ec_app_statusf(a, "Could not make a private temporary folder for the files brought from the server.");
    return r->folder != NULL;
}

/* a curl process of the account's: its credentials go in through its standard input, never on the command line */
static struct ec_tool_process *ec_remote_start(ec_app *a, const ec_ftp_account *account, const char *const *argv) {
    ec_remote_state *r = &a->uploads.remote;
    char config[2 * (sizeof account->username + sizeof account->password) + 16];
    size_t len = ec_upload_config(config, account);
    struct ec_tool_process *child = ec_tool_host_start(argv, r->folder, EC_TOOL_FILTER, config, len, NULL, 0);
    ec_upload_wipe(config, sizeof config);
    return child;
}

/* "ftp://server:port/directory/name", without the credentials */
static void ec_remote_address(const ec_ftp_account *account, const char *directory, const char *name, char *out, size_t cap) {
    char *url = ec_upload_url(account, directory, name);
    snprintf(out, cap, "%s", url ? url : "");
    free(url);
}

void ec_remote_url(const ec_document *d, char *out, size_t cap) {
    out[0] = 0;
    if (d->remote) ec_remote_address(&d->remote->account, d->remote->directory, d->remote->name, out, cap);
}

/* the account and the subdirectory as the dialog gives them: NULL when they will do */
static const char *ec_remote_checked(const ec_uploads *u) {
    const char *error = ec_upload_validate(&u->account);
    if (!error && !ec_upload_directory(u->remote.directory)) error = "Use a subdirectory without control characters or dot segments.";
    return error;
}

/* a file name as it may be on the server: not empty, no path in it, no dot segment, no control character */
static bool ec_remote_named(const char *name) {
    return name[0] && !strchr(name, '/') && !strchr(name, '\\') && !ec_upload_controls(name) && !ec_upload_dot(name, strlen(name));
}

/* the document that is this remote file already, or -1 */
static int ec_remote_opened(const ec_app *a, const char *directory, const char *name) {
    const ec_ftp_account *account = &a->uploads.account;
    for (int i = 0; i < a->count; i++) {
        const ec_remote *info = a->docs[i].remote;
        if (info && strcmp(info->account.server, account->server) == 0 && strcmp(info->account.port, account->port) == 0 &&
            strcmp(info->account.username, account->username) == 0 && strcmp(info->directory, directory) == 0 && strcmp(info->name, name) == 0)
            return i;
    }
    return -1;
}

static void ec_remote_list(ec_app *a) {
    ec_uploads *u = &a->uploads;
    ec_remote_state *r = &u->remote;
    char *program = NULL, *url = NULL;
    r->error = ec_remote_checked(u);
    if (r->error || r->child) return;
    if (!ec_remote_folder(a)) { r->error = "Could not make the folder of the local copies."; return; }
    program = ec_remote_program(&u->account);
    url = program ? ec_upload_url(&u->account, r->directory, "") : NULL;
    if (!program) r->error = "curl was not found. Set its path in the FTP settings.";
    else if (!url) r->error = "Out of memory.";
    else {
        const char *argv[] = { program, "--disable", "--silent", "--globoff", "--noproxy", "*", "--proto", "=ftp",
                               "--connect-timeout", "15", "--max-time", "60", "--ftp-skip-pasv-ip", "--url", url, "--config", "-",
                               u->account.plain ? NULL : "--ssl-reqd", NULL };
        r->child = ec_remote_start(a, &u->account, argv);
        if (r->child) {
            r->job = EC_REMOTE_JOB_LISTING;
            r->cancel = r->stopping = false;
            r->listed = 0;
            ec_remote_entries_clear(r);
            snprintf(r->note, sizeof r->note, "Listing %.140s...", url);
        } else r->error = "Could not start curl.";
    }
    free(program);
    free(url);
}

/* the directory above the one listed: the part before the last slash */
static void ec_remote_up(ec_app *a) {
    ec_remote_state *r = &a->uploads.remote;
    size_t n = strlen(r->directory);
    while (n && r->directory[n - 1] == '/') n--;
    while (n && r->directory[n - 1] != '/') n--;
    if (n) n--;                                    /* and past the slash before it */
    r->directory[n] = 0;
    r->error = NULL;
    ec_remote_list(a);
}

/* a folder of the local copies' folder, for the copy number `number`; NULL when it could not be made */
static char *ec_remote_copy_folder(ec_app *a, unsigned number) {
    ec_remote_state *r = &a->uploads.remote;
    char text[16];
    char *sub;
    if (!ec_remote_folder(a)) return NULL;
    snprintf(text, sizeof text, "%u", number);
    sub = ec_path_join(r->folder, text);
    if (sub && !ec_host_make_dir(sub)) { free(sub); return NULL; }
    return sub;
}

/* the copy a download brought, and its folder, when nothing was opened from them: gone */
static void ec_remote_drop_download(ec_remote_state *r) {
    if (r->target) ec_host_remove(r->target);
    if (r->target_folder) ec_host_remove_dir(r->target_folder);
    free(r->target);
    free(r->target_folder);
    r->target = r->target_folder = NULL;
}

/* Takes ownership of the path even when the allocation fails. */
static ec_remote *ec_remote_create(ec_app *a, char *copy) {
    ec_remote *info = (ec_remote *)calloc(1, sizeof *info);
    if (!info) { free(copy); return NULL; }
    info->account = a->uploads.account;
    snprintf(info->directory, sizeof info->directory, "%s", a->uploads.remote.directory);
    snprintf(info->name, sizeof info->name, "%s", a->uploads.remote.name);
    info->copy = copy;
    return info;
}

static void ec_remote_free(ec_remote *info) {
    char *folder;
    if (!info) return;
    if (info->copy) {
        folder = ec_path_parent(info->copy);        /* the folder was made for this copy alone */
        ec_host_remove(info->copy);
        if (folder) ec_host_remove_dir(folder);
        free(folder);
    }
    free(info->copy);
    ec_upload_wipe(info->account.password, sizeof info->account.password);
    free(info);
}

void ec_remote_release(ec_app *a, ec_document *d) {
    (void)a;
    ec_remote_free(d->remote);
    d->remote = NULL;
}

static void ec_remote_download(ec_app *a) {
    ec_uploads *u = &a->uploads;
    ec_remote_state *r = &u->remote;
    char *program = NULL, *url = NULL, *sub = NULL, *target = NULL;
    int open;
    if (r->child) return;
    if (!ec_remote_named(r->name)) { r->error = "Give the name of the file on the server, or choose it from the list."; return; }
    r->error = ec_remote_checked(u);
    if (r->error) return;
    open = ec_remote_opened(a, r->directory, r->name);
    if (open >= 0) {                                /* it is open already: it is shown */
        ec_app_activate(a, open);
        r->error = NULL;
        snprintf(r->note, sizeof r->note, "It is open already.");
        if (r->close_after) r->open = false;
        return;
    }
    ec_remote_drop_download(r);
    sub = ec_remote_copy_folder(a, r->copies + 1);
    program = sub ? ec_remote_program(&u->account) : NULL;
    url = program ? ec_upload_url(&u->account, r->directory, r->name) : NULL;
    target = url ? ec_path_join(sub, r->name) : NULL;
    if (!target) r->error = !sub ? "The folder for the local copy could not be made." : !program ? "curl was not found. Set its path in the FTP settings." : "Out of memory.";
    else {
        const char *argv[] = { program, "--disable", "--silent", "--globoff", "--noproxy", "*", "--proto", "=ftp",
                               "--connect-timeout", "15", "--max-time", "300", "--ftp-skip-pasv-ip",
                               "--output", target, "--url", url, "--config", "-", u->account.plain ? NULL : "--ssl-reqd", NULL };
        r->child = ec_remote_start(a, &u->account, argv);
        if (!r->child) { r->error = "Could not start curl."; free(target); }
        else {
            r->target = target;
            r->target_folder = sub;
            sub = target = NULL;
            r->copies++;
            r->job = EC_REMOTE_JOB_DOWNLOAD;
            r->cancel = r->stopping = false;
            r->error = NULL;
            snprintf(r->note, sizeof r->note, "Downloading %.140s...", url);
        }
    }
    free(target);
    free(sub);
    free(program);
    free(url);
}

/* the listing came down: the list shows it */
static void ec_remote_listed(ec_app *a, unsigned long code, bool cancel, char *text) {
    ec_remote_state *r = &a->uploads.remote;
    if (code) {
        r->error = cancel ? "Canceled." : ec_remote_failed(r, "The directory could not be listed", code, text, 96);
        ec_app_statusf(a, "%s", r->error);
        return;
    }
    ec_remote_entries_parse(r);
    if (!r->count) snprintf(r->note, sizeof r->note, "The directory is empty.");
    else snprintf(r->note, sizeof r->note, r->count == 1 ? "1 entry." : "%lu entries.", (unsigned long)r->count);
}

/* the file came down: it is opened as a document of the server's */
static void ec_remote_downloaded(ec_app *a, unsigned long code, bool cancel, char *text) {
    ec_remote_state *r = &a->uploads.remote;
    char address[EC_REMOTE_ADDRESS_MAX], err[160];
    ec_enc enc = r->encoding > 0 && r->encoding <= EC_ENCODING_CHOICES ? ec_encoding_choices[r->encoding - 1] : (ec_enc)-1;
    ec_document *d;
    if (code) {
        r->error = cancel ? "Canceled." : ec_remote_failed(r, "The file could not be downloaded", code, text, 96);
        ec_app_statusf(a, "%s", r->error);
        ec_remote_drop_download(r);
        return;
    }
    err[0] = 0;
    if (!ec_app_open_as(a, r->target, enc, err, sizeof err)) {
        snprintf(r->why, sizeof r->why, "The file came down, but could not be opened: %s", err[0] ? err : "not enough memory");
        r->error = r->why;
        ec_app_statusf(a, "%s", r->why);
        ec_remote_drop_download(r);
        return;
    }
    d = &a->docs[a->active];
    ec_remote_free(d->remote);
    d->remote = ec_remote_create(a, r->target);
    r->target = NULL;
    free(r->target_folder);
    r->target_folder = NULL;
    if (d->remote) ec_remote_address(&d->remote->account, d->remote->directory, d->remote->name, address, sizeof address);
    ec_app_statusf(a, "Opened %s", d->remote ? address : r->name);
    r->error = NULL;
    snprintf(r->note, sizeof r->note, "Opened %s.", r->name);
    if (r->close_after) r->open = false;
}

/* Save As Remote was asked for: the document shown takes the local copy, and
 * the upload follows from the save (the start of a frame: no interface is being drawn) */
static void ec_remote_become(ec_app *a, ec_document *d) {
    ec_uploads *u = &a->uploads;
    ec_remote_state *r = &u->remote;
    char *sub = NULL, *copy = NULL;
    if (r->child) return;
    if (ec_remote_save_pending(a, d)) { r->error = "Wait for the current save to finish."; return; }
    if (!ec_remote_named(r->name)) { r->error = "Give the name the file has on the server."; return; }
    int opened = ec_remote_opened(a, r->directory, r->name);
    if (opened >= 0 && &a->docs[opened] != d) { r->error = "That file is open in another tab."; return; }
    r->error = ec_remote_checked(u);
    if (r->error) return;
    sub = ec_remote_copy_folder(a, r->copies + 1);
    copy = sub ? ec_path_join(sub, r->name) : NULL;
    ec_remote *next = copy ? ec_remote_create(a, copy) : NULL;
    if (!next) {
        r->error = sub ? "Out of memory." : "The folder for the local copy could not be made.";
        if (sub) ec_host_remove_dir(sub);
    } else {
        ec_remote *previous = d->remote;
        d->remote = next;
        bool started = ec_app_save_to(a, (int)(d - a->docs), next->copy);
        /* A launch failure after writing the new copy leaves a retryable tab.
         * A local write failure must instead preserve the old path and account. */
        if (d->doc.path && strcmp(d->doc.path, next->copy) == 0) {
            ec_remote_free(previous);
            r->copies++;
            r->error = started ? NULL : "Upload could not start. Retry Save or save a local file.";
            if (started && r->close_after) r->open = false;
        } else {
            d->remote = previous;
            ec_remote_free(next);
            r->error = "The document could not be written as its local copy.";
        }
    }
    free(sub);
}

static void ec_remote_pending(cui_ctx *ui, ec_app *a) {
    ec_uploads *u = &a->uploads;
    ec_remote_state *r = &u->remote;
    char text[96];
    if (r->save_asked) {
        ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
        r->save_asked = false;
        if (d) ec_remote_become(a, d);
    }
    if (r->child) {
        unsigned long code = 0;
        if (!ec_tool_host_poll(r->child, r->job == EC_REMOTE_JOB_LISTING ? ec_remote_output : NULL, r, &code)) {
            if (r->cancel && !r->stopping) { ec_tool_host_stop(r->child); r->stopping = true; }
            cui_request_wakeup(ui, 0.05f);
        } else {
            int job = r->job;
            bool cancel = r->cancel;
            ec_tool_host_free(r->child);
            r->child = NULL;
            r->job = EC_REMOTE_JOB_NONE;
            r->cancel = r->stopping = false;
            r->note[0] = 0;
            if (job == EC_REMOTE_JOB_LISTING) ec_remote_listed(a, code, cancel, text);
            else ec_remote_downloaded(a, code, cancel, text);
        }
    }
    for (int i = 0; i < EC_REMOTE_JOBS_MAX; i++) {  /* the uploads of Saves */
        ec_remote_save *save = &r->saves[i];
        unsigned long code = 0;
        if (!save->child) continue;
        if (!ec_tool_host_poll(save->child, NULL, NULL, &code)) { cui_request_wakeup(ui, 0.05f); continue; }
        ec_tool_host_free(save->child);
        save->child = NULL;
        ec_document *d = ec_upload_document(a, save->serial);
        if (code || save->stopping) {
            if (d && d->remote) d->doc.modified = true;
            ec_app_statusf(a, "%s was saved on this computer, but not on the server: %s.", save->name,
                           save->stopping ? "canceled" : ec_remote_reason(code, text, sizeof text));
        } else if (d && d->remote && d->doc.edit_seq == save->edit_seq &&
                   (int)d->doc.enc == save->encoding && (int)d->doc.eol == save->eol) {
            ec_doc_mark_saved(&d->doc);
            d->doc.modified = false;
            ec_app_statusf(a, "Saved %s to %s.", save->name, save->url);
        } else ec_app_statusf(a, "Uploaded %s. Later changes are still unsaved.", save->name);
        ec_host_remove(save->snapshot);
        free(save->snapshot);
        free(save->url);
        free(save->name);
        save->snapshot = save->url = save->name = NULL;
        save->stopping = false;
    }
}

/* the transfers going on are stopped; when the application ends, what they used is let go of too */
static void ec_remote_stop_everything(ec_app *a, bool freeing) {
    ec_remote_state *r = &a->uploads.remote;
    if (r->child) {
        ec_tool_host_stop(r->child);
        if (freeing) { ec_tool_host_free(r->child); r->child = NULL; }
    }
    for (int i = 0; i < EC_REMOTE_JOBS_MAX; i++) {
        ec_remote_save *save = &r->saves[i];
        if (!save->child) continue;
        ec_tool_host_stop(save->child);
        save->stopping = true;
        if (!freeing) continue;
        ec_tool_host_free(save->child);
        save->child = NULL;
        ec_host_remove(save->snapshot);
        free(save->snapshot);
        free(save->url);
        free(save->name);
        save->snapshot = save->url = save->name = NULL;
    }
    if (!freeing) return;
    ec_remote_entries_clear(r);
    free(r->listing);
    ec_remote_drop_download(r);
    if (r->folder) ec_host_remove_dir(r->folder);
    free(r->folder);
    r->listing = r->folder = NULL;
    r->listing_cap = r->listed = 0;
}

static void ec_remote_dialog(cui_ctx *ui, ec_app *a) {
    ec_uploads *u = &a->uploads;
    ec_remote_state *r = &u->remote;
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    bool busy = r->child != NULL;
    int first = 0, last = -1;
    cui_dialog(ui, r->saving ? "Save As Remote File" : "Open Remote File", &r->open, .width = 640, .persistent = busy, .no_close_button = busy) {
        cui_push_id_int(ui, (int)r->generation);
        ec_upload_summary(ui, &u->account);
        cui_row(ui, .gap = 8) {
            int changed = cui_input(ui, "remote directory", r->directory, sizeof r->directory, .label = "Subdirectory", .placeholder = "Server login directory",
                                    .width = CUI_FILL, .disabled = busy);
            if (changed & CUI_CHANGED) r->error = NULL;
            if (cui_button(ui, "Up", .disabled = busy || !r->directory[0])) ec_remote_up(a);
            if (cui_button(ui, "Connect", .disabled = busy)) ec_remote_list(a);
        }
        cui_label(ui, "Files");
        cui_virtual_list_begin(ui, "remote files", (int)r->count, 30, (cui_size){ CUI_SIZE_FIXED, 150 }, &first, &last);   /* five rows: the dialog has to fit a small window */
        for (int i = first > 0 ? first : 0; i < (int)r->count && i <= last; i++) {
            char title[320];
            snprintf(title, sizeof title, "%.300s%s", r->entry[i].name, r->entry[i].dir ? "/" : "");
            if (!cui_list_item(ui, title, .selected = i == r->selected) || busy) continue;
            if (!r->entry[i].dir) {                 /* chosen: its name is the file name */
                r->selected = i;
                snprintf(r->name, sizeof r->name, "%s", r->entry[i].name);
                r->error = NULL;
            } else {                                /* a directory: it is listed */
                size_t n = strlen(r->directory);
                if (n + 1 + strlen(r->entry[i].name) < sizeof r->directory) {
                    if (n && r->directory[n - 1] != '/') r->directory[n++] = '/';
                    snprintf(r->directory + n, sizeof r->directory - n, "%s", r->entry[i].name);
                    ec_remote_list(a);
                }
                break;                              /* the entries there were are let go of */
            }
        }
        cui_virtual_list_end(ui);
        int named = cui_input(ui, "remote name", r->name, sizeof r->name, .label = "File name", .width = CUI_FILL, .disabled = busy);
        if (named & CUI_CHANGED) { r->error = NULL; r->selected = -1; }
        if (!r->saving) {
            const char *encodings[EC_ENCODING_CHOICES + 1];
            encodings[0] = "Automatic";
            for (int i = 0; i < EC_ENCODING_CHOICES; i++) encodings[i + 1] = ec_enc_name(ec_encoding_choices[i]);
            cui_select(ui, "remote encoding", encodings, EC_ENCODING_CHOICES + 1, &r->encoding, .label = "Encoding", .width = CUI_FILL);
        }
        cui_checkbox(ui, "Close dialog box after transfer", &r->close_after);
        if (r->error) cui_text(ui, r->error, .color = CUI_COLOR_DANGER);
        else if (r->note[0]) cui_text(ui, r->note, .color = CUI_COLOR_TEXT_MUTED);
        cui_dialog_footer(ui) {
            if (busy) { if (cui_button(ui, "Cancel Transfer", .disabled = r->cancel)) r->cancel = true; }
            if (cui_button(ui, "Setting", .disabled = busy)) ec_uploads_open_settings(a);
            if (!busy && cui_button(ui, "Close")) r->open = false;
            if (cui_button(ui, r->saving ? "Save" : "Open", .variant = CUI_BUTTON_PRIMARY, .disabled = busy || (r->saving && !d))) {
                if (r->saving) r->save_asked = true;  /* the document changes: when the next frame begins */
                else ec_remote_download(a);
            }
        }
        cui_pop_id(ui);
    }
    if (r->open && (busy || r->save_asked)) cui_request_wakeup(ui, 0);
}

void ec_uploads_open_remote(ec_app *a, bool saving) {
    ec_uploads *u = &a->uploads;
    ec_remote_state *r = &u->remote;
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    if (r->open || u->open || u->settings_open || u->running) return;
    if (saving && d && ec_remote_save_pending(a, d)) return;
    if (saving && !d) { ec_app_statusf(a, "There is no document to save on the server."); return; }
    r->saving = saving;
    r->generation++;
    r->error = NULL;
    r->note[0] = 0;
    r->name[0] = 0;
    ec_remote_entries_clear(r);
    snprintf(r->directory, sizeof r->directory, "%s", u->account.directory);
    r->close_after = true;
    r->save_asked = false;
    r->open = true;
}

void ec_uploads_disconnect(ec_app *a) {
    ec_uploads *u = &a->uploads;
    ec_remote_state *r = &u->remote;
    bool going = u->running;
    if (u->running) u->cancel = true;
    if (r->child) { r->cancel = r->stopping = true; ec_tool_host_stop(r->child); going = true; }
    for (int i = 0; i < EC_REMOTE_JOBS_MAX; i++) {
        ec_remote_save *save = &r->saves[i];
        if (!save->child) continue;
        save->stopping = true;
        ec_tool_host_stop(save->child);
        going = true;
    }
    ec_app_statusf(a, "%s", going ? "Disconnected: the transfers going on are stopped. No connection is kept open between transfers."
                                  : "There is no FTP connection to close: each transfer opens its own, and closes it.");
}

bool ec_uploads_remote_busy(const ec_app *a) {
    const ec_remote_state *r = &a->uploads.remote;
    if (r->child) return true;
    for (int i = 0; i < EC_REMOTE_JOBS_MAX; i++) if (r->saves[i].child) return true;
    return false;
}

bool ec_remote_save_pending(ec_app *a, const ec_document *d) {
    for (int i = 0; i < EC_REMOTE_JOBS_MAX; i++) {
        const ec_remote_save *save = &a->uploads.remote.saves[i];
        if (save->child && (!d || d->serial == save->serial)) {
            ec_app_statusf(a, "Upload in progress. Wait or use FTP > Disconnect, then try again. File: %s", save->name);
            return true;
        }
    }
    return false;
}

bool ec_uploads_save_remote(ec_app *a, ec_document *d, const char *text, size_t len) {
    ec_uploads *u = &a->uploads;
    ec_remote_state *r = &u->remote;
    const ec_remote *info = d->remote;
    ec_remote_save *save = NULL;
    const char *error;
    char *name = NULL, *program = NULL, *url = NULL, *snapshot = NULL, number[32];
    int slot;
    if (!info || !info->copy || !d->doc.path) return false;
    for (slot = 0; slot < EC_REMOTE_JOBS_MAX; slot++) if (!r->saves[slot].child) { save = &r->saves[slot]; break; }
    if (!save) { ec_app_statusf(a, "%s was saved on this computer. Too many uploads go on to start another: save again when one has ended.", info->name); return false; }
    error = ec_upload_validate(&info->account);
    if (error) { ec_app_statusf(a, "%s was saved on this computer, not on the server: %s", info->name, error); return false; }
    if (!ec_remote_folder(a)) { ec_app_statusf(a, "%s was saved on this computer, not on the server.", info->name); return false; }
    snprintf(number, sizeof number, "save-%d.tmp", slot);
    snapshot = ec_path_join(r->folder, number);
    name = ec_path_join("", info->name);
    program = ec_remote_program(&info->account);
    url = ec_upload_url(&info->account, info->directory, info->name);
    bool ok = name && program && url && snapshot && ec_doc_save_copy(&d->doc, text, len, snapshot, NULL, 0);
    if (ok) {                                       /* the copy may change while the upload goes on: what was saved is uploaded */
        const char *argv[] = { program, "--disable", "--silent", "--globoff", "--noproxy", "*", "--proto", "=ftp",
                               "--connect-timeout", "15", "--max-time", "300", "--ftp-skip-pasv-ip", "--upload-file", snapshot,
                               "--url", url, "--config", "-", info->account.plain ? NULL : "--ssl-reqd", NULL };
        save->child = ec_remote_start(a, &info->account, argv);
        ok = save->child != NULL;
    }
    if (ok) {
        save->snapshot = snapshot;
        save->url = url;
        save->name = name;
        save->serial = d->serial;
        save->edit_seq = d->doc.edit_seq;
        save->encoding = (int)d->doc.enc;
        save->eol = (int)d->doc.eol;
        save->stopping = false;
        ec_app_statusf(a, "Saving %s to %s...", info->name, url);
    } else {
        if (snapshot) ec_host_remove(snapshot);
        ec_app_statusf(a, "%s was saved on this computer, not on the server: %s", info->name, program ? "the upload could not be started" : "curl was not found. Set its path in the FTP settings.");
    }
    free(program);
    if (!ok) { free(snapshot); free(url); free(name); }
    return ok;
}
