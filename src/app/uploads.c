#include "app/app.h"
#include "app/uploads.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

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
    ec_upload_clear_list(u);
    ec_upload_wipe(u->account.password, sizeof u->account.password);
    ec_upload_wipe(u->draft.password, sizeof u->draft.password);
    memset(u, 0, sizeof *u);
}

/* A NULL selection means all documents. Entries retain their original names
 * and serials so closing or renaming a tab cannot silently change the batch. */
static void ec_upload_open(ec_app *a, const uint64_t *serials, size_t count) {
    ec_uploads *u = &a->uploads;
    if (u->running || u->open || u->settings_open) return;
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
    if (u->settings_open || u->running || u->start) return;
    u->draft = u->account;
    u->settings_error = NULL;
    u->settings_generation++;
    u->settings_open = true;
}

bool ec_uploads_dialog_open(const ec_app *a) {
    return a->uploads.open || a->uploads.settings_open;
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

void ec_uploads_dialogs(cui_ctx *ui, ec_app *a) {
    ec_uploads *u = &a->uploads;
    if (!ec_uploads_dialog_open(a)) return;
    a->dialog_open = true;
    if (u->settings_open) { ec_ftp_settings_dialog(ui, u); return; }
    bool included = false;
    for (size_t i = 0; i < u->count; i++) if (u->files[i].included) { included = true; break; }
    cui_dialog(ui, "Upload Multiple", &u->open, .width = 600, .persistent = u->running, .no_close_button = u->running,
               .description = "Click a file to include or exclude it from this batch.") {
        cui_push_id_int(ui, (int)u->generation);
        if (u->account.server[0]) {
            char summary[440];
            if (u->account.description[0])
                cui_text(ui, u->account.description, .nowrap = true, .width = CUI_FILL);
            snprintf(summary, sizeof summary, "%s:%s  |  %s", u->account.server,
                     u->account.port[0] ? u->account.port : "21", u->account.plain ? "Plain FTP" : "Verified FTPS");
            cui_text(ui, summary, .nowrap = true, .width = CUI_FILL);
        } else cui_text(ui, "Set an FTP server in Settings.");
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
