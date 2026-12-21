/* Git's transport, SSH agent and repository discovery are Git's own. Pass
 * individual arguments with an explicit working directory, never a shell. */
#include "app/app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ec_git_job {
    int cmd;
    uint64_t serial;
    char *file, *folder;
    char program[EC_PATH_MAX], input[1024];
    ec_host_stamp program_stamp, file_stamp;
    ec_tool_process *process;
    char *output;
    size_t len, cap;
    bool truncated;
};
typedef struct ec_git_job git_job;

static bool commit(int cmd) { return cmd == EC_FILE_SVN_COMMIT || cmd == EC_FILE_SVN_COMMIT_DIR; }
static bool update(int cmd) { return cmd == EC_FILE_SVN_UPDATE || cmd == EC_FILE_SVN_UPDATE_DIR; }
static bool mutating(int cmd) { return commit(cmd) || update(cmd) || cmd == EC_FILE_SVN_CHECKOUT; }
static bool directory(int cmd) { return cmd == EC_FILE_SVN_COMMIT_DIR || cmd == EC_FILE_SVN_SHOW_LOG_DIR; }

void ec_git_free(ec_app *a) {
    ec_git_cli *g = &a->git_cli;
    git_job *j = g->job;
    if (j) {
        if (j->process) { ec_tool_host_stop(j->process); ec_tool_host_free(j->process); }
        free(j->file); free(j->folder); free(j->output); free(j);
    }
    g->job = NULL;
    g->open = g->approved = g->stop = false;
}

bool ec_git_command(ec_app *a, int cmd) {
    ec_git_cli *g = &a->git_cli;
    if (g->job || a->vcs.request || a->record.playing || a->record.injecting || a->ask != EC_ASK_NONE) return false;
    if (cmd == EC_FILE_USE_GIT_CLI) {
        a->vcs.cli = true;
        ec_app_statusf(a, "Git/SVN | Using command-line Git.");
        return true;
    }
    if (a->active < 0 || a->active >= a->count) return false;
    ec_document *d = &a->docs[a->active];
    if (d->remote || !d->doc.path || a->print.preview) return false;
    git_job *j = calloc(1, sizeof *j);
    if (!j) return false;
    g->job = j;
    j->cmd = cmd;
    j->serial = d->serial;
    j->file = ec_host_full_path(d->doc.path);
    j->folder = j->file ? ec_path_parent(j->file) : NULL;
    if (!j->folder || !ec_host_file_stamp(j->file, &j->file_stamp)) {
        ec_app_statusf(a, "Git requires a local file on disk.");
        ec_git_free(a);
        return false;
    }
    if (!ec_host_git(j->program, sizeof j->program) || !ec_host_file_stamp(j->program, &j->program_stamp)) {
        ec_app_statusf(a, "Git not found. Install Git on PATH or set EDITCRAFT_GIT to its full path.");
        ec_git_free(a);
        return false;
    }
    g->open = mutating(cmd);
    if (g->open) ec_app_statusf(a, "Git | Review %s before continuing.", ec_command_info(cmd)->label);
    g->generation++;
    return true;
}

static bool valid_input(const git_job *j) {
    if (commit(j->cmd)) return j->input[strspn(j->input, " \t\r\n")] != 0;
    if (j->cmd != EC_FILE_SVN_CHECKOUT) return true;
    /* Only a named local branch. Git verifies the rest of the ref syntax. */
    return *j->input && *j->input != '-' && !strpbrk(j->input, " ~^:?*[\\\t\r\n") &&
           !strstr(j->input, "..") && !strstr(j->input, "@{") && strcmp(j->input, "HEAD");
}

void ec_git_dialog(cui_ctx *ui, ec_app *a) {
    ec_git_cli *g = &a->git_cli;
    git_job *j = g->job;
    if (!g->open || !j) return;
    bool branch = j->cmd == EC_FILE_SVN_CHECKOUT;
    char *target = commit(j->cmd) && !directory(j->cmd) ? j->file : j->folder;
    const char *detail = branch ? "Switch the entire working tree to an existing local branch." :
        update(j->cmd) ? "Pull the current branch from its upstream. Fast-forward only. This affects the entire working tree." :
        directory(j->cmd) ? "Commit tracked changes under this directory, including unstaged changes on disk." :
        "Commit the tracked file as saved on disk, including unstaged changes.";
    a->dialog_open = true;
    cui_dialog(ui, "Confirm Git", &g->open, .description = detail, .width = 560) {
        cui_push_id_int(ui, (int)g->generation);
        cui_input(ui, "git target", target, strlen(target) + 1, .label = target == j->file ? "File" : "Directory", .read_only = true, .width = CUI_FILL);
        cui_input(ui, "git program", j->program, sizeof j->program, .label = "Program", .read_only = true, .width = CUI_FILL);
        if (branch || commit(j->cmd))
            cui_input(ui, "git value", j->input, sizeof j->input, .label = branch ? "Local branch" : "Commit message", .autofocus = true, .width = CUI_FILL);
        cui_text(ui, "Unsaved edits are excluded. Run only in a trusted repository.", .color = CUI_COLOR_TEXT_MUTED);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) g->open = false;
            if (cui_button(ui, branch ? "Switch" : update(j->cmd) ? "Pull" : "Commit", .variant = CUI_BUTTON_PRIMARY, .disabled = !valid_input(j)))
                g->approved = true;
        }
        cui_pop_id(ui);
    }
    if (!g->open) {
        g->approved = false;
        ec_app_statusf(a, "Git | Cancelled.");
    }
    if (g->approved || !g->open) { g->open = false; cui_request_wakeup(ui, 0); }
}

static bool unchanged(const char *path, ec_host_stamp expected) {
    ec_host_stamp now;
    return ec_host_file_stamp(path, &now) && now.size == expected.size && now.written == expected.written;
}

static bool start_git(ec_app *a, git_job *j) {
    if (mutating(j->cmd) && (!a->git_cli.approved || !valid_input(j))) return false;
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    if (!a->vcs.cli || a->ask != EC_ASK_NONE || a->record.playing || a->record.injecting ||
        !d || d->remote || d->serial != j->serial || !d->doc.path || !ec_host_filechange_same_path(d->doc.path, j->file) ||
        !unchanged(j->file, j->file_stamp) || !unchanged(j->program, j->program_stamp)) {
        ec_app_statusf(a, "Git request cancelled. Check the file, program and active tab.");
        return false;
    }
    const char *args[16] = { j->program, "--no-pager", "--literal-pathspecs", "-c", "color.ui=false" };
    int n = 5;
    if (update(j->cmd)) {
        args[n++] = "pull"; args[n++] = "--ff-only";
    } else if (j->cmd == EC_FILE_SVN_CHECKOUT) {
        args[n++] = "switch"; args[n++] = "--no-guess"; args[n++] = "--"; args[n++] = j->input;
    } else {
        if (commit(j->cmd)) {
            args[n++] = "commit"; args[n++] = "--only"; args[n++] = "-m"; args[n++] = j->input;
        } else if (j->cmd == EC_FILE_SVN_DIFF) {
            args[n++] = "diff"; args[n++] = "--no-ext-diff"; args[n++] = "--no-textconv"; args[n++] = "HEAD";
        } else {
            args[n++] = "log"; args[n++] = "--oneline"; args[n++] = "-n"; args[n++] = "50";
        }
        args[n++] = "--";
        args[n++] = directory(j->cmd) ? "." : ec_path_name(j->file);
    }
    args[n] = NULL;
    char error[160] = "";
    if (a->vcs.launch) {
        if (!a->vcs.launch(args, j->folder, error, sizeof error)) ec_app_statusf(a, "Git | %s", error);
        return false;
    }
    j->process = ec_tool_host_start(args, j->folder, EC_TOOL_CAPTURE, NULL, 0, error, sizeof error);
    if (!j->process) { ec_app_statusf(a, "Git | %s", error); return false; }
    ec_output_clear(&a->output);
    a->output.show = true;
    snprintf(a->output.summary, sizeof a->output.summary, "Git | %s in progress...", ec_command_info(j->cmd)->label);
    return true;
}

static void capture(void *user, const char *text, size_t len, bool diagnostic) {
    git_job *j = user;
    (void)diagnostic;
    if (j->truncated) return;
    if (len > EC_TOOL_OUTPUT_MAX - j->len) { len = EC_TOOL_OUTPUT_MAX - j->len; j->truncated = true; }
    if (j->len + len + 1 > j->cap) {
        size_t cap = j->cap ? j->cap * 2 : 8192;
        if (cap < j->len + len + 1) cap = j->len + len + 1;
        if (cap > EC_TOOL_OUTPUT_MAX + 1) cap = EC_TOOL_OUTPUT_MAX + 1;
        char *p = realloc(j->output, cap);
        if (!p) { j->truncated = true; return; }
        j->output = p;
        j->cap = cap;
    }
    memcpy(j->output + j->len, text, len);
    j->len += len;
    j->output[j->len] = 0;
}

static void finish_git(ec_app *a, git_job *j, unsigned long code) {
    ec_output *out = &a->output;
    ec_output_clear(out);
    out->show = true;
    if (j->output) {
        for (size_t i = 0; i < j->len; i++) if (!j->output[i]) j->output[i] = '?';
        for (char *p = j->output; *p;) {
            char *end = p + strcspn(p, "\r\n");
            char *next = end + strspn(end, "\r\n");
            *end = 0;
            if (!ec_output_append(out, p)) { j->truncated = true; break; }
            /* Git output is plain text, even if a commit title looks like a source location. */
            ec_output_row *row = &out->rows[out->count - 1];
            free(row->path); row->path = NULL;
            p = next;
        }
    }
    snprintf(out->summary, sizeof out->summary, "Git | %s | %s (exit %lu)%s", ec_command_info(j->cmd)->label,
             a->git_cli.stop ? "Stopped" : code ? "Failed" : "Done", code, j->truncated ? " | Output truncated" : "");
    ec_app_statusf(a, "%s", out->summary);
    if (j->cmd == EC_FILE_SVN_CHECKOUT || update(j->cmd)) a->file_changes.scan_all = true;
}

void ec_git_pending(cui_ctx *ui, ec_app *a) {
    ec_git_cli *g = &a->git_cli;
    git_job *j = g->job;
    if (!j || g->open) return;
    if (!j->process && !start_git(a, j)) { ec_git_free(a); return; }
    unsigned long code;
    if (g->stop) ec_tool_host_stop(j->process);
    if (!ec_tool_host_poll(j->process, capture, j, &code)) { cui_request_wakeup(ui, 0.05f); return; }
    ec_tool_host_free(j->process);
    j->process = NULL;
    finish_git(a, j, code);
    ec_git_free(a);
}
