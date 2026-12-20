#include "app/acp.h"
#include "app/app.h"

#include <stdlib.h>
#include <string.h>

/* Type indexes and the decoded resources have the same lifetime. Cache bad
 * files too: an ordinary space must not reparse them on every keystroke. */
typedef struct ec_acp_table {
    ec_clip_library clips;
    bool tried, case_sensitive;
} ec_acp_table;

static ec_acp_table tables[EC_FILE_TYPE_MAX];

void ec_acp_refresh(void) {
    for (size_t i = 0; i < EC_FILE_TYPE_MAX; i++) ec_clip_library_free(&tables[i].clips);
    memset(tables, 0, sizeof tables);
}

void ec_acp_init(ec_app *a) {
    a->quick_insert = false;
}

void ec_acp_free(ec_app *a) {
    (void)a;
    ec_acp_refresh();
}

/* Supply the header required by the shared Cliptext reader even for an ACP
 * starting directly with #T=. Only ACP comments and ^; need preprocessing.
 * Keep the original line endings and leave ^!, ^^, ^#, ^@ and ^% intact. */
static bool ec_acp_parse(ec_acp_table *table, const char *text, size_t len) {
    static const char header[] = "#TITLE=ACP\n";
    if (!text || len > SIZE_MAX - sizeof header || memchr(text, 0, len)) return false;
    char *source = malloc(sizeof header + len);
    if (!source) return false;
    size_t used = sizeof header - 1;
    memcpy(source, header, used);
    bool entries = false;
    size_t i = len >= 3 && memcmp(text, "\xef\xbb\xbf", 3) == 0 ? 3 : 0;
    while (i < len) {
        size_t line = i;
        while (i < len && text[i] != '\r' && text[i] != '\n') i++;
        size_t n = i - line;
        int term;
        ec_eol_at(text, len, i, &term);
        i += (size_t)term;
        if (text[line] == ';') continue;
        if (n >= 3 && memcmp(text + line, "#T=", 3) == 0) entries = true;
        if (!entries) {
            if (n == 7 && memcmp(text + line, "#CASE=", 6) == 0)
                table->case_sensitive = text[line + 6] == 'y' || text[line + 6] == 'Y';
            continue;
        }
        if (n >= 2 && text[line] == '^' && text[line + 1] == ';') line++;
        memcpy(source + used, text + line, i - line);
        used += i - line;
    }
    bool ok = entries && ec_clip_library_parse(&table->clips, source, used);
    free(source);
    return ok;
}

bool ec_acp_load(int type) {
    if (type < 0 || type >= EC_FILE_TYPE_MAX) return false;
    ec_acp_table *table = &tables[type];
    if (!table->tried) {
        size_t length;
        const char *text = ec_file_type_acp(type, &length);
        table->tried = true;
        if (!ec_acp_parse(table, text, length)) return false;
    }
    return table->clips.count != 0;
}

static unsigned char ec_acp_lower(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c;
}

static bool ec_acp_word(unsigned char c) {
    return c >= 0x80 || c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* Match whole words, not the "if" of "endif". A title can itself include
 * delimiters, so prefer the longest matching abbreviation at the caret. */
static const ec_clip_entry *ec_acp_match(const ec_acp_table *table, const ec_view *v) {
    const ec_clip_entry *best = NULL;
    size_t length = 0;
    for (size_t i = 0; i < table->clips.count; i++) {
        const ec_clip_entry *entry = &table->clips.entries[i];
        size_t n = strlen(entry->name);
        if (n <= length || n > v->caret) continue;
        size_t start = v->caret - n;
        if (start && ec_acp_word((unsigned char)entry->name[0]) &&
            ec_acp_word((unsigned char)ec_doc_char(v->doc, start - 1))) continue;
        size_t j = 0;
        for (; j < n; j++) {
            unsigned char c = (unsigned char)ec_doc_char(v->doc, start + j);
            unsigned char key = (unsigned char)entry->name[j];
            if (c != key && (table->case_sensitive || ec_acp_lower(c) != ec_acp_lower(key))) break;
        }
        if (j == n) { best = entry; length = n; }
    }
    return best;
}

static bool ec_acp_can_edit(const ec_document *d) {
    if (!d || d->hex || d->doc.read_only || d->view.doc != &d->doc) return false;
    const ec_view *v = &d->view;
    return v->caret <= d->doc.len && !ec_view_has_sel(v) && !ec_view_virtual_cells(v) &&
           !ec_view_word_count(v) && ec_view_column_mode(v) == EC_COLUMN_NONE;
}

bool ec_acp_apply(ec_app *a, ec_document *d, size_t start, const char *body) {
    if (!a || !ec_acp_can_edit(d) || start > d->view.caret) return false;
    if (!ec_view_complete_clip(&d->view, start, d->view.caret, body, ec_app_datetime(a, EC_DT_DATE), a->quick_insert))
        return false;
    ec_view_ensure_visible(&d->view);
    return true;
}

bool ec_acp_expand_space(ec_app *a, ec_document *d, bool suppress) {
    if (!a || suppress || !ec_acp_can_edit(d) || !d->auto_completion || !d->view.caret ||
        (a->suggest.open && a->suggest.bodies) || !ec_acp_load(d->file_type))
        return false;
    const ec_clip_entry *entry = ec_acp_match(&tables[d->file_type], &d->view);
    if (!entry) return false;
    /* Syntax highlighting can be hidden without changing the syntax rules. */
    ec_lexer lx = { ec_file_type_syntax(d->file_type), ec_file_type_host(d->file_type) };
    if (!ec_syntax_can_complete(&lx, &d->doc, &d->lex, d->view.caret)) return false;
    if (!ec_acp_apply(a, d, d->view.caret - strlen(entry->name), entry->body)) return false;
    ec_suggest_close(a);
    return true;
}

bool ec_acp_suggest_cliptext(ec_app *a, ec_document *d) {
    if (!a || !ec_acp_can_edit(d) || a->active < 0 || a->active >= a->count || d != &a->docs[a->active]) return false;
    return ec_suggest_clips(a, ec_cliptext_current(&a->cliptext));
}
