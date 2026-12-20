/* The third batch D: File > Print and its relations, Print Preview, and the
 * Print page of the Preferences. The printer is a stand-in: two printers, an
 * A4 page of 96 pixels to the inch with a font of 8 by 16 (the second printer
 * a wider, shorter page), which keeps what it is given as a grid of
 * characters, and can refuse a page. */

enum { FAKE_PAGES_MAX = 64, FAKE_ROWS_MAX = 80, FAKE_COLS_MAX = 160, FAKE_JOBS_MAX = 64 };

static char fake_grid[FAKE_PAGES_MAX][FAKE_ROWS_MAX][FAKE_COLS_MAX];
static struct {
    int pages, jobs, ended, cancelled, failed_at, asked, copies, font_size, colored;
    int job_pages[FAKE_JOBS_MAX];                  /* the pages of each job, in their turn */
    char title[160], printer[64], font[EC_PATH_MAX];
    char header[FAKE_PAGES_MAX][3][EC_PRINT_PART_MAX], footer[FAKE_PAGES_MAX][3][EC_PRINT_PART_MAX];
    bool rules;
} fake;
static int fake_setups;

static void fake_reset(void) {
    memset(&fake, 0, sizeof fake);
    fake.failed_at = -1;
}

static bool fake_count(const char *name, bool is_default, void *user) {
    (void)name;
    (void)is_default;
    (*(int *)user)++;
    return true;
}

static void fake_printers(ec_host_name_fn entry, void *user) {
    entry("Stand-in Printer", true, user);
    entry("Second Printer", false, user);
}

static bool fake_paper(const char *printer, const char *font_file, int size, ec_host_paper *out) {
    memset(out, 0, sizeof *out);
    fake.asked++;
    snprintf(fake.font, sizeof fake.font, "%s", font_file ? font_file : "");
    fake.font_size = size;
    if (printer && strcmp(printer, "Second Printer") == 0) {
        out->width = 1056;
        out->height = 816;
    } else {
        out->width = 794;                              /* A4 */
        out->height = 1123;
    }
    out->dpi = 96;
    out->cell_w = 8;
    out->line_h = 16;
    return true;
}

static void *fake_start(const ec_host_print_job *job, char *error, size_t cap) {
    if (error && cap) error[0] = 0;
    fake.jobs++;
    snprintf(fake.title, sizeof fake.title, "%s", job->title ? job->title : "");
    snprintf(fake.printer, sizeof fake.printer, "%s", job->printer ? job->printer : "");
    fake.copies = job->copies;
    return (void *)(uintptr_t)(0x100u + (unsigned)fake.jobs);   /* a handle that is not NULL */
}

static bool fake_page(void *job, const ec_host_page *page) {
    int n = fake.pages;
    (void)job;
    if (n >= FAKE_PAGES_MAX || n == fake.failed_at) return false;
    memset(fake_grid[n], ' ', sizeof fake_grid[n]);     /* the page begins blank */
    if (fake.jobs - 1 < FAKE_JOBS_MAX) fake.job_pages[fake.jobs - 1]++;
    for (size_t i = 0; i < page->count; i++) {       /* the text laid on the grid of the page, character by character */
        const ec_host_print_text *t = &page->text[i];
        int row = (int)((t->y + 0.5f) / 16), col = (int)((t->x + 0.5f) / 8);
        size_t k = 0;
        while (k < (size_t)t->len) {
            size_t next = ec_utf8_next(t->text, (size_t)t->len, k);
            if (row >= 0 && row < FAKE_ROWS_MAX && col >= 0 && col + (int)(next - k) < FAKE_COLS_MAX) memcpy(&fake_grid[n][row][col], t->text + k, next - k);
            col += t->cells;
            k = next;
        }
        if (t->color) fake.colored++;
    }
    for (int r = 0; r < FAKE_ROWS_MAX; r++) {        /* a row ends after its last letter */
        int c = FAKE_COLS_MAX - 1;
        while (c >= 0 && fake_grid[n][r][c] == ' ') c--;
        fake_grid[n][r][c + 1] = 0;
    }
    for (int k = 0; k < 3; k++) {
        snprintf(fake.header[n][k], sizeof fake.header[n][k], "%s", page->header[k] ? page->header[k] : "");
        snprintf(fake.footer[n][k], sizeof fake.footer[n][k], "%s", page->footer[k] ? page->footer[k] : "");
    }
    fake.rules = fake.rules || page->separate_line;
    fake.pages++;
    return true;
}

static bool fake_end(void *job, bool cancel) {
    (void)job;
    if (cancel) fake.cancelled++;
    else fake.ended++;
    return true;
}

static const ec_host_printing fake_printing = { fake_printers, fake_paper, fake_start, fake_page, fake_end };

static bool on_print_setup(ec_app *a) {
    (void)a;
    fake_setups++;
    return true;
}

/* the text of a row of a page the stand-in was given, without the blanks before it */
static const char *fake_row(int page, int row) {
    const char *s = page >= 0 && page < FAKE_PAGES_MAX && row >= 0 && row < FAKE_ROWS_MAX ? fake_grid[page][row] : "";
    while (*s == ' ') s++;
    return s;
}

/* the first row with text on the page, and the last: -1 when there is none */
static int fake_first_row(int page) {
    for (int row = 0; row < FAKE_ROWS_MAX; row++)
        if (*fake_row(page, row)) return row;
    return -1;
}

static int fake_last_row(int page) {
    for (int row = FAKE_ROWS_MAX - 1; row >= 0; row--)
        if (*fake_row(page, row)) return row;
    return -1;
}

/* the controls of a dialog whose controls are new each time it opens, with the
 * count of openings the other helpers do not know of it */
static void opening_click(const char *dialog, unsigned generation, const char *id) {
    float x = 0, y = 0;
    bool found = control_in(dialog, generation, id, 0, &x, &y);
    CHECK(found);
    if (found) click(x, y);
}

static void opening_field(const char *dialog, unsigned generation, const char *id, const char *value) {
    float x = 0, y = 0;
    bool found = control_in(dialog, generation, id, 0, &x, &y);
    CHECK(found);
    if (found) test_field(x, y, value);
}

/* a radio button (cui_radio) or a check box (cui_checkbox) of such a dialog, by its label */
static void opening_tick(const char *dialog, unsigned generation, const char *label, bool radio, int option) {
    cui_id scope = cui_make_id(ui, dialog) ^ 0xD1A106u;
    cui_rect r;
    cui_push_id_int(ui, (int)scope);
    cui_push_id_int(ui, (int)generation);
    r = cui_get_rect(ui, radio ? ec_hash(&option, sizeof option, cui_make_id(ui, label) ^ 0x4AD10003u) : cui_make_id(ui, label) ^ 0xC0EC0001u);
    cui_pop_id(ui);
    cui_pop_id(ui);
    CHECK(r.w > 0 && r.h > 0);
    if (r.w > 0 && r.h > 0) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

/* how many rows the page has */
static int page_rows(const ec_print_pages *p, int page) {
    int n = 0;
    for (size_t i = 0; i < p->n; i++) n += p->row[i].page == page;
    return n;
}

/* the line the page begins with */
static size_t page_first_line(const ec_print_pages *p, int page) {
    for (size_t i = 0; i < p->n; i++)
        if (p->row[i].page == page && p->row[i].y == 0) return p->row[i].line;
    return (size_t)-1;
}

/* what a line comes out as on the page: its number, a blank cell, and the line */
static const char *numbered(char *out, size_t cap, unsigned long number, const char *line) {
    snprintf(out, cap, "%lu  %s", number, line);
    return out;
}

enum { PRINT_PAGE = 10, TOOLS_PAGE = 9 };   /* the pages of the Preferences Tools and Print Setup open, as its list orders them */

/* whether the Preferences shows a control of the page: by its name, in the dialog's own scope, or in the scope of a number of its own */
static bool prefs_has(const char *id, int scope, cui_id mark) {
    cui_id dialog = cui_make_id(ui, "Preferences") ^ 0xD1A106u;
    cui_rect r;
    cui_push_id_int(ui, (int)dialog);
    if (scope >= 0) cui_push_id_int(ui, scope);
    r = cui_get_rect(ui, cui_make_id(ui, id) ^ mark);
    if (scope >= 0) cui_pop_id(ui);
    cui_pop_id(ui);
    return r.w > 0 && r.h > 0;
}

static void test_printing(void) {
    static const char first_line[] = "line 00001 some words here\r\n";
    static const char broke[] = "before the break\r\n\fafter the break\r\nlast\r\n";
    static const char few[] = "first\r\nsecond\r\nthird\r\n";
    static const char code[] = "int x = \"text\";\r\nreturn 0;\r\n";
    size_t used = 0;
    char *text = (char *)malloc(400000u), long_line[240], want[600], font_file[EC_PATH_MAX];
    const ec_host_printing *real = app.printing;
    bool (*real_setup)(ec_app *) = app.print_setup;
    ec_print_prefs saved = app.prefs.print;
    float printer_size = app.printer_font_size;
    char printer_file[EC_PATH_MAX];
    int tab = -1, active = app.active, pages, n, counted = 0, before = app.count, cols, row;
    bool numbers = app.show_line_numbers;
    size_t first;
    uint64_t serial = 0;
    float x = 0, y = 0;
    cui_rect r;
    snprintf(printer_file, sizeof printer_file, "%s", app.printer_font_file);
    if (!text) { CHECK(false); return; }
    for (int i = 1; i <= 12000; i++)                   /* more pages than go in the frames a click takes: the job can be stopped half way */
        used += (size_t)snprintf(text + used, 64, "line %05d some words here\r\n", i);
    app.printing = &fake_printing;
    app.print_setup = on_print_setup;
    fake_reset();
    fake_setups = 0;
    if (!numbers) run_keyed(EC_VIEW_LINE_NUMBER);     /* the lines are numbered on the pages, as the editor numbers them */

    /* what this machine's own printers say: written for the log, not what is tried here */
    if (real) {
        ec_host_paper paper;
        real->printers(fake_count, &counted);
        if (real->paper(NULL, NULL, 13, &paper))
            printf("printer probe: %d printers; the default one's paper %.0f x %.0f pixels at %.0f dpi, a cell %.1f x %.1f\n", counted, paper.width, paper.height,
                   paper.dpi, paper.cell_w, paper.line_h);
        else printf("printer probe: %d printers; the default one's paper could not be told\n", counted);
    }

    /* Print Preview: the pages in place of the text, and their keys are the preview's */
    if (!ec_app_open_text(&app, "print.txt", text, 85 * (sizeof first_line - 1))) { CHECK(false); goto restore; }   /* 85 whole lines */
    tab = app.active;
    serial = shown()->serial;
    run(3);
    run_keyed(EC_FILE_PRINT_PREVIEW);
    CHECK(app.print.preview && app.print.ready && app.print.page == 0 && app.print.zoom == 0 && !app.print.two);
    pages = app.print.sheet.pages.count;
    CHECK(pages == 2 && page_rows(&app.print.sheet.pages, 0) > 10 && shown()->serial == serial);
    run(2);
    shot("94-print-preview");
    n = (int)shown()->doc.len;
    type("x");                                         /* nothing reaches the text while the pages are shown */
    CHECK((int)shown()->doc.len == n && !app.editor_focused);
    key(CUI_KEY_PAGE_DOWN, 0);
    CHECK(app.print.page == 1);
    key(CUI_KEY_END, 0);
    CHECK(app.print.page == pages - 1);
    key(CUI_KEY_HOME, 0);
    CHECK(app.print.page == 0);
    key('+', 0);
    CHECK(app.print.zoom == 1);
    key(CUI_KEY_PAGE_DOWN, 0);                         /* another page is shown from its top left corner */
    CHECK(app.print.page == 1 && app.print.scroll_x == 0 && app.print.scroll_y == 0);
    key('-', 0);
    CHECK(app.print.zoom == 0);
    key(CUI_KEY_ESCAPE, 0);
    CHECK(!app.print.preview);
    run(2);
    CHECK(app.editor_focused);

    /* two pages at a time, from the toolbar of the preview */
    run_keyed(EC_FILE_PRINT_PREVIEW);
    if (p1_scoped_rect("print preview", "Two Page", &r)) {
        click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        run(2);
    } else CHECK(false);
    CHECK(app.print.two && app.print.page == 0);
    shot("95-print-preview-two");
    if (p1_scoped_rect("print preview", "One Page", &r)) {
        click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        run(2);
    } else CHECK(false);
    CHECK(!app.print.two);
    key(CUI_KEY_ESCAPE, 0);
    run(1);
    CHECK(!app.print.preview);

    /* the Print dialog: the printers; Cancel prints nothing */
    run_keyed(EC_FILE_PRINT);
    CHECK(app.print.dialog && app.dialog_open && app.print.count == 2 && app.print.is_default == 0 && app.print.printer == 0);
    run(2);
    shot("96-print-dialog");
    opening_click("Print", app.print.generation, "Cancel");
    run(2);
    CHECK(!app.print.dialog && fake.jobs == 0 && fake.pages == 0);

    /* the range and the copies: the second page, twice, on the printer chosen in the list */
    run_keyed(EC_FILE_PRINT);
    n = (int)app.print.generation;
    opening_tick("Print", (unsigned)n, "Pages", true, 2);
    run(1);
    CHECK(app.print.range == 2);
    opening_field("Print", (unsigned)n, "from", "2");
    opening_field("Print", (unsigned)n, "to", "2");
    opening_field("Print", (unsigned)n, "copies", "2");
    run(1);
    opening_click("Print", (unsigned)n, "Print");
    run(3);
    CHECK(!app.print.dialog && !app.print.run.on);
    CHECK(fake.jobs == 1 && fake.pages == 1 && fake.copies == 2 && fake.ended == 1 && fake.cancelled == 0);
    CHECK(fake.font_size == (int)(app.font_size + 0.5f) && strcmp(fake.font, app.font_file) == 0);   /* the screen font, mirrored */
    first = page_first_line(&app.print.sheet.pages, 1);
    snprintf(want, sizeof want, "line %05lu some words here", (unsigned long)(first + 1));
    row = fake_first_row(0);
    CHECK(row >= 0 && strcmp(fake_row(0, row), numbered(long_line, sizeof long_line, (unsigned long)(first + 1), want)) == 0);   /* the page the range asks for, with its line's number */
    CHECK(strcmp(app.status, "1 page printed on Stand-in Printer.") == 0 && strcmp(fake.title, "print.txt") == 0 && strcmp(fake.printer, "Stand-in Printer") == 0);

    /* a range that is not one: said under the fields, and the dialog stays */
    fake_reset();
    run_keyed(EC_FILE_PRINT);
    n = (int)app.print.generation;
    opening_tick("Print", (unsigned)n, "Pages", true, 2);
    opening_field("Print", (unsigned)n, "from", "5");
    opening_field("Print", (unsigned)n, "to", "2");
    opening_click("Print", (unsigned)n, "Print");
    run(2);
    CHECK(app.print.dialog && strcmp(app.print.error, "The pages go from a first page number to a last one.") == 0 && fake.jobs == 0);
    opening_click("Print", (unsigned)n, "Cancel");
    run(2);
    CHECK(!app.print.dialog);

    /* another printer: its paper, and its name in what is said (the list opens with a click, and the keys choose) */
    run_keyed(EC_FILE_PRINT);
    n = (int)app.print.generation;
    if (control_in("Print", (unsigned)n, "printer", 0, &x, &y)) {
        click(x, y);
        run(2);
        key(CUI_KEY_DOWN, 0);
        key(CUI_KEY_ENTER, 0);
        run(2);
    } else CHECK(false);
    CHECK(app.print.printer == 1 && app.print.dialog && app.print.ready);
    CHECK(app.print.range == 0 && atoi(app.print.to) == app.print.sheet.pages.count && app.print.sheet.pages.count != pages);   /* its paper: the last page is another number, and All is chosen as the dialog opens */
    opening_click("Print", (unsigned)n, "Print");
    run(3);
    CHECK(fake.jobs == 1 && strcmp(fake.printer, "Second Printer") == 0 && fake.pages > pages);   /* its page is shorter: the document takes more of them */
    snprintf(want, sizeof want, "%d pages printed on Second Printer.", fake.pages);
    CHECK(strcmp(app.status, want) == 0);
    app.print.printer = 0;
    app.print.printer_name[0] = 0;
    app.print.ready = false;

    /* Print Direct: every page, without the dialog, as the preview shows them for the default printer */
    run_keyed(EC_FILE_PRINT_PREVIEW);
    CHECK(app.print.preview && app.print.sheet.pages.count == pages);
    first = page_first_line(&app.print.sheet.pages, 1);
    key(CUI_KEY_ESCAPE, 0);
    run(1);
    fake_reset();
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(!app.print.dialog && !app.print.run.on && fake.jobs == 1 && fake.ended == 1);
    CHECK(fake.pages == 2 && fake.pages == fake.job_pages[0] && fake.printer[0] == 0);
    row = fake_first_row(0);
    CHECK(row >= 0 && strcmp(fake_row(0, row), numbered(long_line, sizeof long_line, 1, "line 00001 some words here")) == 0 && fake_last_row(0) > row + 50);
    snprintf(want, sizeof want, "line %05lu some words here", (unsigned long)(first + 1));
    CHECK(strcmp(fake_row(1, fake_first_row(1)), numbered(long_line, sizeof long_line, (unsigned long)(first + 1), want)) == 0);   /* the page the preview begins with */
    CHECK(strcmp(fake_row(1, fake_last_row(1)), numbered(long_line, sizeof long_line, 85, "line 00085 some words here")) == 0);
    CHECK(strcmp(app.status, "2 pages printed on the default printer.") == 0);

    /* the job goes a few pages at a time, the Printing dialog says how far it is, and Cancel stops it */
    fake_reset();
    if (!ec_app_open_text(&app, "long.txt", text, used)) { CHECK(false); goto restore; }
    run(3);
    run_keyed(EC_FILE_PRINT_DIRECT);
    CHECK(app.print.run.on && fake.pages > 0 && fake.pages < 16);
    n = fake.pages;
    run(1);
    CHECK(app.print.run.on && fake.pages == 2 * n && app.dialog_open);   /* as many again in a frame */
    shot("97-printing");
    n = fake.pages;
    plain_click("Printing", "Cancel");
    run(2);
    CHECK(!app.print.run.on && fake.cancelled == 1 && fake.ended == 0 && fake.pages >= n && fake.pages < 100);
    CHECK(status_has("Printing was stopped after"));
    clip_advanced_close(shown()->serial);
    ec_app_activate(&app, tab);
    run(2);

    /* a page the printer refuses: said, and the job is ended as stopped */
    fake_reset();
    fake.failed_at = 1;
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(!app.print.run.on && fake.pages == 1 && fake.cancelled == 1 && status_has("Page 2 could not be sent to the printer."));

    /* Print All: the documents one after the other, in the order of their tabs */
    if (!ec_app_open_text(&app, "small.txt", few, sizeof few - 1)) { CHECK(false); goto restore; }
    run(3);
    fake_reset();
    run_keyed(EC_FILE_PRINT_ALL);
    run(4);
    CHECK(!app.print.run.on && fake.jobs == app.count && fake.ended == fake.jobs);
    CHECK(fake.jobs >= 2 && fake.job_pages[fake.jobs - 2] == 2 && fake.job_pages[fake.jobs - 1] == 1);   /* print.txt, then small.txt; what was open before them came first */
    CHECK(fake.pages >= 3 && strcmp(fake_row(fake.pages - 1, fake_first_row(fake.pages - 1)), "1  first") == 0);
    CHECK(strcmp(fake_row(fake.pages - 1, fake_last_row(fake.pages - 1)), "3  third") == 0);
    snprintf(want, sizeof want, "%d pages printed on the default printer.", fake.pages);
    CHECK(strcmp(app.status, want) == 0 && strcmp(fake.title, "small.txt") == 0);

    /* the selection, not the whole document */
    fake_reset();
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_DOWN, CUI_MOD_SHIFT);
    CHECK(ec_view_has_sel(&shown()->view));
    run_keyed(EC_FILE_PRINT);
    n = (int)app.print.generation;
    opening_tick("Print", (unsigned)n, "Selection", true, 1);
    run(1);
    CHECK(app.print.range == 1);
    opening_click("Print", (unsigned)n, "Print");
    run(3);
    row = fake_first_row(0);
    CHECK(fake.jobs == 1 && fake.pages == 1 && row >= 0);
    CHECK(row >= 0 && strcmp(fake_row(0, row), "1  second") == 0 && fake_last_row(0) == row);   /* the one line that was selected, and nothing more */
    key(CUI_KEY_END, 0);

    /* a page break in the text: a new page where it is */
    fake_reset();
    if (!ec_app_open_text(&app, "broke.txt", broke, sizeof broke - 1)) { CHECK(false); goto restore; }
    run(3);
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(fake.pages == 2);
    CHECK(strcmp(fake_row(0, fake_first_row(0)), "1  before the break") == 0 && strcmp(fake_row(1, fake_first_row(1)), "2  after the break") == 0);
    CHECK(strcmp(fake_row(1, fake_last_row(1)), "3  last") == 0);

    /* the header and the footer: their macros, the beginning page number, and the lines between them and the text */
    fake_reset();
    snprintf(app.prefs.print.header, sizeof app.prefs.print.header, "&L&f&CPage &p of &P");
    app.prefs.print.separate_line = true;
    app.prefs.print.first_page = 5;
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(fake.pages == 2 && fake.rules);
    CHECK(strcmp(fake.header[0][0], "broke.txt") == 0 && strcmp(fake.header[0][1], "Page 5 of 6") == 0 && fake.header[0][2][0] == 0);
    CHECK(strcmp(fake.footer[0][0], "broke.txt") == 0 && fake.footer[0][1][0] == 0 && strcmp(fake.footer[0][2], "5 / 6") == 0);
    CHECK(strcmp(fake.header[1][1], "Page 6 of 6") == 0 && strcmp(fake.footer[1][2], "6 / 6") == 0);
    snprintf(app.prefs.print.header, sizeof app.prefs.print.header, "&d &t");
    fake_reset();
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(fake.header[0][0][0] == 0 && fake.header[0][1][0] && fake.header[0][2][0] == 0);   /* the date and the time, in the middle */
    app.prefs.print.ignore_header = true;
    fake_reset();
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(fake.pages == 2 && fake.header[0][0][0] == 0 && fake.header[0][1][0] == 0 && fake.footer[0][2][0] == 0 && !fake.rules);
    app.prefs.print = saved;
    app.prefs.print.ignore_header = true;              /* what follows is clearer without a footer */

    /* a long line: cut at the edge of the page, or wrapped when that is asked for; the numbers can be left out */
    memset(long_line, 'a', 200);
    long_line[200] = 0;
    snprintf(want, sizeof want, "%s\r\nshort\r\n", long_line);
    if (!ec_app_open_text(&app, "wrap.txt", want, strlen(want))) { CHECK(false); goto restore; }
    run(3);
    run_keyed(EC_FILE_PRINT_PREVIEW);
    cols = app.print.sheet.pages.opts.cols;
    CHECK(app.print.sheet.pages.count == 1 && page_rows(&app.print.sheet.pages, 0) == 2);   /* the line as one row, and short: the empty line the text ends with has no row */
    app.prefs.print.always_wrap = true;
    app.print.ready = false;
    run(2);
    n = (200 + cols - 1) / cols + 1;                   /* the long line in rows of cols letters, and the short line */
    CHECK(app.print.sheet.pages.opts.wrap && page_rows(&app.print.sheet.pages, 0) == n);
    app.prefs.print.hide_numbers = true;
    app.print.ready = false;
    run(2);
    CHECK(app.print.sheet.number == 0 && page_rows(&app.print.sheet.pages, 0) == n);
    key(CUI_KEY_ESCAPE, 0);
    run(1);
    CHECK(!app.print.preview);
    app.prefs.print.hide_numbers = false;
    app.print.ready = false;
    fake_reset();
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    row = fake_first_row(0);
    CHECK(fake.pages == 1 && row >= 0 && strncmp(fake_row(0, row), "1  ", 3) == 0 && strlen(fake_row(0, row)) == 3 + (size_t)cols);   /* the first row: its number, and cols letters of the line */
    CHECK(row >= 0 && strspn(fake_row(0, row) + 3, "a") == (size_t)cols && strlen(fake_row(0, row + 1)) == (size_t)cols);   /* the rows after it go on with the line, without a number */
    CHECK(strcmp(fake_row(0, row + n - 1), "2  short") == 0 && fake_last_row(0) == row + n - 1);
    app.prefs.print.always_wrap = false;
    app.print.ready = false;
    fake_reset();
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(fake.pages == 1 && fake_last_row(0) == row + 1 && strncmp(fake_row(0, fake_last_row(0)), "2  short", 8) == 0);

    /* the colours of the syntax go to the printer, unless they are ignored (the numbers of the lines are grey either way) */
    fake_reset();
    if (!ec_app_open_text(&app, "colour.c", code, sizeof code - 1)) { CHECK(false); goto restore; }
    run(3);
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(fake.pages == 1 && fake.colored > 2);
    fake_reset();
    app.prefs.print.ignore_color = true;
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(fake.pages == 1 && fake.colored == 2);
    app.prefs.print.ignore_color = false;

    /* Mirror Screen Font, and the printer's own font */
    CHECK(app.prefs.print.mirror);
    run_keyed(EC_VIEW_PRINTER_MIRROR);
    CHECK(!app.prefs.print.mirror && status_has("Printer font mirrors screen font: off"));
    fake_reset();
    app.printer_font_size = 20;
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(fake.asked > 0 && fake.font_size == 20 && fake.font[0] == 0 && fake.pages == 1);
    run_keyed(EC_VIEW_PRINTER_FONT);
    CHECK(app.fonts.open && app.fonts.printer && app.dialog_open && app.fonts.count >= 1);
    run(2);
    shot("98-set-printer-font");
    for (n = 0; n < app.fonts.count; n++) if (ec_host_exists(app.fonts.items[n].path)) break;   /* a font whose file is there: an earlier test points the first one's at a file that is gone */
    font_file[0] = 0;
    if (n < app.fonts.count) {
        snprintf(font_file, sizeof font_file, "%s", app.fonts.items[n].path);   /* the file chosen, written down before the dialog goes */
        if (control_in("Set Printer Font", app.fonts.generation, app.fonts.items[n].family, 0x115E0008u, &x, &y)) {
            click(x, y);
            run(14);                                   /* its font is loaded for the sample */
            CHECK(app.fonts.sel == n + 1 && app.fonts.items[n].loaded >= 0);
            opening_field("Set Printer Font", app.fonts.generation, "size", "16");
            run(1);
            opening_click("Set Printer Font", app.fonts.generation, "OK");
            run(3);
        } else CHECK(false);
    }
    CHECK(!app.fonts.open && font_file[0] && strcmp(app.printer_font_file, font_file) == 0);
    CHECK(app.printer_font_size == 16 && !app.prefs.print.mirror && status_has("Mirror Screen Font is off"));
    fake_reset();
    run_keyed(EC_FILE_PRINT_DIRECT);
    run(3);
    CHECK(fake.font_size == 16 && strcmp(fake.font, app.printer_font_file) == 0);
    run_keyed(EC_VIEW_PRINTER_MIRROR);
    CHECK(app.prefs.print.mirror);

    /* the list of pages: each name shows its own page (User tools sends on to the dialog of the user tools; Tools is the page of the browser).
     * The rectangle of a control that is not made any more stays to be found for a while (the library drops it when it
     * collects: after 30 frames, or 300 for one that keeps text): the pages are left that long before what is gone is looked for */
    run_keyed(EC_TOOLS_PREFERENCES);
    run(2);
    preferences_control("User tools", NULL, 0, 0x4A570005u, NULL);
    CHECK(app.preferences.open && app.preferences.page == PRINT_PAGE - 2 && prefs_has("Configure User Tools", -1, 0));
    preferences_control("Tools", NULL, 0, 0x4A570005u, NULL);
    run(370);
    CHECK(app.preferences.page == TOOLS_PAGE && prefs_has("browser location", 1, 0) && !prefs_has("Configure User Tools", -1, 0));
    preferences_control("User tools", NULL, 0, 0x4A570005u, NULL);
    run(370);
    CHECK(app.preferences.page == PRINT_PAGE - 2 && prefs_has("Configure User Tools", -1, 0) && !prefs_has("browser location", 1, 0));
    preferences_control("Print", NULL, 0, 0x4A570005u, NULL);
    CHECK(app.preferences.page == PRINT_PAGE && control_in("Preferences", app.preferences.print_generation, "left margin", 0, &x, &y));
    plain_click("Preferences", "Cancel");
    run(2);
    CHECK(!app.preferences.open);

    /* Print Setup is the Print page of the Preferences; its numbers go into the page's settings */
    run_keyed(EC_FILE_PRINT_SETUP);
    CHECK(app.preferences.open && app.preferences.page == PRINT_PAGE);
    run(2);
    shot("99-preferences-print");
    n = (int)app.preferences.print_generation;
    opening_field("Preferences", (unsigned)n, "left margin", "25");
    opening_field("Preferences", (unsigned)n, "beginning page number", "3");
    run(1);
    plain_click("Preferences", "OK");
    run(2);
    CHECK(!app.preferences.open && app.prefs.print.margin[EC_PRINT_MARGIN_LEFT] == 25 && app.prefs.print.first_page == 3);
    run_keyed(EC_FILE_PRINT_SETUP);
    n = (int)app.preferences.print_generation;
    opening_field("Preferences", (unsigned)n, "top margin", "wide");
    run(1);
    plain_click("Preferences", "OK");
    run(2);
    CHECK(app.preferences.open && app.preferences.page == PRINT_PAGE);
    CHECK(strcmp(app.preferences.print_error, "The top margin is a number of millimetres from 0 to 100.") == 0);
    run(4);
    if (control_in("Preferences", (unsigned)n, "beginning page number", 0, &x, &y)) {   /* the page is a scroll area: the wheel over it brings its end into view */
        mouse(x, y, 1);
        cui_input_scroll(ui, 0, -20);
        run(2);
    } else CHECK(false);
    opening_click("Preferences", (unsigned)n, "Printer Setup");   /* the system's dialog comes when the next frame begins */
    run(2);
    CHECK(fake_setups == 1 && app.preferences.open);
    plain_click("Preferences", "Cancel");
    run(2);
    CHECK(!app.preferences.open);

    /* the settings are kept with the session */
    app.prefs.print.ignore_header = false;
    app.prefs.print.mirror = false;
    if (ec_session_save(&app)) {
        ec_app *reopened = calloc(1, sizeof *reopened);
        CHECK(reopened != NULL);
        if (reopened) {
            ec_app_init(reopened, config);
            ec_session_load(reopened);
            CHECK(reopened->prefs.print.margin[0] == 25 && reopened->prefs.print.first_page == 3 && !reopened->prefs.print.mirror);
            CHECK(reopened->printer_font_size == 16 && strcmp(reopened->printer_font_file, app.printer_font_file) == 0);
            ec_app_free(reopened);
            free(reopened);
        }
    } else CHECK(false);

restore:
    app.print.run.cancel = true;                       /* what is still printing is stopped, with the stand-in still in place */
    run(2);
    app.fonts.open = false;
    app.preferences.open = false;
    app.print.dialog = false;
    app.print.preview = false;
    app.prefs.print = saved;
    app.printer_font_size = printer_size;
    snprintf(app.printer_font_file, sizeof app.printer_font_file, "%s", printer_file);
    app.print.ready = false;
    app.print.printer_name[0] = 0;
    app.print.printer = 0;
    app.printing = real;
    app.print_setup = real_setup;
    free(text);
    while (app.count > before) clip_advanced_close(app.docs[app.count - 1].serial);   /* what this test opened */
    if (numbers != app.show_line_numbers) run_keyed(EC_VIEW_LINE_NUMBER);
    unbind_key();
    if (app.count > 0) ec_app_activate(&app, active >= 0 && active < app.count ? active : app.count - 1);
    run(2);
}
