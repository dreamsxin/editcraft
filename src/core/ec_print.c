/* ec_print: see the header. */
#include "core/ec_print.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EC_PRINT_MAX_TAB = 64 };

void ec_print_free(ec_print_pages *p) {
    free(p->row);
    memset(p, 0, sizeof *p);
}

/* a row on the page where there is room for it */
static bool ec__push(ec_print_pages *p, int *page, int *y, size_t line, size_t start, size_t end) {
    ec_print_row *bigger;
    size_t cap;
    if (*y >= p->opts.rows) {                         /* the page is full: the row begins the next one */
        (*page)++;
        *y = 0;
    }
    if (p->n == p->cap) {
        cap = p->cap ? p->cap * 2 : 256;
        if (cap > SIZE_MAX / sizeof *p->row) return false;
        bigger = (ec_print_row *)realloc(p->row, cap * sizeof *bigger);
        if (!bigger) return false;
        p->row = bigger;
        p->cap = cap;
    }
    p->row[p->n].page = *page;
    p->row[p->n].y = *y;
    p->row[p->n].line = line;
    p->row[p->n].start = start;
    p->row[p->n].end = end;
    p->row[p->n].col = p->opts.number;
    p->n++;
    (*y)++;
    return true;
}

/* the text [a,e) of a line, on the rows it takes */
static bool ec__piece(const ec_doc *d, ec_print_pages *p, ec_wrap_rows *rows, size_t line, size_t a, size_t e, int *page, int *y) {
    size_t k;
    if (!p->opts.wrap) return ec__push(p, page, y, line, a, e);
    if (!ec_view_layout_rows(d, a, e, p->opts.cols, p->opts.tab, rows)) return false;
    for (k = 0; k < rows->n; k++)
        if (!ec__push(p, page, y, line, rows->row[k].start, rows->row[k].end)) return false;
    return true;
}

bool ec_print_layout(const ec_doc *d, const ec_print_opts *opts, ec_print_pages *out) {
    ec_wrap_rows rows;
    size_t lines, line;
    int page = 0, y = 0;
    bool ok = true;
    memset(out, 0, sizeof *out);
    memset(&rows, 0, sizeof rows);
    out->opts = *opts;
    out->opts.cols = opts->cols > 0 ? opts->cols : 1;
    out->opts.rows = opts->rows > 0 ? opts->rows : 1;
    out->opts.tab = opts->tab > 0 ? opts->tab : 4;
    if (out->opts.tab > EC_PRINT_MAX_TAB) out->opts.tab = EC_PRINT_MAX_TAB;
    out->opts.number = opts->number > 0 ? opts->number : 0;
    lines = ec_doc_line_count(d);
    for (line = 0; ok && line < lines; line++) {
        size_t a = ec_doc_line_start(d, line), b = ec_doc_line_end(d, line) - (size_t)ec_doc_line_term(d, line), pieces = 0;
        if (line + 1 == lines && a == b && line > 0) break;   /* the empty line after the last line break */
        for (; ok && a <= b; pieces++) {
            size_t e = a;
            while (e < b && ec_doc_char(d, e) != '\f') e++;
            if (e > a) ok = ec__piece(d, out, &rows, line, a, e, &page, &y);
            else if (!pieces && e >= b) ok = ec__push(out, &page, &y, line, a, a);   /* an empty line is a row */
            if (e >= b) break;
            page++;                                   /* a page break: what follows it begins a page */
            y = 0;
            a = e + 1;
        }
    }
    free(rows.row);
    if (!ok) ec_print_free(out);
    else out->count = page + 1;
    return ok;
}

/* ------------------------------------------------------ header and footer ---- */

static void ec__add(char *part, const char *s, size_t n) {
    size_t used = strlen(part);
    if (n > EC_PRINT_PART_MAX - 1 - used) n = EC_PRINT_PART_MAX - 1 - used;
    memcpy(part + used, s, n);
    part[used + n] = 0;
}

static void ec__number(char *part, int n) {
    char text[16];
    snprintf(text, sizeof text, "%d", n);
    ec__add(part, text, strlen(text));
}

/* a part cut at its end is cut after a whole character */
static void ec__whole(char *part) {
    size_t i = 0, n = strlen(part), len;
    while (i < n) {
        len = (size_t)ec_utf8_len((unsigned char)part[i]);
        if (i + len > n) {
            part[i] = 0;
            break;
        }
        i += len;
    }
}

void ec_print_header(const char *text, const ec_print_head *head, ec_print_text *out) {
    char *part[3];
    int at = 1;                                       /* the middle, unless said */
    memset(out, 0, sizeof *out);
    part[0] = out->part[0];
    part[1] = out->part[1];
    part[2] = out->part[2];
    for (; *text; text++) {
        char macro = text[1];
        if (*text != '&' || !macro) {
            ec__add(part[at], text, 1);
            continue;
        }
        switch (macro) {
        case 'f': if (head->name) ec__add(part[at], head->name, strlen(head->name)); break;
        case 'F': if (head->path) ec__add(part[at], head->path, strlen(head->path)); break;
        case 'd': if (head->date) ec__add(part[at], head->date, strlen(head->date)); break;
        case 't': if (head->time) ec__add(part[at], head->time, strlen(head->time)); break;
        case 's': if (head->stamp) ec__add(part[at], head->stamp, strlen(head->stamp)); break;
        case 'p': ec__number(part[at], head->page); break;
        case 'P': ec__number(part[at], head->pages); break;
        case 'L': at = 0; break;
        case 'C': at = 1; break;
        case 'R': at = 2; break;
        case '&': ec__add(part[at], text, 1); break;
        default: ec__add(part[at], text, 2); break;  /* not a macro: as written */
        }
        text++;
    }
    ec__whole(part[0]);
    ec__whole(part[1]);
    ec__whole(part[2]);
}
