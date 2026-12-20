/* Text utilities. Build the complete result before changing the document. */
#include "core/ec_view_utilities.h"

#include <stdlib.h>
#include <string.h>

typedef struct ec_text_buffer {
    char *s;
    size_t len, cap;
} ec_text_buffer;

static bool append(ec_text_buffer *b, const char *s, size_t n) {
    if (n >= SIZE_MAX - b->len) return false;
    size_t need = b->len + n + 1;
    if (need > b->cap) {
        size_t cap = need < 128 ? 256 : need <= SIZE_MAX / 2 ? need * 2 : need;
        char *p = realloc(b->s, cap);
        if (!p) return false;
        b->s = p;
        b->cap = cap;
    }
    if (n) memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = 0;
    return true;
}

static bool put_cp(ec_text_buffer *b, uint32_t cp) {
    char bytes[4];
    int n = ec_utf8_encode(bytes, cp);
    return n > 0 && append(b, bytes, (size_t)n);
}

static int digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* The Latin-1 named entities, indexed by code point minus U+00A0. */
static const char *const latin[] = {
    "nbsp", "iexcl", "cent", "pound", "curren", "yen", "brvbar", "sect",
    "uml", "copy", "ordf", "laquo", "not", "shy", "reg", "macr",
    "deg", "plusmn", "sup2", "sup3", "acute", "micro", "para", "middot",
    "cedil", "sup1", "ordm", "raquo", "frac14", "frac12", "frac34", "iquest",
    "Agrave", "Aacute", "Acirc", "Atilde", "Auml", "Aring", "AElig", "Ccedil",
    "Egrave", "Eacute", "Ecirc", "Euml", "Igrave", "Iacute", "Icirc", "Iuml",
    "ETH", "Ntilde", "Ograve", "Oacute", "Ocirc", "Otilde", "Ouml", "times",
    "Oslash", "Ugrave", "Uacute", "Ucirc", "Uuml", "Yacute", "THORN", "szlig",
    "agrave", "aacute", "acirc", "atilde", "auml", "aring", "aelig", "ccedil",
    "egrave", "eacute", "ecirc", "euml", "igrave", "iacute", "icirc", "iuml",
    "eth", "ntilde", "ograve", "oacute", "ocirc", "otilde", "ouml", "divide",
    "oslash", "ugrave", "uacute", "ucirc", "uuml", "yacute", "thorn", "yuml"
};

static uint32_t entity(const char *s, size_t n) {
    if (n && s[0] == '#') {
        bool hex = n > 1 && (s[1] == 'x' || s[1] == 'X');
        uint32_t value = 0;
        for (size_t i = hex ? 2 : 1; i < n; i++) {
            int d = digit(s[i]);
            if (d < 0 || (!hex && d > 9)) return 0;
            value = value * (hex ? 16 : 10) + (uint32_t)d;
            if (value > 255) return 0;
        }
        return value >= 160 ? value : 0;
    }
    for (size_t i = 0; i < sizeof latin / sizeof latin[0]; i++)
        if (strlen(latin[i]) == n && !memcmp(latin[i], s, n)) return (uint32_t)i + 160;
    return 0;
}

static bool entities(ec_text_buffer *out, const char *s, size_t n, bool encode) {
    if (encode && !ec_utf8_valid(s, n)) return false;
    for (size_t i = 0; i < n;) {
        if (!encode && s[i] == '&') {
            size_t end = i + 1;
            while (end < n && end - i <= 12 && s[end] != ';') end++;
            uint32_t cp = end < n && s[end] == ';' ? entity(s + i + 1, end - i - 1) : 0;
            if (cp) {
                if (!put_cp(out, cp)) return false;
                i = end + 1;
                continue;
            }
        } else if (encode && (unsigned char)s[i] >= 0x80) {
            uint32_t cp;
            int width = ec_utf8_decode(s, n, i, &cp);
            if (width <= 0) return false;
            if (cp >= 160 && cp <= 255) {
                const char *name = latin[cp - 160];
                if (!append(out, "&", 1) || !append(out, name, strlen(name)) || !append(out, ";", 1)) return false;
            } else if (!append(out, s + i, (size_t)width)) return false;
            i += (size_t)width;
            continue;
        }
        if (!append(out, s + i++, 1)) return false;
    }
    return true;
}

static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

/* A '>' in an attribute is data. Keep incomplete markup and literal comparisons. */
static bool strip_tags(ec_text_buffer *out, const char *s, size_t n) {
    size_t kept = 0;
    for (size_t i = 0; i < n;) {
        if (s[i] != '<' || i + 1 == n) { i++; continue; }
        size_t end = i + 1;
        if (n - i >= 4 && !memcmp(s + i, "<!--", 4)) {
            end = i + 4;
            while (n - end >= 3 && memcmp(s + end, "-->", 3)) end++;
            if (n - end < 3) break;
            end += 3;
        } else {
            if (s[end] == '/') end++;
            if (end == n || (!letter(s[end]) && s[end] != '!' && s[end] != '?')) { i++; continue; }
            char quote = 0;
            while (end < n) {
                char c = s[end];
                if (quote) { if (c == quote) quote = 0; }
                else if (c == '\'' || c == '"') quote = c;
                else if (c == '>' || c == '<') break;
                end++;
            }
            if (end == n) break;
            if (s[end] == '<') { i = end; continue; }
            end++;
        }
        if (!append(out, s + kept, i - kept)) return false;
        kept = i = end;
    }
    return append(out, s + kept, n - kept);
}

/* Parse JSON without converting numbers or rebuilding string literals. */
typedef struct ec_json {
    const char *s;
    size_t at, n;
    ec_text_buffer *out;
    const ec_view *v;
} ec_json;

static char peek(const ec_json *j) { return j->at < j->n ? j->s[j->at] : 0; }
static bool take(ec_json *j, char c) {
    if (peek(j) != c) return false;
    j->at++;
    return true;
}
static void spaces(ec_json *j) {
    while (j->at < j->n && strchr(" \t\r\n", j->s[j->at])) j->at++;
}
static bool hex4(ec_json *j, uint32_t *cp) {
    *cp = 0;
    for (int i = 0; i < 4; i++) {
        int d = digit(peek(j));
        if (d < 0) return false;
        *cp = *cp * 16 + (uint32_t)d;
        j->at++;
    }
    return true;
}
static bool escape(ec_json *j, uint32_t *cp) {
    const char *escapes = "\"\\/bfnrt";
    char c = peek(j);
    if (!c) return false;
    j->at++;
    if (c != 'u') {
        const char *p = strchr(escapes, c);
        if (!p) return false;
        *cp = (unsigned char)"\"\\/\b\f\n\r\t"[p - escapes];
        return true;
    }
    if (!hex4(j, cp)) return false;
    if (*cp >= 0xd800 && *cp <= 0xdbff) {
        uint32_t low;
        if (!take(j, '\\') || !take(j, 'u') || !hex4(j, &low) || low < 0xdc00 || low > 0xdfff) return false;
        *cp = 0x10000 + ((*cp - 0xd800) << 10) + low - 0xdc00;
    }
    return *cp < 0xdc00 || *cp > 0xdfff;
}

static bool json_string(ec_json *j, bool decode, bool quoted) {
    size_t start = j->at;
    if (quoted && !take(j, '"')) return false;
    while (j->at < j->n) {
        unsigned char c = (unsigned char)j->s[j->at++];
        if (c == '"') {
            if (!quoted) return false;
            return decode || append(j->out, j->s + start, j->at - start);
        }
        if (c < 0x20) return false;
        if (c == '\\') {
            uint32_t cp;
            if (!escape(j, &cp) || (decode && !put_cp(j->out, cp))) return false;
        } else if (decode && !append(j->out, j->s + j->at - 1, 1)) return false;
    }
    return !quoted;
}

static bool digits(ec_json *j) {
    size_t start = j->at;
    while (peek(j) >= '0' && peek(j) <= '9') j->at++;
    return j->at > start;
}
static bool json_atom(ec_json *j) {
    size_t start = j->at;
    const char *literal = peek(j) == 't' ? "true" : peek(j) == 'f' ? "false" : peek(j) == 'n' ? "null" : NULL;
    if (literal) {
        size_t n = strlen(literal);
        if (n > j->n - j->at || memcmp(j->s + j->at, literal, n)) return false;
        j->at += n;
    } else {
        take(j, '-');
        if (!take(j, '0') && !digits(j)) return false;
        if (take(j, '.') && !digits(j)) return false;
        if (take(j, 'e') || take(j, 'E')) {
            if (!take(j, '+')) take(j, '-');
            if (!digits(j)) return false;
        }
    }
    return append(j->out, j->s + start, j->at - start);
}
static bool json_indent(ec_json *j, int depth) {
    ec_eol eol = j->v->doc->eol;
    if (!append(j->out, ec_eol_bytes(eol), ec_eol_len(eol))) return false;
    int width = j->v->tab_size;
    if (width < 1 || width > 64) width = 4;
    char unit[64];
    memset(unit, j->v->use_tabs ? '\t' : ' ', sizeof unit);
    for (int i = 0; i < depth; i++)
        if (!append(j->out, unit, j->v->use_tabs ? 1 : (size_t)width)) return false;
    return true;
}
static bool json_value(ec_json *j, int depth) {
    spaces(j);
    char open = peek(j);
    if (open == '"') return json_string(j, false, true);
    if (open != '{' && open != '[') return json_atom(j);
    if (depth >= 128 || !append(j->out, &open, 1)) return false;
    j->at++;
    char close = open == '{' ? '}' : ']';
    spaces(j);
    if (take(j, close)) return append(j->out, &close, 1);
    for (;;) {
        if (!json_indent(j, depth + 1)) return false;
        if (open == '{') {
            if (!json_string(j, false, true)) return false;
            spaces(j);
            if (!take(j, ':') || !append(j->out, ": ", 2)) return false;
        }
        if (!json_value(j, depth + 1)) return false;
        spaces(j);
        if (take(j, close)) return json_indent(j, depth) && append(j->out, &close, 1);
        if (!take(j, ',') || !append(j->out, ",", 1)) return false;
        spaces(j);
    }
}

static bool json_convert(ec_json *j, bool decode) {
    if (!ec_utf8_valid(j->s, j->n) || memchr(j->s, 0, j->n)) return false;
    if (decode) {
        spaces(j);
        if (peek(j) != '"') { j->at = 0; return json_string(j, true, false); }
        if (!append(j->out, j->s, j->at) || !json_string(j, true, true)) return false;
        size_t tail = j->at;
        spaces(j);
        return j->at == j->n && append(j->out, j->s + tail, j->n - tail);
    }
    if (!json_value(j, 0)) return false;
    spaces(j);
    if (j->at != j->n) return false;
    if (j->n && (j->s[j->n - 1] == '\n' || j->s[j->n - 1] == '\r')) return json_indent(j, 0);
    return true;
}

char *ec_text_utility(const ec_view *v, ec_view_text_op op, const char *in, size_t len, size_t *out_len) {
    ec_text_buffer out = { 0 };
    ec_json j = { in, 0, len, &out, v };
    bool ok;
    switch (op) {
    case EC_TEXT_STRIP_HTML: ok = strip_tags(&out, in, len); break;
    case EC_TEXT_ANSI_TO_ENTITY: case EC_TEXT_ENTITY_TO_ANSI:
        ok = entities(&out, in, len, op == EC_TEXT_ANSI_TO_ENTITY); break;
    case EC_TEXT_JSON_BEAUTIFY: case EC_TEXT_JSON_UNESCAPE:
        ok = json_convert(&j, op == EC_TEXT_JSON_UNESCAPE); break;
    default: return NULL;
    }
    if (!ok || !append(&out, "", 0)) { free(out.s); return NULL; }
    *out_len = out.len;
    return out.s;
}
