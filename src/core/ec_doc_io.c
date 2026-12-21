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

/* UTF-16 to UTF-8. An unpaired surrogate becomes U+FFFD, like in a browser.
 * The byte order mark is passed over when the file begins with one. */
static char *ec__utf16_to_utf8(const unsigned char *s, size_t n, int be, size_t *out_len) {
    char *out = (char *)malloc(n / 2 * 3 + 4);   /* every two bytes are one unit, which takes at most three in UTF-8 (a pair of surrogates: four bytes either way) */
    if (!out) return NULL;
    size_t i = 0, o = 0;
    if (n >= 2 && ((be && s[0] == 0xFE && s[1] == 0xFF) || (!be && s[0] == 0xFF && s[1] == 0xFE))) i = 2;   /* the mark */
    while (i + 1 < n) {
        uint32_t u = be ? ((uint32_t)s[i] << 8 | s[i + 1]) : (uint32_t)s[i + 1] << 8 | s[i];
        i += 2;
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < n) {
            uint32_t lo = be ? ((uint32_t)s[i] << 8 | s[i + 1]) : (uint32_t)s[i + 1] << 8 | s[i];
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

size_t ec_io_encode_character(ec_enc enc, uint32_t cp, unsigned char *out, size_t cap) {
    char utf8[4], *owned = NULL;
    const char *bytes = utf8;
    size_t len = (size_t)ec_utf8_encode(utf8, cp);
    if (enc == EC_ENC_UTF16LE || enc == EC_ENC_UTF16BE) {
        owned = ec__utf8_to_utf16(utf8, len, enc == EC_ENC_UTF16BE, &len);
        if (!owned) return 0;
        bytes = owned + 2;
        len -= 2;
    } else if (enc == EC_ENC_SYSTEM) {
        if (ec__from_utf8) {
            if (!ec__from_utf8(utf8, len, &owned, &len) || !owned) return 0;
            bytes = owned;
        } else if (cp >= 0x80) return 0;
    }
    if (len <= cap) memcpy(out, bytes, len);
    else len = 0;
    free(owned);
    return len;
}

/* What the file holds as UTF-8. `forced` is an encoding to read it as, or
 * (ec_enc)-1 to have it found from the file: the byte order mark, then UTF-8,
 * then the system code page. Text that is not valid in the encoding is
 * refused. `enc` is what the file was read as. */
static bool ec__decode(const unsigned char *raw, size_t n, ec_enc forced, ec_enc *enc, char **text, size_t *tlen, bool *owned, char *err, size_t err_cap) {
    bool bom = n >= 2 && ((raw[0] == 0xFF && raw[1] == 0xFE) || (raw[0] == 0xFE && raw[1] == 0xFF));
    bool utf8_bom = n >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF;
    bool find = forced == (ec_enc)-1;
    *text = NULL;
    *tlen = 0;
    *owned = false;
    if (forced == EC_ENC_UTF16LE || (find && !utf8_bom && raw[0] == 0xFF && raw[1] == 0xFE)) {
        *enc = EC_ENC_UTF16LE;
        *text = ec__utf16_to_utf8(raw, n, 0, tlen);
        *owned = *text != NULL;
    } else if (forced == EC_ENC_UTF16BE || (find && !utf8_bom && bom)) {
        *enc = EC_ENC_UTF16BE;
        *text = ec__utf16_to_utf8(raw, n, 1, tlen);
        *owned = *text != NULL;
    } else if (forced == EC_ENC_SYSTEM || (find && !utf8_bom && !ec_utf8_valid((const char *)raw, n))) {
        /* the system code page, through the converter the platform layer registered */
        *enc = EC_ENC_SYSTEM;
        if (ec__to_utf8) {
            *owned = ec__to_utf8((const char *)raw, n, text, tlen);
            if (!*owned) *text = NULL;
        }
        if (!*text) ec__err(err, err_cap, "The file is not UTF-8 and no system code page converter is available.");
    } else {
        /* UTF-8: with the byte order mark when the file has one */
        size_t skip = utf8_bom ? 3 : 0;
        if (!ec_utf8_valid((const char *)raw + skip, n - skip)) {
            ec__err(err, err_cap, "The file is not valid UTF-8: Reload As with the encoding it was written in.");
            return false;
        }
        *enc = find ? (utf8_bom ? EC_ENC_UTF8_BOM : EC_ENC_UTF8) : forced;
        *text = (char *)raw + skip;
        *tlen = n - skip;
    }
    return *text != NULL;
}

bool ec_doc_load(ec_doc *d, const char *path, char *err, size_t err_cap) {
    return ec_doc_load_as(d, path, (ec_enc)-1, err, err_cap);
}

/* Reload As: the file read again as `enc` (EC_ENC_SYSTEM: through the
 * registered converter), whatever a byte order mark or a guess would say. */
bool ec_doc_load_as(ec_doc *d, const char *path, ec_enc enc, char *err, size_t err_cap) {
    return ec_doc_load_limited(d, path, enc, NULL, err, err_cap);
}

/* Check before allocating a line index: even a small input made of newlines
 * can otherwise require many times the file size in offsets. */
static bool ec__within_limits(const char *text, size_t n, const ec_load_limits *limits, char *err, size_t cap) {
    if (n > limits->text_bytes) { ec__err(err, cap, "The decoded text exceeds the byte limit."); return false; }
    size_t lines = 0;
    for (size_t i = 0; i < n;) {
        if (++lines > limits->lines) { ec__err(err, cap, "The text exceeds the line limit."); return false; }
        while (i < n && text[i] != '\r' && text[i] != '\n') i++;
        if (i < n && text[i++] == '\r' && i < n && text[i] == '\n') i++;
    }
    return true;
}

bool ec_doc_load_limited(ec_doc *d, const char *path, ec_enc enc, const ec_load_limits *limits, char *err, size_t err_cap) {
    ec__err(err, err_cap, "");
    FILE *f = ec__open(path, "rb");
    if (!f) { ec__err(err, err_cap, "The file could not be opened."); return false; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); ec__err(err, err_cap, "The file could not be read."); return false; }
    long size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); ec__err(err, err_cap, "The file could not be read."); return false; }
    size_t n = (size_t)size;
    if (limits && n > limits->file_bytes) {
        fclose(f);
        ec__err(err, err_cap, "The file exceeds the byte limit.");
        return false;
    }
    unsigned char *raw = (unsigned char *)malloc(n + 1);
    bool ok = raw != NULL;
    if (ok && n && fread(raw, 1, n, f) != n) ok = false;
    fclose(f);
    if (!ok) { free(raw); ec__err(err, err_cap, "Out of memory."); return false; }
    raw[n] = 0;

    char *text = NULL;
    size_t tlen = 0;
    bool owned = false;
    ec_enc read_as = EC_ENC_UTF8;
    ok = ec__decode(raw, n, enc, &read_as, &text, &tlen, &owned, err, err_cap);
    if (ok && limits) ok = ec__within_limits(text, tlen, limits, err, err_cap);
    if (ok) ok = ec_doc_set_text(d, text, tlen);
    if (owned) free(text);
    free(raw);
    if (!ok) {
        if (err && err_cap && !err[0]) ec__err(err, err_cap, "Out of memory.");
        return false;
    }
    ec_eol eol = ec_doc_detect_eol(d);
    d->eol = eol == (ec_eol)-1 ? ec__platform_eol() : eol;
    d->enc = read_as;
    if (!ec_doc_set_path(d, path)) { ec__err(err, err_cap, "Out of memory."); return false; }
    d->read_only = false;
    ec_doc_mark_saved(d);
    return true;
}

bool ec_doc_save(ec_doc *d, const char *path, char *err, size_t err_cap) {
    ec__err(err, err_cap, "");
    char *text = ec_doc_slice(d, 0, d->len);
    if (!text) { ec__err(err, err_cap, "Out of memory."); return false; }
    bool ok = ec_doc_save_text(d, text, d->len, path, err, err_cap);
    free(text);
    return ok;
}

/* `text` as the bytes of its file: in the document's encoding, with the byte
 * order mark. `bytes` is `text` itself, `bom` or `owned`; only the last two
 * are the caller's to free. False when the text cannot be written in this
 * encoding on this system. */
static bool ec__encode(const ec_doc *d, const char *text, size_t len, const char **bytes, size_t *n, char **owned, char **bom) {
    *bytes = text;
    *n = len;
    *owned = NULL;
    *bom = NULL;
    switch (d->enc) {
    case EC_ENC_UTF8_BOM:
        *bom = (char *)malloc(len + 3);
        if (*bom) { memcpy(*bom, "\xEF\xBB\xBF", 3); memcpy(*bom + 3, text, len); *bytes = *bom; *n = len + 3; }
        else *bytes = NULL;
        break;
    case EC_ENC_UTF16LE:
        *owned = ec__utf8_to_utf16(text, len, 0, n);
        *bytes = *owned;
        break;
    case EC_ENC_UTF16BE:
        *owned = ec__utf8_to_utf16(text, len, 1, n);
        *bytes = *owned;
        break;
    case EC_ENC_SYSTEM:
        if (ec__from_utf8) {
            if (!ec__from_utf8(text, len, owned, n)) *owned = NULL;
            *bytes = *owned;
        } else {
            /* without a converter only text that is the same in every code page can be written */
            for (size_t i = 0; i < len; i++) {
                if ((unsigned char)text[i] >= 0x80) { *owned = (char *)text; *bytes = NULL; break; }
            }
        }
        break;
    default:
        break;
    }
    return *bytes != NULL;
}

/* `text` written as a file at `path`, in the document's encoding. */
static bool ec__write(ec_doc *d, const char *text, size_t len, const char *path, char *err, size_t err_cap) {
    ec__err(err, err_cap, "");
    const char *bytes;
    size_t n;
    char *owned, *bom;
    bool ok = ec__encode(d, text, len, &bytes, &n, &owned, &bom);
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
    return ok;
}

unsigned char *ec_doc_encode_text(const ec_doc *d, const char *text, size_t len, size_t *n) {
    const char *bytes;
    size_t count;
    char *owned, *bom;
    unsigned char *copy = NULL;
    if (ec__encode(d, text, len, &bytes, &count, &owned, &bom)) {
        copy = (unsigned char *)malloc(count ? count : 1);
        if (copy) {
            if (count) memcpy(copy, bytes, count);
            *n = count;
        }
    }
    if (owned != text) free(owned);
    free(bom);
    return copy;
}

/* Writes `text` as the document's file, in its encoding: what ec_doc_save
 * does with other text in place of the document's (Save wrapped lines with
 * CR/LF). The document itself is not changed, only marked saved. */
bool ec_doc_save_text(ec_doc *d, const char *text, size_t len, const char *path, char *err, size_t err_cap) {
    if (!ec__write(d, text, len, path, err, err_cap)) return false;
    if (!ec_doc_set_path(d, path)) { ec__err(err, err_cap, "Out of memory."); return false; }
    ec_doc_mark_saved(d);
    return true;
}

/* Save Copy As: `text` written to another file, in the document's encoding.
 * The document is not touched: it keeps its name, its path and whether it has
 * changes. */
bool ec_doc_save_copy(ec_doc *d, const char *text, size_t len, const char *path, char *err, size_t err_cap) {
    return ec__write(d, text, len, path, err, err_cap);
}
