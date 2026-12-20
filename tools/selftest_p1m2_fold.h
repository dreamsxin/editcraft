/* The fourth batch A: View > Code Folding. The blocks are by the indentation of the lines: a line
 * whose next line that is not blank is more indented begins one, and a fold on it hides the lines
 * of the block. The caret, the rows and the scrolling pass over the lines that are hidden. */

static size_t fold_line(const char *text, const char *part) {
    ec_document *d = shown();
    return d ? ec_doc_line_of(&d->doc, (size_t)(strstr(text, part) - text)) : 0;
}

static bool fold_hidden(const ec_view *v, size_t line) { return ec_fold_hidden(ec_fold_view(v), v->doc, line); }

static size_t fold_count(void) {
    ec_document *d = shown();
    return d ? ec_doc_fold_count(&d->doc) : 0;
}

/* the point at a row from the top of the editor and `col` cells into the text; a `col` below 0 is
 * the strip at the left of the gutter, where the fold boxes are */
static bool fold_point(float row, float col, cui_vec2 *point) {
    cui_rect r;
    ec_document *d = shown();
    float cell, line, gutter;
    size_t n;
    int digits = 1;
    if (!d || !clip_advanced_rect(app.editor_id, &r)) return false;
    cell = cui_measure_text(ui, app.editor_font, app.font_size, "M", 1).width;
    line = (float)d->view.m.line_h;
    for (n = ec_doc_line_count(&d->doc); n >= 10; n /= 10) digits++;
    if (digits < app.prefs.layout.line_number_min_digits) digits = app.prefs.layout.line_number_min_digits;
    gutter = app.show_line_numbers ? (float)(int)((float)(digits + 2) * cell + 12) : (app.folding ? 12.0f : 0.0f);
    *point = (cui_vec2){ r.x + (col < 0 ? 6.0f : gutter + (col + 0.25f) * cell), r.y + (app.show_ruler ? line : 0) + (row + 0.5f) * line };
    return true;
}

/* the row on the screen of a line that is shown */
static float fold_row(size_t line) {
    ec_document *d = shown();
    return (float)ec_view_rows_between(&d->view, d->view.top_line, d->view.top_row, line, 0);
}

/* the caret goes to the line of `part` with a click on it */
static bool fold_caret(const char *text, const char *part) {
    ec_document *d = shown();
    size_t line = fold_line(text, part);
    cui_vec2 at;
    float row = fold_row(line);
    if (row < 0 || !fold_point(row, 2, &at)) return false;
    click(at.x, at.y);
    return ec_view_caret_line(&d->view) == line;
}

static void test_folding(void) {
    static const char code[] =
        "def a():\n"          /* a block of its own: down to the blank line after y */
        "    if x:\n"        /* a block inside it */
        "        pass\n"
        "\n"
        "        return\n"
        "    y = 1\n"
        "\n"
        "def b():\n"          /* a block of one line */
        "    pass\n"
        "z = 0\n";
    char want[160];
    ec_document *d;
    size_t a, iff, pass, blank, ret, y, b, z;
    bool was = app.folding;
    int active = app.active;
    uint64_t serial;
    cui_vec2 at;
    if (!ec_app_open_text(&app, "fold.py", code, sizeof code - 1)) { CHECK(false); return; }
    d = shown();
    serial = d->serial;
    a = fold_line(code, "def a():");
    iff = fold_line(code, "    if x:");
    pass = fold_line(code, "        pass");
    blank = fold_line(code, "\n\n") + 1;
    ret = fold_line(code, "        return");
    y = fold_line(code, "    y = 1");
    b = fold_line(code, "def b():");
    z = fold_line(code, "z = 0");
    if (!app.folding) run_keyed(EC_VIEW_FOLDING_USE);
    CHECK(app.folding && fold_count() == 0);
    run(3);

    /* Collapse: the block under the line the caret is on; the caret, on a line that is hidden now, goes to the end of that line */
    CHECK(fold_caret(code, "        pass"));
    run_keyed(EC_VIEW_FOLDING_COLLAPSE);
    CHECK(ec_doc_fold_has(&d->doc, iff) && fold_count() == 1);
    CHECK(!fold_hidden(&d->view, iff) && fold_hidden(&d->view, pass) && fold_hidden(&d->view, blank) && fold_hidden(&d->view, ret));
    CHECK(!fold_hidden(&d->view, y) && !fold_hidden(&d->view, a) && !fold_hidden(&d->view, z));
    snprintf(want, sizeof want, "Collapsed %lu lines under line %lu.", (unsigned long)(ret - iff), (unsigned long)(iff + 1));
    CHECK(strcmp(app.status, want) == 0);
    CHECK(ec_view_caret_line(&d->view) == iff);
    /* the caret passes over the lines that are hidden, both ways */
    key(CUI_KEY_DOWN, 0);
    CHECK(ec_view_caret_line(&d->view) == y);
    key(CUI_KEY_UP, 0);
    CHECK(ec_view_caret_line(&d->view) == iff);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    CHECK(ec_view_caret_line(&d->view) == ec_doc_line_count(&d->doc) - 1);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    CHECK(ec_view_caret_line(&d->view) == 0);
    CHECK(d->view.top_line == 0);
    /* Expand: the fold under the caret; on a line that is not folded it says so */
    CHECK(fold_caret(code, "    if x:"));
    run_keyed(EC_VIEW_FOLDING_EXPAND);
    CHECK(fold_count() == 0 && !fold_hidden(&d->view, pass) && status_has("Expanded the block under line 2."));
    run_keyed(EC_VIEW_FOLDING_EXPAND);
    CHECK(status_has("Line 2 is not folded."));
    /* Toggle Folding: a line that begins a block folds, a folded line unfolds */
    run_keyed(EC_VIEW_FOLDING_TOGGLE);
    CHECK(ec_doc_fold_has(&d->doc, iff) && fold_count() == 1);
    run_keyed(EC_VIEW_FOLDING_TOGGLE);
    CHECK(fold_count() == 0);
    /* Collapse inside a block that begins nothing: the block around the caret */
    CHECK(fold_caret(code, "        return"));
    run_keyed(EC_VIEW_FOLDING_COLLAPSE);
    CHECK(ec_doc_fold_has(&d->doc, iff) && !ec_doc_fold_has(&d->doc, a) && fold_hidden(&d->view, pass));
    CHECK(ec_view_caret_line(&d->view) == iff);
    run_keyed(EC_VIEW_FOLDING_EXPAND);
    /* where there is no block at all */
    CHECK(fold_caret(code, "z = 0"));
    run_keyed(EC_VIEW_FOLDING_COLLAPSE);
    CHECK(fold_count() == 0 && status_has("There is no indented block here to collapse."));

    /* Collapse All, and one level at a time back: the blocks furthest in open first */
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run(2);
    shot("101-code-folding-open");                           /* every block open: its box with a bar, and a line down the block */
    run_keyed(EC_VIEW_FOLDING_COLLAPSE_ALL);
    CHECK(fold_count() == 3 && ec_doc_fold_has(&d->doc, a) && ec_doc_fold_has(&d->doc, iff) && ec_doc_fold_has(&d->doc, b));
    CHECK(fold_hidden(&d->view, pass) && fold_hidden(&d->view, y) && !fold_hidden(&d->view, a) && !fold_hidden(&d->view, b) && !fold_hidden(&d->view, z));
    CHECK(strcmp(app.status, "Collapsed all: 3 blocks.") == 0);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run(2);
    shot("100-code-folding");
    run_keyed(EC_VIEW_FOLDING_EXPAND_LEVEL);
    CHECK(fold_count() == 2 && !ec_doc_fold_has(&d->doc, iff) && ec_doc_fold_has(&d->doc, a) && ec_doc_fold_has(&d->doc, b));
    CHECK(strcmp(app.status, "Expanded one level: 1 block.") == 0);
    run_keyed(EC_VIEW_FOLDING_EXPAND_LEVEL);
    CHECK(fold_count() == 0 && !fold_hidden(&d->view, pass));
    run_keyed(EC_VIEW_FOLDING_EXPAND_LEVEL);
    CHECK(status_has("No block is collapsed."));
    /* one level at a time down: the outer blocks first, then the one inside */
    run_keyed(EC_VIEW_FOLDING_COLLAPSE_LEVEL);
    CHECK(fold_count() == 2 && ec_doc_fold_has(&d->doc, a) && ec_doc_fold_has(&d->doc, b) && !ec_doc_fold_has(&d->doc, iff));
    CHECK(strcmp(app.status, "Collapsed one level: 2 blocks.") == 0);
    run_keyed(EC_VIEW_FOLDING_COLLAPSE_LEVEL);
    CHECK(fold_count() == 3 && ec_doc_fold_has(&d->doc, iff) && strcmp(app.status, "Collapsed one level: 1 block.") == 0);
    run_keyed(EC_VIEW_FOLDING_COLLAPSE_LEVEL);
    CHECK(fold_count() == 3 && status_has("Every block is collapsed already."));
    run_keyed(EC_VIEW_FOLDING_EXPAND_ALL);
    CHECK(fold_count() == 0 && strcmp(app.status, "Expanded all: 3 blocks.") == 0);
    run_keyed(EC_VIEW_FOLDING_EXPAND_ALL);
    CHECK(status_has("No block is collapsed."));

    /* the caret goes where a fold hides the line: the folds around it open */
    CHECK(fold_caret(code, "def a():"));
    run_keyed(EC_VIEW_FOLDING_COLLAPSE);
    CHECK(fold_count() == 1 && fold_hidden(&d->view, ret));
    key(CUI_KEY_G, CUI_MOD_CTRL);
    run(3);
    snprintf(want, sizeof want, "%lu", (unsigned long)(ret + 1));
    type(want);
    key(CUI_KEY_ENTER, 0);
    run(2);
    CHECK(fold_count() == 0 && !fold_hidden(&d->view, ret) && ec_view_caret_line(&d->view) == ret);

    /* the fold box in the gutter: the block folds and unfolds, and the caret stays where it is */
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    CHECK(fold_point(fold_row(b), -1, &at));
    click(at.x, at.y);
    CHECK(fold_count() == 1 && ec_doc_fold_has(&d->doc, b) && fold_hidden(&d->view, b + 1) && ec_view_caret_line(&d->view) == 0);
    click(at.x, at.y);
    CHECK(fold_count() == 0 && !fold_hidden(&d->view, b + 1) && ec_view_caret_line(&d->view) == 0);
    CHECK(fold_point(fold_row(z), -1, &at));
    click(at.x, at.y);                                    /* no block begins there: an ordinary click in the gutter */
    CHECK(fold_count() == 0 && ec_view_caret_line(&d->view) == z);

    /* two panes: the folds are the document's, and each pane passes over the lines they hide */
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run_keyed(EC_WINDOW_SPLIT);
    key(CUI_KEY_ENTER, 0);
    CHECK(d->split);
    run_keyed(EC_VIEW_FOLDING_COLLAPSE);
    CHECK(fold_count() == 1 && fold_hidden(&d->view, a + 1) && fold_hidden(&d->other, a + 1) && !fold_hidden(&d->other, a));
    key(CUI_KEY_F6, 0);
    CHECK(d->split_active);
    key(CUI_KEY_DOWN, 0);
    CHECK(ec_view_caret_line(&d->view) == b);
    run_keyed(EC_WINDOW_SPLIT);
    for (int i = 0; i < 20; i++) key(CUI_KEY_UP, 0); /* the bar to the top edge: one pane is left */
    key(CUI_KEY_ENTER, 0);
    CHECK(!d->split);

    /* Use Code Folding off: every line is shown again, and the folds wait; on again: a caret under a fold is not left there */
    run_keyed(EC_VIEW_FOLDING_EXPAND_ALL);
    CHECK(fold_caret(code, "def a():"));
    run_keyed(EC_VIEW_FOLDING_COLLAPSE);
    CHECK(fold_count() == 1);
    run_keyed(EC_VIEW_FOLDING_USE);
    CHECK(!app.folding && fold_count() == 1 && !fold_hidden(&d->view, a + 1) && status_has("Code folding: off"));
    key(CUI_KEY_DOWN, 0);
    CHECK(ec_view_caret_line(&d->view) == a + 1);
    run_keyed(EC_VIEW_FOLDING_USE);
    CHECK(app.folding && fold_hidden(&d->view, a + 1) && ec_view_caret_line(&d->view) == a);

    /* the switch is kept with the session; a command of folding turns it on when it is off */
    run_keyed(EC_VIEW_FOLDING_USE);
    if (ec_session_save(&app)) {
        ec_app *reopened = calloc(1, sizeof *reopened);
        CHECK(reopened != NULL);
        if (reopened) {
            ec_app_init(reopened, config);
            ec_session_load(reopened);
            CHECK(!reopened->folding);
            ec_app_free(reopened);
            free(reopened);
        }
    } else CHECK(false);
    run_keyed(EC_VIEW_FOLDING_EXPAND_ALL);
    CHECK(app.folding && fold_count() == 0);

    ec_doc_folds_clear(&d->doc);
    if (app.folding != was) run_keyed(EC_VIEW_FOLDING_USE);
    clip_advanced_close(serial);
    unbind_key();
    if (app.count > 0) ec_app_activate(&app, active >= 0 && active < app.count ? active : app.count - 1);
    run(2);
}
