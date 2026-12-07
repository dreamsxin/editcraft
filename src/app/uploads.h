#ifndef EC_UPLOADS_H
#define EC_UPLOADS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ec_app;
struct cui_ctx;
struct ec_tool_process;

typedef struct ec_ftp_account {
    char description[128], server[256], port[8], username[256], password[256];
    char directory[512], curl_path[1024];
    bool plain;
} ec_ftp_account;

typedef enum ec_upload_result {
    EC_UPLOAD_READY, EC_UPLOAD_SENDING, EC_UPLOAD_OK, EC_UPLOAD_FAILED, EC_UPLOAD_CANCELED
} ec_upload_result;

typedef struct ec_upload_file {
    uint64_t serial;
    char *path, *name, *snapshot;
    const char *reason;
    unsigned long curl_code;
    ec_upload_result result;
    bool included;
} ec_upload_file;

typedef struct ec_uploads {
    ec_ftp_account account, draft;
    ec_upload_file *files;
    size_t count, next;
    struct ec_tool_process *child;
    char *temp_dir, *program;
    char directory[512];
    const char *error, *settings_error;
    unsigned generation, settings_generation;
    bool open, settings_open, start, cancel, stopping, running, upload_pressed;
} ec_uploads;

void ec_uploads_free(struct ec_app *a);
void ec_uploads_open_current(struct ec_app *a);
void ec_uploads_open_all(struct ec_app *a);
void ec_uploads_open_selected(struct ec_app *a, const uint64_t *serials, size_t count);
void ec_uploads_open_settings(struct ec_app *a);
bool ec_uploads_dialog_open(const struct ec_app *a);
void ec_uploads_pending(struct cui_ctx *ui, struct ec_app *a);
void ec_uploads_dialogs(struct cui_ctx *ui, struct ec_app *a);

#endif
