/* record.c: Tools > Record. See the header. */
#include "app/app.h"
#include "app/record.h"
#include "app/host.h"

#include <stdlib.h>
#include <string.h>

enum { EC_RECORD_TEXT_FRAME = 200 };      /* typed text that goes in in one frame, in bytes: a field of the interface takes no more at once */
enum { EC_RECORD_FILE_MAX = 16 << 20 };   /* an imported file larger than this is no recording */
enum { EC_RECORD_SETTLE = 3 };            /* frames after the last one went in before a playback is judged over */

static ec_document *ec__shown(ec_app *a) { return a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL; }

static char *ec__dup(const char *s) {
    size_t n = strlen(s) + 1;
    char *copy = (char *)malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

static void ec__clear(ec_record *r) {
    for (size_t i = 0; i < r->n; i++) free(r->event[i].text);
    r->n = 0;
    r->bytes = 0;
}

static void ec_record_free_events(ec_record *r) {
    ec__clear(r);
    free(r->event);
    r->event = NULL;
    r->cap = 0;
}

static bool ec__push(ec_record *r, const ec_rec_event *e) {
    if (r->n == EC_RECORD_EVENTS_MAX) return false;
    if (r->n == r->cap) {
        size_t cap = r->cap ? r->cap * 2 : 256;
        ec_rec_event *bigger = (ec_rec_event *)realloc(r->event, cap * sizeof *bigger);
        if (!bigger) return false;
        r->event = bigger;
        r->cap = cap;
    }
    r->event[r->n++] = *e;
    return true;
}

static void ec__full(ec_app *a) {
    a->record.on = false;
    ec_app_statusf(a, "The recording is full. It is stopped with %lu keystrokes.", (unsigned long)a->record.n);
}

/* the keys that type a character when pressed on their own: what they type comes as text, and that is recorded */
static bool ec__types(int key) {
    return key == CUI_KEY_SPACE || (key >= CUI_KEY_A && key <= CUI_KEY_9) || (key >= CUI_KEY_MINUS && key <= CUI_KEY_SLASH) ||
           (key >= CUI_KEY_LEFT_BRACKET && key <= CUI_KEY_GRAVE);
}

/* the key as shortcuts are written: "Ctrl+Shift+Home" */
static void ec__combo(int key, int mods, char *out, size_t cap) {
    snprintf(out, cap, "%s%s%s%s%s", mods & CUI_MOD_CTRL ? "Ctrl+" : "", mods & CUI_MOD_SHIFT ? "Shift+" : "",
             mods & CUI_MOD_ALT ? "Alt+" : "", mods & CUI_MOD_SUPER ? "Win+" : "", cui_key_name((cui_key)key));
}

/* `n` bytes of text in the one line of a file: the bytes that would end it, and the backslash, written with an escape */
static void ec__escaped(const char *s, size_t n, char *out, size_t cap) {
    size_t o = 0;
    for (size_t i = 0; i < n && o + 8 < cap; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\\') { out[o++] = '\\'; out[o++] = '\\'; }
        else if (c == '\n') { out[o++] = '\\'; out[o++] = 'n'; }
        else if (c == '\r') { out[o++] = '\\'; out[o++] = 'r'; }
        else if (c == '\t') { out[o++] = '\\'; out[o++] = 't'; }
        else if (c < 0x20 || c == 0x7f) o += (size_t)snprintf(out + o, cap - o, "\\x%02X", c);
        else out[o++] = (char)c;
    }
    out[o] = 0;
}

void ec_record_describe(const ec_app *a, const ec_rec_event *e, char *out, size_t cap) {
    char combo[64], quoted[320];
    int cmd;
    if (e->kind == EC_REC_TEXT) {
        ec__escaped(e->text, strlen(e->text), quoted, sizeof quoted);
        snprintf(out, cap, "Type \"%s\"", quoted);
        return;
    }
    ec__combo(e->key, e->mods, combo, sizeof combo);
    cmd = ec_shortcut_lookup(&a->prefs, e->mods, e->key);
    if (cmd != EC_CMD_NONE) snprintf(out, cap, "%s   %s", combo, ec_command_info(cmd)->label);
    else snprintf(out, cap, "%s", combo);
}

/* ------------------------------------------------------------- recording ---- */

void ec_record_take(ec_app *a, const cui_input_event *ev, bool took) {
    ec_record *r = &a->record;
    ec_rec_event e;
    int mods, cmd;
    size_t len = 0;
    if (r->injecting) {                             /* a key of the playback: whether the hook took it says how long the next one waits */
        if (ev->kind == CUI_INPUT_KEY && ev->down) r->took = took;
        return;
    }
    if (r->playing && ((ev->kind == CUI_INPUT_KEY && ev->down) || ev->kind == CUI_INPUT_TEXT ||
                       (ev->kind == CUI_INPUT_MOUSE_BUTTON && ev->down)))
        ec_record_stop(a, "The playback was stopped.");
    if (!r->on) return;
    memset(&e, 0, sizeof e);
    if (ev->kind == CUI_INPUT_TEXT) {
        len = ev->text ? strlen(ev->text) : 0;
        if (!len) return;
        if (r->bytes + len > EC_RECORD_TEXT_MAX || !(e.text = ec__dup(ev->text))) { ec__full(a); return; }
        e.kind = EC_REC_TEXT;
    } else {
        if (ev->kind != CUI_INPUT_KEY || !ev->down || ev->key <= 0 || ev->key >= CUI_KEY_COUNT) return;
        mods = ev->mods & (CUI_MOD_CTRL | CUI_MOD_SHIFT | CUI_MOD_ALT | CUI_MOD_SUPER);
        cmd = ec_shortcut_lookup(&a->prefs, mods, ev->key);
        if (cmd == EC_TOOLS_RECORD || cmd == EC_TOOLS_RECORD_PLAYBACK) return;   /* the keys of the recorder itself are no part of what it records: played back, the one would play it all again from the start */
        if (!took && !(mods & (CUI_MOD_CTRL | CUI_MOD_ALT | CUI_MOD_SUPER)) && ec__types(ev->key)) return;   /* what it typed is its record */
        e.kind = EC_REC_KEY;
        e.key = ev->key;
        e.mods = mods;
    }
    if (!ec__push(r, &e)) { free(e.text); ec__full(a); return; }
    r->bytes += e.kind == EC_REC_TEXT ? len : 0;
}

void ec_record_toggle(ec_app *a) {
    ec_record *r = &a->record;
    if (r->on) {
        r->on = false;
        if (r->n == 1) ec_app_statusf(a, "Recording stopped: 1 keystroke.");
        else if (r->n) ec_app_statusf(a, "Recording stopped: %lu keystrokes.", (unsigned long)r->n);
        else ec_app_statusf(a, "Recording stopped: nothing came in.");
        return;
    }
    r->playing = false;                             /* what was being played is not played on under a new recording */
    ec__clear(r);
    r->on = true;
    ec_app_statusf(a, "Recording keystrokes. %s (%s) ends it.", ec_command_info(EC_TOOLS_RECORD)->label, ec_shortcut_display(a, EC_TOOLS_RECORD));
}

/* -------------------------------------------------------------- playback ---- */

void ec_record_stop(ec_app *a, const char *why) {
    a->record.playing = false;
    ec_app_statusf(a, "%s", why);
}

void ec_record_play(ec_app *a, int times, bool to_end) {
    ec_record *r = &a->record;
    if (!ec__shown(a)) { ec_app_statusf(a, "There is no document to play the recording into."); return; }
    if (!r->n) { ec_app_statusf(a, "No keystrokes have been recorded."); return; }
    if (r->playing) return;                         /* a key of a recording that is the playback's own: the playback going on is not begun again */
    r->on = false;                                  /* a recording going on ends without a word: the playback is the news */
    r->playing = true;
    r->at = 0;
    r->left = times > 0 ? times : 1;
    r->to_end = to_end;
    r->wait = 0;
    r->passes = 0;
    if (r->left > 1 && to_end) ec_app_statusf(a, "Playing the recording up to %d times, stopping at the end of the file.", r->left);
    else if (r->left > 1) ec_app_statusf(a, "Playing the recording %d times.", r->left);
    else ec_app_statusf(a, "Playing the recording.");
}

/* a playback ended: false when that was the last; true when the next one begins */
static bool ec__again(ec_app *a) {
    ec_record *r = &a->record;
    ec_document *d = ec__shown(a);
    char what[160];
    r->passes++;
    if (!d) { ec_record_stop(a, "The playback stopped: the document was closed."); return false; }
    if (--r->left <= 0) {
        if (r->passes == 1) ec_record_stop(a, "Played the recording.");
        else {
            snprintf(what, sizeof what, "Played the recording %lu times.", (unsigned long)r->passes);
            ec_record_stop(a, what);
        }
        return false;
    }
    if (r->to_end && d->view.caret >= d->doc.len) {
        snprintf(what, sizeof what, "Stopped at the end of the file, after %lu time%s.", (unsigned long)r->passes, r->passes == 1 ? "" : "s");
        ec_record_stop(a, what);
        return false;
    }
    r->at = 0;
    return true;
}

void ec_record_pending(ec_app *a, cui_ctx *ui) {
    ec_record *r = &a->record;
    size_t fed = 0;
    if (r->export_asked) {                          /* the file dialog is the system's: it opens when no interface is being drawn */
        r->export_asked = false;
        r->view = false;
        ec_record_export(a);
    }
    if (!r->playing) return;
    cui_request_wakeup(ui, 0);                      /* the playback goes on while nothing comes in: there has to be a next frame */
    if (r->wait) {
        r->wait--;
        if (r->wait) return;
        if (r->at >= r->n && !ec__again(a)) return; /* the last one went in and has run: the playback is judged over */
    }
    /* a key goes in with its release, one a frame: what it opens (a dialog, a list) is built before what comes after it arrives.
     * The typed text of a run goes in together: nothing of the interface changes between one character and the next. */
    r->injecting = true;
    while (r->playing && r->at < r->n && fed < EC_RECORD_TEXT_FRAME) {
        const ec_rec_event *e = &r->event[r->at];
        if (e->kind == EC_REC_TEXT) {
            cui_input_text(ui, e->text);
            fed += strlen(e->text) + 1;
        } else {
            r->took = true;
            cui_input_key(ui, (cui_key)e->key, true, e->mods);
            cui_input_key(ui, (cui_key)e->key, false, e->mods);
            if (!r->took) r->wait = 2;              /* the interface took it: a dialog shuts a frame or two later, and the keyboard comes back */
        }
        r->at++;
        if (e->kind == EC_REC_KEY) break;
    }
    r->injecting = false;
    if (r->playing && r->at >= r->n && r->wait < EC_RECORD_SETTLE) r->wait = EC_RECORD_SETTLE;
}

/* ----------------------------------------------------------------- files ---- */

static bool ec__fail(char *error, size_t cap, const char *text) {
    snprintf(error, cap, "%s", text);
    return false;
}

bool ec_record_write(const ec_record *r, FILE *file, char *error, size_t cap) {
    char combo[64], escaped[1024];
    if (fputs("; EditCraft keystroke recording\nversion 1\n", file) == EOF) return ec__fail(error, cap, "The file could not be written.");
    for (size_t i = 0; i < r->n; i++) {
        const ec_rec_event *e = &r->event[i];
        if (e->kind == EC_REC_TEXT) {
            size_t len = strlen(e->text);
            if (fputs("text ", file) == EOF) return ec__fail(error, cap, "The file could not be written.");
            for (size_t at = 0; at < len;) {        /* a long text in pieces, each ending between two characters */
                size_t piece = 0;
                while (piece < 200 && at + piece < len) piece++;
                ec__escaped(e->text + at, piece, escaped, sizeof escaped);
                if (fputs(escaped, file) == EOF) return ec__fail(error, cap, "The file could not be written.");
                at += piece;
            }
            if (fputc('\n', file) == EOF) return ec__fail(error, cap, "The file could not be written.");
        } else {
            ec__combo(e->key, e->mods, combo, sizeof combo);
            if (fprintf(file, "key %s\n", combo) < 0) return ec__fail(error, cap, "The file could not be written.");
        }
    }
    return true;
}

static int ec__hex(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* the escapes of a text line undone; NULL when there was no room for it */
static char *ec__unescaped(const char *s, size_t n) {
    char *out = (char *)malloc(n + 1);
    size_t o = 0, i = 0;
    if (!out) return NULL;
    while (i < n) {
        char c = s[i++];
        if (c == '\\' && i < n) {
            char d = s[i++];
            int h, l;
            if (d == 'n') out[o++] = '\n';
            else if (d == 'r') out[o++] = '\r';
            else if (d == 't') out[o++] = '\t';
            else if (d == '\\') out[o++] = '\\';
            else if (d == 'x' && i + 1 < n && (h = ec__hex(s[i])) >= 0 && (l = ec__hex(s[i + 1])) >= 0) { out[o++] = (char)(h * 16 + l); i += 2; }
            else { out[o++] = '\\'; out[o++] = d; } /* not an escape of this file: as it stands */
        } else out[o++] = c;
    }
    out[o] = 0;
    return out;
}

bool ec_record_read(ec_record *r, const char *text, size_t len, char *error, size_t cap) {
    ec_record got;
    const char *not_ours = "This is not a keystroke recording of this program. EditPlus' own recording files cannot be read.";
    const char *p = text, *end = text + len;
    size_t number = 0;
    bool version = false;
    memset(&got, 0, sizeof got);
    while (p < end) {
        const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
        const char *e = nl ? nl : end;
        size_t n = (size_t)(e - p);
        ec_rec_event ev;
        number++;
        if (n && p[n - 1] == '\r') n--;
        if (!n || p[0] == ';') { p = nl ? nl + 1 : end; continue; }
        memset(&ev, 0, sizeof ev);
        if (!version) {
            if (n == 9 && strncmp(p, "version 1", 9) == 0) { version = true; p = nl ? nl + 1 : end; continue; }
            ec__clear(&got);
            return ec__fail(error, cap, not_ours);
        }
        if (n > 4 && strncmp(p, "key ", 4) == 0) {
            char name[96];
            int mods, key;
            if (n - 4 >= sizeof name) goto unknown;
            memcpy(name, p + 4, n - 4);
            name[n - 4] = 0;
            if (!ec_command_parse_key(name, &mods, &key)) goto unknown;
            ev.kind = EC_REC_KEY;
            ev.key = key;
            ev.mods = mods;
        } else if (strncmp(p, "text", 4) == 0 && (n == 4 || p[4] == ' ')) {
            if (!(ev.text = ec__unescaped(p + (n > 4 ? 5 : 4), n > 4 ? n - 5 : 0))) { ec__clear(&got); return ec__fail(error, cap, "Out of memory."); }
            ev.kind = EC_REC_TEXT;
        } else {
unknown:
            ec__clear(&got);
            snprintf(error, cap, "Line %lu of the file is not one a recording is made of.", (unsigned long)number);
            return false;
        }
        if (!ec__push(&got, &ev)) {
            free(ev.text);
            ec__clear(&got);
            return ec__fail(error, cap, "The recording in the file is longer than this program can play back.");
        }
        got.bytes += ev.kind == EC_REC_TEXT ? strlen(ev.text) : 0;
        p = nl ? nl + 1 : end;
    }
    if (!version) { ec__clear(&got); return ec__fail(error, cap, not_ours); }
    ec_record_free_events(r);
    *r = got;
    return true;
}

/* the whole of an open file: NULL when there was no room for it, or when it is larger than a recording can be */
static char *ec__slurp(FILE *file, size_t *len, bool *too_long) {
    size_t cap = 1 << 16, used = 0, n;
    char *data = (char *)malloc(cap);
    if (!data) return NULL;
    while ((n = fread(data + used, 1, cap - used - 1, file)) > 0) {   /* a byte is kept for the closing NUL */
        used += n;
        if (cap - used - 1 == 0) {
            char *bigger;
            if (used >= EC_RECORD_FILE_MAX) { free(data); *too_long = true; return NULL; }
            cap *= 2;
            bigger = (char *)realloc(data, cap);
            if (!bigger) { free(data); return NULL; }
            data = bigger;
        }
    }
    data[used] = 0;
    *len = used;
    return data;
}

/* "3": a repeat count */
static bool ec__count(const char *text, long *out) {
    char *end;
    long n;
    while (*text == ' ' || *text == '\t') text++;
    if (!*text) return false;
    n = strtol(text, &end, 10);
    while (*end == ' ' || *end == '\t') end++;
    if (*end || n < 1 || n > EC_RECORD_TIMES_MAX) return false;
    *out = n;
    return true;
}

typedef bool (*ec_pick_fn)(ec_app *, bool, char *, size_t);

static ec_pick_fn ec__picker(const ec_app *a) { return a->pick_recording ? a->pick_recording : a->pick_file; }

void ec_record_export(ec_app *a) {
    ec_record *r = &a->record;
    char path[EC_PATH_MAX] = "", error[96] = "";
    ec_pick_fn pick = ec__picker(a);
    FILE *file;
    bool ok;
    if (!r->n) { ec_app_statusf(a, "Nothing has been recorded to export."); return; }
    if (!pick || !pick(a, true, path, sizeof path) || !path[0]) return;
    file = ec_host_open_write(path);
    if (!file) { ec_app_statusf(a, "The file could not be created: %s", path); return; }
    ok = ec_record_write(r, file, error, sizeof error);
    if (fclose(file) != 0) ok = false;
    if (!ok) ec_app_statusf(a, "The recording could not be written to %s. %s", path, error);
    else ec_app_statusf(a, "Exported the recording (%lu keystrokes) to %s.", (unsigned long)r->n, path);
}

void ec_record_import(ec_app *a) {
    ec_record *r = &a->record;
    char path[EC_PATH_MAX] = "", error[200];
    ec_pick_fn pick = ec__picker(a);
    FILE *file;
    char *data;
    size_t len = 0;
    bool too_long = false;
    if (!pick || !pick(a, false, path, sizeof path) || !path[0]) return;
    file = ec_host_open_read(path);
    if (!file) { ec_app_statusf(a, "The file could not be read: %s", path); return; }
    data = ec__slurp(file, &len, &too_long);
    fclose(file);
    if (!data) { ec_app_statusf(a, "%s", too_long ? "The file is too large for a keystroke recording." : "Out of memory."); return; }
    if (!ec_record_read(r, data, len, error, sizeof error)) {
        free(data);
        ec_app_statusf(a, "%s", error);
        return;
    }
    free(data);
    r->on = r->playing = false;                     /* what was recorded or played gives way to what came from the file */
    ec_app_statusf(a, "Imported a recording of %lu keystrokes.", (unsigned long)r->n);
}

/* -------------------------------------------------------------- dialogs ---- */

void ec_record_ask_open(ec_app *a) {
    ec_record *r = &a->record;
    if (!r->times[0]) snprintf(r->times, sizeof r->times, "2");
    r->error[0] = 0;
    r->generation++;
    r->ask = true;
}

void ec_record_view_open(ec_app *a) {
    a->record.generation++;
    a->record.view = true;
}

bool ec_record_dialog_open(const ec_app *a) { return a->record.ask || a->record.view; }

static void ec__ask_dialog(cui_ctx *ui, ec_app *a) {
    ec_record *r = &a->record;
    bool submit = false;
    long n = 0;
    a->dialog_open = true;
    cui_dialog(ui, "Playback Multiple", &r->ask, .width = 400) {
        cui_push_id_int(ui, (int)r->generation);    /* the controls are new each time it opens: the field that takes the keyboard at once does so again */
        int flags = cui_input(ui, "repeat count", r->times, sizeof r->times, .label = "Repeat count",
                              .error = r->error[0] ? r->error : NULL, .autofocus = true, .select_all = true, .width = CUI_FILL);
        if (flags & CUI_CHANGED) r->error[0] = 0;
        submit = (flags & CUI_SUBMITTED) != 0;
        cui_checkbox(ui, "Stop at the end of file", &r->until_end);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) r->ask = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!r->ask || !submit) return;
    if (!ec__count(r->times, &n)) {
        snprintf(r->error, sizeof r->error, "The repeat count is a whole number from 1 to %d.", EC_RECORD_TIMES_MAX);
        return;
    }
    r->ask = false;
    ec_record_play(a, (int)n, r->until_end);
    r->wait = 2;                                    /* the field that had the keyboard gives it up a frame or two after the dialog is gone */
}

static void ec__view_dialog(cui_ctx *ui, ec_app *a) {
    ec_record *r = &a->record;
    int first = 0, last = -1;
    char line[400];
    a->dialog_open = true;
    cui_dialog(ui, "View Recording", &r->view, .width = 620) {
        cui_push_id_int(ui, (int)r->generation);
        if (!r->n) cui_label(ui, "Nothing has been recorded.");
        else {
            snprintf(line, sizeof line, "%lu keystrokes. Export keeps them in a file that Import reads again.", (unsigned long)r->n);
            cui_label(ui, line);
            cui_virtual_list_begin(ui, "recording", (int)r->n, 30, (cui_size){ CUI_SIZE_FIXED, 300 }, &first, &last);
            for (int i = first > 0 ? first : 0; i < (int)r->n && i <= last; i++) {
                ec_record_describe(a, &r->event[i], line, sizeof line);
                cui_list_item(ui, line);
            }
            cui_virtual_list_end(ui);
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Export...", .disabled = r->n == 0)) r->export_asked = true;   /* its file dialog opens when the next frame begins */
            if (cui_button(ui, "Close", .variant = CUI_BUTTON_PRIMARY)) r->view = false;
        }
        cui_pop_id(ui);
    }
}

void ec_record_dialog(cui_ctx *ui, ec_app *a) {
    if (a->record.ask) ec__ask_dialog(ui, a);
    if (a->record.view) ec__view_dialog(ui, a);
}

void ec_record_discard(ec_record *r) { ec_record_free_events(r); }

void ec_record_free(ec_app *a) { ec_record_discard(&a->record); }
