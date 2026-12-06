/* ec_font: the header tables of font files, read from memory. The fonts are
 * made here (the format is simple enough to write as to read), with name
 * records in the orders that tell the preferences apart; then the font files
 * that come with the interface library are read like the program reads them.
 *    test_ec_font [directory with font files] */
#include "core/ec_font.h"
#include "test_util.h"

#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#endif

/* ----------------------------------------------- font files made here ---- */
/* A font face under construction: the table records and the tables' bytes
 * grow towards each other, each where it belongs in the file. `base` is where
 * the face begins in the file: a collection puts its faces one after another. */
typedef struct {
    unsigned char p[16384];
    size_t n, base, data;
    int count, tables;
} font;

static void put8(font *f, unsigned v) { f->p[f->n++] = (unsigned char)v; }
static void put16(font *f, unsigned v) { put8(f, v >> 8); put8(f, v); }
static void put32(font *f, unsigned long v) { put8(f, v >> 24); put8(f, v >> 16); put8(f, v >> 8); put8(f, v); }
static void put_tag(font *f, const char *tag) { memcpy(f->p + f->n, tag, 4); f->n += 4; }
static void put_bytes(font *f, const void *src, size_t n) { if (n) memcpy(f->p + f->n, src, n); f->n += n; }
static void put_zeros(font *f, size_t n) { memset(f->p + f->n, 0, n); f->n += n; }

/* A face at `base` of a file, new or with bytes in it already: `base` is 0
 * for a font on its own, and what a collection's header says for one of its
 * faces. */
static void font_at(font *f, size_t base, unsigned long version, int tables) {
    f->base = base;
    f->tables = tables;
    f->count = 0;
    f->data = 0;
    f->n = base;
    put32(f, version);
    put16(f, (unsigned)tables);
    put_zeros(f, 6);                       /* searchRange, entrySelector, rangeShift: not read here */
}

static void font_start(font *f, size_t base, unsigned long version, int tables) {
    memset(f, 0, sizeof *f);
    font_at(f, base, version, tables);
}

static void add_table(font *f, const char *tag, const unsigned char *data, size_t len) {
    size_t rec = f->base + 12 + (size_t)f->count * 16;
    size_t at = f->base + 12 + (size_t)f->tables * 16 + f->data, keep = f->n;
    f->n = rec;
    put_tag(f, tag);
    put32(f, 0);                           /* the checksum */
    put32(f, (unsigned long)at);
    put32(f, (unsigned long)len);
    f->n = at;
    put_bytes(f, data, len);
    f->data += len;
    f->count++;
    if (f->n < keep) f->n = keep;
}

/* UTF-16, big-endian, of an ASCII string */
static void put_ascii16(font *f, const char *s) { for (; *s; s++) put16(f, (unsigned)(unsigned char)*s); }

/* A `name` table under construction: the records, then their strings. */
typedef struct { unsigned platform, encoding, language, id; } name_of;

static void names_start(font *t, int count) { t->tables = count; t->count = 0; t->data = 0; t->n = 0; put16(t, 0); put16(t, (unsigned)count); }

static void add_name(font *t, name_of of, const unsigned char *text, size_t len) {
    size_t rec = 6 + (size_t)t->count * 12, at = 6 + (size_t)t->tables * 12 + t->data, keep = t->n;
    t->n = rec;
    put16(t, of.platform); put16(t, of.encoding); put16(t, of.language); put16(t, of.id);
    put16(t, (unsigned)len); put16(t, (unsigned)t->data);   /* from where the strings begin */
    t->n = at;
    put_bytes(t, text, len);
    t->data += len;
    t->count++;
    if (t->n < keep) t->n = keep;
}

static void names_finish(font *t) {
    t->n = 6 + (size_t)t->tables * 12 + t->data;   /* the string offset the header promises */
    t->p[4] = (unsigned char)(((6 + 12 * t->tables) >> 8) & 0xFF);
    t->p[5] = (unsigned char)((6 + 12 * t->tables) & 0xFF);
}

static void add_ascii_name(font *t, name_of of, const char *s) {
    static font text;
    text.n = 0;
    put_ascii16(&text, s);
    add_name(t, of, text.p, text.n);
}

/* `post` with its fixed-pitch flag; `OS/2` with the proportion of its PANOSE digits */
static void make_post(font *t, unsigned long fixed) {
    t->n = 0;
    put32(t, 0x00020000u);
    put32(t, 0);                           /* italicAngle */
    put16(t, 0); put16(t, 0);              /* underline position and thickness */
    CHECK(t->n == 12);
    put32(t, fixed);
    put32(t, 0); put32(t, 0); put32(t, 0); put32(t, 0);
}

static void make_os2(font *t, unsigned proportion) {
    t->n = 0;
    put_zeros(t, 32);                      /* up to the PANOSE digits */
    put_zeros(t, 4);                       /* family kind, serif style, weight: not read here */
    CHECK(t->n == 36);
    put8(t, proportion);
    put_zeros(t, 2);
}

/* the bytes of the `name` record for a UTF-16 string given as code points */
static void add_name_cp(font *t, name_of of, const unsigned long *cp, int n) {
    static font text;
    text.n = 0;
    for (int i = 0; i < n; i++) {
        if (cp[i] >= 0x10000) {            /* a surrogate pair */
            unsigned long u = cp[i] - 0x10000;
            put16(&text, (unsigned)(0xD800 + (u >> 10)));
            put16(&text, (unsigned)(0xDC00 + (u & 0x3FF)));
        } else put16(&text, (unsigned)cp[i]);
    }
    add_name(t, of, text.p, text.n);
}

/* ----------------------------------------------- reading from memory ---- */
typedef struct { const unsigned char *p; size_t n, reads; } mem;

static bool mem_read(void *user, unsigned long long offset, void *buffer, size_t length) {
    mem *m = (mem *)user;
    m->reads++;
    if (offset > m->n || length > m->n - (size_t)offset) return false;
    memcpy(buffer, m->p + (size_t)offset, length);
    return true;
}

static int faces(const font *f) { mem m = { f->p, f->n, 0 }; return ec_font_face_count(mem_read, &m); }

static bool info(const font *f, int index, ec_font_info *out) { mem m = { f->p, f->n, 0 }; return ec_font_info_read(mem_read, &m, index, out); }

static bool trunc_info(const font *f, size_t n, ec_font_info *out) { mem m = { f->p, n < f->n ? n : f->n, 0 }; return ec_font_info_read(mem_read, &m, 0, out); }

/* The font of most of the tests: a TrueType font whose name records come in
 * an order that tells the preferences apart, and which says it is fixed-pitch. */
static void make_main(font *f) {
    static font names, post, os2;
    static const unsigned long style_cp[] = { 'B', 'o', 'l', 'd', ' ', 0x00DC, ' ', 0x1D11E };
    names_start(&names, 9);
    add_ascii_name(&names, (name_of){ 3, 1, 0x0411, 1 }, "Family in Japanese");      /* the legacy family, in Japanese */
    add_ascii_name(&names, (name_of){ 3, 1, 0x0409, 1 }, "Legacy Family");           /* the legacy family, American English */
    add_ascii_name(&names, (name_of){ 3, 1, 0x0809, 16 }, "Typo Family");            /* the typographic family, British */
    add_name(&names, (name_of){ 3, 1, 0x0409, 16 }, NULL, 0);                         /* empty: does not count */
    add_ascii_name(&names, (name_of){ 1, 0, 0, 1 }, "Macintosh only");               /* not a Windows record */
    add_ascii_name(&names, (name_of){ 3, 0, 0x0409, 1 }, "Symbol encoding");         /* not Unicode */
    add_ascii_name(&names, (name_of){ 3, 1, 0x0409, 2 }, "Regular");
    add_name_cp(&names, (name_of){ 3, 10, 0x0409, 17 }, style_cp, (int)(sizeof style_cp / sizeof style_cp[0]));
    add_ascii_name(&names, (name_of){ 3, 1, 0x0409, 4 }, "The full name");           /* a name that is not asked for */
    names_finish(&names);
    make_post(&post, 1);
    make_os2(&os2, 2);
    font_start(f, 0, 0x00010000u, 4);
    add_table(f, "cmap", (const unsigned char *)"\0\0\0\0", 4);
    add_table(f, "name", names.p, names.n);
    add_table(f, "OS/2", os2.p, os2.n);
    add_table(f, "post", post.p, post.n);
    CHECK(f->count == 4 && f->n == 12 + 4 * 16 + 4 + names.n + os2.n + post.n);
}

static void test_names_and_flags(void) {
    static font f, names, post, os2;
    ec_font_info i;
    make_main(&f);
    CHECK(faces(&f) == 1);
    CHECK(info(&f, 0, &i));
    CHECK_STR(i.family, "Typo Family");
    CHECK_STR(i.style, "Bold \xC3\x9C \xF0\x9D\x84\x9E");      /* a pair of surrogates is one character */
    CHECK(i.fixed_pitch);
    CHECK(!info(&f, 1, &i));                                     /* one face in the file */
    CHECK(!info(&f, -1, &i));

    /* a typographic name that is only a NUL gives way to the legacy one; the style has only the legacy one */
    names_start(&names, 3);
    add_name(&names, (name_of){ 3, 1, 0x0409, 16 }, (const unsigned char *)"\0\0", 2);
    add_ascii_name(&names, (name_of){ 3, 1, 0x0409, 1 }, "Legacy Wins");
    add_ascii_name(&names, (name_of){ 3, 1, 0x0409, 2 }, "Italic");
    names_finish(&names);
    font_start(&f, 0, 0x00010000u, 1);
    add_table(&f, "name", names.p, names.n);
    CHECK(info(&f, 0, &i));
    CHECK_STR(i.family, "Legacy Wins");
    CHECK_STR(i.style, "Italic");
    CHECK(!i.fixed_pitch);                                       /* neither `post` nor `OS/2` */

    /* OpenType with CFF outlines and no `post`: the proportion digit says one width */
    make_os2(&os2, 9);
    names_start(&names, 2);
    add_ascii_name(&names, (name_of){ 3, 1, 0x0409, 1 }, "Cff Mono");
    add_ascii_name(&names, (name_of){ 3, 1, 0x0409, 2 }, "Regular");
    names_finish(&names);
    font_start(&f, 0, 0x4F54544Fu, 2);                          /* 'OTTO' */
    add_table(&f, "OS/2", os2.p, os2.n);
    add_table(&f, "name", names.p, names.n);
    CHECK(faces(&f) == 1 && info(&f, 0, &i));
    CHECK_STR(i.family, "Cff Mono");
    CHECK(i.fixed_pitch);

    /* `post` says no and the digits agree; the names are the other way round in the file */
    make_post(&post, 0);
    make_os2(&os2, 3);
    font_start(&f, 0, 0x74727565u, 3);                          /* 'true' */
    add_table(&f, "name", names.p, names.n);
    add_table(&f, "post", post.p, post.n);
    add_table(&f, "OS/2", os2.p, os2.n);
    CHECK(info(&f, 0, &i));
    CHECK_STR(i.family, "Cff Mono");
    CHECK(!i.fixed_pitch);

    /* tables cut short do not count as flags */
    make_post(&post, 1);
    make_os2(&os2, 9);
    font_start(&f, 0, 0x00010000u, 2);
    add_table(&f, "post", post.p, 15);
    add_table(&f, "OS/2", os2.p, 36);
    CHECK(info(&f, 0, &i));
    CHECK(!i.fixed_pitch);
    CHECK_STR(i.family, "");                                     /* no name table: no names, still a font */

    /* the other versions a single font may have */
    font_start(&f, 0, 0x00030000u, 0);
    CHECK(faces(&f) == 1 && info(&f, 0, &i));

    /* a string that is not where the table says: that record is passed over, the rest still read */
    names_start(&names, 2);
    add_ascii_name(&names, (name_of){ 3, 1, 0x0409, 1 }, "Intact");
    add_ascii_name(&names, (name_of){ 3, 1, 0x0409, 2 }, "Beyond");
    names.p[6 + 12 + 8] = 0xFF;                                  /* the second string's length: far outside */
    names.p[6 + 12 + 9] = 0xFF;
    font_start(&f, 0, 0x00010000u, 1);
    add_table(&f, "name", names.p, names.n);
    CHECK(info(&f, 0, &i));
    CHECK_STR(i.family, "Intact");
    CHECK_STR(i.style, "");
}

/* `hhea`, which says how many widths `hmtx` holds, and that table: one width
 * and a side bearing per glyph */
static void make_hhea(font *t, unsigned count) {
    t->n = 0;
    put_zeros(t, 34);
    CHECK(t->n == 34);
    put16(t, count);
    put_zeros(t, 16);
}

static void make_hmtx(font *t, const unsigned *widths, int n) {
    t->n = 0;
    for (int i = 0; i < n; i++) { put16(t, widths[i]); put16(t, 0); }
}

/* A font that says nothing, with the widths of `hmtx`: is it on the editor's grid? */
static bool measured(const unsigned *widths, int n) {
    static font f, hhea, hmtx;
    ec_font_info i;
    make_hmtx(&hmtx, widths, n);
    make_hhea(&hhea, (unsigned)n);
    font_start(&f, 0, 0x00010000u, 2);
    add_table(&f, "hhea", hhea.p, hhea.n);
    add_table(&f, "hmtx", hmtx.p, hmtx.n);
    return info(&f, 0, &i) && i.fixed_pitch;
}

static void test_measured(void) {
    static const unsigned latin[] = { 1126, 1126, 0, 1126 };
    static const unsigned cjk[] = { 128, 256, 0, 128, 256 };
    static const unsigned three[] = { 500, 1000, 1000, 1500 };
    static const unsigned uneven[] = { 128, 300 };
    static const unsigned marks[] = { 0, 0 };
    static const struct { const unsigned *widths; int n; bool fixed; const char *what; } sets[] = {
        { latin, (int)(sizeof latin / sizeof latin[0]), true, "one width, and a mark that takes no room" },
        { cjk, (int)(sizeof cjk / sizeof cjk[0]), true, "half and whole" },
        { three, (int)(sizeof three / sizeof three[0]), false, "three widths" },
        { uneven, (int)(sizeof uneven / sizeof uneven[0]), false, "two widths, but not half and whole" },
        { marks, (int)(sizeof marks / sizeof marks[0]), false, "nothing takes room" },
    };
    ec_font_info i;
    static font f, post, hhea, hmtx;
    static unsigned many[3000];

    /* the file's word stands even where the glyphs disagree */
    make_post(&post, 1);
    make_hmtx(&hmtx, three, (int)(sizeof three / sizeof three[0]));
    make_hhea(&hhea, (unsigned)(sizeof three / sizeof three[0]));
    font_start(&f, 0, 0x00010000u, 3);
    add_table(&f, "post", post.p, post.n);
    add_table(&f, "hhea", hhea.p, hhea.n);
    add_table(&f, "hmtx", hmtx.p, hmtx.n);
    CHECK(info(&f, 0, &i) && i.fixed_pitch);

    for (size_t k = 0; k < sizeof sets / sizeof sets[0]; k++) {
        bool got = measured(sets[k].widths, sets[k].n);
        if (got != sets[k].fixed) { ec_test_failures++; fprintf(stderr, "measured %s: got %d\n", sets[k].what, (int)got); }
    }
    /* the widths `hhea` promises are not all in the table */
    make_hmtx(&hmtx, latin, (int)(sizeof latin / sizeof latin[0]));
    make_hhea(&hhea, (unsigned)(sizeof latin / sizeof latin[0]) + 2);
    font_start(&f, 0, 0x00010000u, 2);
    add_table(&f, "hhea", hhea.p, hhea.n);
    add_table(&f, "hmtx", hmtx.p, hmtx.n);
    CHECK(info(&f, 0, &i) && !i.fixed_pitch);

    /* more widths than are read at once: half and whole throughout, then a third one far in */
    for (int k = 0; k < 3000; k++) many[k] = k % 2 ? 128 : 256;
    CHECK(measured(many, 3000));
    many[2999] = 300;
    CHECK(!measured(many, 3000));
}

static void test_collections(void) {
    static font one, two, f;
    ec_font_info i;
    names_start(&one, 1);
    add_ascii_name(&one, (name_of){ 3, 1, 0x0409, 1 }, "Face One");
    names_finish(&one);
    names_start(&two, 1);
    add_ascii_name(&two, (name_of){ 3, 1, 0x0409, 1 }, "Face Two");
    names_finish(&two);
    /* the faces follow the header, each where the header says */
    memset(&f, 0, sizeof f);
    font_at(&f, 20, 0x00010000u, 1);
    add_table(&f, "name", one.p, one.n);
    one.n = f.n - 20;                                            /* how long the first face is */
    font_at(&f, 20 + one.n, 0x00010000u, 1);
    add_table(&f, "name", two.p, two.n);
    two.n = f.n - 20 - one.n;
    memcpy(f.p, "ttcf", 4);
    f.n = 4;
    put32(&f, 0x00010000u);
    put32(&f, 2);
    put32(&f, 20);
    put32(&f, 20 + one.n);
    f.n = 20 + one.n + two.n;
    CHECK(faces(&f) == 2);
    CHECK(info(&f, 0, &i));
    CHECK_STR(i.family, "Face One");
    CHECK(info(&f, 1, &i));
    CHECK_STR(i.family, "Face Two");
    CHECK(!info(&f, 2, &i));
    /* the second face is missing from the end of the file: the header still counts it, but it is not there */
    f.n = 20 + one.n;
    CHECK(faces(&f) == 2);
    CHECK(!info(&f, 1, &i));
    CHECK(info(&f, 0, &i));
    /* the list of offsets itself is cut short */
    f.n = 18;
    CHECK(faces(&f) == 0);
    /* a collection header that promises too many faces */
    memcpy(f.p, "ttcf", 4);
    f.n = 4;
    put32(&f, 0x00010000u);
    put32(&f, 5000);
    CHECK(faces(&f) == 0);
}

static void test_not_fonts(void) {
    static const unsigned char junk[] = "Not a font at all, but long enough to hold a header.";
    ec_font_info i;
    mem m = { junk, sizeof junk, 0 };
    CHECK(ec_font_face_count(mem_read, &m) == 0);
    CHECK(!ec_font_info_read(mem_read, &m, 0, &i));
    m.n = 0;
    CHECK(ec_font_face_count(mem_read, &m) == 0);
    CHECK(!ec_font_info_read(mem_read, &m, 0, &i));
}

/* Every truncation of the main font: nothing is read outside what is left,
 * and what comes back is either the whole font's answer or a failure. */
static void test_truncations(void) {
    static font f;
    ec_font_info whole, cut;
    int failed = 0, partial = 0, complete = 0;
    make_main(&f);
    CHECK(info(&f, 0, &whole));
    for (size_t n = 0; n < f.n; n++) {
        if (!trunc_info(&f, n, &cut)) { failed++; continue; }
        /* the names come from one table, read whole or not at all */
        if (strcmp(cut.family, whole.family) == 0) { CHECK(strcmp(cut.style, whole.style) == 0); complete++; }
        else { CHECK(cut.family[0] == '\0' && cut.style[0] == '\0'); partial++; }
        CHECK(cut.fixed_pitch == whole.fixed_pitch || !cut.fixed_pitch);
    }
    CHECK(failed > 0 && partial > 0 && complete > 0);            /* the three outcomes were all met */
    CHECK(!trunc_info(&f, 0, &cut));
    CHECK(!trunc_info(&f, 12 + 4 * 16, &cut));                   /* the tables' bytes are missing */
    CHECK(trunc_info(&f, f.n, &cut));
    CHECK(strcmp(cut.family, whole.family) == 0);
}

/* ------------------------------------------ the files that are here ---- */
static FILE *open_utf8(const char *path) {
#ifdef _WIN32
    wchar_t wide[1024];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1024)) return NULL;
    return _wfopen(wide, L"rb");
#else
    return fopen(path, "rb");
#endif
}

static bool read_real(const char *dir, const char *name, const char *family, const char *style, bool fixed) {
    char path[1024];
    FILE *f;
    ec_font_info i;
    bool ok;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    f = open_utf8(path);
    if (!f) { fprintf(stderr, "%s cannot be opened\n", path); ec_test_failures++; return false; }
    memset(&i, 0, sizeof i);
    ok = ec_font_face_count_file(f) >= 1 && ec_font_info_read_file(f, 0, &i);
    fclose(f);
    CHECK(ok);
    if (!ok) return false;
    fprintf(stderr, "  %-24s %-28s %-12s %s\n", name, i.family, i.style, i.fixed_pitch ? "fixed" : "proportional");
    CHECK_STR(i.family, family);
    CHECK_STR(i.style, style);
    CHECK(fixed == i.fixed_pitch);
    return true;
}

static void test_real_files(const char *dir) {
    /* read twice through one handle: the position the last read left is not relied on */
    char path[1024];
    FILE *f;
    ec_font_info a, b;
    if (!dir) return;
    read_real(dir, "GeistMono-Regular.ttf", "Geist Mono", "Regular", true);
    read_real(dir, "Inter-Regular.ttf", "Inter", "Regular", false);
    read_real(dir, "Geist-Medium.ttf", "Geist", "Medium", false);
    snprintf(path, sizeof path, "%s/GeistMono-Regular.ttf", dir);
    f = open_utf8(path);
    if (!f) return;
    CHECK(ec_font_info_read_file(f, 0, &a));
    fseek(f, 7, SEEK_CUR);                                       /* wherever it is now */
    CHECK(ec_font_info_read_file(f, 0, &b));
    CHECK(strcmp(a.family, b.family) == 0 && strcmp(a.style, b.style) == 0 && a.fixed_pitch == b.fixed_pitch);
    CHECK(ec_font_face_count_file(f) == 1);
    fclose(f);
}

int main(int argc, char **argv) {
    ec_test_start();
    test_names_and_flags();
    test_measured();
    test_collections();
    test_not_fonts();
    test_truncations();
    test_real_files(argc > 1 ? argv[1] : NULL);
    return TEST_RESULT("ec_font");
}
