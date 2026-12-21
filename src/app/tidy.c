#include "app/tidy.h"
#include "app/app.h"
#include "app/usertools.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <wchar.h>
#endif

typedef struct ec_tidy_stream {
    char *data;
    size_t len, cap;
} ec_tidy_stream;

typedef struct ec_tidy_job {
    ec_tool_process *child;
    uint64_t serial, edit_seq;
    ec_sel sel;
    ec_eol eol;
    size_t start, end;
    char *input;
    ec_tidy_stream out, err;
    double deadline;
    bool limited;
} ec_tidy_job;

/* Never resolve a bare or drive-relative name against the editor's working
 * directory. The executable and its inherited Tidy configuration are trusted. */
static char *ec_tidy_program(void) {
#ifdef _WIN32
    /* The narrow CRT environment can silently substitute characters in paths. */
    const wchar_t *s = _wgetenv(L"EDITCRAFT_TIDY");
    if (!s || !((s[0] >= L'A' && s[0] <= L'Z') || (s[0] >= L'a' && s[0] <= L'z')) ||
        s[1] != L':' || (s[2] != L'/' && s[2] != L'\\') || wcschr(s + 2, L':')) return NULL;
    const wchar_t *ext = wcsrchr(s, L'.');
    if (!ext || _wcsicmp(ext, L".exe")) return NULL;
    char *path = malloc(wcslen(s) * 3 + 1);
    if (!path) return NULL;
    size_t len = 0;
    while (*s) {
        uint32_t cp = *s++;
        if (cp >= 0xd800 && cp <= 0xdbff && *s >= 0xdc00 && *s <= 0xdfff)
            cp = 0x10000u + ((cp - 0xd800u) << 10) + (*s++ - 0xdc00u);
        else if (cp >= 0xd800 && cp <= 0xdfff) { free(path); return NULL; }
        len += (size_t)ec_utf8_encode(path + len, cp);
    }
    path[len] = 0;
    return path;
#else
    const char *path = getenv("EDITCRAFT_TIDY");
    return path && path[0] == '/' && ec_utf8_valid(path, strlen(path)) ? ec_path_join("", path) : NULL;
#endif
}

static ec_document *ec_tidy_target(ec_app *a) {
    if (a->active < 0 || a->active >= a->count || a->ask != EC_ASK_NONE || a->workspace_session.reload) return NULL;
    ec_document *d = &a->docs[a->active];
    if (d->hex || d->doc.read_only || ec_view_column_mode(&d->view) != EC_COLUMN_NONE ||
        ec_view_word_count(&d->view) || ec_view_virtual_cells(&d->view)) return NULL;
    return d;
}

void ec_tidy_free(ec_app *a) {
    ec_tidy_job *job = a->tidy.job;
    if (!job) return;
    if (job->child) {
        ec_tool_host_stop(job->child);
        ec_tool_host_free(job->child);
    }
    free(job->input);
    free(job->out.data);
    free(job->err.data);
    free(job);
    a->tidy.job = NULL;
}

bool ec_tidy_command(ec_app *a, bool xml) {
    if (a->tidy.job) { ec_app_statusf(a, "HTML Tidy is already running."); return false; }
    ec_document *d = ec_tidy_target(a);
    if (!d) { ec_app_statusf(a, "HTML Tidy requires editable text and a single regular selection or caret."); return false; }
    size_t from, to;
    ec_view_sel(&d->view, &from, &to);
    bool selected = from != to;
    if (!selected) { from = 0; to = d->doc.len; }
    if (from == to || to - from > EC_TOOL_OUTPUT_MAX) {
        ec_app_statusf(a, "HTML Tidy requires non-empty input of at most 4 MiB.");
        return false;
    }
    char *path = ec_tidy_program();
    char *cwd = path ? ec_path_parent(path) : NULL;
    char error[160] = "Out of memory.";
    ec_host_stamp stamp;
    if (!cwd || !ec_host_file_stamp(path, &stamp)) {
        snprintf(error, sizeof error, "Set EDITCRAFT_TIDY to the absolute path of a trusted Tidy executable.");
        goto fail;
    }
    ec_tidy_job *job = calloc(1, sizeof *job);
    if (!job) goto fail;
    a->tidy.job = job;
    job->input = ec_doc_slice(&d->doc, from, to);
    if (!job->input) goto fail;
    if (memchr(job->input, 0, to - from) || !ec_utf8_valid(job->input, to - from)) {
        snprintf(error, sizeof error, "Input must be UTF-8 text without NUL bytes.");
        goto fail;
    }
    job->serial = d->serial;
    job->edit_seq = d->doc.edit_seq;
    job->sel = (ec_sel){ d->view.anchor, d->view.caret };
    job->eol = d->doc.eol;
    job->start = from;
    job->end = to;
    /* For an HTML fragment, suppress an implied document wrapper. */
    const char *args[] = { path, "-quiet", "-utf8", "-indent", xml ? "-xml" : "-ashtml",
                           selected && !xml ? "--show-body-only" : NULL, "auto", NULL };
    job->child = ec_tool_host_start(args, cwd, EC_TOOL_FILTER, job->input, to - from, error, sizeof error);
    if (!job->child) goto fail;
    free(cwd);
    free(path);
    ec_app_statusf(a, "Running HTML Tidy (%s)…", xml ? "XML" : "HTML");
    return true;
fail:
    free(cwd);
    free(path);
    ec_tidy_free(a);
    ec_app_statusf(a, "HTML Tidy | %s", error);
    return false;
}

/* Chunks can split both CRLF and UTF-8 characters. Decode only after EOF. */
static void ec_tidy_receive(void *user, const char *bytes, size_t len, bool diagnostic) {
    ec_tidy_job *job = user;
    ec_tidy_stream *s = diagnostic ? &job->err : &job->out;
    if (job->limited) return;
    if (len > EC_TOOL_OUTPUT_MAX - s->len) { job->limited = true; return; }
    size_t need = s->len + len + 1;
    if (need > s->cap) {
        size_t cap = s->cap ? s->cap : 1024;
        while (cap < need) cap *= 2;
        if (cap > EC_TOOL_OUTPUT_MAX + 1) cap = EC_TOOL_OUTPUT_MAX + 1;
        char *data = realloc(s->data, cap);
        if (!data) { job->limited = true; return; }
        s->data = data;
        s->cap = cap;
    }
    memcpy(s->data + s->len, bytes, len);
    s->len += len;
    s->data[s->len] = 0;
}

static void ec_tidy_diagnostics(ec_app *a, ec_tidy_stream *err) {
    ec_output *out = &a->output;
    ec_output_clear(out);
    a->output_jump = -1;
    out->show = true;
    snprintf(out->summary, sizeof out->summary, "%s", a->status);
    if (!ec_utf8_valid(err->data, err->len) || memchr(err->data, 0, err->len)) {
        ec_output_append(out, "HTML Tidy diagnostics contain invalid UTF-8 or NUL bytes.");
    } else {
        for (size_t i = 0; i < err->len;) {
            size_t start = i;
            while (i < err->len && err->data[i] != '\r' && err->data[i] != '\n') i++;
            bool pair = i + 1 < err->len && err->data[i] == '\r' && err->data[i + 1] == '\n';
            err->data[i] = 0;
            if (!ec_output_append(out, err->data + start)) break;
            i += pair ? 2u : 1u;
        }
    }
    out->list.selected = out->count ? 0 : -1;
}

static const char *ec_tidy_apply(ec_document *d, ec_tidy_job *job) {
    const char *s = job->out.data;
    size_t n = job->out.len;
    if (n >= 3 && !memcmp(s, "\xef\xbb\xbf", 3)) { s += 3; n -= 3; }
    if (!n || strspn(s, " \t\r\n") == n) return "Empty output discarded.";
    if (memchr(s, 0, n) || !ec_utf8_valid(s, n)) return "Invalid UTF-8 or NUL in output. No change.";

    const char *eol = ec_eol_bytes(job->eol);
    size_t el = ec_eol_len(job->eol), len = 0;
    char *text = malloc(n * el);
    if (!text) return "Out of memory.";
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\r' || s[i] == '\n') {
            if (s[i] == '\r' && i + 1 < n && s[i + 1] == '\n') i++;
            memcpy(text + len, eol, el);
            len += el;
        } else text[len++] = s[i];
    }
    size_t old = job->end - job->start;
    const char *result;
    if (len == old && !memcmp(job->input, text, len)) result = "No change.";
    else {
        ec_doc_set_selection(&d->doc, job->sel.anchor, job->sel.caret);
        ec_doc_break_undo(&d->doc);
        if (ec_doc_replace(&d->doc, job->start, old, text, len)) {
            ec_view_select(&d->view, job->start, job->start);
            result = "Formatted.";
        } else result = "Could not replace text.";
    }
    free(text);
    return result;
}

void ec_tidy_pending(cui_ctx *ui, ec_app *a) {
    ec_tidy_job *job = a->tidy.job;
    if (!job) return;
    ec_document *d = ec_tidy_target(a);
    if (!d || d->serial != job->serial || d->doc.edit_seq != job->edit_seq || d->doc.eol != job->eol ||
        d->view.anchor != job->sel.anchor || d->view.caret != job->sel.caret) {
        ec_app_statusf(a, "HTML Tidy | Document or selection changed. Result discarded.");
        ec_tidy_free(a);
        return;
    }
    if (!job->deadline) job->deadline = cui_time(ui) + 60.0;
    unsigned long code;
    bool done = ec_tool_host_poll(job->child, ec_tidy_receive, job, &code);
    if (done) {
        ec_tool_host_free(job->child);
        job->child = NULL;
    }
    /* A stopped Windows process can also report 1. Only natural completion
     * with Tidy's warning status is allowed to edit the document. */
    if (job->limited) ec_app_statusf(a, "HTML Tidy | Output exceeded 4 MiB or ran out of memory. No change.");
    else if (!done) {
        if (cui_time(ui) < job->deadline) { cui_request_wakeup(ui, 0.025f); return; }
        ec_app_statusf(a, "HTML Tidy | Timed out. No change.");
    } else if (code > 1) ec_app_statusf(a, "HTML Tidy | Exit code %lu. No change.", code);
    else ec_app_statusf(a, "HTML Tidy | %s%s", code == 1 ? "Warnings. " : "", ec_tidy_apply(d, job));
    if (job->err.len) ec_tidy_diagnostics(a, &job->err);
    ec_tidy_free(a);
}
