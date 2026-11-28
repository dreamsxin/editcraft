/* ec_view_match: matching brackets and matching tags. A bracket is matched
 * by counting the ones of its kind between it and its partner, passing over
 * those in strings and comments when a lexer is at hand. A tag is matched
 * by name: <name ...> with </name>, nested elements of the same name
 * counted. Pure C99. */
#include "core/ec_view.h"

#include <string.h>

enum { EC_MATCH_LIMIT = 8u << 20, EC_TAG_NAME = 48, EC_TAG_STACK = 32, EC_TAG_REACH = 4096 };

/* ------------------------------------------------------------- brackets ---- */

typedef struct ec_tokens {               /* the tokens of one line, lexed when a bracket on it is met */
    size_t line, ls;                     /* the line, and where it starts */
    int state;                           /* 0: none, 1: lexed, 2: more tokens than fit */
    ec_token tok[64];
    size_t n;
} ec_tokens;

static bool ec__pair(char c, char *other) {
    switch (c) {
    case '(': *other = ')'; return true;
    case '[': *other = ']'; return true;
    case '{': *other = '}'; return true;
    case ')': *other = '('; return true;
    case ']': *other = '['; return true;
    case '}': *other = '{'; return true;
    default: return false;
    }
}

/* is the bracket at `pos` inside a string or a comment? */
static bool ec__quoted(const ec_view *v, const ec_lexer *lx, ec_lex_cache *cache, ec_tokens *tt, size_t pos) {
    const ec_doc *d = v->doc;
    char buf[2048];
    ec_lex_state st;
    size_t line, n, k;
    if (!lx) return false;
    line = ec_doc_line_of(d, pos);
    if (tt->state && tt->line == line) goto look;
    tt->line = line;
    tt->state = 0;
    if (!ec_lex_state_at(lx, d, cache, line, &st)) return false;
    tt->ls = ec_doc_line_start(d, line);
    ec_doc_copy(d, tt->ls, ec_doc_line_end(d, line), buf, sizeof buf);   /* returns the length of the line; writes what fits */
    n = ec_doc_line_end(d, line) - tt->ls;
    if (n > sizeof buf - 1) n = sizeof buf - 1;
    if (pos - tt->ls >= n) return false;                               /* beyond what was lexed: not told */
    if (!ec_syntax_line(lx, buf, n, &st, tt->tok, 64, &tt->n)) tt->state = 2;
    else tt->state = 1;
look:
    if (!tt->state) return false;
    for (k = 0; k < tt->n; k++) {
        const ec_token *t = &tt->tok[k];
        if (t->kind >= EC_TOKEN_COMMENT && t->pos <= pos - tt->ls && pos - tt->ls < t->pos + t->len) return true;
    }
    return false;
}

bool ec_view_find_bracket(const ec_view *v, const ec_lexer *lx, ec_lex_cache *cache, size_t *from, size_t *to, size_t limit) {
    const ec_doc *d = v->doc;
    ec_tokens tt;
    size_t p, i, end, stop;
    char open, close, other;
    int depth = 0, forward;
    memset(&tt, 0, sizeof tt);
    if (!limit) limit = EC_MATCH_LIMIT;
    /* the bracket at the caret, or the one just before it; one in a string or
     * a comment is not one */
    p = v->caret;
    if (!(p < d->len && ec__pair(ec_doc_char(d, p), &other))) {
        if (p == 0 || !ec__pair(ec_doc_char(d, p - 1), &other)) return false;
        p--;
    }
    if (ec__quoted(v, lx, cache, &tt, p)) return false;
    open = ec_doc_char(d, p);
    if (open == '(' || open == '[' || open == '{') {
        forward = 1;
        close = other;
    } else {
        forward = 0;
        close = open;
        open = other;
    }
    if (forward) {
        i = p;
        stop = d->len - p < limit ? d->len : p + limit;
        while (i < stop) {
            char c = ec_doc_char(d, i);
            if ((c == open || c == close) && !ec__quoted(v, lx, cache, &tt, i)) {
                if (c == open) depth++;
                else if (--depth == 0) {
                    *from = p;
                    *to = i;
                    return true;
                }
            }
            i++;
        }
    } else {
        end = p < limit ? 0 : p - limit;
        i = p + 1;
        while (i-- > end) {
            char c = ec_doc_char(d, i);
            if ((c == open || c == close) && !ec__quoted(v, lx, cache, &tt, i)) {
                if (c == close) depth++;
                else if (--depth == 0) {
                    *from = p;
                    *to = i;
                    return true;
                }
            }
        }
    }
    return false;
}

/* ------------------------------------------------------------------ tags ---- */

static char ec__lc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static bool ec__name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ':' || c == '.';
}

/* the tag whose < is at `lt`: where its > is, whether it is a closing tag
 * (<x>) or an empty one (<x/>). false when what is there is not an element
 * tag: a comment, a declaration, or a < in text. */
static bool ec__tag(const ec_doc *d, size_t lt, size_t *gt, bool *closing, bool *empty) {
    size_t k = lt + 1, end;
    char c;
    if (lt >= d->len || ec_doc_char(d, lt) != '<') return false;
    *closing = k < d->len && ec_doc_char(d, k) == '/';
    if (*closing) k++;
    if (k >= d->len || !ec__name_char(ec_doc_char(d, k)) || ec_doc_char(d, k) == '-') return false;
    end = d->len - lt < EC_TAG_REACH ? d->len : lt + EC_TAG_REACH;
    for (; k < end; k++) {
        c = ec_doc_char(d, k);
        if (c == '>') {
            *gt = k;
            *empty = !*closing && k > lt + 1 && ec_doc_char(d, k - 1) == '/';
            return true;
        }
        if (c == '<') return false;               /* a new tag began: this < was text */
    }
    return false;
}

static void ec__tag_name(const ec_doc *d, size_t lt, bool closing, char *out) {
    size_t k = lt + 1 + (closing ? 1 : 0), n = 0;
    out[0] = '\0';
    while (k < d->len && ec__name_char(ec_doc_char(d, k))) {
        if (n + 1 < EC_TAG_NAME) out[n++] = ec__lc(ec_doc_char(d, k));
        k++;
    }
    out[n] = '\0';
}

/* the tag the position is in, from its < to its >: the caret may be right
 * before the > that ends it, or right after it */
static bool ec__tag_at(const ec_doc *d, size_t pos, size_t *lt, size_t *gt, bool *closing, bool *empty) {
    size_t i = pos, start;
    if (pos >= d->len) {
        if (pos == 0) return false;
        i = pos - 1;
    } else if (ec_doc_char(d, pos) == '>') {
        if (pos == 0) return false;
        i = pos - 1;                              /* the caret just before the closing > */
    }
    start = i < EC_TAG_REACH ? 0 : i - EC_TAG_REACH + 1;
    for (i++; i-- > start;) {
        char c = ec_doc_char(d, i);
        if (c == '>') return false;               /* a tag ended before the position: it is in text */
        if (c == '<') {                           /* the tag the position is in, when it is a tag */
            if (!ec__tag(d, i, gt, closing, empty)) return false;
            *lt = i;
            return true;
        }
    }
    return false;
}

/* </name> that closes the <name ...> ending at `from` */
static bool ec__close_after(const ec_doc *d, size_t from, const char *name, size_t *lt, size_t *gt) {
    char other[EC_TAG_NAME];
    size_t i = from, end = d->len - from < EC_MATCH_LIMIT ? d->len : from + EC_MATCH_LIMIT;
    bool closing, empty;
    int depth = 0;
    while (i < end) {
        if (ec_doc_char(d, i) == '<' && ec__tag(d, i, gt, &closing, &empty)) {
            ec__tag_name(d, i, closing, other);
            if (strcmp(other, name) == 0) {
                if (closing) {
                    if (depth-- == 0) {
                        *lt = i;
                        return true;
                    }
                } else if (!empty) depth++;
            }
            i = *gt;
        }
        i++;
    }
    return false;
}

/* <name ...> that opens the </name> starting at `from` */
static bool ec__open_before(const ec_doc *d, size_t from, const char *name, size_t *lt, size_t *gt) {
    char other[EC_TAG_NAME];
    size_t i = from, start = from < EC_MATCH_LIMIT ? 0 : from - EC_MATCH_LIMIT;
    size_t end;
    bool closing, empty;
    int depth = 0;
    while (i-- > start) {
        if (ec_doc_char(d, i) != '<' || !ec__tag(d, i, &end, &closing, &empty)) continue;
        ec__tag_name(d, i, closing, other);
        if (strcmp(other, name) == 0) {
            if (!closing && !empty) {
                if (depth-- == 0) {
                    *lt = i;
                    *gt = end;
                    return true;
                }
            } else if (closing) depth++;
        }
    }
    return false;
}

/* the innermost element whose text holds `pos`: walking back, a closing tag
 * waits for its opening one; an opening tag nobody waits for is still open. */
static bool ec__around(const ec_doc *d, size_t pos, size_t *oa, size_t *ob, size_t *ca, size_t *cb) {
    char stack[EC_TAG_STACK][EC_TAG_NAME], name[EC_TAG_NAME];
    int n = 0;
    size_t i = pos, start = pos < EC_MATCH_LIMIT ? 0 : pos - EC_MATCH_LIMIT;
    size_t end;
    bool closing, empty;
    while (i-- > start) {
        if (ec_doc_char(d, i) != '<' || !ec__tag(d, i, &end, &closing, &empty) || end >= pos) continue;
        ec__tag_name(d, i, closing, name);
        if (closing) {
            if (n < EC_TAG_STACK) strcpy(stack[n++], name);
        } else if (!empty) {
            if (n > 0 && strcmp(stack[n - 1], name) == 0) n--;
            else {
                *oa = i;
                *ob = end;
                return ec__close_after(d, end, name, ca, cb);
            }
        }
    }
    return false;
}

bool ec_view_find_tag(const ec_view *v, size_t *oa, size_t *ob, size_t *ca, size_t *cb) {
    const ec_doc *d = v->doc;
    char name[EC_TAG_NAME];
    size_t a = 0, b = 0;
    bool closing = false, empty = false, after = v->caret > 0 && ec_doc_char(d, v->caret - 1) == '>';
    /* the tag the caret is in: on its <, or between that and its >. A tag
     * that has no partner (<br/>) does not count when one has just ended at
     * the caret: then it is that one, as it is right after any tag. */
    bool in = v->caret < d->len && ec__tag_at(d, v->caret, &a, &b, &closing, &empty);
    if (in && empty && after) in = false;
    if (!in && after) in = ec__tag_at(d, v->caret - 1, &a, &b, &closing, &empty);
    if (in && empty) return false;                 /* <br/> has no partner */
    if (!in) return ec__around(d, v->caret, oa, ob, ca, cb);
    ec__tag_name(d, a, closing, name);
    if (closing) {
        if (!ec__open_before(d, a, name, oa, ob)) return false;
        *ca = a;
        *cb = b;
    } else {
        if (!ec__close_after(d, b, name, ca, cb)) return false;
        *oa = a;
        *ob = b;
    }
    return true;
}

/* -------------------------------------------------------------- commands ---- */

bool ec_view_match_bracket(ec_view *v, const ec_lexer *lx, ec_lex_cache *cache) {
    size_t from, to;
    if (!ec_view_find_bracket(v, lx, cache, &from, &to, 0)) return false;
    ec_view_move(v, to < from ? to : to + 1, false);      /* past a closing bracket, onto an opening one */
    return true;
}

bool ec_view_select_bracket(ec_view *v, const ec_lexer *lx, ec_lex_cache *cache) {
    size_t from, to;
    if (!ec_view_find_bracket(v, lx, cache, &from, &to, 0)) return false;
    if (to < from) ec_view_select(v, to, from + 1);
    else ec_view_select(v, from, to + 1);
    return true;
}

bool ec_view_match_tag(ec_view *v) {
    size_t oa, ob, ca, cb;
    if (!ec_view_find_tag(v, &oa, &ob, &ca, &cb)) return false;
    /* in the opening tag or in the text after it: on to the closing tag; there already: back to the opening one */
    ec_view_move(v, v->caret < ca ? cb + 1 : oa, false);
    return true;
}

bool ec_view_select_tag(ec_view *v) {
    size_t oa, ob, ca, cb;
    if (!ec_view_find_tag(v, &oa, &ob, &ca, &cb)) return false;
    ec_view_select(v, oa, cb + 1);
    return true;
}
