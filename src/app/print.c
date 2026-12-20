/* ec_print: see the header. */
#include "app/app.h"
#include "app/print.h"
#include "app/datetime.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EC_PRINT_BLACK = 0, EC_PRINT_GREY = 0x505050, EC_PRINT_KINDS = 64, EC_PRINT_STEP = 8, EC_PRINT_PRINTERS_MAX = 256 };
enum { EC_PRINT_ZOOM_LEAST = -2, EC_PRINT_ZOOM_MOST = 14 };

/* ---------------------------------------------------------- preferences ---- */

void ec_print_prefs_defaults(ec_print_prefs *p) {
    memset(p, 0, sizeof *p);
    p->margin[EC_PRINT_MARGIN_LEFT] = p->margin[EC_PRINT_MARGIN_RIGHT] = 20;
    p->margin[EC_PRINT_MARGIN_TOP] = p->margin[EC_PRINT_MARGIN_BOTTOM] = 20;
    p->first_page = 1;
    p->mirror = true;
    snprintf(p->footer, sizeof p->footer, "&L&f&R&p / &P");
}

static bool ec__number(const char *text, long least, long most, long *out) {
    char *end;
    long n;
    while (*text == ' ' || *text == '\t') text++;
    if (*text == '+' || *text == '-') return false;
    if (!*text) return false;
    n = strtol(text, &end, 10);
    while (*end == ' ' || *end == '\t') end++;
    if (*end || n < least || n > most) return false;
    *out = n;
    return true;
}

static bool ec__one_line(const char *text) { return !strchr(text, '\t') && !strchr(text, '\n') && !strchr(text, '\r'); }

bool ec_print_prefs_valid(const ec_print_prefs *p, char *error, size_t cap) {
    static const char *const names[] = { "Left", "Right", "Top", "Bottom" };
    for (int i = 0; i < 4; i++)
        if (p->margin[i] < 0 || p->margin[i] > 100) {
            snprintf(error, cap, "The %s margin is a number of millimetres from 0 to 100.", names[i]);
            return false;
        }
    if (p->first_page < 1 || p->first_page > 999999) {
        snprintf(error, cap, "The beginning page number is from 1 to 999999.");
        return false;
    }
    if (!ec__one_line(p->header) || !ec__one_line(p->footer)) {
        snprintf(error, cap, "The header and the footer are one line each.");
        return false;
    }
    return true;
}

static bool ec__same_prefs(const ec_print_prefs *a, const ec_print_prefs *b) {
    return memcmp(a->margin, b->margin, sizeof a->margin) == 0 && a->draw_margin == b->draw_margin && a->first_page == b->first_page &&
           a->separate_line == b->separate_line && a->ignore_header == b->ignore_header && a->ignore_color == b->ignore_color &&
           a->always_wrap == b->always_wrap && a->hide_numbers == b->hide_numbers && a->mirror == b->mirror &&
           strcmp(a->header, b->header) == 0 && strcmp(a->footer, b->footer) == 0;
}

/* ------------------------------------------------------------- the pages ---- */

static char *ec__dup(const char *s) {
    size_t n = strlen(s) + 1;
    char *copy = (char *)malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

static void ec__sheet_free(ec_sheet *s) {
    ec_print_free(&s->pages);
    free(s->bytes);
    free(s->text);
    memset(s, 0, sizeof *s);
}

/* the font the pages are set in: the screen's while they mirror it, else the printer's own */
static const char *ec__font_file(const ec_app *a) { return a->prefs.print.mirror ? a->font_file : a->printer_font_file; }
static int ec__font_size(const ec_app *a) { return (int)((a->prefs.print.mirror ? a->font_size : a->printer_font_size) + 0.5f); }

/* The pages of `text` on the printer `printer` (NULL: the default one), with
 * the margins and the rest of the Print page, for a document that wraps its
 * long lines or does not, with tabs `tab` cells apart, with its lines
 * numbered or not. */
static bool ec__sheet_layout(const ec_app *a, ec_sheet *s, const ec_doc *text, int wrap, int tab, bool numbers, const char *printer) {
    const ec_print_prefs *prefs = &a->prefs.print;
    ec_print_opts opts;
    size_t lines = ec_doc_line_count(text);
    int digits = 1;
    float px, room_top = 0, room_bottom = 0;
    if (!a->printing->paper(printer, ec__font_file(a), ec__font_size(a), &s->paper)) return false;
    px = s->paper.dpi / 25.4f;                        /* a millimetre, in the printer's pixels */
    s->cell_w = s->paper.cell_w > 0 ? s->paper.cell_w : 1;
    s->line_h = s->paper.line_h > 0 ? s->paper.line_h : s->cell_w * 1.4f;
    s->x0 = fmaxf(s->paper.left, (float)prefs->margin[EC_PRINT_MARGIN_LEFT] * px);
    s->x1 = s->paper.width - fmaxf(s->paper.right, (float)prefs->margin[EC_PRINT_MARGIN_RIGHT] * px);
    s->y0 = fmaxf(s->paper.top, (float)prefs->margin[EC_PRINT_MARGIN_TOP] * px);
    s->y1 = s->paper.height - fmaxf(s->paper.bottom, (float)prefs->margin[EC_PRINT_MARGIN_BOTTOM] * px);
    if (s->x1 < s->x0) s->x1 = s->x0;                /* margins wider than the paper: nothing of it is left, and nothing is less */
    if (s->y1 < s->y0) s->y1 = s->y0;
    s->header_y = s->y0;                             /* the header and the footer take a line each off the text's room, when there is one */
    s->footer_y = s->y1 - s->line_h;
    if (!prefs->ignore_header && prefs->header[0]) room_top = s->line_h;
    if (!prefs->ignore_header && prefs->footer[0]) room_bottom = s->line_h;
    s->y0 += room_top;
    s->y1 -= room_bottom;
    if (s->y1 < s->y0) s->y1 = s->y0;
    while (lines >= 10) { lines /= 10; digits++; }   /* the numbers are as wide as the last line's, and two cells more */
    s->number = numbers && !prefs->hide_numbers ? digits + 2 : 0;   /* Hide line numbers on the Print page wins over View > Line Number */
    opts.cols = (int)((s->x1 - s->x0) / s->cell_w) - s->number;
    opts.rows = (int)((s->y1 - s->y0) / s->line_h);
    opts.tab = tab;
    opts.number = s->number;
    opts.wrap = wrap != 0 || prefs->always_wrap;     /* the document's own way, or Always apply word wrap */
    ec_print_free(&s->pages);
    return ec_print_layout(text, &opts, &s->pages);
}

static bool ec__reserve(ec_sheet *s, size_t need) {
    size_t cap = s->cap ? s->cap : 4096;
    char *bytes;
    while (cap < need + 1) cap *= 2;
    if (cap == s->cap) return true;
    bytes = (char *)realloc(s->bytes, cap);          /* the text of a page points into this: it is made room for before, never while the page is made */
    if (!bytes) return false;
    s->bytes = bytes;
    s->cap = cap;
    return true;
}

/* a stretch of text on the page being made */
static void ec__put(ec_sheet *s, const char *bytes, size_t len, float x, int y, int cells, uint32_t color) {
    if (s->n == s->room) {
        size_t room = s->room ? s->room * 2 : 256;
        ec_host_print_text *bigger = (ec_host_print_text *)realloc(s->text, room * sizeof *bigger);
        if (!bigger) return;
        s->text = bigger;
        s->room = room;
    }
    if (s->used + len + 1 > s->cap || len > 0x7ffffffeu) return;
    memcpy(s->bytes + s->used, bytes, len);
    s->bytes[s->used + len] = 0;
    s->text[s->n].text = s->bytes + s->used;
    s->text[s->n].len = (int)len;
    s->text[s->n].cells = cells;
    s->text[s->n].x = x;
    s->text[s->n].y = s->y0 + (float)y * s->line_h;
    s->text[s->n].color = color;
    s->used += len;
    s->n++;
}

/* the line as its syntax sees it, for the rows of it on a page */
typedef struct ec_print_line {
    size_t line, start;
    bool colored;
    ec_token tok[128];
    size_t ntok;
} ec_print_line;

/* `owner` is not const for the lexer fills its cache as it goes */
static void ec__line(ec_app *a, ec_document *owner, ec_print_line *l, const ec_doc *text, size_t line, ec_carry *carry) {
    ec_lexer lx;
    ec_lex_state state;
    char buf[8192];
    size_t end, n;
    l->line = line;
    l->colored = false;
    l->ntok = 0;
    l->start = ec_doc_line_start(text, line);
    if (!owner || !ec_app_lexer(a, owner, &lx)) return;
    end = ec_doc_line_end(text, line);
    n = end - l->start < sizeof buf - 1 ? end - l->start : sizeof buf - 1;
    if (carry) {                                      /* text the lexer does not remember: the state is carried from the first line on */
        if (carry->line == (size_t)-1 || carry->line > line) {
            carry->line = 0;
            carry->state = ec_lex_start(&lx);
        }
        while (carry->line < line) {                  /* the lines before this one, for the state they leave */
            size_t from = ec_doc_line_start(text, carry->line), to = ec_doc_line_end(text, carry->line);
            size_t k = to - from < sizeof buf - 1 ? to - from : sizeof buf - 1;
            ec_doc_copy(text, from, to, buf, sizeof buf);
            ec_syntax_line(&lx, buf, k, &carry->state, l->tok, 128, &l->ntok);
            carry->line++;
        }
        state = carry->state;
    } else if (!ec_lex_state_at(&lx, &owner->doc, &owner->lex, line, &state)) return;
    ec_doc_copy(text, l->start, end, buf, sizeof buf);
    ec_syntax_line(&lx, buf, n, &state, l->tok, 128, &l->ntok);
    l->colored = true;
    if (carry) {
        carry->state = state;
        carry->line = line + 1;
    }
}

/* the kind of token the byte at `rel` of the line is in; -1: plain */
static int ec__kind(const ec_token *tok, size_t ntok, size_t *ti, size_t rel) {
    while (*ti < ntok && tok[*ti].pos + tok[*ti].len <= rel) (*ti)++;
    if (*ti < ntok && tok[*ti].pos <= rel) return (int)tok[*ti].kind;
    return -1;
}

typedef struct ec_print_paint {
    cui_ctx *ui;
    ec_app *a;
    ec_document *owner;
    uint32_t cache[EC_PRINT_KINDS];   /* the colours of the kinds met on the page */
    unsigned char have[EC_PRINT_KINDS];
    bool colour;
} ec_print_paint;

static uint32_t ec__kind_rgb(ec_print_paint *paint, int kind) {
    const ec_document *owner = paint->owner;
    const ec_type_options *options;
    uint32_t color;
    int slot = kind >= 0 && kind < EC_PRINT_KINDS ? kind : -1;
    if (slot >= 0 && paint->have[slot]) return paint->cache[slot];
    color = (uint32_t)EC_PRINT_BLACK;
    if (owner) {
        color = ec_editor_kind_rgb(paint->ui, paint->a, owner, kind);
        options = ec_file_type_options(owner->file_type);
        /* a dark theme's colours are light: on paper they are black, unless the file type says a colour of its own */
        if (cui_get_theme_mode(paint->ui) == CUI_THEME_DARK && !(kind >= 0 && kind < EC_TYPE_SYNTAX_COLOR_COUNT && options->colors[kind].enabled))
            color = (uint32_t)EC_PRINT_BLACK;
    }
    if (slot >= 0) {
        paint->cache[slot] = color;
        paint->have[slot] = 1;
    }
    return color;
}

static void ec__flush(ec_sheet *s, const char *run, size_t used, int col, int y, int cells, uint32_t color, bool *open) {
    if (*open && used) ec__put(s, run, used, s->x0 + (float)col * s->cell_w, y, cells, color);
    *open = false;
}

/* the text of a row: stretches of one colour and one width, tabs expanded, as
 * far as the page is wide */
static void ec__row(ec_sheet *s, const ec_doc *text, const ec_print_row *r, const ec_print_line *l, ec_print_paint *paint) {
    int tab = s->pages.opts.tab, limit = s->pages.opts.cols, col = r->col, run_col = 0, run_cells = 1, width;
    uint32_t run_color = (uint32_t)EC_PRINT_BLACK, color;
    size_t i = r->start, ti = 0, n, k, used = 0, guard = (size_t)1 << 20;
    char run[4096];
    bool open = false;
    while (i < r->end && guard--) {
        char c = ec_doc_char(text, i);
        uint32_t cp = 0;
        if (c == '\t') {
            ec__flush(s, run, used, run_col, r->y, run_cells, run_color, &open);
            col += tab - ((col - r->col) % tab);
            i++;
        } else if ((unsigned char)c < 0x20 || c == 0x7f) {
            i++;                                      /* another control character prints as nothing */
        } else {
            n = (size_t)ec_doc_decode(text, i, &cp);
            if (n < 1) n = 1;
            width = ec_char_width(cp);
            if (width <= 0) {
                if (open && used + n <= sizeof run)   /* a mark of no width goes with the character before it */
                    for (k = 0; k < n; k++) run[used++] = ec_doc_char(text, i + k);
            } else {
                color = paint->colour ? ec__kind_rgb(paint, l->colored ? ec__kind(l->tok, l->ntok, &ti, i - l->start) : -1) : (uint32_t)EC_PRINT_BLACK;
                if (open && (color != run_color || width != run_cells || used + n > sizeof run))
                    ec__flush(s, run, used, run_col, r->y, run_cells, run_color, &open);
                if (!open) {
                    open = true;
                    run_col = col;
                    run_cells = width;
                    run_color = color;
                    used = 0;
                }
                if (used + n <= sizeof run)
                    for (k = 0; k < n; k++) run[used++] = ec_doc_char(text, i + k);
                col += width;
            }
            i += n;
        }
        if (!s->pages.opts.wrap && col - r->col >= limit) break;   /* a row that does not wrap is cut at the edge of the page */
    }
    ec__flush(s, run, used, run_col, r->y, run_cells, run_color, &open);
}

/* the time stamp of the file, as the Date and the Time commands write it */
static void ec__stamp(ec_app *a, const ec_document *owner, char *out, size_t cap) {
    ec_dt_names names;
    const ec_dt_names *spoken = ec_host_dt_names(&names) ? &names : ec_dt_names_english();
    char date_format[EC_DT_FORMAT_MAX], time_format[EC_DT_FORMAT_MAX], one[EC_DT_TEXT_MAX];
    int f[6];
    struct tm tm;
    out[0] = 0;
    if (!owner || !owner->has_stamp || !ec_host_stamp_time(owner->stamp, f)) return;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = f[0] - 1900;
    tm.tm_mon = f[1] - 1;
    tm.tm_mday = f[2];
    tm.tm_hour = f[3];
    tm.tm_min = f[4];
    tm.tm_sec = f[5];
    ec_app_datetime_format(a, EC_DT_DATE, date_format, sizeof date_format);
    ec_app_datetime_format(a, EC_DT_TIME, time_format, sizeof time_format);
    if (ec_dt_expand(one, sizeof one, date_format, &tm, spoken) > 0) snprintf(out, cap, "%s", one);
    if (ec_dt_expand(one, sizeof one, time_format, &tm, spoken) > 0) {
        if (out[0]) snprintf(out + strlen(out), cap - strlen(out), " %s", one);
        else snprintf(out, cap, "%s", one);
    }
}

static void ec__head(ec_app *a, const ec_document *owner, const ec_doc *text, ec_sheet *s, int page) {
    const ec_print_prefs *prefs = &a->prefs.print;
    ec_print_head head;
    char date[64], time[64], stamp[160];
    memset(&s->header, 0, sizeof s->header);
    memset(&s->footer, 0, sizeof s->footer);
    if (prefs->ignore_header) return;
    snprintf(date, sizeof date, "%s", ec_app_datetime(a, EC_DT_DATE));
    snprintf(time, sizeof time, "%s", ec_app_datetime(a, EC_DT_TIME));
    ec__stamp(a, owner, stamp, sizeof stamp);
    head.name = text->name ? text->name : "Untitled";
    head.path = text->path ? text->path : head.name;
    head.date = date;
    head.time = time;
    head.stamp = stamp;
    head.page = prefs->first_page + page;
    head.pages = prefs->first_page + s->pages.count - 1;   /* &P is the number of the last page: the first one's is not always 1 */
    ec_print_header(prefs->header, &head, &s->header);
    ec_print_header(prefs->footer, &head, &s->footer);
}

/* Makes page `page` of the sheet: its text in `s->text`, with the header and
 * the footer. `text` is the document printed, `owner` the document whose
 * syntax colours it (NULL: plain); `carry` for text of a selection. */
static bool ec__sheet_page(cui_ctx *ui, ec_app *a, ec_sheet *s, ec_document *owner, const ec_doc *text, int page, ec_carry *carry) {
    ec_print_paint paint;
    ec_print_line line;
    size_t need = 0, i, previous = 0;
    bool first = true;
    char number[40];
    if (page < 0 || page >= s->pages.count) return false;
    memset(&paint, 0, sizeof paint);
    paint.ui = ui;
    paint.a = a;
    paint.owner = owner;
    paint.colour = !a->prefs.print.ignore_color;
    s->n = 0;
    s->used = 0;
    for (i = 0; i < s->pages.n; i++) {
        const ec_print_row *r = &s->pages.row[i];
        if (r->page != page) continue;
        need += s->pages.opts.wrap ? (r->end - r->start) : 0;   /* a row that does not wrap shows no more than the page is wide */
        need += (size_t)s->pages.opts.cols * 4 + 64;
    }
    if (!ec__reserve(s, need)) return false;
    for (i = 0; i < s->pages.n; i++) {
        const ec_print_row *r = &s->pages.row[i];
        if (r->page < page) continue;
        if (r->page > page) break;
        if (first || r->line != previous) {
            ec__line(a, owner, &line, text, r->line, carry);
            if (s->number > 0) {                     /* the number of the line, at the right of its room */
                snprintf(number, sizeof number, "%*lu ", s->number - 2, (unsigned long)(r->line + 1));
                ec__put(s, number, strlen(number), s->x0, r->y, 1, (uint32_t)EC_PRINT_GREY);
            }
        }
        ec__row(s, text, r, &line, &paint);
        first = false;
        previous = r->line;
    }
    ec__head(a, owner, text, s, page);
    return true;
}

/* --------------------------------------------------------------- the dialog ---- */

static bool ec__take_printer(const char *name, bool is_default, void *user) {
    ec_print *p = (ec_print *)user;
    char **bigger = (char **)realloc(p->names, (size_t)(p->count + 1) * sizeof *bigger);
    char *copy;
    if (!bigger) return true;
    p->names = bigger;
    copy = ec__dup(name);
    if (!copy) return true;
    p->names[p->count] = copy;
    if (is_default) p->is_default = p->count;
    p->count++;
    return p->count < EC_PRINT_PRINTERS_MAX;
}

static ec_document *ec__shown(ec_app *a) { return a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL; }

static ec_document *ec__by_serial(ec_app *a, uint64_t serial) {
    for (int i = 0; i < a->count; i++)
        if (a->docs[i].serial == serial) return &a->docs[i];
    return NULL;
}

/* the pages of the document shown, made again when what they depend on changed */
static void ec__ensure(ec_app *a, ec_document *d) {
    ec_print *p = &a->print;
    if (p->ready && p->serial == d->serial && p->seq == d->doc.edit_seq && p->wrap == (int)d->view.wrap && p->tab == d->view.tab_size &&
        p->line_numbers == a->show_line_numbers && p->font_size == a->font_size && p->printer_font_size == a->printer_font_size &&
        p->pages_age == p->paper_age && strcmp(p->font_file, a->font_file) == 0 && strcmp(p->printer_font_file, a->printer_font_file) == 0 &&
        strcmp(p->paper_printer, p->printer_name) == 0 && ec__same_prefs(&p->prefs, &a->prefs.print)) return;
    p->ready = ec__sheet_layout(a, &p->sheet, &d->doc, (int)d->view.wrap, d->view.tab_size, a->show_line_numbers,
                                p->printer_name[0] ? p->printer_name : NULL);
    if (!p->ready) return;
    p->serial = d->serial;
    p->seq = d->doc.edit_seq;
    p->wrap = (int)d->view.wrap;
    p->tab = d->view.tab_size;
    p->line_numbers = a->show_line_numbers;
    p->font_size = a->font_size;
    p->printer_font_size = a->printer_font_size;
    p->pages_age = p->paper_age;
    p->prefs = a->prefs.print;
    snprintf(p->font_file, sizeof p->font_file, "%s", a->font_file);
    snprintf(p->printer_font_file, sizeof p->printer_font_file, "%s", a->printer_font_file);
    snprintf(p->paper_printer, sizeof p->paper_printer, "%s", p->printer_name);
    if (p->page >= p->sheet.pages.count) p->page = p->sheet.pages.count > 0 ? p->sheet.pages.count - 1 : 0;
}

void ec_print_open(ec_app *a) {
    ec_print *p = &a->print;
    ec_document *d = ec__shown(a);
    if (!d) return;
    if (p->run.on) { ec_app_statusf(a, "Wait until the document being printed is done."); return; }
    if (!p->listed) {                                 /* the printers, once: the dialog lists them */
        p->listed = true;
        a->printing->printers(ec__take_printer, p);
        p->printer = -1;
        if (p->printer_name[0])                        /* the one the pages were made for last time, when it is still there */
            for (int i = 0; i < p->count; i++)
                if (strcmp(p->names[i], p->printer_name) == 0) p->printer = i;
        if (p->printer < 0) p->printer_name[0] = 0;    /* gone: the default one's paper from now on */
    }
    if (p->count > 0 && p->printer < 0) p->printer = p->is_default >= 0 ? p->is_default : 0;
    ec__ensure(a, d);                                 /* the pages, for how many there are */
    snprintf(p->from, sizeof p->from, "1");
    snprintf(p->to, sizeof p->to, "%d", p->ready ? p->sheet.pages.count : 1);
    snprintf(p->copies, sizeof p->copies, "1");
    p->error[0] = 0;
    p->range = 0;                                     /* all the pages, as the dialog of the system begins */
    p->generation++;
    p->dialog = true;
}

void ec_print_dialog(cui_ctx *ui, ec_app *a) {
    ec_print *p = &a->print;
    ec_document *d = ec__shown(a);
    bool go = false;
    long first = 1, last = 1, copies = 1;
    char note[48];
    int chosen;
    a->dialog_open = true;
    if (!d) { p->dialog = false; return; }
    ec__ensure(a, d);
    chosen = p->printer;
    cui_dialog(ui, "Print", &p->dialog, .width = 440) {
        cui_push_id_int(ui, (int)p->generation);   /* the controls are new each time it opens: as the other dialogs' */
        if (p->count > 0) cui_select(ui, "printer", (const char *const *)p->names, p->count, &p->printer, .label = "Printer", .width = CUI_FILL);
        else cui_label(ui, "No printer is installed: the pages can be seen in the preview, and cannot be printed.");
        if (p->printer != chosen && p->printer >= 0 && p->printer < p->count) {   /* another printer: its paper, and so its pages */
            snprintf(p->printer_name, sizeof p->printer_name, "%s", p->names[p->printer]);
            ec__ensure(a, d);
            if (p->ready) snprintf(p->to, sizeof p->to, "%d", p->sheet.pages.count);
        }
        last = p->ready ? p->sheet.pages.count : 1;
        snprintf(note, sizeof note, "of %ld", last);
        cui_row(ui, .width = CUI_FILL, .gap = 12) {
            cui_radio(ui, "All", &p->range, 0);
            cui_radio(ui, "Selection", &p->range, 1, .disabled = !ec_view_has_sel(&d->view));
            cui_radio(ui, "Pages", &p->range, 2);
        }
        cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
            cui_input(ui, "from", p->from, sizeof p->from, .label = "From", .disabled = p->range != 2, .width = CUI_PX(96));
            cui_input(ui, "to", p->to, sizeof p->to, .label = "To", .disabled = p->range != 2, .width = CUI_PX(96));
            cui_label(ui, note);
        }
        cui_input(ui, "copies", p->copies, sizeof p->copies, .label = "Number of copies", .width = CUI_PX(180));
        if (p->error[0]) cui_text(ui, p->error, .color = CUI_COLOR_DANGER);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Printer Setup") && a->print_setup) p->setup_asked = true;
            if (cui_button(ui, "Cancel")) p->dialog = false;
            if (cui_button(ui, "Print", .variant = CUI_BUTTON_PRIMARY)) go = true;
        }
        cui_pop_id(ui);
    }
    if (!go || !p->dialog) return;
    if (p->range == 2 && (!ec__number(p->from, 1, 1000000, &first) || !ec__number(p->to, 1, 1000000, &last) || first > last)) {
        snprintf(p->error, sizeof p->error, "The pages go from a first page number to a last one.");
        p->dialog = true;
        return;
    }
    if (!ec__number(p->copies, 1, 999, &copies)) {
        snprintf(p->error, sizeof p->error, "The number of copies is from 1 to 999.");
        p->dialog = true;
        return;
    }
    p->error[0] = 0;
    snprintf(p->printer_name, sizeof p->printer_name, "%s", p->printer >= 0 && p->printer < p->count ? p->names[p->printer] : "");
    p->dialog = false;
    ec_print_start(a, a->active, (int)first, (int)last, (int)copies, p->printer_name, p->range == 1);
}

/* --------------------------------------------------------------- the job ---- */

static void ec__run_clear(ec_print_run *r) {
    free(r->part);
    free(r->queue);
    if (r->has_part) ec_doc_free(&r->part_doc);
    ec__sheet_free(&r->sheet);
    memset(r, 0, sizeof *r);
    r->carry.line = (size_t)-1;
}

/* the document whose turn it is: its pages, and the printer's job for them */
static bool ec__run_begin(ec_app *a, ec_print_run *r) {
    ec_document *d = ec__by_serial(a, r->queue[r->queue_i]);
    const ec_doc *text;
    ec_host_print_job job;
    if (!d) return false;                             /* closed in the meantime: nothing to print of it */
    text = &d->doc;
    if (r->part) {                                    /* a selection: it, as a document of its own */
        if (!r->has_part) {
            ec_doc_init(&r->part_doc);
            r->has_part = true;
            if (!ec_doc_set_text(&r->part_doc, r->part, strlen(r->part))) {
                snprintf(r->error, sizeof r->error, "Out of memory.");
                return false;
            }
        }
        text = &r->part_doc;
    }
    snprintf(r->title, sizeof r->title, "%s", d->doc.name ? d->doc.name : "Untitled");
    if (!ec__sheet_layout(a, &r->sheet, text, (int)d->view.wrap, d->view.tab_size, a->show_line_numbers, r->printer[0] ? r->printer : NULL)) {
        snprintf(r->error, sizeof r->error, "The paper of the printer could not be told.");
        return false;
    }
    r->at = r->first - 1;
    if (r->at < 0) r->at = 0;
    if (r->at >= r->sheet.pages.count) r->at = r->sheet.pages.count > 0 ? r->sheet.pages.count - 1 : 0;
    r->last = r->last_page < r->sheet.pages.count ? r->last_page : r->sheet.pages.count;
    if (r->last < r->at) r->last = r->at;
    memset(&job, 0, sizeof job);
    job.printer = r->printer[0] ? r->printer : NULL;
    job.title = r->title;
    job.font_file = ec__font_file(a);
    job.font_size = ec__font_size(a);
    job.copies = r->copies;
    r->job = a->printing->start(&job, r->error, sizeof r->error);
    if (!r->job) return false;
    r->serial = d->serial;
    r->seq = d->doc.edit_seq;
    r->carry.line = (size_t)-1;
    r->documents++;
    return true;
}

static void ec__run_end(ec_app *a, bool cancel) {
    ec_print_run *r = &a->print.run;
    if (r->job) a->printing->end(r->job, cancel || r->failed);
    r->job = NULL;
    r->on = false;
    if (r->has_part) {
        ec_doc_free(&r->part_doc);
        r->has_part = false;
    }
    if (r->error[0]) ec_app_statusf(a, "%s", r->error);
    else if (cancel) ec_app_statusf(a, "Printing was stopped after %d page%s.", r->printed, r->printed == 1 ? "" : "s");
    else if (r->printed)
        ec_app_statusf(a, "%d page%s printed on %s.", r->printed, r->printed == 1 ? "" : "s", r->printer[0] ? r->printer : "the default printer");
    else ec_app_statusf(a, "Nothing to print.");
}

void ec_print_start(ec_app *a, int doc, int first, int last, int copies, const char *printer, bool selection) {
    ec_print *p = &a->print;
    ec_print_run *r = &p->run;
    int count = doc >= 0 ? 1 : a->count;
    if (r->on) { ec_app_statusf(a, "Wait until the document being printed is done."); return; }
    if (count <= 0) { ec_app_statusf(a, "No document is open."); return; }
    ec__run_clear(r);
    r->queue = (uint64_t *)malloc((size_t)count * sizeof *r->queue);
    if (!r->queue) { ec_app_statusf(a, "Out of memory."); return; }
    for (int i = 0; i < count; i++) r->queue[r->queue_n++] = a->docs[doc >= 0 ? doc : i].serial;
    if (selection) {
        ec_document *d = &a->docs[doc];
        size_t from, to;
        if (!ec_view_has_sel(&d->view)) { free(r->queue); memset(r, 0, sizeof *r); r->carry.line = (size_t)-1; ec_app_statusf(a, "Nothing is selected."); return; }
        ec_view_sel(&d->view, &from, &to);
        r->part = ec_doc_slice(&d->doc, from, to);
        if (!r->part) { free(r->queue); memset(r, 0, sizeof *r); r->carry.line = (size_t)-1; ec_app_statusf(a, "Out of memory."); return; }
    }
    r->first = first > 1 ? first : 1;
    r->last_page = last;
    r->copies = copies > 0 ? copies : 1;
    snprintf(r->printer, sizeof r->printer, "%s", printer ? printer : "");
    r->on = true;
    r->cancel = r->failed = false;
}

void ec_print_pending(ec_app *a, cui_ctx *ui) {
    ec_print *p = &a->print;
    ec_print_run *r = &p->run;
    int sent = 0;
    if (p->setup_asked) {
        p->setup_asked = false;
        if (a->print_setup) a->print_setup(a);
        ec_print_setup_done(a);
    }
    if (!r->on) return;
    while (r->on) {
        ec_document *d = r->job ? ec__by_serial(a, r->serial) : NULL;
        ec_host_page page;
        if (r->cancel || r->failed) { ec__run_end(a, r->cancel); return; }
        if (!r->job) {                              /* the document before this one is done, or none began yet: the next one begins */
            if (r->queue_i >= r->queue_n) { ec__run_end(a, false); return; }
            if (!ec__run_begin(a, r)) {             /* nothing came of this one: said, and on to the next */
                if (r->error[0]) { ec_app_statusf(a, "%s", r->error); r->error[0] = 0; }
                r->queue_i++;
            }
            continue;
        }
        if (!d || (!r->part && d->doc.edit_seq != r->seq)) {   /* closed or changed while it was printed */
            snprintf(r->error, sizeof r->error, "The document was closed or changed while it was printed.");
            r->failed = true;
            continue;
        }
        if (r->at >= r->last) {                     /* its pages are all sent */
            a->printing->end(r->job, false);
            r->job = NULL;
            r->queue_i++;
            if (r->has_part) {
                ec_doc_free(&r->part_doc);
                r->has_part = false;
            }
            continue;
        }
        if (!ec__sheet_page(ui, a, &r->sheet, d, r->part ? &r->part_doc : &d->doc, r->at, r->part ? &r->carry : NULL)) {
            snprintf(r->error, sizeof r->error, "Page %d could not be made.", r->at + 1);
            r->failed = true;
            continue;
        }
        memset(&page, 0, sizeof page);
        page.text = r->sheet.text;
        page.count = r->sheet.n;
        for (int k = 0; k < 3; k++) {
            page.header[k] = r->sheet.header.part[k];
            page.footer[k] = r->sheet.footer.part[k];
        }
        page.x0 = r->sheet.x0;
        page.x1 = r->sheet.x1;
        page.header_y = r->sheet.header_y;
        page.footer_y = r->sheet.footer_y;
        page.line_h = r->sheet.line_h;
        page.separate_line = a->prefs.print.separate_line && !a->prefs.print.ignore_header;
        if (!a->printing->page(r->job, &page)) {
            snprintf(r->error, sizeof r->error, "Page %d could not be sent to the printer.", r->at + 1);
            r->failed = true;
            continue;
        }
        r->at++;
        r->printed++;
        if (++sent >= EC_PRINT_STEP) break;
    }
    if (r->on) cui_request_wakeup(ui, 0);           /* the window gets no frames while nothing happens: the next pages ask for them */
}

void ec_print_progress(cui_ctx *ui, ec_app *a) {
    ec_print_run *r = &a->print.run;
    char line[160];
    float done;
    bool open = true;
    if (!r->on) return;
    a->dialog_open = true;
    done = r->last > r->at ? (float)(r->at - r->first + 1) / (float)(r->last - r->first + 1) : 1.0f;
    if (done < 0) done = 0;
    if (done > 1) done = 1;
    snprintf(line, sizeof line, "Printing page %d of %d", r->at + 1 - (r->first - 1), r->last - (r->first - 1));
    if (r->queue_n > 1) snprintf(line + strlen(line), sizeof line - strlen(line), "   (%d of %d documents)", r->queue_i + 1 > r->queue_n ? r->queue_n : r->queue_i + 1, r->queue_n);
    cui_dialog(ui, "Printing", &open, .width = 360) {
        cui_text(ui, r->title);
        cui_progress(ui, done);
        cui_text(ui, line, .color = CUI_COLOR_TEXT_MUTED);
        cui_dialog_footer(ui) { if (cui_button(ui, "Cancel")) r->cancel = true; }
    }
}

void ec_print_setup_done(struct ec_app *a) { a->print.paper_age++; }

void ec_print_app_free(struct ec_app *a) {
    ec_print *p = &a->print;
    if (p->run.on) {
        if (p->run.job) a->printing->end(p->run.job, true);
        p->run.on = false;
        p->run.job = NULL;
    }
    ec__run_clear(&p->run);
    ec__sheet_free(&p->sheet);
    for (int i = 0; i < p->count; i++) free(p->names[i]);
    free(p->names);
    memset(p, 0, sizeof *p);
}

/* ------------------------------------------------------------- the preview ---- */

typedef struct ec_preview_page {
    ec_host_print_text *text;
    size_t n;
    ec_print_text header, footer;
} ec_preview_page;

typedef struct ec_preview_paint {
    ec_app *a;
    ec_preview_page page[2];
    int pages;                    /* how many of the two hold a page */
} ec_preview_paint;

/* the page just made, in the memory of the frame: it is drawn when the frame is */
static bool ec__copy_page(cui_ctx *ui, const ec_sheet *s, ec_preview_page *out) {
    size_t bytes = s->used, head, texts = s->n * sizeof(ec_host_print_text);
    char *block;
    ec_host_print_text *text;
    if (bytes > 0x7ffffffeu || texts > 0x7ffffffeu) return false;
    head = (bytes + 1 + 15) & ~(size_t)15;
    block = (char *)cui_frame_alloc(ui, head + texts);
    if (!block) return false;
    text = (ec_host_print_text *)(block + head);
    memcpy(block, s->bytes, bytes);
    memcpy(text, s->text, texts);
    for (size_t i = 0; i < s->n; i++) text[i].text = block + (size_t)(s->text[i].text - s->bytes);
    out->text = text;
    out->n = s->n;
    out->header = s->header;
    out->footer = s->footer;
    return true;
}

static float ec__least(float v, float least) { return v > least ? v : least; }

static void ec__paint_part(cui_ctx *ui, cui_font font, float size, float x0, float x1, float y, const char part[3][EC_PRINT_PART_MAX], cui_color color) {
    float width = cui_measure_text(ui, font, size, part[1], -1).width;
    if (part[0][0]) cui_draw_text(ui, font, size, (cui_vec2){ x0, y }, color, part[0], -1);
    if (part[1][0]) cui_draw_text(ui, font, size, (cui_vec2){ x0 + (x1 - x0 - width) * 0.5f, y }, color, part[1], -1);
    if (part[2][0])
        cui_draw_text(ui, font, size, (cui_vec2){ x1 - cui_measure_text(ui, font, size, part[2], -1).width, y }, color, part[2], -1);
}

static void ec__paint_preview(cui_ctx *ui, cui_rect rect, void *user) {
    ec_preview_paint *paint = (ec_preview_paint *)user;
    ec_app *a = paint->a;
    ec_print *p = &a->print;
    const ec_sheet *s = &p->sheet;
    const ec_print_prefs *prefs = &p->prefs;
    const float pad = 12, gap = 16, reference = 14;
    float paper_w = s->paper.width, paper_h = s->paper.height, fit, scale, content_w, content_h, advance, size;
    int shown = p->two ? 2 : 1;
    char label[64];
    cui_wheel_region(ui, cui_make_id(ui, "print preview"), rect);
    cui_draw_rect(ui, rect, CUI_CORNERS(0), CUI_COLOR_SURFACE_MUTED);
    if (!p->ready || paper_w <= 0 || paper_h <= 0) {
        cui_draw_text(ui, CUI_FONT_BODY, 13, (cui_vec2){ rect.x + 16, rect.y + 16 }, CUI_COLOR_TEXT_MUTED,
                      "The pages could not be made: the printer did not say what its paper is.", -1);
        return;
    }
    fit = fminf((rect.h - 2 * pad) / paper_h, (rect.w - 2 * pad - (float)(shown - 1) * gap) / ((float)shown * paper_w));
    fit = ec__least(fit, 0.01f);
    scale = fit * powf(1.2f, (float)p->zoom);
    content_w = 2 * pad + (float)shown * paper_w * scale + (float)(shown - 1) * gap;
    content_h = 2 * pad + paper_h * scale;
    p->scroll_x = fminf(ec__least(p->scroll_x, 0), ec__least(content_w - rect.w, 0));
    p->scroll_y = fminf(ec__least(p->scroll_y, 0), ec__least(content_h - rect.h, 0));
    advance = cui_measure_text(ui, a->editor_font, reference, "M", 1).width / reference;   /* a cell of the font, per unit of its size */
    size = advance > 0 ? s->cell_w * scale / advance : 10;
    cui_push_clip(ui, rect);
    for (int k = 0; k < paint->pages; k++) {
        cui_rect page = { rect.x + pad + (float)k * (paper_w * scale + gap) - p->scroll_x, rect.y + pad - p->scroll_y, paper_w * scale, paper_h * scale };
        const ec_preview_page *shown_page = &paint->page[k];
        if (page.x + page.w < rect.x || page.x > rect.x + rect.w || page.y + page.h < rect.y || page.y > rect.y + rect.h) continue;
        cui_draw_rect(ui, page, CUI_CORNERS(2), CUI_RGB(0xffffff));
        if (prefs->draw_margin) {                    /* the margins: thin lines round the text, the header and the footer */
            float left = page.x + s->x0 * scale, right = page.x + s->x1 * scale, top = page.y + s->header_y * scale, bottom = page.y + (s->footer_y + s->line_h) * scale;
            cui_color line = CUI_RGB(0xd4d4d4);
            cui_draw_rect(ui, (cui_rect){ left, top, right - left, 1 }, CUI_CORNERS(0), line);
            cui_draw_rect(ui, (cui_rect){ left, bottom - 1, right - left, 1 }, CUI_CORNERS(0), line);
            cui_draw_rect(ui, (cui_rect){ left, top, 1, bottom - top }, CUI_CORNERS(0), line);
            cui_draw_rect(ui, (cui_rect){ right - 1, top, 1, bottom - top }, CUI_CORNERS(0), line);
        }
        if (prefs->separate_line && !prefs->ignore_header) {
            cui_color line = CUI_RGB(0x909090);
            if (prefs->header[0]) cui_draw_rect(ui, (cui_rect){ page.x + s->x0 * scale, page.y + (s->header_y + s->line_h) * scale - 1, (s->x1 - s->x0) * scale, 1 }, CUI_CORNERS(0), line);
            if (prefs->footer[0]) cui_draw_rect(ui, (cui_rect){ page.x + s->x0 * scale, page.y + s->footer_y * scale, (s->x1 - s->x0) * scale, 1 }, CUI_CORNERS(0), line);
        }
        if (size >= 1.5f) {
            cui_color ink = CUI_RGB(0x404040);
            if (!prefs->ignore_header && prefs->header[0])
                ec__paint_part(ui, a->editor_font, size, page.x + s->x0 * scale, page.x + s->x1 * scale, page.y + s->header_y * scale, shown_page->header.part, ink);
            if (!prefs->ignore_header && prefs->footer[0])
                ec__paint_part(ui, a->editor_font, size, page.x + s->x0 * scale, page.x + s->x1 * scale, page.y + s->footer_y * scale, shown_page->footer.part, ink);
            for (size_t i = 0; i < shown_page->n; i++) {
                const ec_host_print_text *t = &shown_page->text[i];
                cui_color color = t->color == (uint32_t)EC_PRINT_BLACK ? CUI_RGB(0x000000)
                    : CUI_RGB((uint32_t)((t->color & 0xff) << 16 | (t->color & 0xff00) | (t->color >> 16 & 0xff)));
                cui_draw_text(ui, a->editor_font, size, (cui_vec2){ page.x + t->x * scale, page.y + t->y * scale + (s->line_h * scale - size) * 0.5f }, color, t->text, t->len);
            }
        }
    }
    cui_pop_clip(ui);
    snprintf(label, sizeof label, "Page %d of %d", p->page + 1, s->pages.count);
    cui_draw_text(ui, CUI_FONT_BODY, 12, (cui_vec2){ rect.x + rect.w - cui_measure_text(ui, CUI_FONT_BODY, 12, label, -1).width - 12, rect.y + rect.h - 24 },
                  CUI_COLOR_TEXT_SECONDARY, label, -1);
}

bool ec_print_preview_on(const ec_app *a) { return a->print.preview; }

void ec_print_preview_toggle(ec_app *a) {
    ec_print *p = &a->print;
    ec_document *d = ec__shown(a);
    if (p->preview) {
        p->preview = false;
        a->editor_focus_request = true;
        return;
    }
    if (!d) return;
    if (d->hex) { ec_app_statusf(a, "The Hex Viewer shows the document: Print Preview shows the text of it."); return; }
    p->preview = true;
    p->page = 0;
    p->zoom = 0;
    p->scroll_x = p->scroll_y = 0;
    ec__ensure(a, d);
}

void ec_print_preview(cui_ctx *ui, ec_app *a) {
    ec_print *p = &a->print;
    ec_document *d = ec__shown(a);
    ec_preview_paint *paint;
    cui_id id = cui_make_id(ui, "print preview");
    cui_vec2 wheel;
    if (!d) {
        p->preview = false;
        return;
    }
    ec__ensure(a, d);
    memset(&wheel, 0, sizeof wheel);
    if (cui_wheel_take(ui, id, &wheel)) {            /* a page larger than the window is scrolled with the wheel */
        p->scroll_x -= wheel.x * 40;
        p->scroll_y -= wheel.y * 40;
    }
    paint = (ec_preview_paint *)cui_frame_alloc(ui, sizeof *paint);
    if (!paint) return;
    paint->a = a;
    paint->pages = 0;
    if (p->ready)
        for (int k = 0; k < 2; k++) {
            if ((k > 0 && !p->two) || p->page + k >= p->sheet.pages.count) break;
            if (!ec__sheet_page(ui, a, &p->sheet, d, &d->doc, p->page + k, NULL)) break;
            if (!ec__copy_page(ui, &p->sheet, &paint->page[k])) break;
            paint->pages++;
        }
    cui_canvas(ui, "print preview", CUI_FILL, CUI_FILL, ec__paint_preview, paint, sizeof *paint);
}

bool ec_print_preview_key_wants(int key) {
    return key == CUI_KEY_ESCAPE || key == CUI_KEY_PAGE_DOWN || key == CUI_KEY_PAGE_UP || key == CUI_KEY_DOWN || key == CUI_KEY_UP ||
           key == CUI_KEY_RIGHT || key == CUI_KEY_LEFT || key == CUI_KEY_HOME || key == CUI_KEY_END || key == CUI_KEY_ENTER || key == CUI_KEY_SPACE ||
           key == '+' || key == '=' || key == '-' || key == '_';
}

bool ec_print_preview_key(struct ec_app *a, int key) {
    ec_print *p = &a->print;
    int step = p->two ? 2 : 1, count = p->ready ? p->sheet.pages.count : 1;
    if (!p->preview) return false;
    if (key == CUI_KEY_ESCAPE) {
        ec_print_preview_toggle(a);
        return true;
    }
    if (key == CUI_KEY_PAGE_DOWN || key == CUI_KEY_DOWN || key == CUI_KEY_RIGHT || key == CUI_KEY_ENTER || key == CUI_KEY_SPACE) p->page += step;
    else if (key == CUI_KEY_PAGE_UP || key == CUI_KEY_UP || key == CUI_KEY_LEFT) p->page -= step;
    else if (key == CUI_KEY_HOME) p->page = 0;
    else if (key == CUI_KEY_END) p->page = count - 1;
    else if (key == '+' || key == '=') {
        if (p->zoom < EC_PRINT_ZOOM_MOST) p->zoom++;
    } else if (key == '-' || key == '_') {
        if (p->zoom > EC_PRINT_ZOOM_LEAST) p->zoom--;
    } else return false;
    if (p->page > count - step) p->page = count - step;
    if (p->page < 0) p->page = 0;
    p->page -= p->page % step;
    p->scroll_x = p->scroll_y = 0;
    return true;
}

bool ec_print_preview_toolbar(cui_ctx *ui, ec_app *a) {
    ec_print *p = &a->print;
    int count = p->ready ? p->sheet.pages.count : 1;
    if (!p->preview) return false;
    cui_toolbar(ui, "print preview", .style = CUI_TOOLBAR_PLAIN) {
        if (cui_toolbar_button(ui, CUI_ICON_PRINTER, .tooltip = "Print", .shortcut = ec_shortcut_display(a, EC_FILE_PRINT))) ec_app_post_command(EC_FILE_PRINT);
        cui_toolbar_separator(ui);
        if (cui_toolbar_button(ui, CUI_ICON_CHEVRON_LEFT, .tooltip = "Prev Page", .disabled = p->page <= 0)) ec_print_preview_key(a, CUI_KEY_PAGE_UP);
        if (cui_toolbar_button(ui, CUI_ICON_CHEVRON_RIGHT, .tooltip = "Next Page", .disabled = p->page + (p->two ? 2 : 1) >= count))
            ec_print_preview_key(a, CUI_KEY_PAGE_DOWN);
        cui_toolbar_separator(ui);
        if (cui_toolbar_button(ui, CUI_ICON_FILE_TEXT, .label = p->two ? "One Page" : "Two Page", .tooltip = "One Page / Two Page")) p->two = !p->two;
        cui_toolbar_separator(ui);
        if (cui_toolbar_button(ui, CUI_ICON_ZOOM_IN, .tooltip = "Zoom In", .disabled = p->zoom >= EC_PRINT_ZOOM_MOST)) ec_print_preview_key(a, '+');
        if (cui_toolbar_button(ui, CUI_ICON_ZOOM_OUT, .tooltip = "Zoom Out", .disabled = p->zoom <= EC_PRINT_ZOOM_LEAST)) ec_print_preview_key(a, '-');
        cui_toolbar_spacer(ui);
        if (cui_toolbar_button(ui, CUI_ICON_X, .tooltip = "Close", .shortcut = "Esc")) ec_print_preview_key(a, CUI_KEY_ESCAPE);
    }
    return true;
}
