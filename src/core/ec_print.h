/* ec_print: the pages a document is printed on, and the text of a header and
 * a footer with its macros put in. The rows are told in the text's columns
 * and the pages in rows; how wide a column and how high a row are on paper is
 * the caller's (the printer's), so the same pages serve the preview and the
 * printer. Pure C99: no CUI, no platform. */
#ifndef EC_PRINT_H
#define EC_PRINT_H

#include "core/ec_doc.h"
#include "core/ec_view.h"

#include <stdbool.h>
#include <stddef.h>

/* what a page holds */
typedef struct ec_print_opts {
    int cols;              /* cells in a row of text, after the place of the line numbers; 1 when less */
    int rows;              /* rows of text on a page; 1 when less */
    int tab;               /* a tab stops at every so many cells (at most 64); 4 when less than 1 */
    int number;            /* the cells the number of a line takes at the start of its rows; 0: none */
    bool wrap;             /* a long line is laid out on several rows, as Document > Word-wrap does; else one row, cut at the edge */
} ec_print_opts;

/* a row of text on a page: the bytes [start,end) of the document's `line`,
 * from the cell `col` of the row */
typedef struct ec_print_row {
    int page;              /* from 0 */
    int y;                 /* its row on the page, from 0 */
    size_t line;           /* its line in the document, from 0 */
    size_t start, end;
    int col;
} ec_print_row;

typedef struct ec_print_pages {
    ec_print_opts opts;    /* what was asked for, within the limits above */
    ec_print_row *row;     /* in the order they are printed */
    size_t n, cap;
    int count;             /* the pages */
} ec_print_pages;

void ec_print_free(ec_print_pages *p);
/* The document as pages. Every line begins a row; a page break (ASCII 12)
 * ends the page where it is, and what follows it on the line begins the next
 * page. A page break that begins a line takes no row. The empty line after the
 * last line break is not printed. False when the rows could not be made:
 * `out` is empty then. */
bool ec_print_layout(const ec_doc *d, const ec_print_opts *opts, ec_print_pages *out);

/* what the macros of a header and a footer stand for */
typedef struct ec_print_head {
    const char *name;      /* &f: the file's name, without its path */
    const char *path;      /* &F: with it */
    const char *date;      /* &d */
    const char *time;      /* &t */
    const char *stamp;     /* &s: when the file was last written */
    int page, pages;       /* &p, &P */
} ec_print_head;

#define EC_PRINT_PART_MAX 160

/* a header or a footer as three parts, each printed on one line: from the
 * left, the middle and the right of the page */
typedef struct ec_print_text { char part[3][EC_PRINT_PART_MAX]; } ec_print_text;

/* `text` with its macros put in. &L, &C and &R say which part what follows
 * goes to (the middle one unless said); &f &F &p &P &d &t &s are the file's;
 * && is an ampersand; an ampersand before anything else is printed as it is.
 * A part too long for its place is cut after a whole character. */
void ec_print_header(const char *text, const ec_print_head *head, ec_print_text *out);

#endif
