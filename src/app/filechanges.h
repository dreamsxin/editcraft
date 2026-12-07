/* Preferences > File: checks on save and activation (filechanges.c). */
#ifndef EC_FILECHANGES_H
#define EC_FILECHANGES_H

#include "app/host.h"
#include "app/workspace.h"   /* EC_PATH_MAX */

#include <stdint.h>

struct ec_app;
struct ec_document;

typedef struct ec_filechange_options {
    bool check_save, check_activate, lock_check, auto_reload, check_delete;
} ec_filechange_options;

typedef enum ec_filechange_presence {
    EC_FILECHANGE_UNAVAILABLE = 0, EC_FILECHANGE_PRESENT, EC_FILECHANGE_MISSING
} ec_filechange_presence;

typedef struct ec_filechange_sample {
    ec_filechange_presence presence;
    ec_host_stamp stamp;
} ec_filechange_sample;

/* A timed Log File Watch check has a separate sample. The baseline here is
 * the version the buffer was loaded from or last saved to. The notice only
 * remembers a version already reported on activation. */
typedef struct ec_filechange_document {
    ec_filechange_sample baseline, noticed;
} ec_filechange_document;

typedef bool (*ec_filechange_write_fn)(struct ec_app *a, int index, const char *path);

typedef enum ec_filechange_question {
    EC_FILECHANGE_NONE = 0, EC_FILECHANGE_RELOAD, EC_FILECHANGE_DELETED,
    EC_FILECHANGE_OVERWRITE, EC_FILECHANGE_EXISTING, EC_FILECHANGE_RECREATE
} ec_filechange_question;

typedef struct ec_filechange_app {
    uint64_t active_serial, question_serial;
    bool focused, scan_all;
    ec_filechange_question question;
    bool accepted;
    unsigned generation;
    ec_filechange_sample observed;
    ec_filechange_write_fn write;
    char target[EC_PATH_MAX];
} ec_filechange_app;

/* An optional, non-blocking lock is held only while the stamp is read. An
 * inaccessible or sharing-busy file is distinguished from a missing file. */
ec_filechange_sample ec_host_filechange_probe(const char *path, bool lock);
bool ec_host_filechange_same_path(const char *a, const char *b);

/* After successfully saving a document. Also usable for a freshly attached
 * disk document when its pre-read sample is unavailable to the caller. */
void ec_filechanges_document_stamp(struct ec_document *d);

/* The preferred load/reload hook: record a sample taken before reading the
 * file. If another writer races with the read, a later check can detect it. */
void ec_filechanges_set_baseline(struct ec_document *d, ec_filechange_sample baseline);

/* Before writing to path, with no prior rebinding of the document's path.
 * False means do not write now. A direct Save, Save As or Save Copy As passes
 * its raw write callback to continue next frame if the user confirms. A batch
 * save passes NULL so a conflict stops the batch and leaves its buffer open. */
bool ec_filechanges_before_save(struct ec_app *a, int index, const char *path, ec_filechange_write_fn resume);

/* Before an operation that could discard this buffer. A deleted, formerly
 * clean file must be treated as a modified buffer in the usual close prompt. */
void ec_filechanges_preserve_missing(struct ec_app *a, int index);

/* The input hook only records window focus, then lets CUI process the event. */
void ec_filechanges_focus(struct ec_app *a, bool focused);

/* Run before building the frame. may_activate is false while menus, other
 * questions, or dialogs are open. A pending answer is handled independently. */
void ec_filechanges_pending(cui_ctx *ui, struct ec_app *a, bool may_activate);
bool ec_filechanges_dialog_open(const struct ec_app *a);
void ec_filechanges_dialog(cui_ctx *ui, struct ec_app *a);

#endif
