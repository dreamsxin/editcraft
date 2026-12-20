/* ec_syntax_lex: the lexer for a parsed syntax file, and the cache that
 * keeps the state at the start of every line of a document. One call colours
 * one line: the tokens report only what is highlighted, in order. */
#include "core/ec_syntax.h"
#include "core/ec_syntax_int.h"

#include <stdlib.h>
#include <string.h>

typedef struct { ec_token *tok; size_t cap, n; bool full; } ec__out;

static void ec__emit(ec__out *o, size_t pos, size_t end, ec_token_kind kind) {
    if (end <= pos) return;
    if (o->n < o->cap) {
        o->tok[o->n].pos = pos;
        o->tok[o->n].len = end - pos;
        o->tok[o->n].kind = kind;
        o->n++;
    } else {
        o->full = true;
    }
}

static bool ec__starts(const char *t, size_t limit, size_t i, const char *s) {
    size_t n = strlen(s);
    return n && i + n <= limit && memcmp(t + i, s, n) == 0;
}

/* where `s` next begins at or after i; limit when it does not */
static size_t ec__find(const char *t, size_t limit, size_t i, const char *s) {
    size_t n = strlen(s);
    if (!n) return limit;
    for (; i + n <= limit; i++) {
        if (t[i] == s[0] && memcmp(t + i, s, n) == 0) return i;
    }
    return limit;
}

/* a character a keyword can be made of: not a delimiter, not blank. The
 * bytes of a character outside ASCII all count, so accented words are words. */
static bool ec__word_char(const ec_syntax *s, char c) {
    unsigned char u = (unsigned char)c;
    if (u >= 0x80) return true;
    return c > ' ' && c != 0x7F && !strchr(s->delimiters, c);
}

static bool ec__digit(char c) { return c >= '0' && c <= '9'; }
static bool ec__hex(char c) { return ec__digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
static bool ec__bin(char c) { return c == '0' || c == '1'; }
static bool ec__oct(char c) { return c >= '0' && c <= '7'; }
static bool ec__letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static bool ec__csuffix(char c) { return c == 'u' || c == 'U' || c == 'l' || c == 'L' || c == 'f' || c == 'F'; }


/* Like the general word scanner, treat non-ASCII bytes as part of words. */
static bool ec__go_name_start(char c) {
    return c == '_' || ec__letter(c) || (unsigned char)c >= 0x80;
}

static bool ec__go_name_continue(char c) {
    return ec__go_name_start(c) || ec__digit(c);
}

static size_t ec__run(const char *t, size_t limit, size_t i, bool (*is)(char)) {
    while (i < limit && is(t[i])) i++;
    return i;
}

/* The number that begins at i, by the syntax's pattern: where it ends, or
 * i when there is none. It may reach past the word it began in (1.5e+3). */
static size_t ec__number(ec_number_pattern p, const char *t, size_t limit, size_t i) {
    size_t j = i;
    if (p == EC_NUMBER_PAS && t[i] == '$') {
        j = ec__run(t, limit, i + 1, ec__hex);
        return j > i + 1 ? j : i;
    }
    if (p == EC_NUMBER_ASM && ec__digit(t[i])) {
        /* hex with an h, binary with a b, octal with an o: the longest of them */
        j = ec__run(t, limit, i + 1, ec__hex);
        if (j < limit && (t[j] == 'h' || t[j] == 'H')) return j + 1;
        j = ec__run(t, limit, i + 1, ec__bin);
        if (j < limit && (t[j] == 'b' || t[j] == 'B')) return j + 1;
        j = ec__run(t, limit, i + 1, ec__oct);
        if (j < limit && (t[j] == 'o' || t[j] == 'O')) return j + 1;
        return ec__run(t, limit, i, ec__digit);
    }
    if (p == EC_NUMBER_CPP && t[i] == '0' && i + 1 < limit && (t[i + 1] == 'x' || t[i + 1] == 'X')) {
        j = ec__run(t, limit, i + 2, ec__hex);
        if (j == i + 2) return i;
    } else {
        if (t[i] == '.') {
            if (i + 1 >= limit || !ec__digit(t[i + 1])) return i;
            j = ec__run(t, limit, i + 2, ec__digit);
        } else {
            j = ec__run(t, limit, i, ec__digit);
            if (j + 1 < limit && t[j] == '.' && ec__digit(t[j + 1])) j = ec__run(t, limit, j + 2, ec__digit);
        }
        if (j == i) return i;
        if (p == EC_NUMBER_CPP && j < limit && (t[j] == 'e' || t[j] == 'E')) {     /* an exponent */
            size_t k = j + 1;
            if (k < limit && (t[k] == '+' || t[k] == '-')) k++;
            if (k < limit && ec__digit(t[k])) j = ec__run(t, limit, k + 1, ec__digit);
        }
    }
    if (p == EC_NUMBER_CPP) {                     /* u, l, f: three at the most */
        size_t e = ec__run(t, limit, j, ec__csuffix);
        j = e > j + 3 ? j + 3 : e;
    }
    if (p == EC_NUMBER_CSS) {
        if (j < limit && t[j] == '%') j++;
        else j = ec__run(t, limit, j, ec__letter);
    }
    return j;
}

/* Where a block comment of kind k ends, looking from i: after its closing
 * string, or the end of the line when it runs on (the state keeps it open).
 * A nested syntax counts the openers it passes. */
static size_t ec__comment_end(const ec_syntax *s, int k, const char *t, size_t limit, size_t i, ec_lex_state *st) {
    const char *off = s->block_off[k], *on = s->block_on[k];
    bool has_off = off && *off, has_on = s->nested && on && *on;
    for (;;) {
        size_t c = has_off ? ec__find(t, limit, i, off) : limit;
        size_t o = has_on ? ec__find(t, limit, i, on) : limit;
        if (c < o) {
            i = c + strlen(off);
            if (st->depth > 1) {
                st->depth--;
                continue;
            }
            break;
        }
        if (o < c) {
            st->depth++;
            i = o + strlen(on);
            continue;
        }
        return limit;                /* still open at the end of the line */
    }
    st->comment = 0;
    st->depth = 0;
    return i;
}

/* where a string that began at i - 1 ends: after its closing quotation mark,
 * or the end of the line. */
static size_t ec__string_end(const ec_syntax *s, const char *t, size_t limit, size_t i, char q, bool *closed) {
    for (; i < limit; i++) {
        if (s->escape && t[i] == s->escape) {
            i++;
            continue;
        }
        if (t[i] == q) {
            *closed = true;
            return i + 1;
        }
    }
    *closed = false;
    return limit;
}

/* The word at i and what it is: a number, a keyword, a word marked by a
 * prefix or suffix character, or nothing special. Returns where it ends. */
static size_t ec__word(const ec_syntax *s, const char *t, size_t i, ec_lex_state *st, ec__out *o, size_t limit) {
    size_t j = i;
    while (j < limit && ec__word_char(s, t[j])) j++;
    size_t n = ec__number(s->number_pattern, t, limit, i);
    if (n > i && n >= j) {
        ec__emit(o, i, n, EC_TOKEN_NUMBER);
        return n;
    }
    const ec_word *w = ec__lookup(s, t + i, j - i);
    if (w) {
        if (s->special == EC_SPECIAL_HTML) {
            /* a tag name is a keyword only after < or </; the groups after the first are attributes, inside the tag */
            bool name = (i >= 1 && t[i - 1] == '<') || (i >= 2 && t[i - 1] == '/' && t[i - 2] == '<');
            if (!name && !st->context) return j;
            if (name) st->context = 1;
        } else if (s->special == EC_SPECIAL_GO && j - i == sizeof("package") - 1 &&
                   memcmp(t + i, "package", j - i) == 0) {
            st->context = 1;
        }
        ec__emit(o, i, j, (ec_token_kind)(EC_TOKEN_KEYWORD + w->group));
        return j;
    }
    for (int k = 0; k < 5; k++) {
        if (s->prefix[k] && *s->prefix[k] && i >= 1 && t[i - 1] == *s->prefix[k]) {
            ec__emit(o, i - 1, j, EC_TOKEN_MARKUP);
            return j;
        }
    }
    for (int k = 0; k < 5; k++) {
        if (s->suffix[k] && *s->suffix[k] && j < limit && t[j] == *s->suffix[k]) {
            ec__emit(o, i, j + 1, EC_TOKEN_MARKUP);
            return j + 1;
        }
    }
    /* a colour in CSS: #1a2b3c */
    if (s->number_pattern == EC_NUMBER_CSS && i >= 1 && t[i - 1] == '#' && ec__run(t, j, i, ec__hex) == j &&
        (j - i == 3 || j - i == 4 || j - i == 6 || j - i == 8)) {
        ec__emit(o, i - 1, j, EC_TOKEN_NUMBER);
    }
    return j;
}

/* Lexes [i, limit) of one line with one syntax. `bol` when i is the start
 * of the line. Stops short (*i < limit) where the end string of an embedded
 * script begins. */
static void ec__scan(const ec_syntax *s, const char *t, size_t limit, size_t *ip, bool bol, ec_lex_state *st, ec__out *o) {
    size_t i = *ip, first = i;                    /* when bol, `first` is the start of the line */
    while (i < limit) {
        if (st->comment) {                       /* a block comment, open or carried over */
            size_t j = ec__comment_end(s, st->comment - 1, t, limit, i, st);
            ec__emit(o, i, j, EC_TOKEN_COMMENT);
            i = j;
            continue;
        }
        if (st->quote) {                         /* a string that ran past the end of the last line */
            bool closed = false;
            size_t j = ec__string_end(s, t, limit, i, (char)st->quote, &closed);
            ec__emit(o, i, j, EC_TOKEN_STRING);
            i = j;
            if (closed) st->quote = 0;
            continue;
        }
        if (s->html_embedded && s->script_end && *s->script_end && ec__starts(t, limit, i, s->script_end)) break;
        char c = t[i];
        int k;
        for (k = 0; k < 2; k++) {                /* a line comment: the rest of the line */
            const char *lc = s->line_comment[k];
            if (lc && *lc && (!s->line_comment_bol[k] || (bol && i == first)) && ec__starts(t, limit, i, lc)) break;
        }
        if (k < 2) {
            ec__emit(o, i, limit, EC_TOKEN_COMMENT);
            i = limit;
            continue;
        }
        for (k = 0; k < 2; k++) {                /* a block comment opens */
            const char *on = s->block_on[k];
            if (on && *on && ec__starts(t, limit, i, on)) break;
        }
        if (k < 2) {
            st->comment = (unsigned char)(k + 1);
            st->depth = 1;
            size_t j = ec__comment_end(s, k, t, limit, i + strlen(s->block_on[k]), st);
            ec__emit(o, i, j, EC_TOKEN_COMMENT);
            i = j;
            continue;
        }
        /* Comments and line breaks are allowed between package and its name. */
        if (s->special == EC_SPECIAL_GO && st->context && (unsigned char)c > ' ') {
            st->context = 0;
            if (ec__go_name_start(c)) {
                size_t end = ec__run(t, limit, i + 1, ec__go_name_continue);
                const ec_word *word = ec__lookup(s, t + i, end - i);
                if ((!word || word->group != 0) && !(c == '_' && end == i + 1)) {
                    ec__emit(o, i, end, EC_TOKEN_NAMESPACE);
                    i = end;
                    continue;
                }
            }
        }
        if ((s->quote1 && c == s->quote1) || (s->quote2 && c == s->quote2)) {
            bool closed = false;
            size_t j = ec__string_end(s, t, limit, i + 1, c, &closed);
            if (closed) {
                ec__emit(o, i, j, EC_TOKEN_STRING);
                i = j;
            } else if (s->continue_quote) {      /* it runs on into the next line */
                ec__emit(o, i, limit, EC_TOKEN_STRING);
                st->quote = (unsigned char)c;
                i = limit;
            } else {
                /* unterminated: shown as a string unless the syntax wants a closing quotation mark */
                if (!s->closing_quote) ec__emit(o, i, limit, EC_TOKEN_STRING);
                i = limit;
            }
            continue;
        }
        if (ec__word_char(s, c) && (i == 0 || !ec__word_char(s, t[i - 1]))) {
            i = ec__word(s, t, i, st, o, limit);
            continue;
        }
        if (s->special == EC_SPECIAL_HTML && c == '>') st->context = 0;
        i++;
    }
    *ip = i;
}

/* The embedded script and the text around it each keep their own comment,
 * string and syntax-specific state. The inactive side waits in the h fields. */
static void ec__swap(ec_lex_state *st) {
    unsigned char t;
    t = st->comment; st->comment = st->hcomment; st->hcomment = t;
    t = st->quote; st->quote = st->hquote; st->hquote = t;
    t = st->context; st->context = st->hcontext; st->hcontext = t;
}

ec_lex_state ec_lex_start(const ec_lexer *lx) {
    ec_lex_state st;
    memset(&st, 0, sizeof st);
    if (!lx->syn->html_embedded) st.script = 1;
    return st;
}

bool ec_syntax_line(const ec_lexer *lx, const char *t, size_t len, ec_lex_state *st,
                    ec_token *out, size_t cap, size_t *count) {
    ec__out o;
    const ec_syntax *s = lx->syn;
    size_t i = 0;
    o.tok = out;
    o.cap = cap;
    o.n = 0;
    o.full = false;
    while (i < len) {
        if (!s->html_embedded || st->script) {
            bool bol = i == 0;
            ec__scan(s, t, len, &i, bol, st, &o);
            if (s->html_embedded && i < len) {       /* the scanner stopped at the end string */
                size_t n = strlen(s->script_end);
                ec__emit(&o, i, i + n, EC_TOKEN_MARKUP);
                i += n;
                ec__swap(st);
                st->script = 0;
            }
        } else {
            size_t j = s->script_begin ? ec__find(t, len, i, s->script_begin) : len;
            if (lx->host && j > i) ec__scan(lx->host, t, j, &i, i == 0, st, &o);
            i = j;
            if (j < len) {                           /* the script begins */
                size_t n = strlen(s->script_begin);
                ec__emit(&o, j, j + n, EC_TOKEN_MARKUP);
                i = j + n;
                ec__swap(st);
                st->script = 1;
            }
        }
    }
    *count = o.n;
    return !o.full;
}

/* --------------------------------------------------------------- the cache ---- */

void ec_lex_cache_free(ec_lex_cache *c) {
    free(c->states);
    memset(c, 0, sizeof *c);
}

static bool ec__cache_reserve(ec_lex_cache *c, size_t need) {
    if (need <= c->cap) return true;
    size_t cap = c->cap ? c->cap : 256;
    while (cap < need) cap *= 2;
    ec_lex_state *s = (ec_lex_state *)realloc(c->states, cap * sizeof *s);
    if (!s) return false;
    c->states = s;
    c->cap = cap;
    return true;
}

/* Brings the cache up to date with the document. After one edit the states
 * of the lines before the edited line still hold; after more than one, or
 * a text put in as a whole, nothing does. */
static void ec__cache_sync(ec_lex_cache *c, const ec_doc *d) {
    if (c->doc != d) {
        c->doc = d;
        c->count = 0;
    } else if (c->seq != d->edit_seq) {
        if (d->edit_seq != c->seq + 1) c->count = 0;
        else if (c->count > d->edit_line + 1) c->count = d->edit_line + 1;
    }
    c->seq = d->edit_seq;
}

bool ec_lex_state_at(const ec_lexer *lx, const ec_doc *d, ec_lex_cache *c, size_t line, ec_lex_state *state) {
    ec__cache_sync(c, d);
    if (line < c->count) {
        *state = c->states[line];
        return true;
    }
    if (!ec__cache_reserve(c, line + 2)) return false;
    if (c->count == 0) {
        c->states[0] = ec_lex_start(lx);       /* the start of the first line is the start of the document */
        c->count = 1;
    }
    char buf[1024];
    ec_token tok[32];
    /* states[0 .. count) hold; the last of them is the start of line count - 1, which is lexed again to get the next */
    for (size_t l = c->count - 1; l < line; l++) {
        ec_lex_state st = c->states[l];
        size_t ls = ec_doc_line_start(d, l), le = ec_doc_line_end(d, l);
        while (ls < le) {                          /* a long line in pieces: only the state matters here */
            size_t n = ec_doc_copy(d, ls, le, buf, sizeof buf), k = 0;
            if (n > sizeof buf - 1) n = sizeof buf - 1;   /* it returns the length of the whole range */
            if (!n) break;
            ec_syntax_line(lx, buf, n, &st, tok, 32, &k);
            ls += n;
        }
        c->states[l + 1] = st;
    }
    c->count = line + 1;
    *state = c->states[line];
    return true;
}

bool ec_syntax_can_complete(const ec_lexer *lx, const ec_doc *doc, ec_lex_cache *cache, size_t caret) {
    if (!lx || !lx->syn) return true;
    if (caret > doc->len) return false;
    if (lx->syn->autocomplete_quote && (!lx->host || lx->host->autocomplete_quote)) return true;
    size_t line = ec_doc_line_of(doc, caret), start = ec_doc_line_start(doc, line), n;
    ec_lex_state state;
    if (!ec_lex_state_at(lx, doc, cache, line, &state)) return false;
    char *prefix = ec_doc_slice(doc, start, caret);
    if (!prefix) return false;
    /* Treat the caret as a temporary end of line. Carry even a single-line
     * quotation across this boundary so the lexer reports that it is open. */
    ec_syntax syn = *lx->syn, host;
    ec_lexer probe = { &syn, NULL };
    syn.continue_quote = true;
    if (lx->host) {
        host = *lx->host;
        host.continue_quote = true;
        probe.host = &host;
    }
    ec_syntax_line(&probe, prefix, caret - start, &state, NULL, 0, &n);
    free(prefix);
    const ec_syntax *active = state.script ? lx->syn : lx->host;
    return !state.quote || !active || active->autocomplete_quote;
}
