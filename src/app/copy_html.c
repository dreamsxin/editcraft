/* Edit > Clipboard > Copy as HTML writes HTML source, not rendered text. */
#include "app/app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ec_html {
    char *text;
    size_t len, cap;
} ec_html;

static bool ec_html_add(ec_html *out, const char *s, size_t len) {
    if (len >= SIZE_MAX - out->len) return false;
    size_t need = out->len + len + 1;
    if (need > out->cap) {
        size_t cap = need > SIZE_MAX / 2 ? need : need * 2;
        char *text = realloc(out->text, cap);
        if (!text) return false;
        out->text = text;
        out->cap = cap;
    }
    memcpy(out->text + out->len, s, len);
    out->len += len;
    out->text[out->len] = 0;
    return true;
}

static bool ec_html_escape(ec_html *out, const char *text, size_t len) {
    size_t start = 0;
    for (size_t i = 0; i < len; i++) {
        const char *entity;
        switch (text[i]) {
        case '<': entity = "&lt;"; break;
        case '>': entity = "&gt;"; break;
        case '&': entity = "&amp;"; break;
        case '"': entity = "&quot;"; break;
        case '\'': entity = "&#39;"; break;
        case '\0': entity = "&#xfffd;"; break;
        default: continue;
        }
        if (!ec_html_add(out, text + start, i - start) || !ec_html_add(out, entity, strlen(entity))) return false;
        start = i + 1;
    }
    return ec_html_add(out, text + start, len - start);
}

/* Lex the entire logical line before clipping its tokens to the selection. */
static bool ec_html_line(ec_html *out, cui_ctx *ui, ec_app *a, ec_document *d, const ec_lexer *lx,
                         size_t line, const char *text, size_t start, size_t end) {
    ec_token local[128], *tokens = local;
    ec_lex_state state;
    size_t count = 0, cap = sizeof local / sizeof *local;
    if (lx && ec_lex_state_at(lx, &d->doc, &d->lex, line, &state)) {
        for (;;) {
            ec_lex_state current = state;
            if (ec_syntax_line(lx, text, ec_view_line_len(&d->view, line), &current, tokens, cap, &count)) break;
            if (tokens != local) free(tokens);
            if (cap > SIZE_MAX / sizeof *tokens / 2) return false;
            cap *= 2;
            tokens = malloc(cap * sizeof *tokens);
            if (!tokens) return false;
        }
    }
    for (size_t i = 0; i < count && start < end; i++) {
        size_t from = tokens[i].pos, to = from + tokens[i].len;
        if (from >= end) break;
        if (to <= start) continue;
        if (from < start) from = start;
        if (to > end) to = end;
        if (!ec_html_escape(out, text + start, from - start)) goto failed;
        uint32_t rgb = ec_editor_kind_rgb(ui, a, d, tokens[i].kind);
        char tag[48];
        snprintf(tag, sizeof tag, "<span style=\"color:#%02X%02X%02X\">", rgb & 255u, (rgb >> 8) & 255u, (rgb >> 16) & 255u);
        if (!ec_html_add(out, tag, strlen(tag)) || !ec_html_escape(out, text + from, to - from) ||
            !ec_html_add(out, "</span>", sizeof "</span>" - 1)) goto failed;
        start = to;
    }
    if (tokens != local) free(tokens);
    return ec_html_escape(out, text + start, end - start);
failed:
    if (tokens != local) free(tokens);
    return false;
}

bool ec_copy_as_html(cui_ctx *ui, ec_app *a, ec_document *d) {
    ec_html out = { 0 };
    ec_lexer lx;
    size_t start, end;
    ec_view_sel(&d->view, &start, &end);
    if (start == end || ec_view_word_count(&d->view) > 1) return false;
    bool syntax = ec_app_lexer(a, d, &lx);
    bool ok = ec_html_add(&out, "<pre><code>", sizeof "<pre><code>" - 1);
    for (size_t line = ec_doc_line_of(&d->doc, start); ok && start < end; line++) {
        size_t base = ec_doc_line_start(&d->doc, line), limit = ec_doc_line_end(&d->doc, line);
        char *text = ec_doc_slice(&d->doc, base, limit);
        if (limit > end) limit = end;
        ok = text && ec_html_line(&out, ui, a, d, syntax ? &lx : NULL, line, text, start - base, limit - base);
        free(text);
        start = limit;
    }
    if (ok) ok = ec_html_add(&out, "</code></pre>", sizeof "</code></pre>" - 1);
    if (ok) cui_set_clipboard_text(ui, out.text);
    free(out.text);
    return ok;
}
