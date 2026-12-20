#ifndef EC_UPLOADS_H
#define EC_UPLOADS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ec_app;
struct cui_ctx;
struct ec_tool_process;
struct ec_document;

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

/* A document that is a file on an FTP server, opened by Open Remote or saved
 * by Save As Remote: what is edited is its local copy; File > Save writes the
 * copy and uploads it (uploads.c). */
typedef struct ec_remote {
    ec_ftp_account account;          /* as the account was when the document became remote: the password stays until the document is a remote one no longer */
    char directory[512], name[256];
    char *copy;                      /* the local copy, in a private folder of this session */
} ec_remote;

enum { EC_REMOTE_JOB_NONE = 0, EC_REMOTE_JOB_LISTING, EC_REMOTE_JOB_DOWNLOAD };
enum { EC_REMOTE_JOBS_MAX = 8 };     /* the uploads of Saves that can go on at once */

typedef struct ec_remote_entry {
    char *name;
    bool dir;
} ec_remote_entry;

/* the upload of a Save: a snapshot of the local copy goes to the server */
typedef struct ec_remote_save {
    struct ec_tool_process *child;
    char *snapshot;                  /* the text as it was saved, uploaded in place of the copy that may change meanwhile */
    char *url, *name;
    uint64_t serial, edit_seq;       /* the tab may move or be edited before curl finishes */
    int encoding, eol;
    bool stopping;
} ec_remote_save;

/* FTP > Open Remote and Save As Remote: their dialog, the listing it shows, a
 * download going on, and the uploads of Saves. */
typedef struct ec_remote_state {
    bool open, saving;               /* the dialog is open; it saves the document shown (Save As Remote) or opens a file */
    unsigned generation;
    char directory[512];             /* the subdirectory listed, or to list */
    char name[256];                  /* File name */
    bool close_after;                /* Close dialog box after transfer */
    int encoding;                    /* Open Remote: 0 reads the file as its type says (and as its BOM says); else ec_encoding_choices[encoding - 1] */
    ec_remote_entry *entry;
    size_t count;
    int selected;
    char *listing;                   /* what curl brought of the directory, until it has ended */
    size_t listed, listing_cap;
    char note[160];
    const char *error;
    char why[200];                   /* the error of a transfer, as it was put together */
    char *folder;                    /* the private folder of the local copies */
    unsigned copies;                 /* how many were begun: each has a folder of its own in it */
    struct ec_tool_process *child;
    int job;
    bool cancel, stopping;
    char *target, *target_folder;    /* where a download goes, and its folder (gone again when nothing is opened from it) */
    bool save_asked;                 /* Save was pressed: the document becomes remote when the next frame begins */
    ec_remote_save saves[EC_REMOTE_JOBS_MAX];
} ec_remote_state;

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
    ec_remote_state remote;
} ec_uploads;

void ec_uploads_free(struct ec_app *a);
void ec_uploads_open_current(struct ec_app *a);
void ec_uploads_open_all(struct ec_app *a);
void ec_uploads_open_selected(struct ec_app *a, const uint64_t *serials, size_t count);
void ec_uploads_open_settings(struct ec_app *a);
bool ec_uploads_dialog_open(const struct ec_app *a);
void ec_uploads_pending(struct cui_ctx *ui, struct ec_app *a);
void ec_uploads_dialogs(struct cui_ctx *ui, struct ec_app *a);

/* FTP > Open Remote, and Save As Remote: their dialog. */
void ec_uploads_open_remote(struct ec_app *a, bool saving);
/* FTP > Disconnect: the transfers going on are stopped. No connection is kept
 * open between transfers: each is a curl process of its own. */
void ec_uploads_disconnect(struct ec_app *a);
bool ec_uploads_remote_busy(const struct ec_app *a);          /* a listing, a download or the upload of a Save is going on */
/* A NULL document checks all tabs. Destructive operations must wait for the result. */
bool ec_remote_save_pending(struct ec_app *a, const struct ec_document *d);
/* Queue the exact text passed to the local save, in the document's encoding. */
bool ec_uploads_save_remote(struct ec_app *a, struct ec_document *d, const char *text, size_t len);
/* The document is a remote one no longer (Save As to a file of the disk, or
 * it closes): its copy goes, and the password with it. */
void ec_remote_release(struct ec_app *a, struct ec_document *d);
/* "ftp://server:port/directory/name" of a remote document, as the title shows it */
void ec_remote_url(const struct ec_document *d, char *out, size_t cap);

#endif
