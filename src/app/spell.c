/* Tools > Spell Check. Positions always refer to the active document's UTF-8
 * bytes. Neither the scanner nor the dictionary retains a pointer into it. */
#include "app/app.h"
#include "app/spell.h"

#include <stdlib.h>
#include <string.h>

/* A scan may yield even inside a long word, URL or quoted HTML attribute. */
typedef struct spell_scan {
    size_t pos, start, url_at, url_end, url_limit;
    bool word, all_caps, mixed, tag, comment, url_tail;
    char quote;
} spell_scan;

static bool upper(uint32_t c) {
    return (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7);
}

static bool letter(uint32_t c, bool latin_only) {
    if (upper(c) || (c >= 'a' && c <= 'z') || (c >= 0xdf && c <= 0xff && c != 0xf7)) return true;
    if (latin_only) return false;
    return (c >= 0x100 && c <= 0x2af) || (c >= 0x370 && c <= 0x52f) ||
           (c >= 0x1e00 && c <= 0x1eff) || (c >= 0x3041 && c <= 0x30ff) ||
           (c >= 0x3400 && c <= 0x9fff) || (c >= 0xac00 && c <= 0xd7a3);
}

static uint32_t scalar(const ec_doc *doc, size_t pos, size_t *bytes) {
    uint32_t c = (unsigned char)ec_doc_char(doc, pos);
    *bytes = 1;
    if (c >= 128) {
        int n = ec_doc_decode(doc, pos, &c);
        if (n > 0) *bytes = (size_t)n;
    }
    return c;
}

/* Use the editor's URL and e-mail recognizer. Keep the next hit, or the
 * extent known to be clear. Overlap windows for addresses at their edges. */
static bool skip_url(spell_scan *scan, const ec_doc *doc, size_t stop) {
    size_t p = scan->pos;
    if (scan->url_tail) {
        while (p < stop) {
            unsigned char c = (unsigned char)ec_doc_char(doc, p);
            if (c <= ' ' || c == 127 || strchr("\"'<>", c)) { scan->url_tail = false; break; }
            p++;
        }
        if (p != scan->pos) { scan->pos = p; return true; }
    }
    if (p < scan->url_at) return false;
    if (p >= scan->url_end) {
        char text[4097];
        size_t n = doc->len - p, at, len;
        if (n >= sizeof text) n = sizeof text - 1;
        ec_doc_copy(doc, p, p + n, text, sizeof text);
        if (!ec_search_url(text, n, 0, &at, &len)) {
            scan->url_at = scan->url_end = p + (n < doc->len - p ? n / 2 : n);
            return false;
        }
        scan->url_at = p + at;
        scan->url_end = p + at + len;
        scan->url_limit = p + n;
        if (p < scan->url_at) return false;
    }
    /* When the hit reaches the window edge, finish skipping its body. */
    scan->pos = scan->url_end;
    scan->url_tail = scan->url_end == scan->url_limit && scan->url_end < doc->len;
    return true;
}

static bool skip_markup(spell_scan *scan, const ec_doc *doc) {
    size_t p = scan->pos;
    char c = ec_doc_char(doc, p);
    if (!scan->tag) {
        if (c != '<') return false;
        char next = ec_doc_char(doc, p + 1);
        if (!letter((unsigned char)next, true) && next != '/' && next != '!' && next != '?') return false;
        scan->tag = true;
        scan->comment = next == '!' && ec_doc_char(doc, p + 2) == '-' && ec_doc_char(doc, p + 3) == '-';
    } else if (scan->comment) {
        if (c == '>' && ec_doc_char(doc, p - 1) == '-' && ec_doc_char(doc, p - 2) == '-') scan->tag = false;
    } else if (scan->quote) {
        if (scan->quote == c) scan->quote = 0;
    } else if (c == '\'' || c == '"') scan->quote = c;
    else if (c == '>') scan->tag = false;
    scan->pos++;
    return true;
}

/* A word is a run of letters, including apostrophes between letters. Keep
 * its original spelling for Replace All, Ignore All and case-sensitive Add. */
static bool next_word(spell_scan *scan, const ec_doc *doc, const ec_spell_options *o, size_t stop, char word[128]) {
    while (scan->pos < stop || (scan->word && scan->pos == doc->len)) {
        size_t p = scan->pos, bytes = 1;
        if (!scan->word) {
            if (o->skip_html && skip_markup(scan, doc)) continue;
            if (o->ignore_urls && skip_url(scan, doc, stop)) continue;
        }
        uint32_t c = p < doc->len ? scalar(doc, p, &bytes) : 0;
        if (letter(c, o->latin_only)) {
            if (!scan->word) {
                scan->word = true;
                scan->start = p;
                scan->all_caps = true;
                scan->mixed = false;
            } else if (upper(c)) scan->mixed = true;
            if (!upper(c)) scan->all_caps = false;
        } else if (scan->word) {
            size_t after;
            if ((c == '\'' || c == 0x2019) && p + bytes < doc->len && letter(scalar(doc, p + bytes, &after), o->latin_only)) {
                scan->pos += bytes;
                continue;
            }
            scan->word = false;
            if (p - scan->start >= 128 || (o->ignore_caps && scan->all_caps) || (o->ignore_mixed && scan->mixed)) continue;
            ec_doc_copy(doc, scan->start, p, word, 128);
            return true;
        }
        scan->pos += bytes;
    }
    return false;
}

/* User dictionary: UTF-8, one =Exact or ~folded entry per line. ! entries
 * live only for this check (Ignore All). Lookups use the sorted keys. */
typedef struct spell_words {
    char **keys;
    size_t count, cap;
    ec_host_stamp stamp;
    bool exists;
} spell_words;

static void make_key(char key[129], char kind, const char *word) {
    key[0] = kind;
    size_t n = strlen(word);
    memcpy(key + 1, word, n + 1);
    if (kind != '~') return;
    /* Lowercasing the English and Latin-1 capitals preserves UTF-8 length. */
    for (size_t i = 0; i < n; i = ec_utf8_next(word, n, i)) {
        uint32_t c;
        ec_utf8_decode(word, n, i, &c);
        if (upper(c)) ec_utf8_encode(key + 1 + i, c + 32);
    }
}

static int key_compare(const void *left, const void *right) {
    return strcmp(*(char *const *)left, *(char *const *)right);
}

static bool accepted(const spell_words *words, const char *word) {
    if (!words->count) return false;
    char key[129], *ptr = key;
    for (const char *kind = "=!~"; *kind; kind++) {
        make_key(key, *kind, word);
        if (bsearch(&ptr, words->keys, words->count, sizeof ptr, key_compare)) return true;
    }
    return false;
}

static bool append_key(spell_words *words, const char *key) {
    if (words->count == words->cap) {
        size_t cap = words->cap ? words->cap * 2 : 32;
        if (cap < words->cap || cap > SIZE_MAX / sizeof(char *)) return false;
        char **keys = (char **)realloc(words->keys, cap * sizeof *keys);
        if (!keys) return false;
        words->keys = keys;
        words->cap = cap;
    }
    size_t n = strlen(key) + 1;
    char *copy = (char *)malloc(n);
    if (!copy) return false;
    memcpy(copy, key, n);
    words->keys[words->count++] = copy;
    return true;
}

static bool load_words(spell_words *words, const char *path) {
    if (!path || !ec_host_exists(path)) return true;
    words->exists = true;
    if (!ec_host_file_stamp(path, &words->stamp)) return false;
    FILE *file = ec_host_open_read(path);
    if (!file) return false;
    char line[132];
    bool ok = true;
    while (fgets(line, sizeof line, file)) {
        size_t n = strcspn(line, "\r\n");
        line[n] = 0;
        if (!n) continue;
        if (n < 2 || n > 128 || (line[0] != '=' && line[0] != '~') || !ec_utf8_valid(line, n) || !append_key(words, line)) {
            ok = false;
            break;
        }
    }
    if (ferror(file)) ok = false;
    fclose(file);
    if (words->count) qsort(words->keys, words->count, sizeof(char *), key_compare);
    return ok;
}

static bool save_words(spell_words *words, const char *dir) {
    if (!dir || !*dir || !ec_host_make_dir(dir)) return false;
    char *path = ec_path_join(dir, "spell-user.txt"), *temp = ec_path_join(dir, "spell-user.txt.tmp");
    ec_host_stamp now;
    bool ok = path && temp && (!words->exists || (ec_host_file_stamp(path, &now) &&
              now.written == words->stamp.written && now.size == words->stamp.size));
    size_t len = 0;
    for (size_t i = 0; i < words->count; i++) {
        if (*words->keys[i] != '!') len += strlen(words->keys[i]) + 1;
    }
    char *data = ok ? (char *)malloc(len) : NULL;
    if (data) {
        size_t pos = 0;
        for (size_t i = 0; i < words->count; i++) {
            if (*words->keys[i] == '!') continue;
            size_t n = strlen(words->keys[i]);
            memcpy(data + pos, words->keys[i], n);
            pos += n;
            data[pos++] = '\n';
        }
        ok = ec_host_publish(path, temp, data, len, words->exists);
        if (ok) words->exists = ec_host_file_stamp(path, &words->stamp);
    } else ok = false;
    free(data);
    free(temp);
    free(path);
    return ok;
}

static bool remember(spell_words *words, const char *dir, char kind, const char *word) {
    char key[129];
    make_key(key, kind, word);
    if (!append_key(words, key)) return false;
    if (kind != '!' && !save_words(words, dir)) {
        free(words->keys[--words->count]);
        return false;
    }
    qsort(words->keys, words->count, sizeof(char *), key_compare);
    return true;
}

/* The modal session. Replace All gathers eligible offsets in slices, leaving
 * the document untouched until the whole list is ready to apply backwards. */
typedef enum spell_action {
    SPELL_NONE, SPELL_REPLACE, SPELL_ALL, SPELL_IGNORE, SPELL_IGNORE_ALL, SPELL_ADD, SPELL_UNCAP, SPELL_OPTIONS
} spell_action;

typedef struct ec_spell_session {
    uint64_t serial, seq;
    ec_spell_dict *dict;
    spell_words words;
    spell_scan scan, following;
    spell_action action;
    bool found, gathering, failed;
    size_t *matches, count, cap;
    char word[128], change[256], suggestions[8][128], error[256];
    int suggested, selected;
    char known[256][128];
} ec_spell_session;

void ec_spell_free(ec_app *a) {
    ec_spell_session *s = a->spell.session;
    a->spell.open = false;
    if (!s) return;
    if (s->dict) ec_spell_dict_free(s->dict);
    for (size_t i = 0; i < s->words.count; i++) free(s->words.keys[i]);
    free(s->words.keys);
    free(s->matches);
    free(s);
    a->spell.session = NULL;
}

bool ec_spell_open(ec_app *a) {
    if (a->active < 0 || a->active >= a->count || a->docs[a->active].hex) return false;
    ec_spell_free(a);
    ec_spell_session *s = (ec_spell_session *)calloc(1, sizeof *s);
    if (!s) { ec_app_statusf(a, "Spell Checker: Out of memory."); return false; }
    a->spell.session = s;
    a->spell.generation++;
    a->spell.open = true;
    s->serial = a->docs[a->active].serial;
    s->seq = a->docs[a->active].doc.edit_seq;
    s->dict = ec_spell_dict_open(&a->prefs.spell, s->error, sizeof s->error);
    if (!s->dict) {
        s->failed = true;
        if (!s->error[0]) snprintf(s->error, sizeof s->error, "No English dictionary available. Choose one in Options.");
        return true;
    }
    char *path = a->config_dir ? ec_path_join(a->config_dir, "spell-user.txt") : NULL;
    if (!load_words(&s->words, path)) {
        s->failed = true;
        snprintf(s->error, sizeof s->error, "Cannot read the user dictionary (spell-user.txt).");
    }
    free(path);
    return true;
}

static bool match_push(ec_spell_session *s, size_t pos) {
    if (s->count == s->cap) {
        size_t cap = s->cap ? s->cap * 2 : 64;
        if (cap < s->cap || cap > SIZE_MAX / sizeof(size_t)) return false;
        size_t *matches = (size_t *)realloc(s->matches, cap * sizeof *matches);
        if (!matches) return false;
        s->matches = matches;
        s->cap = cap;
    }
    s->matches[s->count++] = pos;
    return true;
}

/* A document edit rescans the line prefix and moves the following line
 * starts. Collapse dense runs into a single edit instead of doing quadratic
 * work on e.g. a long minified file. Never swallow a bookmark/fold anchor,
 * or increase the step beyond the document's history budget. */
static bool apply_replacements(ec_spell_session *s, ec_doc *doc, size_t old, size_t len) {
    size_t begin = s->matches[0], end = s->matches[s->count - 1] + old;
    size_t span = end - begin, unchanged = span - s->count * old;
    if (s->count >= 512 && !doc->nmarkers && !doc->nfold &&
        unchanged <= (((size_t)64 << 20) - s->count * (old + len)) / 2) {
        size_t total = unchanged + s->count * len;
        char *text = (char *)malloc(total + 1);
        if (!text) return false;
        size_t pos = begin, written = 0;
        for (size_t i = 0; i < s->count; i++) {
            size_t at = s->matches[i];
            ec_doc_copy(doc, pos, at, text + written, total + 1 - written);
            written += at - pos;
            memcpy(text + written, s->change, len);
            written += len;
            pos = at + old;
        }
        bool ok = ec_doc_replace(doc, begin, span, text, total);
        free(text);
        return ok;
    }
    for (size_t i = s->count; i > 0; i--) {
        if (!ec_doc_replace(doc, s->matches[i - 1], old, s->change, len)) return false;
    }
    return true;
}

static void replace_matches(ec_spell_session *s, ec_document *d) {
    size_t old = strlen(s->word), len = strlen(s->change);
    size_t caret = s->scan.start + len;
    /* ec_doc trims individual records past its 64 MiB history limit. Do not
     * allow the earliest replacements in this step to become irreversible. */
    if (s->count > ((size_t)64 << 20) / (old + len)) {
        s->count = 0;
        s->gathering = false;
        snprintf(s->error, sizeof s->error, "Too many replacements for one undo step. Use Replace instead.");
        return;
    }
    ec_doc_begin_step(&d->doc);
    bool ok = !d->doc.read_only && apply_replacements(s, &d->doc, old, len);
    ec_doc_end_step(&d->doc);
    s->count = 0;
    s->gathering = false;
    if (!ok) {
        if (s->seq != d->doc.edit_seq) ec_doc_undo(&d->doc, NULL);
        s->seq = d->doc.edit_seq;
        s->count = 0;
        snprintf(s->error, sizeof s->error, "Could not replace the text.");
        return;
    }
    s->seq = d->doc.edit_seq;
    ec_view_select(&d->view, caret, caret);
    s->scan = (spell_scan){ .pos = caret };
    s->found = false;
}

static void act(ec_app *a, ec_spell_session *s, ec_document *d) {
    spell_action action = s->action;
    s->action = SPELL_NONE;
    s->error[0] = 0;
    if (action == SPELL_REPLACE || action == SPELL_ALL) {
        if (!match_push(s, s->scan.start)) { snprintf(s->error, sizeof s->error, "Out of memory."); return; }
        if (action == SPELL_REPLACE) replace_matches(s, d);
        else { s->following = s->scan; s->gathering = true; }
        return;
    }
    if (action != SPELL_IGNORE) {
        char kind = action == SPELL_IGNORE_ALL ? '!' : (action == SPELL_UNCAP ? '~' : '=');
        if (!remember(&s->words, a->config_dir, kind, s->word)) {
            snprintf(s->error, sizeof s->error, "%s", kind == '!' ? "Out of memory." :
                     "Cannot save spell-user.txt. Check permissions or reopen Spell Checker if the file changed.");
            return;
        }
    }
    s->found = false;
}

static void choose(ec_spell_session *s, int index) {
    s->selected = index;
    snprintf(s->change, sizeof s->change, "%s", index < 0 ? "" : s->suggestions[index]);
}

static bool known_word(ec_spell_session *s, const char *word) {
    /* Avoid repeated calls across the system spelling API for common words. */
    unsigned hash = 0;
    for (const char *p = word; *p; p++) hash = hash * 33u + (unsigned char)*p;
    char *slot = s->known[hash % 256];
    if (!strcmp(slot, word)) return true;
    if (!accepted(&s->words, word) && !ec_spell_dict_has(s->dict, word)) return false;
    memcpy(slot, word, strlen(word) + 1);
    return true;
}

void ec_spell_pending(ec_app *a) {
    ec_spell_session *s = a->spell.session;
    if (!s) return;
    if (!a->spell.open) { ec_spell_free(a); return; }
    if (s->action == SPELL_OPTIONS) {
        ec_spell_free(a);
        ec_preferences_open_spell(a);
        return;
    }
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    if (!d || d->hex || d->serial != s->serial || d->doc.edit_seq != s->seq) {
        ec_spell_free(a);
        ec_app_statusf(a, "Spell Checker stopped because the document changed.");
        return;
    }
    if (s->failed) return;
    if (s->action) act(a, s, d);
    if (s->found && !s->gathering) return;
    spell_scan *scan = s->gathering ? &s->following : &s->scan;
    size_t stop = d->doc.len - scan->pos > 32768 ? scan->pos + 32768 : d->doc.len;
    int budget = s->gathering ? 4096 : (a->prefs.spell.system ? 32 : 256);
    char word[128];
    while (budget-- && next_word(scan, &d->doc, &a->prefs.spell, stop, word)) {
        if (s->gathering) {
            if (!strcmp(word, s->word) && !match_push(s, scan->start)) {
                s->count = 0;
                s->gathering = false;
                snprintf(s->error, sizeof s->error, "Out of memory.");
                return;
            }
        } else if (!known_word(s, word)) {
            s->found = true;
            memcpy(s->word, word, strlen(word) + 1);
            s->suggested = ec_spell_dict_suggest(s->dict, word, s->suggestions);
            choose(s, s->suggested > 0 ? 0 : -1);
            a->spell.generation++;
            ec_view_column_clear(&d->view);
            ec_view_select(&d->view, scan->start, scan->pos);
            return;
        }
    }
    if (scan->pos < d->doc.len || scan->word) return;
    if (s->gathering) { replace_matches(s, d); return; }
    ec_spell_free(a);
    ec_app_statusf(a, "Spell check complete.");
}

/* UI only: queue the choice for frame start. The generation changes for
 * every misspelling so Change to receives fresh focus and selection. */
static void spell_fields(cui_ctx *ui, ec_spell_session *s, bool read_only) {
    cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
        cui_column(ui, .width = CUI_FILL, .gap = 8) {
            cui_input(ui, "spell word", s->word, sizeof s->word, .label = "Not found", .read_only = true, .width = CUI_FILL);
            int flags = cui_input(ui, "spell change", s->change, sizeof s->change, .label = "Change to", .width = CUI_FILL,
                                  .autofocus = true, .select_all = true, .placeholder = "Enter a correction");
            if (flags & CUI_CHANGED) s->selected = -1;
            if ((flags & CUI_SUBMITTED) && !read_only && s->change[0] && strcmp(s->word, s->change)) s->action = SPELL_REPLACE;
            cui_label(ui, "Suggestions");
            if (s->suggested > 0) {
                int first = 0, last = -1;
                cui_virtual_list_begin(ui, "spell suggestions", s->suggested, 38, CUI_PX(114), &first, &last);
                for (int i = first < 0 ? 0 : first; i < s->suggested && i <= last; i++) {
                    if (cui_list_item(ui, s->suggestions[i], .selected = i == s->selected)) {
                        choose(s, i);
                        cui_request_wakeup(ui, 0);  /* Change to was already drawn. */
                    }
                }
                cui_virtual_list_end(ui);
            } else cui_label(ui, "No suggestions");
        }
        cui_column(ui, .width = CUI_PX(132), .gap = 8) {
            bool disabled = read_only || !s->change[0] || !strcmp(s->word, s->change);
            if (cui_button(ui, "Replace", .full_width = true, .disabled = disabled, .variant = CUI_BUTTON_PRIMARY)) s->action = SPELL_REPLACE;
            if (cui_button(ui, "Replace All", .full_width = true, .disabled = disabled)) s->action = SPELL_ALL;
            if (cui_button(ui, "Ignore", .full_width = true)) s->action = SPELL_IGNORE;
            if (cui_button(ui, "Ignore All", .full_width = true)) s->action = SPELL_IGNORE_ALL;
            if (cui_button(ui, "Add", .full_width = true)) s->action = SPELL_ADD;
            if (cui_button(ui, "Add uncap", .full_width = true)) s->action = SPELL_UNCAP;
        }
    }
}

void ec_spell_dialog(cui_ctx *ui, ec_app *a) {
    ec_spell_session *s = a->spell.session;
    if (!a->spell.open || !s) return;
    a->dialog_open = true;
    bool busy = !s->failed && (!s->found || s->gathering);
    cui_dialog(ui, "Spell Checker", &a->spell.open, .width = 540) {
        cui_push_id_int(ui, (int)a->spell.generation);
        if (busy) cui_label(ui, s->gathering ? "Finding remaining occurrences..." : "Checking spelling...");
        else if (s->found) spell_fields(ui, s, a->active < 0 || a->active >= a->count || a->docs[a->active].doc.read_only);
        if (s->error[0]) cui_text(ui, s->error, .color = CUI_COLOR_DANGER);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Options")) s->action = SPELL_OPTIONS;
            if (cui_button(ui, "Close")) a->spell.open = false;
        }
        cui_pop_id(ui);
    }
    if (!a->spell.open || busy || s->action) cui_request_wakeup(ui, 0);
}
