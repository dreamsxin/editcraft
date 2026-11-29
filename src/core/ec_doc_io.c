/* ec_doc_io: loading and saving with the file's own encoding. The text in
 * memory is UTF-8; the document remembers what it was read as and writes the
 * same back. Pure C99; the system code page comes from a codec the platform
 * layer registers (ec_io_set_system_codec). */
#include "core/ec_doc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ec_codec_fn ec__to_utf8, ec__from_utf8;
static FILE *(*ec__open_file)(const char *, const char *);

void ec_io_set_file_opener(FILE *(*open_file)(const char *, const char *)) {
    ec__open_file = open_file;
}

void ec_io_set_system_codec(ec_codec_fn to_utf8, ec_codec_fn from_utf8) {
    ec__to_utf8 = to_utf8;
    ec__from_utf8 = from_utf8;
}

bool ec_io_has_system_codec(void) { return ec__to_utf8 && ec__from_utf8; }

static FILE *ec__open(const char *path, const char *mode) {
    return ec__open_file ? ec__open_file(path, mode) : fopen(path, mode);
}

static void ec__err(char *err, size_t cap, const char *msg) {
    if (err && cap) snprintf(err, cap, "%s", msg);
}

static ec_eol ec__platform_eol(void) {
#ifdef _WIN32
    return EC_EOL_CRLF;
#else
    return EC_EOL_LF;
#endif
}

static void ec__put_utf8(char *dst, size_t *n, uint32_t cp) {
    if (cp < 0x80) dst[(*n)++] = (char)cp;
    else if (cp < 0x800) {
        dst[(*n)++] = (char)(0xC0 | (cp >> 6));
        dst[(*n)++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        dst[(*n)++] = (char)(0xE0 | (cp >> 12));
        dst[(*n)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        dst[(*n)++] = (char)(0x80 | (cp & 0x3F));
    } else {
        dst[(*n)++] = (char)(0xF0 | (cp >> 18));
        dst[(*n)++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        dst[(*n)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        dst[(*n)++] = (char)(0x80 | (cp & 0x3F));
    }
}

/* UTF-16 to UTF-8. An unpaired surrogate becomes U+FFFD, like in a browser. */
static char *ec__utf16_to_utf8(const unsigned char *s, size_t n, int be, size_t *out_len) {
    char *out = (char *)malloc(n + 1);   /* UTF-8 is never longer than one byte per UTF-16 half */
    if (!out) return NULL;
    size_t i = (n >= 2) ? 2 : n, o = 0;   /* skip the BOM */
    while (i + 1 < n) {
        uint32_t u = be ? ((uint32_t)s[i] << 8 | s[i + 1]) : ((uint32_t)s[i + 1] << 8 | s[i]);
        i += 2;
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < n) {
            uint32_t lo = be ? ((uint32_t)s[i] << 8 | s[i + 1]) : ((uint32_t)s[i + 1] << 8 | s[i]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            }
        }
        if (u >= 0xD800 && u <= 0xDFFF) u = 0xFFFD;
        ec__put_utf8(out, &o, u);
    }
    out[o] = 0;
    *out_len = o;
    return out;
}

/* UTF-8 to UTF-16, with the byte order mark the loader looks for. */
static char *ec__utf8_to_utf16(const char *s, size_t n, int be, size_t *out_len) {
    unsigned char *out = (unsigned char *)malloc(n * 2 + 2);   /* at most one unit per UTF-8 byte, plus the mark */
    if (!out) return NULL;
    size_t i = 0, o = 0;
    if (be) { out[o++] = 0xFE; out[o++] = 0xFF; }
    else { out[o++] = 0xFF; out[o++] = 0xFE; }
    while (i < n) {
        uint32_t cp = 0;
        i += (size_t)ec_utf8_decode(s, n, i, &cp);
        if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
        if (cp > 0x10FFFF) cp = 0xFFFD;
        if (cp >= 0x10000) {
            uint32_t v = cp - 0x10000;
            uint32_t hi = 0xD800 + (v >> 10), lo = 0xDC00 + (v & 0x3FF);
            if (be) { out[o++] = (unsigned char)(hi >> 8); out[o++] = (unsigned char)hi; out[o++] = (unsigned char)(lo >> 8); out[o++] = (unsigned char)lo; }
            else { out[o++] = (unsigned char)hi; out[o++] = (unsigned char)(hi >> 8); out[o++] = (unsigned char)lo; out[o++] = (unsigned char)(lo >> 8); }
        } else {
            if (be) { out[o++] = (unsigned char)(cp >> 8); out[o++] = (unsigned char)cp; }
            else { out[o++] = (unsigned char)cp; out[o++] = (unsigned char)(cp >> 8); }
        }
    }
    *out_len = o;
    return (char *)out;
}

bool ec_doc_load(ec_doc *d, const char *path, char *err, size_t err_cap) {
    ec__err(err, err_cap, "");
    FILE *f = ec__open(path, "rb");
    if (!f) { ec__err(err, err_cap, "The file could not be opened."); return false; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); ec__err(err, err_cap, "The file could not be read."); return false; }
    long size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); ec__err(err, err_cap, "The file could not be read."); return false; }
    size_t n = (size_t)size;
    unsigned char *raw = (unsigned char *)malloc(n + 1);
    bool ok = raw != NULL;
    if (ok && n && fread(raw, 1, n, f) != n) ok = false;
    fclose(f);
    if (!ok) { free(raw); ec__err(err, err_cap, "Out of memory."); return false; }
    raw[n] = 0;

    char *text = NULL;
    size_t tlen = 0;
    ec_enc enc = EC_ENC_UTF8;
    bool owned = false;
    if (n >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) {
        enc = EC_ENC_UTF8_BOM;
        text = (char *)raw + 3;
        tlen = n - 3;
    } else if (n >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) {
        enc = EC_ENC_UTF16LE;
        text = ec__utf16_to_utf8(raw, n, 0, &tlen);
        owned = true;
    } else if (n >= 2 && raw[0] == 0xFE && raw[1] == 0xFF) {
        enc = EC_ENC_UTF16BE;
        text = ec__utf16_to_utf8(raw, n, 1, &tlen);
        owned = true;
    } else if (ec_utf8_valid((const char *)raw, n)) {
        enc = EC_ENC_UTF8;
        text = (char *)raw;
        tlen = n;
    } else {
        /* not UTF-8: a file in the system code page, when we know how to read it */
        enc = EC_ENC_SYSTEM;
        if (ec__to_utf8) {
            owned = ec__to_utf8((const char *)raw, n, &text, &tlen);
            if (!owned) text = NULL;
        }
        if (!text) {
            free(raw);
            ec__err(err, err_cap, "The file is not UTF-8 and no system code page converter is available.");
            return false;
        }
    }

    ok = ec_doc_set_text(d, text, tlen);
    if (!owned) text = NULL;
    free(text);
    free(raw);
    if (!ok) { ec__err(err, err_cap, "Out of memory."); return false; }
    ec_eol eol = ec_doc_detect_eol(d);
    d->eol = eol == (ec_eol)-1 ? ec__platform_eol() : eol;
    d->enc = enc;
    d->modified = false;
    d->read_only = false;
    return ec_doc_set_path(d, path);
}

bool ec_doc_save(ec_doc *d, const char *path, char *err, size_t err_cap) {
    ec__err(err, err_cap, "");
    char *text = ec_doc_slice(d, 0, d->len);
    if (!text) { ec__err(err, err_cap, "Out of memory."); return false; }
    const char *bytes = text;
    size_t n = d->len;
    char *owned = NULL, *bom = NULL;
    switch (d->enc) {
    case EC_ENC_UTF8_BOM:
        bom = (char *)malloc(n + 3);
        if (bom) { memcpy(bom, "\xEF\xBB\xBF", 3); memcpy(bom + 3, text, n); bytes = bom; n += 3; }
        else bytes = NULL;
        break;
    case EC_ENC_UTF16LE:
        owned = ec__utf8_to_utf16(text, n, 0, &n);
        bytes = owned;
        break;
    case EC_ENC_UTF16BE:
        owned = ec__utf8_to_utf16(text, n, 1, &n);
        bytes = owned;
        break;
    case EC_ENC_SYSTEM:
        if (ec__from_utf8) {
            if (!ec__from_utf8(text, d->len, &owned, &n)) owned = NULL;
            bytes = owned;
        } else {
            /* without a converter only text that is the same in every code page can be written */
            for (size_t i = 0; i < d->len; i++) {
                if ((unsigned char)text[i] >= 0x80) { owned = (char *)text; bytes = NULL; break; }
            }
        }
        break;
    default:
        break;
    }
    bool ok = bytes != NULL;
    FILE *f = ok ? ec__open(path, "wb") : NULL;
    if (!f) {
        ok = false;
        ec__err(err, err_cap, bytes ? "The file could not be created. Check the path and your permissions."
                                    : "The text cannot be written in this encoding on this system.");
    } else {
        if (n && fwrite(bytes, 1, n, f) != n) ok = false;
        if (fclose(f) != 0) ok = false;
        if (!ok) ec__err(err, err_cap, "The file could not be written. Check the path and your permissions.");
    }
    if (owned != text) free(owned);
    free(bom);
    free(text);
    if (!ok) return false;
    d->modified = false;
    return ec_doc_set_path(d, path);
}
