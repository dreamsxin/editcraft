/* ec_font: the header tables of TrueType, OpenType and collection files.
 * Everything is big-endian in these files. Only what the font list needs is
 * read: the table directory, the fixed-pitch flags and the `name` table. */
#include "core/ec_font.h"

#include <stdlib.h>
#include <string.h>

#define EC__NAME_MAX (1u << 20)        /* a `name` table larger than this is not a name table */
#define EC__TABLES_MAX 4096u           /* as many table records, or faces, as a file is read to have */

typedef struct {
    ec_font_read_fn read;
    void *user;
} ec_source;

static bool ec__rd(const ec_source *s, unsigned long long offset, void *buffer, size_t length) {
    return length == 0 || s->read(s->user, offset, buffer, length);
}

static unsigned long ec__u32(const unsigned char *p) {
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3];
}

static unsigned ec__u16(const unsigned char *p) { return (unsigned)((p[0] << 8) | p[1]); }

static bool ec__is_font(const unsigned char *head) {
    return ec__u32(head) == 0x00010000u || ec__u32(head) == 0x00030000u ||
           memcmp(head, "true", 4) == 0 || memcmp(head, "OTTO", 4) == 0;
}

int ec_font_face_count(ec_font_read_fn read, void *user) {
    ec_source s = { read, user };
    unsigned char head[12];
    unsigned long count;
    if (!ec__rd(&s, 0, head, sizeof head)) return 0;
    if (memcmp(head, "ttcf", 4) != 0) return ec__is_font(head) ? 1 : 0;
    count = ec__u32(head + 8);                      /* a collection says how many faces it holds */
    if (count == 0 || count > EC__TABLES_MAX) return 0;
    return ec__rd(&s, 12 + ((unsigned long long)count - 1) * 4, head, 4) ? (int)count : 0;   /* where the last one is must be in the file */
}

/* The face `index`: where it begins in the file, or -1 when there is no such
 * face. A collection lists where its faces are; a font on its own begins at 0. */
static long long ec__face(const ec_source *s, int index) {
    unsigned char head[12], at[4];
    unsigned long count;
    if (index < 0 || !ec__rd(s, 0, head, sizeof head)) return -1;
    if (memcmp(head, "ttcf", 4) != 0) return ec__is_font(head) && index == 0 ? 0 : -1;
    count = ec__u32(head + 8);
    if (count == 0 || count > EC__TABLES_MAX || (unsigned long)index >= count) return -1;
    if (!ec__rd(s, 12 + (unsigned long long)index * 4, at, sizeof at)) return -1;
    return (long long)ec__u32(at);
}

/* Where a table is and how long: looked up by its tag among the `count`
 * records of the face's directory. */
static bool ec__table(const ec_source *s, long long face, unsigned count, const char *tag, unsigned long long *at, unsigned long *length) {
    unsigned char rec[16];
    unsigned i;
    for (i = 0; i < count; i++) {
        if (!ec__rd(s, (unsigned long long)face + 12 + (unsigned long long)i * 16, rec, sizeof rec)) return false;
        if (memcmp(rec, tag, 4) == 0) {
            *at = ec__u32(rec + 8);
            *length = ec__u32(rec + 12);
            return true;
        }
    }
    return false;
}

/* UTF-16, big-endian, into a field of the info: as much as fits whole
 * characters. An unpaired surrogate becomes U+FFFD, like when a document is
 * loaded; a NUL ends the name. */
static void ec__utf16_name(const unsigned char *p, size_t n, char *out, size_t cap) {
    size_t i = 0, o = 0;
    while (i + 1 < n && o + 4 < cap) {
        unsigned u = ec__u16(p + i), bytes, lead;
        i += 2;
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < n) {
            unsigned lo = ec__u16(p + i);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                u = 0x10000u + ((u - 0xD800u) << 10) + (lo - 0xDC00u);
                i += 2;
            }
        }
        if (u >= 0xD800 && u <= 0xDFFF) u = 0xFFFD;
        if (u == 0) break;
        if (u < 0x80) { out[o++] = (char)u; continue; }
        if (u < 0x800) { bytes = 2; lead = 0xC0; }
        else if (u < 0x10000) { bytes = 3; lead = 0xE0; }
        else { bytes = 4; lead = 0xF0; }
        out[o++] = (char)(lead | (u >> (6 * (bytes - 1))));
        for (unsigned k = bytes - 1; k > 0; k--) out[o++] = (char)(0x80 | ((u >> (6 * (k - 1))) & 0x3F));
    }
    out[o] = '\0';
}

/* The names of one face, from the `name` table at `at`. The Windows records
 * carry UTF-16 and are the ones every font made in the last twenty years has;
 * of those the American English ones come first, then the other English ones,
 * then the rest. The typographic family and style (names 16 and 17) are
 * preferred over the legacy ones (1 and 2), which names a face the same way
 * across its weights; an empty one gives way to the other. A record whose
 * string lies outside the table is passed over. */
static bool ec__names(const ec_source *s, unsigned long long at, unsigned long length, ec_font_info *info) {
    enum { TYPO_FAMILY, TYPO_STYLE, LEGACY_FAMILY, LEGACY_STYLE };
    unsigned char *t;
    unsigned count, strings, i;
    int chosen[4] = { -1, -1, -1, -1 };        /* the record taken for each of the four names */
    int rank_of[4] = { 0, 0, 0, 0 };
    char *field[4];
    if (length < 6 || length > EC__NAME_MAX) return false;
    t = (unsigned char *)malloc(length);
    if (!t) return false;
    if (!ec__rd(s, at, t, length) || 6 + (size_t)ec__u16(t + 2) * 12 > length) { free(t); return false; }
    count = ec__u16(t + 2);
    strings = ec__u16(t + 4);
    for (i = 0; i < count; i++) {
        const unsigned char *r = t + 6 + (size_t)i * 12;
        unsigned platform = ec__u16(r), encoding = ec__u16(r + 2), language = ec__u16(r + 4), id = ec__u16(r + 6);
        unsigned len = ec__u16(r + 8), off = ec__u16(r + 10);
        int slot, rank;
        if (platform != 3 || (encoding != 1 && encoding != 10)) continue;   /* Windows, Unicode */
        switch (id) {
            case 16: slot = TYPO_FAMILY; break;
            case 17: slot = TYPO_STYLE; break;
            case 1: slot = LEGACY_FAMILY; break;
            case 2: slot = LEGACY_STYLE; break;
            default: continue;
        }
        rank = language == 0x0409 ? 3 : (language & 0x3FF) == 0x009 ? 2 : 1;
        if (len == 0 || (size_t)strings + off + len > length) continue;
        if (rank <= rank_of[slot]) continue;
        chosen[slot] = (int)i;
        rank_of[slot] = rank;
    }
    field[TYPO_FAMILY] = field[LEGACY_FAMILY] = info->family;
    field[TYPO_STYLE] = field[LEGACY_STYLE] = info->style;
    for (i = 0; i < 4; i++) {
        const unsigned char *r;
        char text[64];
        if (chosen[i] < 0 || field[i][0]) continue;      /* not given, or the preferred name already took the field */
        r = t + 6 + (size_t)chosen[i] * 12;
        ec__utf16_name(t + strings + ec__u16(r + 10), ec__u16(r + 8), text, sizeof text);
        if (text[0]) snprintf(field[i], i == TYPO_STYLE || i == LEGACY_STYLE ? sizeof info->style : sizeof info->family, "%s", text);
    }
    free(t);
    return true;
}

/* What the glyphs take: the widths in `hmtx`, `count` of them, four bytes
 * each. A font whose glyphs all take one width, or half of it and all of it
 * (Latin and CJK: SimSun), is on a grid like the editor's even where the file
 * does not say so. Three widths, or two that are not the half and the whole,
 * end it; a width of zero (a mark that takes no room) is not one. */
static bool ec__grid_widths(const ec_source *s, unsigned long long hmtx, unsigned count, unsigned long length) {
    unsigned char buf[4096];
    unsigned seen[2] = { 0, 0 };            /* the widths met, the smaller first */
    unsigned n = 0;
    if (length < (unsigned long)count * 4) return false;
    while (count) {
        unsigned take = count < sizeof buf / 4 ? count : (unsigned)(sizeof buf / 4), i;
        if (!ec__rd(s, hmtx, buf, (size_t)take * 4)) return false;
        for (i = 0; i < take; i++) {
            unsigned w = ec__u16(buf + i * 4);
            if (w == 0) continue;
            if (n == 0) { seen[n++] = w; continue; }
            if (w == seen[0]) continue;
            if (n == 1) { if (w > seen[0]) seen[1] = w; else { seen[1] = seen[0]; seen[0] = w; } n = 2; continue; }
            if (w != seen[1]) return false;
        }
        hmtx += (unsigned long long)take * 4;
        count -= take;
    }
    return n == 1 || (n == 2 && seen[1] == 2 * seen[0]);
}

bool ec_font_info_read(ec_font_read_fn read, void *user, int index, ec_font_info *info) {
    ec_source s = { read, user };
    long long face;
    unsigned long long at;
    unsigned long length;
    unsigned char buf[4];
    unsigned tables;
    info->family[0] = info->style[0] = '\0';
    info->fixed_pitch = false;
    face = ec__face(&s, index);
    /* the face's own header says how many tables it has: a face that is not there has none to read */
    if (face < 0 || !ec__rd(&s, (unsigned long long)face + 4, buf, 2)) return false;
    tables = ec__u16(buf);
    if (tables > EC__TABLES_MAX) return false;
    /* `post`: isFixedPitch, its thirteenth byte on */
    if (ec__table(&s, face, tables, "post", &at, &length) && length >= 16 && ec__rd(&s, at + 12, buf, 4))
        info->fixed_pitch = ec__u32(buf) != 0;
    /* `OS/2`: the proportion of the PANOSE digits, 9 for one width */
    if (ec__table(&s, face, tables, "OS/2", &at, &length) && length >= 37 && ec__rd(&s, at + 36, buf, 1))
        info->fixed_pitch = info->fixed_pitch || buf[0] == 9;
    /* not said: measured. `hhea` says how many widths `hmtx` holds */
    if (!info->fixed_pitch && ec__table(&s, face, tables, "hhea", &at, &length) && length >= 36 && ec__rd(&s, at + 34, buf, 2)) {
        unsigned count = ec__u16(buf);
        if (count && ec__table(&s, face, tables, "hmtx", &at, &length)) info->fixed_pitch = ec__grid_widths(&s, at, count, length);
    }
    if (ec__table(&s, face, tables, "name", &at, &length) && !ec__names(&s, at, length, info)) return false;
    return true;
}

static bool ec__file_read(void *user, unsigned long long offset, void *buffer, size_t length) {
    FILE *f = (FILE *)user;
    return offset <= 0x7FFFFFFFull && fseek(f, (long)offset, SEEK_SET) == 0 && fread(buffer, 1, length, f) == length;
}

int ec_font_face_count_file(FILE *f) { return ec_font_face_count(ec__file_read, f); }

bool ec_font_info_read_file(FILE *f, int index, ec_font_info *info) { return ec_font_info_read(ec__file_read, f, index, info); }
