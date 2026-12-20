/* ec_syntax: the reader for EditPlus syntax files (.stx). The statements are
 * the ones the EditPlus help describes; a file the help does not know
 * (a newer statement, a stray line) loads all the same, the unknown parts
 * passed over. */
#include "core/ec_syntax.h"
#include "core/ec_syntax_int.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the delimiters of the sample in the help: what a file that names none gets */
static const char ec__delimiters[] = ",(){}[]-+*%/=\"'~!&|<>?:;.";

char *ec__dupn(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static bool ec__put(char **dst, const char *s, size_t n) {
    char *p = ec__dupn(s, n);
    if (!p) return false;
    free(*dst);
    *dst = p;
    return true;
}

/* A statement value: ^^ is a caret, ^; a semicolon, ^# a hash. */
static size_t ec__unescape(char *s, size_t n) {
    size_t w = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '^' && i + 1 < n && (s[i + 1] == '^' || s[i + 1] == ';' || s[i + 1] == '#')) i++;
        s[w++] = s[i];
    }
    return w;
}

static bool ec__name_is(const char *name, size_t n, const char *want) {
    size_t m = strlen(want);
    if (m != n) return false;
    for (size_t i = 0; i < n; i++) {
        char a = name[i], b = want[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return false;
    }
    return true;
}

static bool ec__add_word(ec_syntax *s, char *text, unsigned char group) {
    if (s->nwords == s->cap) {
        size_t cap = s->cap ? s->cap * 2 : 64;
        ec_word *w = (ec_word *)realloc(s->words, cap * sizeof *w);
        if (!w) return false;
        s->words = w;
        s->cap = cap;
    }
    s->words[s->nwords].text = text;
    s->words[s->nwords].group = group;
    s->nwords++;
    return true;
}

static uint32_t ec__hash(const ec_syntax *s, const char *w, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)w[i];
        if (!s->case_sensitive && c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        h = (h ^ c) * 16777619u;
    }
    return h;
}

static bool ec__build_table(ec_syntax *s) {
    free(s->table);
    s->table = NULL;
    s->table_size = 0;
    if (!s->nwords) return true;
    size_t size = 16;
    while (size < s->nwords * 2) size <<= 1;
    ec_word **t = (ec_word **)calloc(size, sizeof *t);
    if (!t) return false;
    for (size_t i = 0; i < s->nwords; i++) {
        size_t h = ec__hash(s, s->words[i].text, strlen(s->words[i].text)) & (size - 1);
        while (t[h]) h = (h + 1) & (size - 1);
        t[h] = &s->words[i];
    }
    s->table = t;
    s->table_size = size;
    return true;
}

const ec_word *ec__lookup(const ec_syntax *s, const char *text, size_t n) {
    if (!s->table) return NULL;
    size_t h = ec__hash(s, text, n) & (s->table_size - 1);
    for (;;) {
        const ec_word *w = s->table[h];
        if (!w) return NULL;
        const char *a = w->text;
        size_t i = 0;
        while (i < n && a[i]) {
            char x = a[i], y = text[i];
            if (!s->case_sensitive) {
                if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
                if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
            }
            if (x != y) break;
            i++;
        }
        if (i == n && !a[i]) return w;
        h = (h + 1) & (s->table_size - 1);
    }
}

/* --------------------------------------------------------------- reading ---- */

void ec_syntax_init(ec_syntax *s) {
    memset(s, 0, sizeof *s);
    s->delimiters = ec__dupn(ec__delimiters, strlen(ec__delimiters));
    s->quote1 = '\'';
    s->quote2 = '"';
    s->escape = '\\';
}

void ec_syntax_free(ec_syntax *s) {
    free(s->title);
    free(s->delimiters);
    for (int k = 0; k < 2; k++) {
        free(s->line_comment[k]);
        free(s->block_on[k]);
        free(s->block_off[k]);
    }
    for (int k = 0; k < 5; k++) {
        free(s->prefix[k]);
        free(s->suffix[k]);
    }
    free(s->script_begin);
    free(s->script_end);
    for (int k = 0; k < EC_SYNTAX_GROUPS; k++) free(s->group_name[k]);
    for (size_t i = 0; i < s->nwords; i++) free(s->words[i].text);
    free(s->words);
    free(s->table);
    memset(s, 0, sizeof *s);
}

static bool ec__pattern(const char *v, size_t n, ec_number_pattern *out) {
    if (ec__name_is(v, n, "cpp")) *out = EC_NUMBER_CPP;
    else if (ec__name_is(v, n, "pas")) *out = EC_NUMBER_PAS;
    else if (ec__name_is(v, n, "asm")) *out = EC_NUMBER_ASM;
    else if (ec__name_is(v, n, "css")) *out = EC_NUMBER_CSS;
    else return false;
    return true;
}

static bool ec__one(const char *v, size_t n, char *out) {   /* a one-character statement; an empty value takes it away */
    *out = n ? v[0] : '\0';
    return true;
}

static bool ec__yes(const char *v, size_t n) { return n > 0 && (v[0] == 'y' || v[0] == 'Y' || v[0] == '1'); }

/* one statement line, with its '#' */
static bool ec__statement(ec_syntax *s, const char *line, size_t n, size_t *group, char *err, size_t err_cap) {
    size_t eq = 0;
    while (eq < n && line[eq] != '=') eq++;
    bool has_value = eq < n;
    const char *name = line + 1;
    size_t name_n = (has_value ? eq : n) - 1;
    const char *v = has_value ? line + eq + 1 : line + n;
    size_t vn = has_value ? n - eq - 1 : 0;
    char vbuf[512];
    if (vn >= sizeof vbuf) vn = sizeof vbuf - 1;
    memcpy(vbuf, v, vn);
    vn = ec__unescape(vbuf, vn);

    bool ok = true;
    if (ec__name_is(name, name_n, "TITLE")) ok = ec__put(&s->title, vbuf, vn);
    else if (ec__name_is(name, name_n, "DELIMITER")) ok = ec__put(&s->delimiters, vbuf, vn);
    else if (ec__name_is(name, name_n, "QUOTATION1")) ok = ec__one(vbuf, vn, &s->quote1);
    else if (ec__name_is(name, name_n, "QUOTATION2")) ok = ec__one(vbuf, vn, &s->quote2);
    else if (ec__name_is(name, name_n, "CONTINUE_QUOTE")) s->continue_quote = ec__yes(vbuf, vn);
    else if (ec__name_is(name, name_n, "CHECK_CLOSINGQUOTE")) s->closing_quote = ec__yes(vbuf, vn);
    else if (ec__name_is(name, name_n, "AUTOCOMPLETE_QUOTE")) s->autocomplete_quote = ec__yes(vbuf, vn);
    else if (ec__name_is(name, name_n, "LINECOMMENT") || ec__name_is(name, name_n, "LINECOMMENT2")) {
        int k = name_n > 11 ? 1 : 0;
        bool bol = vn >= 2 && vbuf[0] == '^' && vbuf[1] == '!';
        ok = ec__put(&s->line_comment[k], vbuf + (bol ? 2 : 0), vn - (bol ? 2 : 0));
        if (ok) s->line_comment_bol[k] = bol;
    } else if (ec__name_is(name, name_n, "COMMENTON")) ok = ec__put(&s->block_on[0], vbuf, vn);
    else if (ec__name_is(name, name_n, "COMMENTOFF")) ok = ec__put(&s->block_off[0], vbuf, vn);
    else if (ec__name_is(name, name_n, "COMMENTON2")) ok = ec__put(&s->block_on[1], vbuf, vn);
    else if (ec__name_is(name, name_n, "COMMENTOFF2")) ok = ec__put(&s->block_off[1], vbuf, vn);
    else if (ec__name_is(name, name_n, "NESTED_COMMENT")) s->nested = ec__yes(vbuf, vn);
    else if (ec__name_is(name, name_n, "ESCAPE")) ok = ec__one(vbuf, vn, &s->escape);
    else if (ec__name_is(name, name_n, "CASE")) s->case_sensitive = ec__yes(vbuf, vn);
    else if (ec__name_is(name, name_n, "HTML_EMBEDDED")) s->html_embedded = ec__yes(vbuf, vn);
    else if (ec__name_is(name, name_n, "SCRIPT_BEGIN")) ok = ec__put(&s->script_begin, vbuf, vn);
    else if (ec__name_is(name, name_n, "SCRIPT_END")) ok = ec__put(&s->script_end, vbuf, vn);
    else if (ec__name_is(name, name_n, "NUMBER_PATTERN")) {
        ec_number_pattern p = EC_NUMBER_PLAIN;
        if (ec__pattern(vbuf, vn, &p)) s->number_pattern = p;
    } else if (ec__name_is(name, name_n, "SPECIAL_STX")) {
        if (ec__name_is(vbuf, vn, "html")) s->special = EC_SPECIAL_HTML;
        else if (ec__name_is(vbuf, vn, "go")) s->special = EC_SPECIAL_GO;
        else s->special = EC_SPECIAL_NONE;
    } else if (ec__name_is(name, name_n, "KEYWORD")) {
        if (*group < EC_SYNTAX_GROUPS) ok = ec__put(&s->group_name[*group], vbuf, vn);
        (*group)++;
    } else {
        /* PREFIX1..5 and SUFFIX1..5 */
        if (name_n == 7 && ec__name_is(name, 6, "PREFIX") && name[6] >= '1' && name[6] <= '5') {
            ok = ec__put(&s->prefix[name[6] - '1'], vbuf, vn);
        } else if (name_n == 7 && ec__name_is(name, 6, "SUFFIX") && name[6] >= '1' && name[6] <= '5') {
            ok = ec__put(&s->suffix[name[6] - '1'], vbuf, vn);
        }
    }
    if (!ok && err && err_cap) snprintf(err, err_cap, "out of memory");
    return ok;
}

bool ec_syntax_parse(ec_syntax *s, const char *text, size_t len, char *err, size_t err_cap) {
    if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) {
        text += 3;
        len -= 3;
    }
    /* the title opens the file */
    size_t e = 0;
    while (e < len && text[e] != '\n') e++;
    size_t fn = e;
    while (fn && text[fn - 1] == '\r') fn--;
    if (fn < 7 || memcmp(text, "#TITLE=", 7) != 0) {
        if (err && err_cap) snprintf(err, err_cap, "not a syntax file: the first line is not #TITLE=");
        return false;
    }
    size_t group = 0;
    size_t pos = 0;
    bool ok = true;
    while (ok && pos <= len) {
        const char *line = text + pos;
        size_t n = e - pos, k = 0;
        while (n && (line[n - 1] == '\r' || line[n - 1] == '\n')) n--;
        while (k < n && (line[k] == ' ' || line[k] == '\t')) k++;
        if (pos == 0 || (k < n && line[k] == '#')) {
            ok = ec__statement(s, line + k, n - k, &group, err, err_cap);
        } else if (k < n && line[k] != ';') {
            /* a keyword of the open group; spaces around it mean nothing */
            size_t end = n;
            while (end > k && (line[end - 1] == ' ' || line[end - 1] == '\t')) end--;
            if (group && group <= EC_SYNTAX_GROUPS) {
                char vbuf[256];
                size_t vn = end - k;
                if (vn >= sizeof vbuf) vn = sizeof vbuf - 1;
                memcpy(vbuf, line + k, vn);
                vn = ec__unescape(vbuf, vn);
                char *w = ec__dupn(vbuf, vn);
                ok = w ? ec__add_word(s, w, (unsigned char)(group - 1)) : false;
                if (!ok && err && err_cap) snprintf(err, err_cap, "out of memory");
            }
        }
        if (e >= len) break;
        pos = e + 1;
        e = pos;
        while (e < len && text[e] != '\n') e++;
    }
    if (!ok || !ec__build_table(s)) {
        if (ok && err && err_cap) snprintf(err, err_cap, "out of memory");
        return false;
    }
    return true;
}

const char *ec_syntax_comment_prefix(const ec_syntax *s) {
    for (int k = 0; k < 2; k++) if (s->line_comment[k] && *s->line_comment[k]) return s->line_comment[k];
    for (int k = 0; k < 2; k++) if (s->block_on[k] && *s->block_on[k] && s->block_off[k] && *s->block_off[k]) return s->block_on[k];
    return NULL;
}
