/* ec_print: File > Print, Print Preview, Print Direct and Print All, and the
 * Print page of the Preferences. The pages are laid out by the core for the
 * grid the printer gives (the font's cell and line, the paper and the
 * margins); the same pages are what the preview shows and what the printer
 * gets, a page at a time, so that the Printing dialog can say how far the job
 * is and stop it. */
#ifndef EC_APP_PRINT_H
#define EC_APP_PRINT_H

#include "app/host.h"
#include "app/preferences.h"
#include "core/ec_print.h"
#include "core/ec_view.h"

#include <cui/cui.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ec_app;
struct cui_ctx;
struct ec_document;

/* the margins of the Print page, in the order the dialog lists them */
enum { EC_PRINT_MARGIN_LEFT = 0, EC_PRINT_MARGIN_RIGHT, EC_PRINT_MARGIN_TOP, EC_PRINT_MARGIN_BOTTOM };

/* The pages of one text on one printer, and what one page holds when it is
 * drawn or printed: the text as UTF-8 in `bytes`, and where each stretch of
 * it goes. */
typedef struct ec_sheet {
    ec_print_pages pages;        /* the rows, by page */
    ec_host_paper paper;
    float x0, y0, x1, y1;        /* where the text goes on the page, in the printer's pixels */
    float header_y, footer_y;    /* the top of the line the header and the footer take, when they take one */
    float cell_w, line_h;
    int number;                  /* the cells the line numbers take at the start of a row; 0 without them */
    char *bytes;
    size_t used, cap;
    ec_host_print_text *text;
    size_t n, room;
    ec_print_text header, footer;   /* of the page that was made last */
} ec_sheet;

/* the syntax state at the start of a line, for text that is not the whole
 * document the lexer remembers (a selection) */
typedef struct ec_carry {
    ec_lex_state state;
    size_t line;                 /* the line the state is for; (size_t)-1: none yet */
} ec_carry;

/* a job: the pages of one document, or of the documents Print All asked for,
 * one after the other */
typedef struct ec_print_run {
    bool on, cancel, failed;
    void *job;                   /* the printer's job for the document being printed; NULL between two documents */
    int at, last;                /* the page that goes next (from 0), and the one after the last */
    int first, last_page, copies;
    int printed;                 /* the pages that were sent (the self-test's stand-in counts them) */
    uint64_t serial, seq;        /* the document, and its revision when its job began */
    char *part;                  /* the selection that is printed instead of the whole document */
    ec_doc part_doc;             /* it, as a document the pages are laid out for */
    bool has_part;
    ec_carry carry;
    char printer[256], title[160], error[160];
    uint64_t *queue;             /* the documents, by their serials, in the order of their tabs */
    int queue_n, queue_i, documents;
    ec_sheet sheet;
} ec_print_run;

typedef struct ec_print {
    /* the Print dialog */
    bool dialog, setup_asked;
    int printer;                 /* the printer chosen there, as the list gives it: -1 is the default one */
    int range;                   /* 0: All; 1: Selection; 2: Pages */
    char from[8], to[8], copies[8];
    char error[96];
    unsigned generation;         /* counts the openings: the controls of the dialog are new each time */
    char **names;                /* the printers, as the host names them */
    int count, is_default;       /* and which of them is the default one (-1: none) */
    bool listed;
    char printer_name[256];      /* the one the pages are made for; empty: the default one */
    /* the pages of the document shown, with what they were made from: made
     * again when any of it changes */
    uint64_t serial, seq;
    int wrap, tab;
    bool line_numbers, ready;
    float font_size, printer_font_size;
    unsigned paper_age;          /* counts what Printer Setup chose: the pages are made again */
    unsigned pages_age;          /* the age the pages were made for */
    ec_print_prefs prefs;
    char font_file[EC_PATH_MAX], printer_font_file[EC_PATH_MAX], paper_printer[256];
    ec_sheet sheet;
    /* the preview */
    bool preview;
    int page;                    /* the first page that shows, from 0 */
    bool two;
    int zoom;                    /* 0: a page is as high as the window; a step up or down is a fifth larger or smaller */
    float scroll_x, scroll_y;    /* what is scrolled off the top left of the window, in window pixels */
    ec_print_run run;
} ec_print;

/* What Preferences starts with when nothing was saved. */
void ec_print_prefs_defaults(ec_print_prefs *p);
/* The margins and the page number are numbers in range, and the header and
 * the footer are one line: else `error` says what is wrong. */
bool ec_print_prefs_valid(const ec_print_prefs *p, char *error, size_t cap);

/* File > Print: the dialog. */
void ec_print_open(struct ec_app *a);
void ec_print_dialog(struct cui_ctx *ui, struct ec_app *a);
/* File > Print Preview: the preview comes in place of the document, or goes. */
void ec_print_preview_toggle(struct ec_app *a);
bool ec_print_preview_on(const struct ec_app *a);
/* The Print Preview toolbar, in place of the others; false when the preview is not shown. */
bool ec_print_preview_toolbar(struct cui_ctx *ui, struct ec_app *a);
/* The pages, in place of the editor. */
void ec_print_preview(struct cui_ctx *ui, struct ec_app *a);
/* A key of the preview (it has the keyboard): true when the preview takes it.
 * ...The input hook asks the first of these: it runs nothing. */
bool ec_print_preview_key_wants(int key);
bool ec_print_preview_key(struct ec_app *a, int key);

/* Prints the pages `first` to `last` (from 1) of the document `doc`, or of
 * every open document (doc < 0: Print All), `copies` times, on `printer`
 * (NULL: the default one); `selection`: the selection of the document, not
 * the whole of it. The Printing dialog shows while it goes. */
void ec_print_start(struct ec_app *a, int doc, int first, int last, int copies, const char *printer, bool selection);
/* The start of a frame: Printer Setup that was asked for, and the next pages
 * of a job go to the printer. */
void ec_print_pending(struct ec_app *a, struct cui_ctx *ui);
/* The Printing dialog: the page that is being sent, and Cancel. */
void ec_print_progress(struct cui_ctx *ui, struct ec_app *a);
/* What Printer Setup chose counts from now on: the pages are made again. */
void ec_print_setup_done(struct ec_app *a);
void ec_print_app_free(struct ec_app *a);

#endif
