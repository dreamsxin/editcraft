/* File > Git/SVN. Tortoise owns the operation and its UI. We only pass a
 * command and a single absolute, on-disk target, never a shell command. */
#include "app/app.h"
#include "app/vcs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <wchar.h>
#endif

typedef struct ec_vcs_action {
    int cmd;
    const char *svn, *git;
    bool directory, confirm;
} ec_vcs_action;

static const ec_vcs_action *ec_vcs_action_for(int cmd) {
    static const ec_vcs_action actions[] = {
        { EC_FILE_SVN_UPDATE,       "update",   "pull",   false, true  },
        { EC_FILE_SVN_COMMIT,       "commit",   "commit", false, true  },
        { EC_FILE_SVN_SHOW_LOG,     "log",      "log",    false, false },
        { EC_FILE_SVN_DIFF,         "diff",     "diff",   false, false },
        { EC_FILE_SVN_CHECKOUT,     "checkout", "switch", true,  true  },
        { EC_FILE_SVN_UPDATE_DIR,   "update",   "pull",   true,  true  },
        { EC_FILE_SVN_COMMIT_DIR,   "commit",   "commit", true,  true  },
        { EC_FILE_SVN_SHOW_LOG_DIR, "log",      "log",    true,  false }
    };
    for (size_t i = 0; i < sizeof actions / sizeof actions[0]; i++)
        if (actions[i].cmd == cmd) return &actions[i];
    return NULL;  /* Compare Files is not a Tortoise command. */
}

typedef struct ec_vcs_request {
    const ec_vcs_action *action;
    uint64_t serial;
    bool git, directory, approved;
    char *file, *folder;
    char program[EC_PATH_MAX];
    ec_host_stamp stamp;
} ec_vcs_request;

typedef struct ec_vcs_child {
    struct ec_vcs_child *next;
    ec_tool_process *process;
    const char *backend, *verb;
} ec_vcs_child;

static const char *ec_vcs_backend(bool git) { return git ? "TortoiseGit" : "TortoiseSVN"; }

#ifdef _WIN32
static bool ec_vcs_exe(ec_vcs_request *r, const wchar_t *path) {
    if (!((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) ||
        path[1] != L':' || (path[2] != L'\\' && path[2] != L'/') || wcschr(path + 2, L':')) return false;
    const wchar_t *ext = wcsrchr(path, L'.');
    if (!ext || _wcsicmp(ext, L".exe")) return false;
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, r->program,
                               (int)sizeof r->program, NULL, NULL) && ec_host_file_stamp(r->program, &r->stamp);
}
#endif

/* A bad override is an error, not permission to search elsewhere. Resolve
 * Windows' installation folders through the shell, never PATH or the project. */
static bool ec_vcs_program(ec_vcs_request *r) {
#ifdef _WIN32
    const wchar_t *override = _wgetenv(r->git ? L"EDITCRAFT_TORTOISEGIT" : L"EDITCRAFT_TORTOISESVN");
    if (override) return ec_vcs_exe(r, override);
    const int folders[] = { CSIDL_PROGRAM_FILES, CSIDL_PROGRAM_FILESX86 };
    const wchar_t *suffix = r->git ? L"\\TortoiseGit\\bin\\TortoiseGitProc.exe" : L"\\TortoiseSVN\\bin\\TortoiseProc.exe";
    for (size_t i = 0; i < sizeof folders / sizeof folders[0]; i++) {
        wchar_t path[MAX_PATH + 64];
        if (SHGetFolderPathW(NULL, folders[i], NULL, SHGFP_TYPE_CURRENT, path) != S_OK) continue;
        wcscat(path, suffix);
        if (ec_vcs_exe(r, path)) return true;
    }
    return false;
#else
    const char *path = getenv(r->git ? "EDITCRAFT_TORTOISEGIT" : "EDITCRAFT_TORTOISESVN");
    if (!path || path[0] != '/' || strlen(path) >= sizeof r->program || !ec_utf8_valid(path, strlen(path))) return false;
    strcpy(r->program, path);
    return ec_host_file_stamp(r->program, &r->stamp);
#endif
}

static void ec_vcs_clear(ec_vcs *v) {
    if (v->request) {
        free(v->request->file);
        free(v->request->folder);
        free(v->request);
        v->request = NULL;
    }
    v->open = false;
}

static bool ec_vcs_blocked(const ec_app *a) {
    return a->record.playing || a->record.injecting || a->ask != EC_ASK_NONE ||
           a->workspace_session.reload || ec_filechanges_dialog_open(a);
}

static const ec_document *ec_vcs_doc(const ec_app *a) {
    if (a->active < 0 || a->active >= a->count) return NULL;
    const ec_document *d = &a->docs[a->active];
    return !d->remote && d->doc.path && *d->doc.path ? d : NULL;
}

bool ec_vcs_can_run(const ec_app *a, int cmd) {
    if (ec_vcs_blocked(a) || a->vcs.request) return false;
    if (cmd == EC_FILE_SVN_USE_TORTOISEGIT || cmd == EC_FILE_SVN_USE_TORTOISESVN) return true;
    return ec_vcs_action_for(cmd) && ec_vcs_doc(a);
}

bool ec_vcs_command(ec_app *a, int cmd) {
    ec_vcs *v = &a->vcs;
    if (ec_vcs_blocked(a) || v->request) return false;
    if (cmd == EC_FILE_SVN_USE_TORTOISEGIT || cmd == EC_FILE_SVN_USE_TORTOISESVN) {
        v->cli = false;
        v->git = cmd == EC_FILE_SVN_USE_TORTOISEGIT;
        ec_app_statusf(a, "Git/SVN | Using %s.", ec_vcs_backend(v->git));
        return true;
    }
    const ec_vcs_action *action = ec_vcs_action_for(cmd);
    if (!action) return false;
    const ec_document *d = ec_vcs_doc(a);
    ec_host_stamp stamp;
    if (!d || !ec_host_file_stamp(d->doc.path, &stamp)) {
        ec_app_statusf(a, "Git/SVN requires an existing local file.");
        return false;
    }
    ec_vcs_request *r = calloc(1, sizeof *r);
    if (!r) { ec_app_statusf(a, "Git/SVN | Out of memory."); return false; }
    v->request = r;
    r->action = action;
    r->serial = d->serial;
    r->git = v->git;
    r->directory = action->directory || (r->git && cmd == EC_FILE_SVN_UPDATE);
    r->file = ec_host_full_path(d->doc.path);
    r->folder = r->file ? ec_path_parent(r->file) : NULL;
    /* '*' separates multiple targets in Tortoise's /path argument. */
    if (!r->folder || strlen(r->file) >= EC_PATH_MAX || strpbrk(r->file, "*\"\r\n") || !ec_utf8_valid(r->file, strlen(r->file))) {
        ec_app_statusf(a, "Git/SVN | Cannot pass this file path to Tortoise.");
        ec_vcs_clear(v);
        return false;
    }
    if (!ec_vcs_program(r)) {
        ec_app_statusf(a, "%s not found. Set %s to the absolute path of a trusted executable.",
                       ec_vcs_backend(r->git), r->git ? "EDITCRAFT_TORTOISEGIT" : "EDITCRAFT_TORTOISESVN");
        ec_vcs_clear(v);
        return false;
    }
    v->open = action->confirm;
    if (v->open) {
        v->generation++;
        ec_app_statusf(a, "%s | Review %s before continuing.", ec_vcs_backend(r->git), ec_command_info(cmd)->label);
    }
    return true;
}

static const char *ec_vcs_warning(const ec_vcs_request *r) {
    switch (r->action->cmd) {
    case EC_FILE_SVN_UPDATE: case EC_FILE_SVN_UPDATE_DIR:
        if (r->git) return "Pull can change the entire Git working tree, not just this directory or file.";
        return r->directory ? "Update can change files throughout this directory." : "Update can change this file on disk.";
    case EC_FILE_SVN_CHECKOUT:
        return r->git ? "Switch branches in the entire Git working tree, not just this directory. This is not a clone."
                      : "Checkout can write a Subversion working copy into this directory.";
    default:
        return r->directory ? "Open Commit for this directory. Review all selected changes before committing."
                            : "Open Commit for this file. Review the selected changes before committing.";
    }
}

void ec_vcs_dialog(cui_ctx *ui, ec_app *a) {
    ec_vcs *v = &a->vcs;
    if (!v->open) return;
    if (ec_vcs_blocked(a)) { ec_vcs_clear(v); return; }
    ec_vcs_request *r = v->request;
    char heading[96];
    snprintf(heading, sizeof heading, "%s  /  %s", ec_vcs_backend(r->git), ec_command_info(r->action->cmd)->label);
    bool confirm = false;
    a->dialog_open = true;
    cui_dialog(ui, "Confirm Git/SVN", &v->open, .description = ec_vcs_warning(r), .width = 520) {
        cui_push_id_int(ui, (int)v->generation);
        cui_text(ui, heading);
        cui_input(ui, "target", r->directory ? r->folder : r->file, strlen(r->directory ? r->folder : r->file) + 1,
                  .label = r->directory ? "Directory" : "File", .read_only = true, .width = CUI_FILL);
        cui_input(ui, "program", r->program, sizeof r->program, .label = "Program", .read_only = true, .width = CUI_FILL);
        cui_label(ui, "Only files on disk are used. Unsaved edits are not included.");
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) v->open = false;
            if (cui_button(ui, "Continue", .variant = CUI_BUTTON_PRIMARY)) confirm = true;
        }
        cui_pop_id(ui);
    }
    if (!v->open) {
        ec_app_statusf(a, "Git/SVN | Cancelled.");
        ec_vcs_clear(v);
    } else if (confirm) {
        r->approved = true;
        v->open = false;  /* the approved request runs once, at the next frame start */
        cui_request_wakeup(ui, 0);
    }
}

static bool ec_vcs_current(const ec_app *a, const ec_vcs_request *r) {
    const ec_document *d = ec_vcs_doc(a);
    ec_host_stamp stamp;
    if (a->vcs.cli || (r->action->confirm && !r->approved)) return false;
    if (!d || d->serial != r->serial || a->vcs.git != r->git || !ec_host_file_stamp(d->doc.path, &stamp) ||
        !ec_host_file_stamp(r->program, &stamp) || stamp.written != r->stamp.written || stamp.size != r->stamp.size) return false;
    char *path = ec_host_full_path(d->doc.path);
    bool same = path && !strcmp(path, r->file);
    free(path);
    return same;
}

static void ec_vcs_start(ec_app *a, const ec_vcs_request *r) {
    ec_vcs *v = &a->vcs;
    const char *verb = r->git ? r->action->git : r->action->svn;
    const char *backend = ec_vcs_backend(r->git);
    char command[40], target[EC_PATH_MAX + sizeof "/path:"], error[144] = "Out of memory.";
    snprintf(command, sizeof command, "/command:%s", verb);
    snprintf(target, sizeof target, "/path:%s", r->directory ? r->folder : r->file);
    const char *argv[] = { r->program, command, target, NULL };
    /* Do not give a project directory to the executable as its startup cwd. */
    char *cwd = ec_path_parent(r->program);
    bool started = false;
    if (cwd && v->launch) started = v->launch(argv, cwd, error, sizeof error);
    else if (cwd) {
        ec_vcs_child *child = malloc(sizeof *child);
        if (child) {
            child->process = ec_tool_host_start(argv, cwd, EC_TOOL_RUN, NULL, 0, error, sizeof error);
            if (child->process) {
                child->backend = backend;
                child->verb = verb;
                child->next = v->children;
                v->children = child;
                started = true;
            } else free(child);
        }
    }
    free(cwd);
    if (started) ec_app_statusf(a, "%s | Started %s. Unsaved edits are not included.", backend, verb);
    else ec_app_statusf(a, "%s | %s", backend, error);
}

void ec_vcs_pending(cui_ctx *ui, ec_app *a) {
    ec_vcs *v = &a->vcs;
    ec_vcs_child **link = &v->children;
    while (*link) {
        ec_vcs_child *child = *link;
        unsigned long code;
        if (!ec_tool_host_poll(child->process, NULL, NULL, &code)) { link = &child->next; continue; }
        if (code) ec_app_statusf(a, "%s | %s exited with code %lu.", child->backend, child->verb, code);
        *link = child->next;
        ec_tool_host_free(child->process);
        free(child);
    }
    if (v->request && ec_vcs_blocked(a)) ec_vcs_clear(v);
    if (v->request && !v->open) {
        if (ec_vcs_current(a, v->request)) ec_vcs_start(a, v->request);
        else ec_app_statusf(a, "Git/SVN | Document or program changed. Request cancelled.");
        ec_vcs_clear(v);
    }
    if (v->children) cui_request_wakeup(ui, 0.25f);
}

void ec_vcs_free(ec_app *a) {
    ec_vcs *v = &a->vcs;
    ec_vcs_clear(v);
    while (v->children) {
        ec_vcs_child *child = v->children;
        v->children = child->next;
        ec_tool_host_free(child->process);  /* don't terminate a user's commit on editor exit */
        free(child);
    }
}
