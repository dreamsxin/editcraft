/* ec_search: see the header. */
#include "core/ec_search.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ec_regex_fn ec__regex;

void ec_search_set_regex(ec_regex_fn fn) { ec__regex = fn; }
bool ec_search_has_regex(void) { return ec__regex != NULL; }

static char *ec__dupn(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

/* a byte a word is made of: a letter, a digit, _ , or any byte of a character outside ASCII */
static bool ec__word_char(unsigned char c) {
    return c >= 0x80 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

static unsigned char ec__lower(unsigned char c) { return c >= 'A' && c <= 'Z' ? (unsigned char)(c + 32) : c; }

bool ec_matcher_init(ec_matcher *m, const char *pattern, size_t len, bool case_sensitive, bool whole_word, bool regex) {
    memset(m, 0, sizeof *m);
    m->pattern = pattern;
    m->pattern_len = len;
    m->case_sensitive = case_sensitive;
    m->whole_word = whole_word;
    m->regex = regex && ec__regex != NULL;
    m->ok = len > 0;
    if (!m->ok) snprintf(m->error, sizeof m->error, "nothing to look for");
    else if (m->regex) {                          /* the engine tries the pattern on nothing */
        const char *error = NULL;
        size_t pos = 0, n = 0;
        if (!ec__regex(pattern, len, case_sensitive, "", 0, 0, &pos, &n, NULL, NULL, 0, &error) && error) {
            m->ok = false;
            snprintf(m->error, sizeof m->error, "%s", error);
        }
    }
    return m->ok;
}

/* where the pattern is in text at or after `from`, as plain text */
static bool ec__plain(const ec_matcher *m, const char *text, size_t len, size_t from, size_t *pos) {
    size_t n = m->pattern_len, i, k;
    unsigned char first = m->case_sensitive ? (unsigned char)m->pattern[0] : ec__lower((unsigned char)m->pattern[0]);
    if (n > len) return false;
    for (i = from; i + n <= len; i++) {
        unsigned char c = (unsigned char)text[i];
        if ((m->case_sensitive ? c : ec__lower(c)) != first) continue;
        for (k = 1; k < n; k++) {
            char a = text[i + k], b = m->pattern[k];
            if (m->case_sensitive ? a != b : ec__lower((unsigned char)a) != ec__lower((unsigned char)b)) break;
        }
        if (k == n) {
            *pos = i;
            return true;
        }
    }
    return false;
}

/* the match at pos .. pos + n has no letter, digit or _ right beside it */
static bool ec__whole(const char *text, size_t len, size_t pos, size_t n) {
    return (pos == 0 || !ec__word_char((unsigned char)text[pos - 1])) && (pos + n >= len || !ec__word_char((unsigned char)text[pos + n]));
}

static void ec__no_groups(size_t *group_start, size_t *group_end, size_t groups) {
    for (size_t g = 0; g < groups; g++) {
        if (group_start) group_start[g] = 0;
        if (group_end) group_end[g] = (size_t)-1;
    }
}

bool ec_search_text(const ec_matcher *m, const char *text, size_t len, size_t from, size_t *pos, size_t *n,
                    size_t *group_start, size_t *group_end, size_t groups) {
    size_t i = from, p = 0, k = 0;
    if (!m->ok || from > len) return false;
    ec__no_groups(group_start, group_end, groups);
    while (i <= len) {
        if (m->regex) {
            const char *error = NULL;
            if (!ec__regex(m->pattern, m->pattern_len, m->case_sensitive, text, len, i, &p, &k, group_start, group_end, groups, &error)) return false;
            if (k == 0) {                          /* a match with nothing in it is no match: look on from the next byte */
                i = p + 1;
                ec__no_groups(group_start, group_end, groups);
                continue;
            }
        } else {
            if (!ec__plain(m, text, len, i, &p)) return false;
            k = m->pattern_len;
        }
        if (!m->whole_word || ec__whole(text, len, p, k)) {
            *pos = p;
            *n = k;
            return true;
        }
        i = p + k;                                 /* a word the match is only part of: past it */
    }
    return false;
}

bool ec_search_text_back(const ec_matcher *m, const char *text, size_t len, size_t limit, size_t *pos, size_t *n) {
    size_t i = 0, p, k;
    bool found = false;
    if (!m->ok) return false;
    if (limit > len) limit = len;
    while (ec_search_text(m, text, len, i, &p, &k, NULL, NULL, 0)) {
        if (p + k > limit) break;                  /* it ends after the limit */
        found = true;
        *pos = p;
        *n = k;
        i = p + k;
    }
    return found;
}

/* ---------------------------------------------------------- in a document ---- */

typedef struct {              /* the text of a line: a short one on the stack, a long one on the heap */
    char small[4096];
    char *p;
    size_t cap;
    bool heap;
} ec__buf;

static void ec__buf_init(ec__buf *b) {
    b->p = b->small;
    b->cap = sizeof b->small;
    b->heap = false;
}

/* how many bytes the text of a line is, without its terminator */
static size_t ec__content(const ec_doc *d, size_t line) {
    return ec_doc_line_end(d, line) - ec_doc_line_start(d, line) - (size_t)ec_doc_line_term(d, line);
}

/* room for `need` more bytes after the `used` ones already in the buffer
 * (and a NUL): a buffer that has to grow takes what is in it along */
static bool ec__buf_room(ec__buf *b, size_t used, size_t need) {
    size_t cap = b->cap;
    char *q;
    if (need >= SIZE_MAX - used) return false;
    if (used + need + 1 <= b->cap) return true;
    while (cap < used + need + 1) {
        if (cap > SIZE_MAX / 2) { cap = used + need + 1; break; }
        cap *= 2;
    }
    q = b->heap ? (char *)realloc(b->p, cap) : (char *)malloc(cap);
    if (!q) return false;
    if (!b->heap && used) memcpy(q, b->p, used);
    b->p = q;
    b->cap = cap;
    b->heap = true;
    return true;
}

static void ec__buf_free(ec__buf *b) {
    if (b->heap) free(b->p);
}

static bool ec__put(ec__buf *b, const char *s, size_t n, size_t *w) {   /* appends to b->p at *w */
    if (!ec__buf_room(b, *w, n)) return false;
    if (n) memcpy(b->p + *w, s, n);
    *w += n;
    return true;
}

/* the text of a line without its terminator, NUL terminated: its length, or (size_t)-1 */
static size_t ec__line(ec__buf *b, const ec_doc *d, size_t line) {
    size_t ls = ec_doc_line_start(d, line), n = ec__content(d, line);
    if (!ec__buf_room(b, 0, n)) return (size_t)-1;
    ec_doc_copy(d, ls, ls + n, b->p, n + 1);
    return n;
}

bool ec_doc_find(const ec_doc *d, const ec_matcher *m, size_t from, bool forward, size_t *pos, size_t *n) {
    ec__buf b;
    size_t lines = ec_doc_line_count(d), line, own, ls, len, p, k;
    bool found = false;
    if (!m->ok) return false;
    if (from > d->len) from = d->len;
    own = ec_doc_line_of(d, from);
    line = own;
    ec__buf_init(&b);
    if (forward) {
        for (; line < lines && !found; line++) {
            ls = ec_doc_line_start(d, line);
            len = ec__line(&b, d, line);
            if (len == (size_t)-1) break;
            if (ec_search_text(m, b.p, len, line == own ? from - ls : 0, &p, &k, NULL, NULL, 0)) {
                found = true;
                *pos = ls + p;
                *n = k;
            }
        }
    } else {
        ls = ec_doc_line_start(d, line);
        if (from > ls) {                           /* on its own line: what ends before `from` */
            len = ec__line(&b, d, line);
            if (len != (size_t)-1 && ec_search_text_back(m, b.p, len, from - ls, &p, &k)) {
                found = true;
                *pos = ls + p;
                *n = k;
            }
        }
        /* at the start of a line nothing on it is before the caret: the line before is the first to look in */
        for (; !found && line > 0;) {
            line--;
            ls = ec_doc_line_start(d, line);
            len = ec__line(&b, d, line);
            if (len == (size_t)-1) break;
            if (ec_search_text_back(m, b.p, len, len, &p, &k)) {
                found = true;
                *pos = ls + p;
                *n = k;
            }
        }
    }
    ec__buf_free(&b);
    return found;
}

size_t ec_doc_count_matches(const ec_doc *d, const ec_matcher *m) {
    ec__buf b;
    size_t lines = ec_doc_line_count(d), line, len, i, p, k, count = 0;
    if (!m->ok) return 0;
    ec__buf_init(&b);
    for (line = 0; line < lines; line++) {
        len = ec__line(&b, d, line);
        if (len == (size_t)-1) break;
        for (i = 0; ec_search_text(m, b.p, len, i, &p, &k, NULL, NULL, 0); i = p + k) count++;
    }
    ec__buf_free(&b);
    return count;
}

size_t ec_doc_mark_lines(ec_doc *d, const ec_matcher *m) {
    ec__buf b;
    size_t lines = ec_doc_line_count(d), line, len, p, k, count = 0;
    if (!m->ok) return 0;
    ec__buf_init(&b);
    for (line = 0; line < lines; line++) {
        len = ec__line(&b, d, line);
        if (len == (size_t)-1) break;
        if (ec_search_text(m, b.p, len, 0, &p, &k, NULL, NULL, 0)) {
            ec_doc_marker_set(d, line, true);
            count++;
        }
    }
    ec__buf_free(&b);
    return count;
}

/* --------------------------------------------------- URLs and e-mail addresses ---- */
/* What View > URL Highlighting colours and Go to URL opens. A URL is
 * scheme://… (any scheme; mailto: without the slashes) or www.…; an address is
 * someone@host.domain. One ends at the first blank, control character, quote
 * or angle bracket, and then loses the punctuation that follows it: a full
 * stop, a comma, a closing parenthesis it did not open. */

/* a byte of a URL or of an address: not a blank, a control character, a quote or an angle bracket */
static bool ec__url_char(unsigned char c) { return c > ' ' && c != '"' && c != '\'' && c != '<' && c != '>' && c != 0x7F; }

static bool ec__ascii_alpha(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static bool ec__ascii_alnum(unsigned char c) { return ec__ascii_alpha(c) || (c >= '0' && c <= '9'); }

/* what may stand before the @ of an address; a URL begins with one of these too */
static bool ec__local_char(unsigned char c) { return ec__ascii_alnum(c) || c == '.' || c == '_' || c == '%' || c == '+' || c == '-'; }

/* a scheme at `i`: letters, then letters, digits, + - and ., then :// (or a
 * colon alone, for mailto). `body` is where what comes after it begins. */
static bool ec__scheme_at(const char *text, size_t len, size_t i, size_t *body) {
    size_t p = i;
    if (p >= len || !ec__ascii_alpha((unsigned char)text[p])) return false;
    while (p < len && ec__ascii_alpha((unsigned char)text[p])) p++;
    while (p < len && (ec__ascii_alnum((unsigned char)text[p]) || text[p] == '+' || text[p] == '-' || text[p] == '.')) p++;
    if (p >= len || text[p] != ':') return false;
    if (p + 2 < len && text[p + 1] == '/' && text[p + 2] == '/') { *body = p + 3; return true; }
    if (p - i == 6 && memcmp(text + i, "mailto", 6) == 0) { *body = p + 1; return true; }
    return false;
}

/* the URL or the address that begins at `i`, where a character a URL may
 * begin with stands and none did before it */
static bool ec__url_at(const char *text, size_t len, size_t i, size_t *end) {
    size_t s, e, k, opens = 0, closes = 0, dot;
    bool scheme = ec__scheme_at(text, len, i, &s);
    if (!scheme && i + 4 < len && ec__lower((unsigned char)text[i]) == 'w' && ec__lower((unsigned char)text[i + 1]) == 'w' &&
        ec__lower((unsigned char)text[i + 2]) == 'w' && text[i + 3] == '.') { s = i + 4; scheme = true; }   /* www.… */
    if (scheme) {
        if (s >= len || !ec__url_char((unsigned char)text[s])) return false;   /* nothing follows the scheme: not a URL */
        e = s;
        while (e < len && ec__url_char((unsigned char)text[e])) e++;
        while (e > s && strchr(".,;:!?'", text[e - 1])) e--;   /* the punctuation that follows */
        for (k = i; k < e; k++) {
            if (text[k] == '(') opens++;
            else if (text[k] == ')') closes++;
        }
        while (e > s && closes > opens && text[e - 1] == ')') { e--; closes--; }   /* a parenthesis it did not open */
        *end = e;
        return true;
    }
    /* an address: someone@host.domain, the last part of the host being letters, two or more */
    s = i;
    while (s < len && ec__local_char((unsigned char)text[s])) s++;
    if (s == i || s >= len || text[s] != '@') return false;
    s++;
    dot = s;
    if (s >= len || !ec__ascii_alnum((unsigned char)text[s])) return false;
    while (s < len && (ec__ascii_alnum((unsigned char)text[s]) || text[s] == '.' || text[s] == '-')) s++;
    while (s > dot && !ec__ascii_alnum((unsigned char)text[s - 1])) s--;   /* a full stop or a dash that follows */
    k = s;
    while (k > dot && text[k - 1] != '.') k--;
    if (s - k < 2) return false;                            /* no domain, or a one-letter ending */
    for (; k < s; k++) if (!ec__ascii_alpha((unsigned char)text[k])) return false;
    *end = s;
    return true;
}

bool ec_search_url(const char *text, size_t len, size_t from, size_t *pos, size_t *n) {
    size_t i = from > len ? len : from, e = 0;   /* e: set by ec__url_at before it is read */
    while (i < len) {
        if (ec__local_char((unsigned char)text[i]) && (i == 0 || !ec__local_char((unsigned char)text[i - 1])) &&
            ec__url_at(text, len, i, &e)) {
            *pos = i;
            *n = e - i;
            return true;
        }
        i++;
    }
    return false;
}

bool ec_search_url_at(const char *text, size_t len, size_t pos, size_t *start, size_t *end) {
    size_t i = 0, s = 0, n = 0;
    if (pos > len) return false;                       /* past the end of the line: in none of them */
    while (ec_search_url(text, len, i, &s, &n)) {
        if (pos < s) return false;
        if (pos <= s + n) {                                /* at its end counts as in it: a pointer's click lands on either side */
            *start = s;
            *end = s + n;
            return true;
        }
        i = s + n;
    }
    return false;
}

/* The URL Go to URL opens from `from`: the one `from` is in or at the end of,
 * else the first one at or after it; with `wrap`, the first one of the
 * document when there is none, as far back as `from`. */
bool ec_doc_find_url(const ec_doc *d, size_t from, bool wrap, size_t *pos, size_t *n) {
    ec__buf b;
    size_t lines = ec_doc_line_count(d), own, ls, len, p, k, s, e;
    bool found = false;
    if (from > d->len) from = d->len;
    own = ec_doc_line_of(d, from);
    if (ec_doc_url_at(d, from, &s, &e)) {              /* the one it is in: what comes back is where it begins and ends */
        *pos = s;
        *n = e - s;
        return true;
    }
    ec__buf_init(&b);
    for (size_t pass = 0; pass < 2 && !found; pass++) {
        if (pass && (!wrap || own == 0)) break;
        for (size_t line = pass ? 0 : own; line < lines && (pass ? line <= own : 1); line++) {
            ls = ec_doc_line_start(d, line);
            len = ec__line(&b, d, line);
            if (len == (size_t)-1) break;
            if (ec_search_url(b.p, len, line == own ? (pass ? 0 : from - ls) : 0, &p, &k)) {
                if (pass && line == own && ls + p + k > from) break;   /* on `from`'s own line: only what lies before it */
                found = true;
                *pos = ls + p;
                *n = k;
                break;
            }
        }
    }
    ec__buf_free(&b);
    return found;
}

void ec_search_each_word(const char *text, size_t len, ec_search_word_fn fn, void *user) {
    size_t i = 0;
    while (i < len) {
        size_t start;
        while (i < len && !ec__word_char((unsigned char)text[i])) i++;
        start = i;
        while (i < len && ec__word_char((unsigned char)text[i])) i++;
        if (i > start && !fn(text + start, i - start, user)) return;
    }
}

/* The URL or address `pos` is in or at the end of. */
bool ec_doc_url_at(const ec_doc *d, size_t pos, size_t *start, size_t *end) {
    ec__buf b;
    size_t line, ls, len, s = 0, e = 0;
    bool found;
    if (pos > d->len) pos = d->len;
    line = ec_doc_line_of(d, pos);
    ls = ec_doc_line_start(d, line);
    ec__buf_init(&b);
    len = ec__line(&b, d, line);
    found = len != (size_t)-1 && ec_search_url_at(b.p, len, pos - ls, &s, &e);
    if (found) { *start = ls + s; *end = ls + e; }
    ec__buf_free(&b);
    return found;
}

/* ------------------------------------------------------------- replacing ---- */

/* where a position on a line that became `w` bytes long (it was `len`) lands */
static size_t ec__after(size_t at, size_t ls, size_t len, size_t w) {
    if (at < ls) return at;
    if (at <= ls + len) return ls + (at - ls < w ? at - ls : w);   /* on the line: the same place, or its end when it got shorter */
    return at - len + w;                                            /* after the line: it moved with the change in length */
}

char *ec_search_replacement(const ec_matcher *m, const char *text, size_t len, size_t pos, size_t n,
                            const char *replacement, size_t rep_len, size_t *out_len) {
    size_t gs[EC_SEARCH_GROUPS + 1], ge[EC_SEARCH_GROUPS + 1], p, k, w = 0;
    ec__buf out;
    bool ok = true;
    if (!m->ok) return NULL;
    memset(gs, 0, sizeof gs);
    for (size_t g = 0; g <= EC_SEARCH_GROUPS; g++) ge[g] = (size_t)-1;
    gs[0] = pos;                                  /* the whole match */
    ge[0] = pos + n;
    if (m->regex) {                               /* the tagged expressions, from the match where it is */
        if (!ec_search_text(m, text, len, pos, &p, &k, gs + 1, ge + 1, EC_SEARCH_GROUPS) || p != pos) ec__no_groups(gs + 1, ge + 1, EC_SEARCH_GROUPS);
    }
    ec__buf_init(&out);
    for (size_t i = 0; ok && i < rep_len; i++) {
        char c = replacement[i], e = c;
        bool tagged = false, skip = false;
        if ((c == '\\' || c == '$') && i + 1 < rep_len) {
            char next = replacement[i + 1];
            e = next;
            if (c == '\\' && next == 't') { e = '\t'; skip = true; }
            else if (c == '\\' && next == 'n') { e = '\n'; skip = true; }
            else if (c == '\\' && next == '\\') { e = '\\'; skip = true; }
            else if (m->regex && next >= '0' && next <= '9') tagged = true;   /* \1, or $1: a tagged expression */
            else e = c;                           /* nothing special about it: the backslash or the dollar is a character */
        }
        if (tagged) {
            size_t g = (size_t)(e - '0');
            i++;                                  /* past the digit */
            if (g <= EC_SEARCH_GROUPS && ge[g] != (size_t)-1 && ge[g] >= gs[g]) ok = ec__put(&out, text + gs[g], ge[g] - gs[g], &w);
        } else {
            if (skip) i++;
            ok = ec__put(&out, &e, 1, &w);
        }
    }
    if (!ok || !ec__buf_room(&out, w, 0)) {
        ec__buf_free(&out);
        return NULL;
    }
    out.p[w] = '\0';
    *out_len = w;
    if (out.heap) return out.p;
    {
        char *copy = ec__dupn(out.p, w);
        return copy;
    }
}

char *ec_search_filter(const ec_matcher *m, const char *text, size_t len, const char *replacement, size_t *out_len) {
    ec__buf out;
    size_t used = 0, rep_len = strlen(replacement);
    if (!m->ok) return NULL;
    ec__buf_init(&out);
    for (size_t start = 0; start < len;) {
        size_t end = start, from = 0, pos, n;
        while (end < len && text[end] != '\r' && text[end] != '\n') end++;
        const char *line = text + start;
        while (ec_search_text(m, line, end - start, from, &pos, &n, NULL, NULL, 0)) {
            size_t count = 0;
            char *r = ec_search_replacement(m, line, end - start, pos, n, replacement, rep_len, &count);
            bool ok = r && ec__put(&out, line + from, pos - from, &used) && ec__put(&out, r, count, &used);
            free(r);
            if (!ok) { ec__buf_free(&out); return NULL; }
            from = pos + n;
        }
        int term;
        ec_eol_at(text, len, end, &term);
        end += (size_t)term;
        if (!ec__put(&out, line + from, end - start - from, &used)) { ec__buf_free(&out); return NULL; }
        start = end;
    }
    out.p[used] = 0;
    *out_len = used;
    return out.heap ? out.p : ec__dupn(out.p, used);
}

size_t ec_view_replace_all(ec_view *v, const ec_matcher *m, const char *replacement, size_t rep_len, bool in_selection) {
    ec_doc *d = v->doc;
    size_t a = 0, b = d->len, count = 0, caret = v->caret, anchor = v->anchor, line, ls, len, lo, hi, i, p, k, w, rn;
    ec__buf src, dst;
    bool failed = false;
    if (!m->ok || d->read_only) return 0;
    if (in_selection && ec_view_has_sel(v)) ec_view_sel(v, &a, &b);
    ec_doc_break_undo(d);
    ec_doc_begin_step(d);
    ec__buf_init(&src);
    ec__buf_init(&dst);
    for (line = ec_doc_line_count(d); line-- > 0;) {   /* from the last line back: the lines before an edit keep their places */
        ls = ec_doc_line_start(d, line);
        len = ec__content(d, line);
        if (ls + len <= a) break;                      /* it ends before the range: so do all the lines before it */
        if (ls >= b) continue;                         /* it starts after the range */
        len = ec__line(&src, d, line);
        if (len == (size_t)-1) { failed = true; break; }
        lo = a > ls ? a - ls : 0;
        hi = b - ls < len ? b - ls : len;
        if (lo >= hi) continue;
        /* the line as it reads with every match in [lo, hi) replaced */
        w = 0;
        i = lo;
        if (!ec__put(&dst, src.p, lo, &w)) { failed = true; break; }
        while (ec_search_text(m, src.p, len, i, &p, &k, NULL, NULL, 0) && p < hi) {
            char *r = ec_search_replacement(m, src.p, len, p, k, replacement, rep_len, &rn);
            if (!r || !ec__put(&dst, src.p + i, p - i, &w) || !ec__put(&dst, r, rn, &w)) {
                free(r);
                failed = true;
                break;
            }
            free(r);
            i = p + k;
            count++;
        }
        if (failed) break;
        if (i == lo) continue;                         /* nothing in it was replaced */
        if (!ec__put(&dst, src.p + i, len - i, &w)) { failed = true; break; }
        if (!ec_doc_replace(d, ls, len, dst.p, w)) { failed = true; break; }
        caret = ec__after(caret, ls, len, w);
        anchor = ec__after(anchor, ls, len, w);
    }
    ec__buf_free(&src);
    ec__buf_free(&dst);
    ec_doc_end_step(d);
    if (count) ec_view_select(v, anchor, caret);       /* reports the selection the step ended with */
    return count;
}

int ec_view_replace(ec_view *v, const ec_matcher *m, const char *replacement, size_t rep_len, bool wrap) {
    ec_doc *d = v->doc;
    size_t a, b, pos = 0, n = 0, ls, len, p, k, rn;
    ec__buf src;
    bool replaced = false, found = false;
    int result;
    if (!m->ok || d->read_only) return -1;
    a = b = v->caret;
    if (ec_view_has_sel(v)) ec_view_sel(v, &a, &b);
    ec__buf_init(&src);
    if (b > a) {                                       /* is what is selected a match? */
        ls = ec_doc_line_start(d, ec_doc_line_of(d, a));
        len = ec__line(&src, d, ec_doc_line_of(d, a));
        if (len != (size_t)-1 && a - ls <= len && ec_search_text(m, src.p, len, a - ls, &p, &k, NULL, NULL, 0) && p == a - ls && p + k == b - ls) {
            char *r = ec_search_replacement(m, src.p, len, p, k, replacement, rep_len, &rn);
            if (!r) {
                ec__buf_free(&src);
                return -1;
            }
            ec_doc_replace(d, a, k, r, rn);
            free(r);
            replaced = true;
            b = a + rn;
        }
    }
    ec__buf_free(&src);
    found = ec_doc_find(d, m, b, true, &pos, &n);      /* the next one from there, from the top when the end is passed */
    if (!found && wrap) found = ec_doc_find(d, m, 0, true, &pos, &n);
    if (found) ec_view_select(v, pos, pos + n);
    else if (replaced) ec_view_select(v, b, b);
    result = replaced ? 1 : (found ? 0 : -1);
    return result;
}
