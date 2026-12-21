/* Ordinary file change checks run on save and activation. Log File Watch
 * can acknowledge a disk version while a dirty buffer is still based on an
 * older one, so its observation must never authorize an ordinary save. */
#include "app/app.h"
#include "app/filechanges.h"

#include <stdio.h>
#include <string.h>

static bool ec_same_sample(ec_filechange_sample a, ec_filechange_sample b) {
    return a.presence == b.presence && (a.presence != EC_FILECHANGE_PRESENT ||
           (a.stamp.written == b.stamp.written && a.stamp.size == b.stamp.size));
}

void ec_filechanges_set_baseline(ec_document *d, ec_filechange_sample baseline) {
    d->file_changes = (ec_filechange_document){ .baseline = baseline };
}

void ec_filechanges_document_stamp(ec_document *d) {
    ec_filechange_sample baseline = { 0 };
    if (d->doc.path) baseline = ec_host_filechange_probe(d->doc.path, false);
    ec_filechanges_set_baseline(d, baseline);
}

static int ec_document_index(const ec_app *a, uint64_t serial) {
    if (serial) {
        for (int i = 0; i < a->count; i++) if (a->docs[i].serial == serial) return i;
    }
    return -1;
}

static bool ec_target_in_use(const ec_app *a, int index, const char *path) {
    for (int i = 0; i < a->count; i++) {
        const char *other = a->docs[i].doc.path;
        if (i != index && other && ec_host_filechange_same_path(other, path)) return true;
    }
    return false;
}

static void ec_ask_change(ec_app *a, int index, const char *path, ec_filechange_sample observed,
                          ec_filechange_question question, ec_filechange_write_fn write) {
    ec_filechange_app *f = &a->file_changes;
    if (strlen(path) >= sizeof f->target) {
        ec_app_statusf(a, "The file path is too long for confirmation.");
        return;
    }
    snprintf(f->target, sizeof f->target, "%s", path);
    f->question_serial = a->docs[index].serial;
    f->question = question;
    f->observed = observed;
    f->write = write;
    f->accepted = false;
    f->generation++;
}

bool ec_filechanges_before_save(ec_app *a, int index, const char *path, ec_filechange_write_fn resume) {
    const ec_filechange_options *opts = &a->prefs.file_changes;
    ec_filechange_question question = EC_FILECHANGE_NONE;
    if (index < 0 || index >= a->count || !path || !*path || a->file_changes.question) return false;
    ec_document *d = &a->docs[index];
    bool own_path = d->doc.path && ec_host_filechange_same_path(d->doc.path, path);
    /* Another tab retains an independent buffer and cannot authorize this write. */
    if (ec_target_in_use(a, index, path)) {
        ec_app_statusf(a, "That file is already open in another tab. Choose a different name.");
        return false;
    }
    if (own_path && !opts->check_save && !opts->check_delete) return true;
    ec_filechange_sample baseline = d->file_changes.baseline;
    ec_filechange_sample now = ec_host_filechange_probe(path, opts->lock_check && opts->check_save);
    if (now.presence == EC_FILECHANGE_UNAVAILABLE) {
        if (own_path && !opts->check_save) return true;
        ec_app_statusf(a, "Could not check the destination file. It may be busy or inaccessible. Save cancelled.");
        return false;
    }
    if (now.presence == EC_FILECHANGE_PRESENT) {
        if (!own_path) question = EC_FILECHANGE_EXISTING;
        else if (opts->check_save && !ec_same_sample(baseline, now)) question = EC_FILECHANGE_OVERWRITE;
    } else if (own_path && (opts->check_save || opts->check_delete) && baseline.presence == EC_FILECHANGE_PRESENT) {
        /* The file was removed. Even a previously clean buffer is now the
         * only copy we hold, so keep it eligible for save and recovery. */
        ec_doc_invalidate_saved(&d->doc);
        d->doc.modified = true;
        question = EC_FILECHANGE_RECREATE;
    }
    if (!question) return true;
    if (resume) ec_ask_change(a, index, path, now, question, resume);
    else if (!own_path)
        ec_app_statusf(a, "The destination file already exists. Save this document separately to confirm replacement.");
    else if (question == EC_FILECHANGE_RECREATE)
        ec_app_statusf(a, "%s is missing. Save it separately to choose how to proceed.", d->doc.name);
    else
        ec_app_statusf(a, "%s changed on disk. Save it separately to choose how to proceed.", d->doc.name);
    return false;
}

void ec_filechanges_preserve_missing(ec_app *a, int index) {
    if (!a->prefs.file_changes.check_delete || index < 0 || index >= a->count) return;
    ec_document *d = &a->docs[index];
    if (d->doc.modified || !d->doc.path || d->file_changes.baseline.presence != EC_FILECHANGE_PRESENT) return;
    ec_filechange_sample now = ec_host_filechange_probe(d->doc.path, false);
    if (now.presence == EC_FILECHANGE_MISSING) {
        ec_doc_invalidate_saved(&d->doc);
        d->doc.modified = true;
        ec_app_statusf(a, "%s is missing from disk. The open buffer was kept.", d->doc.name);
    }
}

void ec_filechanges_focus(ec_app *a, bool focused) {
    ec_filechange_app *f = &a->file_changes;
    if (focused && !f->focused) f->scan_all = true;
    f->focused = focused;
}

static bool ec_reload_changed(ec_app *a, int index) {
    ec_document *d = &a->docs[index];
    if (d->doc.modified) return false;
    bool read_only = d->doc.read_only;
    if (!ec_reload_file(a, index, (ec_enc)-1)) return false;
    d->doc.read_only = read_only;
    ec_app_statusf(a, "Reloaded %s after it changed on disk.", d->doc.name);
    return true;
}

static void ec_check_activated(ec_app *a, int index) {
    ec_document *d = &a->docs[index];
    const ec_filechange_options *opts = &a->prefs.file_changes;
    ec_filechange_document *state = &d->file_changes;
    if (!d->doc.path || state->baseline.presence == EC_FILECHANGE_UNAVAILABLE) return;
    ec_filechange_sample now = ec_host_filechange_probe(d->doc.path, opts->lock_check && opts->check_activate);
    if (now.presence == EC_FILECHANGE_UNAVAILABLE) return;
    if (ec_same_sample(state->baseline, now)) {
        state->noticed = (ec_filechange_sample){ 0 };
        return;
    }
    if (ec_same_sample(state->noticed, now)) return;
    if (now.presence == EC_FILECHANGE_MISSING) {
        if (!opts->check_delete) return;
        /* The open buffer may be the only copy left. Make it participate in
         * the normal save/close and recovery paths, even if it was clean. */
        ec_doc_invalidate_saved(&d->doc);
        d->doc.modified = true;
        state->noticed = now;
        ec_ask_change(a, index, d->doc.path, now, EC_FILECHANGE_DELETED, NULL);
        ec_app_statusf(a, "%s is missing from disk. The open buffer was kept.", d->doc.name);
        return;
    }
    if (!opts->check_activate) return;
    state->noticed = now;
    if (d->doc.modified) {
        ec_app_statusf(a, "%s changed on disk. Local changes kept.", d->doc.name);
    } else if (!opts->auto_reload || !ec_reload_changed(a, index)) {
        ec_ask_change(a, index, d->doc.path, now, EC_FILECHANGE_RELOAD, NULL);
    }
}

static void ec_apply_answer(ec_app *a) {
    ec_filechange_app *f = &a->file_changes;
    int index = ec_document_index(a, f->question_serial);
    ec_filechange_question question = f->question;
    ec_filechange_write_fn write = f->write;
    char path[sizeof f->target];
    f->accepted = false;
    f->question = EC_FILECHANGE_NONE;
    if (index < 0) return;
    ec_document *d = &a->docs[index];
    snprintf(path, sizeof path, "%s", f->target);
    if (write && ec_target_in_use(a, index, path)) {
        ec_app_statusf(a, "That file is already open in another tab. Choose a different name.");
        return;
    }
    ec_filechange_sample now = ec_host_filechange_probe(path, a->prefs.file_changes.lock_check);
    if (now.presence == EC_FILECHANGE_UNAVAILABLE) {
        ec_app_statusf(a, "Could not check the file. It may be busy or inaccessible.");
        return;
    }
    if (write) {
        /* Confirmation applies only to the version offered by the question. */
        if (ec_same_sample(f->observed, now)) write(a, index, path);
        else {
            bool own_path = d->doc.path && ec_host_filechange_same_path(d->doc.path, path);
            ec_filechange_question next = now.presence == EC_FILECHANGE_MISSING ? EC_FILECHANGE_RECREATE :
                                          own_path ? EC_FILECHANGE_OVERWRITE : EC_FILECHANGE_EXISTING;
            ec_ask_change(a, index, path, now, next, write);
        }
        return;
    }
    if (question != EC_FILECHANGE_RELOAD || !d->doc.path || strcmp(path, d->doc.path) != 0) return;
    if (d->doc.modified) {
        ec_app_statusf(a, "%s changed on disk. Local changes kept.", d->doc.name);
        return;
    }
    if (now.presence == EC_FILECHANGE_PRESENT) ec_reload_changed(a, index);
    else if (a->prefs.file_changes.check_delete) ec_check_activated(a, index);
    else ec_app_statusf(a, "%s is no longer on disk.", d->doc.name);
}

void ec_filechanges_pending(cui_ctx *ui, ec_app *a, bool may_activate) {
    ec_filechange_app *f = &a->file_changes;
    const ec_filechange_options *opts = &a->prefs.file_changes;
    ec_filechanges_focus(a, cui_window_focused(ui));
    if (f->question && ec_document_index(a, f->question_serial) < 0) {
        f->question = EC_FILECHANGE_NONE;
        f->accepted = false;
    }
    if (f->accepted) ec_apply_answer(a);
    if (f->question || !may_activate || !f->focused) return;
    int active = a->active >= 0 && a->active < a->count ? a->active : -1;
    uint64_t serial = active >= 0 ? a->docs[active].serial : 0;
    if (!opts->check_activate && !opts->check_delete) {
        f->scan_all = false;
    } else if (f->scan_all || serial != f->active_serial) {
        if (active >= 0) ec_check_activated(a, active);
        if (f->scan_all) {
            for (int i = 0; i < a->count && !f->question; i++) {
                if (i != active) ec_check_activated(a, i);
            }
            f->scan_all = f->question != EC_FILECHANGE_NONE;
        }
    }
    f->active_serial = active >= 0 ? a->docs[active].serial : 0;
}

bool ec_filechanges_dialog_open(const ec_app *a) {
    return a->file_changes.question != EC_FILECHANGE_NONE;
}

void ec_filechanges_dialog(cui_ctx *ui, ec_app *a) {
    ec_filechange_app *f = &a->file_changes;
    bool open = true, accept = false;
    if (!f->question || f->accepted) return;
    const char *message, *action;
    switch (f->question) {
    case EC_FILECHANGE_RELOAD:
        message = "The file changed on disk. Reload it?";
        action = "Reload";
        break;
    case EC_FILECHANGE_DELETED:
        message = "The file is missing from disk. The open buffer was kept. Save it to recreate the file, or use Save As.";
        action = "OK";
        break;
    case EC_FILECHANGE_RECREATE:
        message = "The file is missing from disk. Recreate it using the open buffer?";
        action = "Recreate";
        break;
    case EC_FILECHANGE_EXISTING:
        message = "The destination already exists on disk. Replace it with the open buffer?";
        action = "Overwrite";
        break;
    default:
        message = "The file changed on disk. Overwrite those changes with the open buffer?";
        action = "Overwrite";
        break;
    }
    a->dialog_open = true;
    cui_dialog(ui, "File Change", &open, .description = message, .width = 490) {
        cui_push_id_int(ui, (int)f->generation);
        cui_input(ui, "File path", f->target, sizeof f->target, .read_only = true, .width = CUI_FILL);
        cui_dialog_footer(ui) {
            if (cui_button(ui, action, .variant = CUI_BUTTON_PRIMARY)) accept = true;
            if (f->question != EC_FILECHANGE_DELETED && cui_button(ui, "Cancel")) open = false;
        }
        cui_pop_id(ui);
    }
    if (accept || !open) {
        a->editor_focus_request = true;
        if (accept && f->question != EC_FILECHANGE_DELETED) f->accepted = true;
        else {
            if (f->write) ec_app_statusf(a, "Save cancelled. The open buffer was kept.");
            f->question = EC_FILECHANGE_NONE;
        }
        cui_request_wakeup(ui, 0);
    }
}
