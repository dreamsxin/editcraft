/* Local, opt-in snapshots of the editor state, not of keyboard events. */
#include "app/app.h"
#include "app/host.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EC_INSPECT_TEXT_MAX 4096
#define EC_INSPECT_JSON_MAX (EC_INSPECT_TEXT_MAX * 6 + 1024)

bool ec_inspect_start(ec_inspector *s, const char *path, bool text) {
    static const char starting[] = "{\"version\":1,\"status\":\"starting\"}\n";
    size_t len;
    if (s->path || !path || !*path) return false;
    s->path = ec_host_full_path(path);
    /* realpath on POSIX needs an existing leaf, so resolve just the parent. */
    if (!s->path) {
        const char *name = ec_path_name(path);
        char *folder = NULL, *absolute = NULL;
        if (!*name) return false;
        if (name == path) absolute = ec_host_full_path(".");
        else {
            len = (size_t)(name - path);
            folder = malloc(len + 1);
            if (folder) {
                memcpy(folder, path, len);
                folder[len] = 0;
                absolute = ec_host_full_path(folder);
            }
        }
        if (absolute) s->path = ec_path_join(absolute, name);
        free(absolute);
        free(folder);
    }
    if (!s->path) return false;
    len = strlen(s->path);
    s->temp = malloc(len + 5);
    if (s->temp) snprintf(s->temp, len + 5, "%s.tmp", s->path);
    if (!s->temp || !ec_host_publish(s->path, s->temp, starting, sizeof starting - 1, false)) {
        free(s->path);
        free(s->temp);
        s->path = s->temp = NULL;
        return false;
    }
    s->text = text;
    return true;
}

/* Small UTF-8 JSON string writer. Bad document bytes become replacement
 * characters. The caller reserves six bytes per input byte plus the quotes. */
static size_t ec_inspect_string(char *out, const char *text, size_t len) {
    size_t pos = 0;
    out[pos++] = '"';
    for (size_t i = 0; i < len;) {
        unsigned char ch = (unsigned char)text[i];
        if (ch == '"' || ch == '\\') { out[pos++] = '\\'; out[pos++] = (char)ch; i++; }
        else if (ch < 0x20) { snprintf(out + pos, 7, "\\u%04x", (unsigned)ch); pos += 6; i++; }
        else if (ch < 0x80) out[pos++] = text[i++];
        else {
            size_t end = ec_utf8_next(text, len, i);
            if (ec_utf8_valid(text + i, end - i)) {
                memcpy(out + pos, text + i, end - i);
                pos += end - i;
            } else { memcpy(out + pos, "\\ufffd", 6); pos += 6; }
            i = end;
        }
    }
    out[pos++] = '"';
    return pos;
}

void ec_inspect_stage(cui_ctx *ui, ec_app *a) {
    ec_inspector *s = &a->inspect;
    const ec_document *d;
    char json[EC_INSPECT_JSON_MAX];
    size_t pos;
    if (!s->path || s->failed) return;
    d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    pos = (size_t)snprintf(json, sizeof json, "{\"version\":1,\"status\":\"ready\",\"window_focused\":%s,\"dpi_percent\":%d,\"document\":",
                           cui_window_focused(ui) ? "true" : "false", (int)lroundf(cui_dpi_scale(ui) * 100.0f));
    if (d) {
        size_t line = ec_view_caret_line(&d->view);
        size_t start, end;
        ec_view_sel(&d->view, &start, &end);
        pos += (size_t)snprintf(json + pos, sizeof json - pos,
            "{\"tab\":%d,\"bytes\":%zu,\"modified\":%s,\"caret\":{\"byte\":%zu,\"line\":%zu,\"column\":%d},"
            "\"selection\":{\"start_byte\":%zu,\"end_byte\":%zu},\"top_line\":%zu",
            a->active + 1, d->doc.len, d->doc.modified ? "true" : "false", d->view.caret, line + 1,
            ec_view_caret_col(&d->view) + 1, start, end, d->view.top_line + 1);
        size_t first, last;
        int left, right;
        if (ec_view_column_range(&d->view, &first, &left, &last, &right)) {
            pos += (size_t)snprintf(json + pos, sizeof json - pos,
                ",\"column_selection\":{\"first_line\":%zu,\"last_line\":%zu,\"left_column\":%d,\"right_column\":%d,\"tracking\":%s}",
                first + 1, last + 1, left + 1, right + 1,
                ec_view_column_mode(&d->view) == EC_COLUMN_TRACK ? "true" : "false");
        }
        if (s->text) {
            char text[EC_INSPECT_TEXT_MAX + 1];
            size_t from = ec_doc_line_start(&d->doc, line), total = ec_view_line_len(&d->view, line);
            size_t n = total > EC_INSPECT_TEXT_MAX ? EC_INSPECT_TEXT_MAX : total;
            while (n && n < total && ((unsigned char)ec_doc_char(&d->doc, from + n) & 0xC0) == 0x80) n--;
            ec_doc_copy(&d->doc, from, from + n, text, sizeof text);
            pos += (size_t)snprintf(json + pos, sizeof json - pos, ",\"line_truncated\":%s,\"line_text\":", n < total ? "true" : "false");
            pos += ec_inspect_string(json + pos, text, n);
        }
        json[pos++] = '}';
    } else { memcpy(json + pos, "null", 4); pos += 4; }
    if (s->has_ime_anchor && !a->dialog_open && !a->menu_open) {
        cui_rect r = s->ime_anchor;
        pos += (size_t)snprintf(json + pos, sizeof json - pos,
            ",\"ime_anchor\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}}\n",
            (int)lroundf(r.x), (int)lroundf(r.y), (int)lroundf(r.w), (int)lroundf(r.h));
    } else pos += (size_t)snprintf(json + pos, sizeof json - pos, ",\"ime_anchor\":null}\n");
    if (s->last && pos == s->last_size && memcmp(s->last, json, pos) == 0) return;
    free(s->pending);
    s->pending = malloc(pos);
    if (!s->pending) {
        s->failed = true;
        ec_app_statusf(a, "Could not prepare the inspection snapshot.");
        return;
    }
    memcpy(s->pending, json, pos);
    s->pending_size = pos;
    /* An idle CUI loop would otherwise wait for an unrelated input event
     * after presenting this frame and before the caller can publish it. */
    cui_request_wakeup(ui, 0);
}

void ec_inspect_flush(ec_app *a) {
    ec_inspector *s = &a->inspect;
    if (!s->pending || s->failed) return;
    if (!ec_host_publish(s->path, s->temp, s->pending, s->pending_size, true)) {
        s->failed = true;
        ec_app_statusf(a, "Could not publish the inspection snapshot.");
        return;
    }
    free(s->last);
    s->last = s->pending;
    s->last_size = s->pending_size;
    s->pending = NULL;
    s->pending_size = 0;
}

void ec_inspect_free(ec_inspector *s) {
    static const char closed[] = "{\"version\":1,\"status\":\"closed\"}\n";
    if (s->path && s->temp) ec_host_publish(s->path, s->temp, closed, sizeof closed - 1, true);
    free(s->path);
    free(s->temp);
    free(s->last);
    free(s->pending);
    memset(s, 0, sizeof *s);
}
