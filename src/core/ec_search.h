/* ec_search: what Find looks for, and where it is found. A matcher is plain
 * text or a regular expression, with the Case sensitive and Whole word only
 * options; it looks in one line at a time, for nothing is found across a
 * line break. The core has no regular expression engine of its own: the app
 * registers one, as it does the converter for the system code page, and
 * without one every pattern is plain text.
 * Pure C99: no CUI, no platform. */
#ifndef EC_SEARCH_H
#define EC_SEARCH_H

#include <stdbool.h>
#include <stddef.h>

#include "core/ec_doc.h"
#include "core/ec_view.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { EC_SEARCH_GROUPS = 10 };

/* A regular expression engine: the first match at or after `from` in
 * text[0 .. len). The tagged expressions (1 .. groups) get where they are
 * in the text; -1 for one that took no part. false when there is none;
 * `error` says why when the pattern is not valid. */
typedef bool (*ec_regex_fn)(const char *pattern, size_t pattern_len, bool case_sensitive, const char *text, size_t text_len, size_t from,
                            size_t *pos, size_t *match_len, size_t *group_start, size_t *group_end, size_t groups, const char **error);
void ec_search_set_regex(ec_regex_fn fn);
bool ec_search_has_regex(void);

typedef struct ec_matcher {
    const char *pattern;       /* bytes: a tab or a line break may be in it */
    size_t pattern_len;
    bool case_sensitive, whole_word, regex;
    bool ok;                   /* there is a pattern, and the engine takes it */
    char error[96];            /* why not */
} ec_matcher;

/* Remembers the pattern and the options, and has the engine try the
 * pattern. Without an engine a regular expression is looked for as plain text. */
bool ec_matcher_init(ec_matcher *m, const char *pattern, size_t len, bool case_sensitive, bool whole_word, bool regex);

/* In one line of text: the first match at or after `from`, and the last one
 * that ends at or before `limit`. */
bool ec_search_text(const ec_matcher *m, const char *text, size_t len, size_t from, size_t *pos, size_t *n,
                    size_t *group_start, size_t *group_end, size_t groups);
bool ec_search_text_back(const ec_matcher *m, const char *text, size_t len, size_t limit, size_t *pos, size_t *n);

/* In a document: the first match from `from` on, or the last one that ends
 * at or before `from`. */
bool ec_doc_find(const ec_doc *d, const ec_matcher *m, size_t from, bool forward, size_t *pos, size_t *n);
size_t ec_doc_count_matches(const ec_doc *d, const ec_matcher *m);
/* A marker on every line with a match; returns how many lines were marked. */
size_t ec_doc_mark_lines(ec_doc *d, const ec_matcher *m);

/* ---- URLs and e-mail addresses (View > URL Highlighting, Go to URL) ----
 * A URL is scheme://… (any scheme; mailto: without the slashes) or www.…, an
 * address someone@host.domain. One ends at the first blank, control
 * character, quote or angle bracket, then loses the punctuation that follows
 * it. */
/* In one line of text: the first one at or after `from`. */
bool ec_search_url(const char *text, size_t len, size_t from, size_t *pos, size_t *n);
/* The one `pos` is in, or at the end of. */
bool ec_search_url_at(const char *text, size_t len, size_t pos, size_t *start, size_t *end);
bool ec_doc_url_at(const ec_doc *d, size_t pos, size_t *start, size_t *end);
/* The one Go to URL opens from `from`: the one it is in or at the end of,
 * else the first one at or after it; with `wrap`, the first one of the
 * document when there is none, as far back as `from`. */
bool ec_doc_find_url(const ec_doc *d, size_t from, bool wrap, size_t *pos, size_t *n);

/* Each word of `text`: the runs of letters, digits, underscore and of what is
 * not ASCII, as Select Word and Whole word take a word to be. `fn` has them
 * in order, as spans that are not ended by NUL; false from it stops there. */
typedef bool (*ec_search_word_fn)(const char *word, size_t len, void *user);
void ec_search_each_word(const char *text, size_t len, ec_search_word_fn fn, void *user);

/* What a match is replaced by, malloc'd: \t \n and \\ are the characters;
 * in a regular expression search \0 .. \9 (and $0 .. $9) are the tagged
 * expressions, \0 the whole match. NULL when out of memory. */
char *ec_search_replacement(const ec_matcher *m, const char *text, size_t len, size_t pos, size_t n,
                            const char *replacement, size_t rep_len, size_t *out_len);

/* Filter a copy line by line without changing the clipboard or a document.
 * The caller owns the NUL-terminated result, including an empty one. */
char *ec_search_filter(const ec_matcher *m, const char *text, size_t len, const char *replacement, size_t *out_len);

/* Replace All: every match in the document, or within the selection when
 * there is one and `in_selection`. One undo step; the caret and the
 * selection keep their places. Returns how many were replaced. */
size_t ec_view_replace_all(ec_view *v, const ec_matcher *m, const char *replacement, size_t rep_len, bool in_selection);
/* Replace: the selected match is replaced when the selection is one;
 * otherwise the next match is only selected, as Find Next does, so that
 * nothing is replaced before it has been seen. The next match is selected
 * afterwards, from the top of the document when the end is passed and `wrap`
 * is set. 1: replaced; 0: a match was selected and nothing replaced; -1: no
 * match (or the document is read only). */
int ec_view_replace(ec_view *v, const ec_matcher *m, const char *replacement, size_t rep_len, bool wrap);

#ifdef __cplusplus
}
#endif
#endif
