/* ec_fonts: the fonts the editor's text can be drawn in. View > Screen Font >
 * Set Font lists the fonts of the system whose characters take one width, or
 * half and whole of it (Latin and CJK), because the editor draws on a fixed
 * grid; the one taken is loaded from its file by the interface library and
 * the editor draws with it from then on. The file and the size go into the
 * session, and are read back at the next start.
 *
 * The list is read from the files themselves (core/ec_font): nothing is asked
 * of the system but where the font files are. Only the first face of a file
 * is listed, that being the one the interface library loads. A font that was
 * loaded stays loaded, the library having no way to let one go, so the sample
 * of the dialog loads a font only once the choice has rested on its row. */
#include "app/app.h"
#include "app/host.h"
#include "core/ec_font.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EC_FONT_REST = 12 };             /* frames a row is rested on before its font is loaded for the sample */
enum { EC_FONT_BYTES_MAX = 256 << 20 };  /* more than any font file: what is bigger is not one */

/* ------------------------------------------------------------ the list ---- */

static char ec__lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c; }

static int ec__icmp(const char *a, const char *b) {
    while (*a && *b && ec__lower(*a) == ec__lower(*b)) { a++; b++; }
    return (unsigned char)ec__lower(*a) - (unsigned char)ec__lower(*b);
}

static int ec__entry_cmp(const void *pa, const void *pb) {
    const ec_font_entry *a = (const ec_font_entry *)pa, *b = (const ec_font_entry *)pb;
    int c = ec__icmp(a->family, b->family);
    if (!c) c = ec__icmp(a->style, b->style);
    if (!c) c = ec__icmp(a->path, b->path);
    return c;
}

/* whether `part`, written in small letters, is in `text`, whatever its case */
static bool ec__has(const char *text, const char *part) {
    size_t n = strlen(part);
    for (; *text; text++) {
        size_t k = 0;
        while (k < n && ec__lower(text[k]) == part[k]) k++;
        if (k == n) return true;
    }
    return n == 0;
}

/* whether every word of `words` (in small letters, separated by spaces) is in
 * the family or the style of a font, whatever their case: "consolas regular"
 * finds Consolas Regular, and so does "regular consolas" */
static bool ec__font_matches(const ec_font_entry *e, const char *words) {
    const char *w = words;
    while (*w) {
        char word[64];
        size_t n = strcspn(w, " \t");
        if (n >= sizeof word) return false;
        memcpy(word, w, n);
        word[n] = 0;
        if (!ec__has(e->family, word) && !ec__has(e->style, word)) return false;
        w += n;
        while (*w == ' ' || *w == '\t') w++;
    }
    return true;
}

static const char *ec__base(const char *path) {
    const char *slash = strrchr(path, '/'), *back = strrchr(path, '\\');
    if (back && (!slash || back > slash)) slash = back;
    return slash ? slash + 1 : path;
}

/* a name ending in one of the four extensions a font file has */
static bool ec__font_file(const char *name) {
    static const char *const ext[] = { ".ttf", ".otf", ".ttc", ".otc" };
    size_t n = strlen(name);
    for (size_t i = 0; i < 4; i++)
        if (n > 4 && ec__icmp(name + n - 4, ext[i]) == 0) return true;
    return false;
}

typedef struct {
    ec_app *a;
    const char *folder;           /* EC_FONT_DIR: this folder instead of the system's */
} ec_listing;

/* A font file, when its face takes one width: it goes into the list, with
 * the name it gives itself. The one the editor draws with already is known
 * to the list by its handle, so that it is not loaded a second time. */
static bool ec__take_font(const char *path, void *user) {
    ec_listing *l = (ec_listing *)user;
    ec_fonts *f = &l->a->fonts;
    ec_font_info info;
    ec_font_entry *e;
    FILE *fp;
    bool keep;
    if (strlen(path) >= sizeof((ec_font_entry *)0)->path || f->count == EC_FONT_MAX) return true;
    if (f->count == f->cap) {
        int cap = f->cap ? f->cap * 2 : 256;
        ec_font_entry *items = (ec_font_entry *)realloc(f->items, (size_t)cap * sizeof *items);
        if (!items) return false;
        f->items = items;
        f->cap = cap;
    }
    fp = ec_host_open_read(path);
    if (!fp) return true;
    keep = ec_font_info_read_file(fp, 0, &info) && info.fixed_pitch;
    fclose(fp);
    if (!keep) return true;
    e = &f->items[f->count++];
    memset(e, 0, sizeof *e);
    snprintf(e->path, sizeof e->path, "%s", path);
    snprintf(e->family, sizeof e->family, "%s", *info.family ? info.family : ec__base(path));
    snprintf(e->style, sizeof e->style, "%s", info.style);
    e->loaded = strcmp(path, l->a->font_file) == 0 ? l->a->editor_font : -1;
    return true;
}

/* The files of the folder EC_FONT_DIR names */
static bool ec__take_in(const char *name, bool directory, void *user) {
    ec_listing *l = (ec_listing *)user;
    char path[EC_PATH_MAX];
    if (directory || !ec__font_file(name)) return true;
    if (snprintf(path, sizeof path, "%s/%s", l->folder, name) >= (int)sizeof path) return true;
    return ec__take_font(path, user);
}

/* The fonts of the system, once: what they say of themselves is read from
 * every font file there is, which takes a moment the first time only. */
static void ec_fonts_list(ec_app *a) {
    ec_fonts *f = &a->fonts;
    ec_listing l = { a, NULL };
    const char *dir = getenv("EC_FONT_DIR");
    if (f->listed) return;
    f->listed = true;
    l.folder = dir && *dir ? dir : NULL;
    if (l.folder) ec_host_list(l.folder, ec__take_in, &l);
    else ec_host_font_files(ec__take_font, &l);
    qsort(f->items, (size_t)f->count, sizeof *f->items, ec__entry_cmp);
}

void ec_fonts_free(ec_fonts *f) {
    free(f->items);
    memset(f, 0, sizeof *f);
}

/* ----------------------------------------------------------- loading ---- */

/* The first face of a font file, as a font of the interface library: it keeps
 * its own copy of the file. -1 when it cannot be drawn. */
static int ec__load(cui_ctx *ui, const char *path) {
    FILE *fp = ec_host_open_read(path);
    unsigned char *data = NULL;
    long size = 0;
    int font = -1;
    if (!fp) return -1;
    if (fseek(fp, 0, SEEK_END) == 0 && (size = ftell(fp)) > 0 && size <= EC_FONT_BYTES_MAX && fseek(fp, 0, SEEK_SET) == 0)
        data = (unsigned char *)malloc((size_t)size);
    if (data && fread(data, 1, (size_t)size, fp) == (size_t)size) font = cui_font_load_memory(ui, data, (size_t)size, true);
    free(data);
    fclose(fp);
    return font;
}

/* A whole number from 6 to 72: the size, in points */
static bool ec__size(const char *text, long *out) {
    char *end;
    long n;
    while (*text == ' ' || *text == '\t') text++;
    if (!*text) return false;
    n = strtol(text, &end, 10);
    while (*end == ' ' || *end == '\t') end++;
    if (*end || n < 6 || n > 72) return false;
    *out = n;
    return true;
}

static void ec__use(ec_app *a, int font, const char *file, long size) {
    a->editor_font = font;
    snprintf(a->font_file, sizeof a->font_file, "%s", file);
    a->font_size = (float)size;
}

bool ec_app_set_font(ec_app *a, cui_ctx *ui, const char *file, int size) {
    int font = CUI_FONT_MONO;
    if (file && *file) {
        font = ec__load(ui, file);
        if (font < 0) return false;
        if (a->font_fallback >= 0) cui_font_add_fallback(ui, font, a->font_fallback);   /* the scripts the font may lack */
    }
    ec__use(a, font, file && *file ? file : "", size);
    return true;
}

void ec_app_font_restore(ec_app *a, cui_ctx *ui) {
    if (!a->font_file[0]) return;
    if (!ec_app_set_font(a, ui, a->font_file, (int)(a->font_size + 0.5f))) {   /* not there any more */
        a->font_file[0] = 0;
        a->editor_font = CUI_FONT_MONO;
    }
}

/* ----------------------------------------------------------- the dialog ---- */

void ec_set_font_open(ec_app *a, bool printer) {
    ec_fonts *f = &a->fonts;
    int sel = 0;
    const char *in_use = printer ? a->printer_font_file : a->font_file;   /* the font the choice begins with: the editor's, or the printer's own */
    ec_fonts_list(a);
    for (int i = 0; i < f->count; i++)                       /* the font the pages are set in is the one chosen */
        if (in_use[0] && strcmp(f->items[i].path, in_use) == 0) sel = i + 1;
    f->printer = printer;
    f->filter[0] = 0;
    f->sel = sel;
    snprintf(f->size, sizeof f->size, "%d", (int)((printer ? a->printer_font_size : a->font_size) + 0.5f));
    f->preview_row = -1;
    f->rest = 0;
    f->error[0] = f->note[0] = 0;
    f->generation++;
    f->open = true;
}

/* The start of a frame: the row chosen has been rested on, so its font is
 * loaded for the sample (the dialog runs at the end of a frame). */
void ec_fonts_pending(ec_app *a, cui_ctx *ui) {
    ec_fonts *f = &a->fonts;
    ec_font_entry *e;
    if (!f->open || f->preview_row != f->sel || f->sel < 1 || f->sel > f->count) return;
    e = &f->items[f->sel - 1];
    if (e->loaded != -1 || ++f->rest < EC_FONT_REST) return;
    e->loaded = ec__load(ui, e->path);
    if (e->loaded < 0) e->loaded = -2;
}

/* The sample: two lines in the font chosen, at the size asked for */
static const char *const ec__sample[] = {
    "The quick brown fox jumps over the lazy dog",
    "0123456789 ()[]{} +=:;!? \xe4\xb8\xad\xe6\x96\x87 \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e \xed\x95\x9c\xea\xb5\xad\xec\x96\xb4",
};

typedef struct { int font; float size; } ec_sample;

static void ec__paint_sample(cui_ctx *ui, cui_rect r, void *user) {
    ec_sample *s = (ec_sample *)user;
    float h = cui_measure_text(ui, s->font >= 0 ? s->font : CUI_FONT_MONO, s->size, "M", 1).height;
    cui_draw_rect(ui, r, CUI_CORNERS(6), CUI_COLOR_SURFACE_MUTED);
    if (s->font < 0) {
        cui_draw_text(ui, CUI_FONT_BODY, 12, (cui_vec2){ r.x + 12, r.y + (r.h - 15) * 0.5f }, CUI_COLOR_TEXT_MUTED,
                      "The sample is drawn in the font that is chosen.", -1);
        return;
    }
    for (size_t i = 0; i < sizeof ec__sample / sizeof ec__sample[0]; i++)
        cui_draw_text(ui, s->font, s->size, (cui_vec2){ r.x + 12, r.y + 12 + (float)i * h }, CUI_COLOR_FOREGROUND, ec__sample[i], -1);
}

void ec_font_dialog(cui_ctx *ui, ec_app *a) {
    ec_fonts *f = &a->fonts;
    bool go = false;
    int first = 0, last = -1, pos = -1;
    float row_h = 28;
    float list_h;                /* the list gives of its height first when the window is short */
    long size = 0;
    char want[64];
    a->dialog_open = true;
    if (!ec__size(f->size, &size)) size = (long)((f->printer ? a->printer_font_size : a->font_size) + 0.5f);
    list_h = fmaxf(fminf(cui_viewport_size(ui).y - 540.0f, 200.0f), 96.0f);
    cui_dialog(ui, f->printer ? "Set Printer Font" : "Set Font", &f->open,
               .description = f->printer ? "The font the pages are set in while View > Printer Font > Mirror Screen Font is off. Choosing one here turns that off."
                                         : "Only the fonts whose characters take one width are listed: the editor draws on a fixed grid.",
               .width = 540) {
        cui_push_id_int(ui, (int)f->generation);
        int flags = cui_input(ui, "filter", f->filter, sizeof f->filter,
                              .label = "Font", .placeholder = "Type part of a name", .autofocus = true, .select_all = true, .width = CUI_FILL);
        if (flags & CUI_CHANGED) { f->sel = -1; f->note[0] = 0; }   /* what was chosen may not be listed any more */
        if (flags & CUI_SUBMITTED) go = true;          /* Enter: the first of what is left is taken */

        /* the rows the filter leaves: the built-in font when nothing is asked for, then the fonts that have each word of it in their name */
        size_t w = 0, n;
        while (f->filter[w] == ' ' || f->filter[w] == '\t') w++;
        snprintf(want, sizeof want, "%s", f->filter + w);
        n = strlen(want);
        while (n > 0 && (want[n - 1] == ' ' || want[n - 1] == '\t')) want[--n] = 0;
        for (size_t k = 0; want[k]; k++) want[k] = ec__lower(want[k]);
        f->shown_count = 0;
        if (!want[0]) f->shown[f->shown_count++] = 0;
        for (int i = 0; i < f->count && f->shown_count <= EC_FONT_MAX; i++)
            if (!want[0] || ec__font_matches(&f->items[i], want)) f->shown[f->shown_count++] = i + 1;

        /* the row chosen, and where it is among those shown */
        pos = -1;
        for (int i = 0; i < f->shown_count; i++) if (f->shown[i] == f->sel) pos = i;
        if (pos < 0 && f->shown_count) { pos = 0; f->sel = f->shown[0]; }

        /* the keys, when no field has them: the choice moves through the rows shown, and Enter takes it. The
         * keyboard focus of the library stays on the row that was clicked: what it makes of Enter is passed over */
        bool enter = false;
        if (!cui_wants_keyboard(ui)) {
            int step = cui_key_pressed(ui, CUI_KEY_DOWN) ? 1 : cui_key_pressed(ui, CUI_KEY_UP) ? -1
                    : cui_key_pressed(ui, CUI_KEY_PAGE_DOWN) ? 8 : cui_key_pressed(ui, CUI_KEY_PAGE_UP) ? -8 : 0;
            int to = -1;
            if (cui_key_pressed(ui, CUI_KEY_HOME)) to = 0;
            if (cui_key_pressed(ui, CUI_KEY_END)) to = f->shown_count - 1;
            if (step && pos >= 0) to = pos + step;
            enter = cui_key_pressed(ui, CUI_KEY_ENTER);
            if (to >= 0 && f->shown_count) {
                pos = to < 0 ? 0 : to >= f->shown_count ? f->shown_count - 1 : to;
                f->sel = f->shown[pos];
                cui_scroll_to(ui, "fonts", (float)(pos > 2 ? pos - 2 : 0) * row_h);   /* a few rows above it stay in view */
            }
        }
        if (f->preview_row != f->sel) { f->preview_row = f->sel; f->rest = 0; }
        /* the window gets no frames while nothing happens: the wait for the sample asks for them */
        if (f->sel > 0 && f->sel <= f->count && f->items[f->sel - 1].loaded == -1) cui_request_wakeup(ui, 1.0f / 60.0f);

        if (f->shown_count) {
            cui_virtual_list_begin(ui, "fonts", f->shown_count, row_h, (cui_size){ CUI_SIZE_FIXED, list_h }, &first, &last);
            for (int i = first; i < f->shown_count && i <= last; i++) {
                int row = f->shown[i];
                bool built = false;
                if (row > 0) built = cui_list_item(ui, f->items[row - 1].family, .trailing = f->items[row - 1].style, .selected = row == f->sel);
                else built = cui_list_item(ui, "(Default)", .trailing = "The font the program comes with", .selected = row == f->sel);
                if (built && !enter) { f->sel = row; f->note[0] = 0; }
            }
            cui_virtual_list_end(ui);
            /* the row chosen is brought into view: when the dialog opens on it far down the list, or when a filter leaves it elsewhere */
            if (pos >= 0 && (pos < first || pos >= last)) cui_scroll_to(ui, "fonts", (float)(pos > 2 ? pos - 2 : 0) * row_h);
        } else {
            cui_label(ui, "No font of that name takes one width.");
        }
        if (enter) go = true;
        if (f->note[0]) cui_label(ui, f->note);
        int size_flags = cui_input(ui, "size", f->size, sizeof f->size,
                                   .label = "Size", .suffix = "pt", .error = f->error[0] ? f->error : NULL, .width = CUI_PX(140));
        if (size_flags & CUI_CHANGED) f->error[0] = 0;
        if (size_flags & CUI_SUBMITTED) go = true;
        {
            ec_sample s;
            s.font = f->sel > 0 && f->sel <= f->count ? f->items[f->sel - 1].loaded : f->sel == 0 ? CUI_FONT_MONO : -1;
            s.size = (float)size;
            cui_canvas(ui, "sample", CUI_FILL, CUI_PX(96), ec__paint_sample, &s, sizeof s);
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) f->open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) go = true;
        }
        cui_pop_id(ui);
    }
    if (!f->open || !go) return;
    if (!ec__size(f->size, &size)) {
        snprintf(f->error, sizeof f->error, "The size is a whole number from 6 to 72.");
        return;
    }
    if (pos < 0) return;                                       /* nothing is listed: the dialog says so under the filter */
    {
        int font = CUI_FONT_MONO;
        const char *file = "", *family = "(Default)", *style = "";
        if (f->sel > 0) {
            ec_font_entry *e = &f->items[f->sel - 1];
            if (e->loaded == -1) e->loaded = ec__load(ui, e->path);   /* chosen without resting on its row */
            font = e->loaded;
            file = e->path;
            family = e->family;
            style = e->style;
        }
        if (font < 0) {
            snprintf(f->note, sizeof f->note, "The file of font %s could not be read, or is not a font the program can draw.", family);
            return;
        }
        f->open = false;
        if (f->printer) {                               /* the printer's own font: it is not drawn with here, only named for the pages */
            snprintf(a->printer_font_file, sizeof a->printer_font_file, "%s", file);
            a->printer_font_size = (float)size;
            a->prefs.print.mirror = false;              /* the font asked for is the one the pages are set in */
            if (font == CUI_FONT_MONO) ec_app_statusf(a, "Printer font: the default font, %d pt. Mirror Screen Font is off.", (int)size);
            else if (*style) ec_app_statusf(a, "Printer font %s %s, %d pt. Mirror Screen Font is off.", family, style, (int)size);
            else ec_app_statusf(a, "Printer font %s, %d pt. Mirror Screen Font is off.", family, (int)size);
            return;
        }
        ec__use(a, font, file, (int)size);
        if (font == CUI_FONT_MONO) ec_app_statusf(a, "Default font, %d pt", (int)size);
        else {
            if (a->font_fallback >= 0) cui_font_add_fallback(ui, font, a->font_fallback);   /* the scripts the font may lack */
            if (*style) ec_app_statusf(a, "Font %s %s, %d pt", family, style, (int)size);
            else ec_app_statusf(a, "Font %s, %d pt", family, (int)size);
        }
    }
}
