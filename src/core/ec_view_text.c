/* ec_view_text: commands that transform the text of the selection (or the
 * whole document, without one) as a single undo step. Pure C99. */
#include "core/ec_view.h"
#include "core/ec_view_utilities.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------ base64 ---- */

static const char ec_b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static bool ec_b64_value(char c, unsigned *v) {
    if (c >= 'A' && c <= 'Z') { *v = (unsigned)(c - 'A'); return true; }
    if (c >= 'a' && c <= 'z') { *v = (unsigned)(c - 'a' + 26); return true; }
    if (c >= '0' && c <= '9') { *v = (unsigned)(c - '0' + 52); return true; }
    if (c == '+') { *v = 62; return true; }
    if (c == '/') { *v = 63; return true; }
    return false;
}

static size_t ec_b64_encode(const char *in, size_t n, char *out) {
    size_t o = 0, i = 0;
    while (i + 3 <= n) {
        unsigned t = (unsigned)(unsigned char)in[i] << 16 | (unsigned)(unsigned char)in[i + 1] << 8 | (unsigned)(unsigned char)in[i + 2];
        out[o++] = ec_b64[(t >> 18) & 63];
        out[o++] = ec_b64[(t >> 12) & 63];
        out[o++] = ec_b64[(t >> 6) & 63];
        out[o++] = ec_b64[t & 63];
        i += 3;
    }
    if (n - i == 1) {
        unsigned t = (unsigned)(unsigned char)in[i] << 16;
        out[o++] = ec_b64[(t >> 18) & 63];
        out[o++] = ec_b64[(t >> 12) & 63];
        out[o++] = '=';
        out[o++] = '=';
    } else if (n - i == 2) {
        unsigned t = (unsigned)(unsigned char)in[i] << 16 | (unsigned)(unsigned char)in[i + 1] << 8;
        out[o++] = ec_b64[(t >> 18) & 63];
        out[o++] = ec_b64[(t >> 12) & 63];
        out[o++] = ec_b64[(t >> 6) & 63];
        out[o++] = '=';
    }
    return o;
}

/* strict RFC 4648: the standard alphabet, blanks are skipped, '=' only at
 * the end; anything else refuses. Returns the byte count, or (size_t)-1. */
static long ec_b64_decode(const char *in, size_t n, char *out) {
    size_t o = 0, i = 0, seen = 0;
    unsigned t = 0;
    for (i = 0; i < n; i++) {
        char c = in[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '=') break;                           /* padding: the rest must be blank or '=' */
        unsigned v;
        if (!ec_b64_value(c, &v)) return -1;
        t = t << 6 | v;
        if (++seen % 4 == 0) {
            out[o++] = (char)(t >> 16);
            out[o++] = (char)(t >> 8);
            out[o++] = (char)t;
            t = 0;
        }
    }
    for (; i < n; i++) {                               /* padding and blanks to the end */
        char c = in[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '=') continue;
        return -1;
    }
    switch (seen % 4) {
    case 0: break;
    case 2:
        out[o++] = (char)(t >> 4);
        if (t & 0x0F) return -1;                       /* bits that cannot be in a decoded byte */
        break;
    case 3:
        out[o++] = (char)(t >> 10);
        out[o++] = (char)(t >> 2);
        if (t & 0x03) return -1;
        break;
    default: return -1;                                /* a single character is not a group */
    }
    return (long)o;
}

/* --------------------------------------------------------- url ---- */

static int ec_hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool ec_url_reserved(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '-' || c == '_' || c == '.' || c == '~';
}

static const char *const ec_hexdigits = "0123456789ABCDEF";

/* the selection, else the whole document, becomes the transform's output */
static bool ec__replace_range(ec_view *v, size_t a, size_t b, const char *text, size_t n) {
    ec_doc *d = v->doc;
    char *old = ec_doc_slice(d, a, b);
    bool same = old && n == b - a && (n == 0 || memcmp(old, text, n) == 0);
    free(old);
    if (same) return false;
    ec_doc_set_selection(d, v->anchor, v->caret);
    ec_doc_break_undo(d);
    if (!ec_doc_replace(d, a, b - a, text, n)) return false;
    v->caret = v->anchor = a;
    v->want_col = -1;
    ec_doc_set_selection(d, v->anchor, v->caret);
    return true;
}

bool ec_view_transform(ec_view *v, ec_view_text_op op) {
    ec_doc *d = v->doc;
    size_t a, b;
    char *in = NULL;
    char *out = NULL;
    size_t n, on = 0;
    bool ok = false;
    if (d->read_only) return false;
    ec_view_sel(v, &a, &b);
    if (a == b) { a = 0; b = d->len; }
    if (a == b) return false;
    in = ec_doc_slice(d, a, b);
    if (!in) return false;
    n = b - a;
    switch (op) {
    case EC_TEXT_BASE64_ENCODE:
        on = ((n + 2) / 3) * 4;
        out = (char *)malloc(on + 1);
        if (out) on = ec_b64_encode(in, n, out);
        break;
    case EC_TEXT_BASE64_DECODE: {
        out = (char *)malloc(n + 1);
        long r = out ? ec_b64_decode(in, n, out) : -1;
        if (r < 0) { free(out); out = NULL; }
        else on = (size_t)r;
        break;
    }
    case EC_TEXT_URL_ENCODE: {
        out = (char *)malloc(n * 3 + 1);
        if (out) {
            for (size_t i = 0; i < n; i++) {
                unsigned char c = (unsigned char)in[i];
                if (ec_url_reserved(c)) out[on++] = (char)c;
                else {
                    out[on++] = '%';
                    out[on++] = ec_hexdigits[c >> 4];
                    out[on++] = ec_hexdigits[c & 15];
                }
            }
        }
        break;
    }
    case EC_TEXT_STRIP_HTML: case EC_TEXT_ANSI_TO_ENTITY: case EC_TEXT_ENTITY_TO_ANSI:
    case EC_TEXT_JSON_BEAUTIFY: case EC_TEXT_JSON_UNESCAPE:
        if (ec_view_word_count(v) <= 1 && ec_view_column_mode(v) == EC_COLUMN_NONE)
            out = ec_text_utility(v, op, in, n, &on);
        break;
    case EC_TEXT_URL_DECODE: {                         /* URL decode: a % and two hex digits, byte for byte */
        out = (char *)malloc(n + 1);
        if (out) {
            bool bad = false;
            for (size_t i = 0; i < n && !bad;) {
                if (in[i] == '%') {
                    if (i + 2 >= n) { bad = true; break; }
                    int hi = ec_hex(in[i + 1]), lo = ec_hex(in[i + 2]);
                    if (hi < 0 || lo < 0) { bad = true; break; }
                    out[on++] = (char)(hi << 4 | lo);
                    i += 3;
                } else out[on++] = in[i++];
            }
            if (bad) { free(out); out = NULL; }
        }
        break;
    }
    }
    if (!out) goto done;
    ok = ec__replace_range(v, a, b, out, on);
    if (ok && op >= EC_TEXT_STRIP_HTML) ec_doc_break_undo(d);
done:
    free(in);
    free(out);
    return ok;
}
