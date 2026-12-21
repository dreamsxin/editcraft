/* Classic and extended ctags records. Only a decimal address or a delimited
 * literal is accepted. Nothing in the record is evaluated as an Ex command. */
#include "ec_tags.h"

#include <string.h>

/* Stop at the first non-digit so the caller can check the exact suffix. */
static char *number(char *p, size_t *line) {
    size_t n = 0;
    while (*p >= '0' && *p <= '9') {
        size_t digit = (size_t)(*p++ - '0');
        if (n > (SIZE_MAX - digit) / 10) return NULL;
        n = n * 10 + digit;
    }
    if (!n) return NULL;
    *line = n;
    return p;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Decode only after finding the field boundaries. Keep single backslashes in
 * classic Windows paths (in particular, src\test and C:\new). */
static bool unescape(char *s, bool path) {
    char *w = s, *p = s;
    if (path && p[0] == '\\' && p[1] == '\\' && p[2] != '\\') p = w = s + 2; /* UNC */
    while (*p) {
        char c = *p++;
        if (c == '\\') {
            if (*p == 'x' && hex_digit(p[1]) >= 0 && hex_digit(p[2]) >= 0) {
                unsigned char byte = (unsigned char)(16 * hex_digit(p[1]) + hex_digit(p[2]));
                if (!byte || byte == '\r' || byte == '\n') return false;
                /* A classic path component such as \x64 or \x86 is not an
                 * escaped character. Only decode whitespace/control bytes there. */
                if (!path || byte <= ' ' || byte == 0x7f) {
                    c = (char)byte;
                    p += 3;
                }
            } else if (*p == '\\' || *p == '/') {
                c = *p++;
            } else if (!path) {
                if (!*p || *p == 'x' || *p == 'n' || *p == 'r') return false;
                c = *p++;
                if (c == 't') c = '\t';
                else if (c == 'a') c = '\a';
                else if (c == 'b') c = '\b';
                else if (c == 'v') c = '\v';
                else if (c == 'f') c = '\f';
            }
        }
        *w++ = c;
    }
    *w = '\0';
    return ec_utf8_valid(s, (size_t)(w - s));
}

/* A pattern can contain actual tabs and even the extension marker ;". Only
 * the unescaped closing delimiter terminates it. Strip anchors before decoding. */
static char *address(char *p, ec_tag *tag) {
    char delim = *p;
    if (delim != '/' && delim != '?') return number(p, &tag->line);
    tag->backward = delim == '?';
    p++;
    tag->bol = *p == '^';
    if (tag->bol) p++;
    tag->pattern = p;
    while (*p && *p != delim) {
        if (*p == '\\') {
            if (!p[1]) return NULL;
            p += 2;
        } else if (*p == '$' && p[1] == delim) {
            tag->eol = true;
            *p++ = '\0';
        } else {
            p++;
        }
    }
    if (!*p) return NULL;
    *p++ = '\0';
    /* // would repeat a previous search in Ex. /^$/ is a literal empty line. */
    if (!*tag->pattern && !(tag->bol && tag->eol)) return NULL;
    return unescape(tag->pattern, false) ? p : NULL;
}

static bool extensions(char *p, ec_tag *tag) {
    if (!*p) return true;
    if (p[0] != ';' || p[1] != '"') return false;
    p += 2;
    if (!*p) return true;
    if (*p++ != '\t') return false;
    while (p) {
        char *field = p, *end, *colon;
        p = strchr(field, '\t');
        if (p) *p++ = '\0';
        colon = strchr(field, ':');
        if (!*field || colon == field) return false;
        if (strncmp(field, "line:", 5) == 0) {
            size_t line;
            end = number(field + 5, &line);
            if (!end || *end || (tag->line && line != tag->line)) return false;
            tag->line = line;
        } else if (!colon || strncmp(field, "kind:", 5) == 0) {
            if (tag->kind) return false;
            tag->kind = colon ? colon + 1 : field;
            if (!*tag->kind || !unescape(tag->kind, false)) return false;
        } /* Other key:value fields are opaque. */
    }
    return true;
}

bool ec_tag_parse(char *record, ec_tag *out) {
    ec_tag tag = { 0 };
    char *p;
    size_t n;
    if (!out) return false;
    *out = tag;
    if (!record) return false;
    if (strncmp(record, "\xef\xbb\xbf", 3) == 0) record += 3;
    if (strncmp(record, "!_", 2) == 0) return false;
    n = strlen(record);
    if (n && record[n - 1] == '\n') n--;
    if (n && record[n - 1] == '\r') n--;
    record[n] = '\0';
    if (strpbrk(record, "\r\n") || !ec_utf8_valid(record, n)) return false;

    tag.name = record;
    p = strchr(record, '\t');
    if (!p || p == record) return false;
    *p++ = '\0';
    tag.file = p;
    p = strchr(tag.file, '\t');
    if (!p || p == tag.file) return false;
    *p++ = '\0';
    if (!unescape(tag.name, false) || !unescape(tag.file, true)) return false;
    p = address(p, &tag);
    if (!p || !extensions(p, &tag)) return false;
    *out = tag;
    return true;
}

/* Find a literal in [a,b), including when the text straddles the gap. */
static size_t find_text(const ec_doc *d, size_t a, size_t b, const char *s, size_t len) {
    if (!len) return a;
    if (len > b - a) return SIZE_MAX;
    for (; a <= b - len; a++) {
        const char *view;
        if (ec_doc_char(d, a) != s[0]) continue;
        if (ec_doc_view(d, a, a + len, &view)) {
            if (memcmp(view, s, len) == 0) return a;
        } else {
            size_t i = 1;
            while (i < len && ec_doc_char(d, a + i) == s[i]) i++;
            if (i == len) return a;
        }
    }
    return SIZE_MAX;
}

bool ec_tag_locate(const ec_doc *d, const ec_tag *tag, size_t *pos) {
    size_t count, len, n;
    bool numbered;
    if (!d || !tag || !pos || !tag->name || !*tag->name) return false;
    count = ec_doc_line_count(d);
    numbered = tag->line && tag->line <= count;
    if (!numbered && !tag->pattern) return false;
    len = numbered ? 0 : strlen(tag->pattern);
    for (n = 0; n < count; n++) {
        size_t line = numbered ? tag->line - 1 : (tag->backward ? count - 1 - n : n);
        size_t a = ec_doc_line_start(d, line);
        size_t b = ec_doc_line_end(d, line) - (size_t)ec_doc_line_term(d, line);
        size_t found;
        if (!numbered) {
            if (len > b - a || (tag->bol && tag->eol && len != b - a)) continue;
            if (find_text(d, tag->eol ? b - len : a, tag->bol ? a + len : b,
                          tag->pattern, len) == SIZE_MAX) continue;
        }
        found = find_text(d, a, b, tag->name, strlen(tag->name));
        *pos = found == SIZE_MAX ? a : found;
        return true;
    }
    return false;
}
