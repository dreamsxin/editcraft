#include "app/app.h"
#include "app/search_web.h"

#include <stdlib.h>
#include <string.h>

/* Check again at confirmation and dispatch. Playback can start in the same
 * command queue as Search Web, before the dialog has taken the keyboard. */
static bool web_available(const ec_app *a) {
    return !a->record.playing && !a->record.injecting && a->ask == EC_ASK_NONE &&
           !a->workspace_session.reload && !ec_filechanges_dialog_open(a) &&
           a->active >= 0 && a->active < a->count && !a->docs[a->active].hex && !a->print.preview;
}

static void web_clear(ec_search_web *w) {
    unsigned generation = w->generation;
    memset(w, 0, sizeof *w);
    w->generation = generation;
}

static const char web_too_long[] = "Use at most 512 UTF-8 bytes for a web search.";

/* Only the value of q comes from the document. Escape each UTF-8 byte except
 * RFC 3986 unreserved ASCII, including '%' even in an existing escape. */
static const char *web_preview(ec_search_web *w, size_t len) {
    static const char base[] = "https://duckduckgo.com/?q=";
    static const char hex[] = "0123456789ABCDEF";
    size_t pos = sizeof base - 1;
    w->url[0] = 0;
    if (len > EC_SEARCH_WEB_MAX || len > (sizeof w->url - sizeof base) / 3) return web_too_long;
    if (memchr(w->query, 0, len) || !ec_utf8_valid(w->query, len)) return "Use UTF-8 text without NUL bytes.";
    if (strspn(w->query, " \t\r\n\v\f") == len) return "Enter a search query.";
    memcpy(w->url, base, pos);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)w->query[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '.' || c == '_' || c == '~') {
            w->url[pos++] = (char)c;
        } else {
            w->url[pos++] = '%';
            w->url[pos++] = hex[c >> 4];
            w->url[pos++] = hex[c & 15];
        }
    }
    w->url[pos] = 0;
    return NULL;
}

static const char *web_selection(ec_search_web *w, ec_view *v) {
    size_t first, last, len;
    int left, right;
    if (ec_view_column_range(v, &first, &left, &last, &right)) {
        /* Never take a linear slice across unselected columns. */
        if (last - first > EC_SEARCH_WEB_MAX || right - left > EC_SEARCH_WEB_MAX) return web_too_long;
        char *block = ec_view_column_text(v, &len);
        if (!block) return "Select text to search.";
        if (len <= EC_SEARCH_WEB_MAX) memcpy(w->query, block, len + 1);
        free(block);
    } else {
        ec_view_sel(v, &first, &last);
        if (first == last && (ec_view_virtual_cells(v) || !ec_view_word_at(v, v->caret, &first, &last)))
            return "Select text or place the caret on a word.";
        if (last - first > EC_SEARCH_WEB_MAX) return web_too_long;
        len = ec_doc_copy(v->doc, first, last, w->query, sizeof w->query);
    }
    return web_preview(w, len);
}

bool ec_search_web_open(ec_app *a) {
    ec_search_web *w = &a->web_search;
    if (w->open || w->approved || !web_available(a)) return false;
    if (!a->open_url) {
        ec_app_statusf(a, "Web addresses cannot be opened from here.");
        return false;
    }
    ec_document *d = &a->docs[a->active];
    const char *error = web_selection(w, &d->view);
    if (error) {
        web_clear(w);
        ec_app_statusf(a, "Search Web | %s", error);
        return false;
    }
    w->serial = d->serial;
    w->generation++;
    w->open = true;
    return true;
}

void ec_search_web_dialog(cui_ctx *ui, ec_app *a) {
    ec_search_web *w = &a->web_search;
    if (!w->open) return;
    if (!web_available(a) || !a->open_url || a->docs[a->active].serial != w->serial) {
        web_clear(w);
        return;
    }
    bool confirm = false;
    a->dialog_open = true;
    cui_dialog(ui, "Search Web", &w->open, .width = 560,
               .description = "Search sends this query to DuckDuckGo in your default browser. Review it for private information first.") {
        cui_push_id_int(ui, (int)w->generation);
        int flags = cui_textarea(ui, "web query", w->query, sizeof w->query, .label = "Query",
                                 .width = CUI_FILL, .height = 96, .autofocus = true, .select_all = true);
        const char *error = web_preview(w, strlen(w->query));
        cui_input(ui, "web url", w->url, sizeof w->url, .label = "Browser URL", .width = CUI_FILL,
                  .read_only = true, .error = error);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) w->open = false;
            if (cui_button(ui, "Search", .variant = CUI_BUTTON_PRIMARY, .disabled = error != NULL))
                confirm = !error && !(flags & CUI_CHANGED);
        }
        cui_pop_id(ui);
    }
    if (!w->open) web_clear(w);
    else if (confirm) {
        w->open = false;
        w->approved = true;
        cui_request_wakeup(ui, 0);
    }
}

void ec_search_web_pending(ec_app *a) {
    ec_search_web *w = &a->web_search;
    if (!w->approved) return;
    /* Consume consent once, for the exact URL shown at confirmation. */
    w->approved = false;
    if (web_available(a) && a->open_url && a->docs[a->active].serial == w->serial && w->url[0])
        a->open_url(a, w->url);
    web_clear(w);
}
