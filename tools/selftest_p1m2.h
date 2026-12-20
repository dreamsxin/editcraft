/* The P1·M2 commands, through the real input hook. The switches and marks of
   the Edit and View menus (Lock Insert Mode, Allow Drag & Drop, the three of
   Clipboard, drag and drop of the selection, the page break, URL and Word
   Highlighting, the indent guide, Go to URL, the column markers), View in
   Browser with the Browser Toolbar, the Drive List and the Custom Filter of
   the Directories pane, Edit > Suggest, the Hex Viewer, and Window > Splitter.
   The browser is a stand-in that remembers what it was asked to open. */

static char opened_url[1200];
static void on_open_url(ec_app *a, const char *url) { (void)a; snprintf(opened_url, sizeof opened_url, "%s", url); }

/* the point at a row and a column (counted from 0) of the document shown */
static bool p1_point(int row, float col, cui_vec2 *point) { return clip_advanced_editor_point(row, col + 0.25f, point); }

/* the selection of the document shown is `part` of `text` */
static bool selection_is(ec_document *d, const char *text, const char *part) {
    size_t a, b;
    char *got;
    bool ok;
    if (!strstr(text, part)) return false;
    ec_view_sel(&d->view, &a, &b);
    got = ec_doc_slice(&d->doc, a, b);
    ok = got && strcmp(got, part) == 0 && a == (size_t)(strstr(text, part) - text);
    if (!ok) fprintf(stderr, "     the selection is \"%s\" at %lu, want \"%s\"\n", got ? got : "(none)", (unsigned long)a, part);
    free(got);
    return ok;
}

/* "two" of the first line is selected with the keys */
static void p1_select_two(void) {
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    for (int i = 0; i < 4; i++) key(CUI_KEY_RIGHT, 0);
    for (int i = 0; i < 3; i++) key(CUI_KEY_RIGHT, CUI_MOD_SHIFT);
}

static void test_edit_switches(void) {
    static const char source[] = "one two\r\nthree four\r\nfive";
    static const char pasted[] = "one two\r\nthree four\r\nfiveone two";
    bool lock = app.lock_insert, drop = app.allow_drag_drop, mouse_copy = app.copy_on_mouse_select, right = app.paste_on_right_click;
    bool only = app.copy_on_selection_only, url = app.show_url, word = app.show_word, guide = app.show_indent_guide;
    void (*was_open)(ec_app *, const char *) = app.open_url;
    ec_document *d;
    uint64_t serial;
    cui_vec2 first, last, other;
    app.open_url = on_open_url;
    if (!ec_app_open_text(&app, "switches.txt", source, sizeof source - 1)) { CHECK(false); goto done; }
    serial = shown()->serial;
    d = shown();
    run(4);
    if (!p1_point(0, 0, &first) || !p1_point(0, 7, &last) || !p1_point(2, 4, &other)) { CHECK(false); goto close; }

    /* as EditPlus has them to begin with */
    CHECK(app.allow_drag_drop && !app.lock_insert && !app.copy_on_mouse_select && !app.paste_on_right_click && !app.copy_on_selection_only);
    CHECK(app.show_url && !app.show_word && app.show_indent_guide);

    /* Lock Insert Mode: the Insert key does not switch to overtype; what was overtype is insert again */
    key(CUI_KEY_INSERT, 0);
    CHECK(d->view.overtype);
    run_keyed(EC_EDIT_LOCK_INSERT_MODE);
    CHECK(app.lock_insert && !d->view.overtype && status_has("Insert mode locked"));
    key(CUI_KEY_INSERT, 0);
    CHECK(!d->view.overtype);
    run_keyed(EC_EDIT_LOCK_INSERT_MODE);
    CHECK(!app.lock_insert);
    key(CUI_KEY_INSERT, 0);
    CHECK(d->view.overtype);
    key(CUI_KEY_INSERT, 0);
    CHECK(!d->view.overtype);

    /* With nothing selected, Copy and Cut take the line, its line break included */
    clipboard[0] = 0;
    key(CUI_KEY_C, CUI_MOD_CTRL);
    CHECK(strcmp(clipboard, "one two\r\n") == 0 && text_is(source));
    key(CUI_KEY_X, CUI_MOD_CTRL);
    CHECK(strcmp(clipboard, "one two\r\n") == 0 && text_is("three four\r\nfive"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source));

    /* Copy on Selection Only: they need a selection */
    run_keyed(EC_EDIT_COPY_ON_SELECTION_ONLY);
    CHECK(app.copy_on_selection_only && status_has("Copy on Selection Only on"));
    clipboard[0] = 0;
    key(CUI_KEY_C, CUI_MOD_CTRL);
    key(CUI_KEY_X, CUI_MOD_CTRL);
    CHECK(clipboard[0] == 0 && text_is(source));
    key(CUI_KEY_W, CUI_MOD_CTRL);                     /* Select Word: "one" */
    key(CUI_KEY_C, CUI_MOD_CTRL);
    CHECK(strcmp(clipboard, "one") == 0 && text_is(source));
    key(CUI_KEY_RIGHT, 0);                            /* the selection goes: the caret is one on from its end */
    CHECK(!ec_view_has_sel(&d->view) && d->view.caret == strlen("one "));

    /* Copy on Mouse Select: what the pointer selects is on the clipboard when the button is let go */
    run_keyed(EC_EDIT_COPY_ON_MOUSE_SELECT);
    CHECK(app.copy_on_mouse_select && status_has("Copy on Mouse Select on"));
    clipboard[0] = 0;
    clip_advanced_drag_selection(first, last);
    CHECK(ec_view_has_sel(&d->view) && strcmp(clipboard, "one two") == 0 && text_is(source));

    /* Paste on Right Click: the right click pastes where it is, the selection is kept whole;
       Shift and the right click still open the menu */
    run_keyed(EC_EDIT_PASTE_ON_RIGHT_CLICK);
    CHECK(app.paste_on_right_click);
    mouse(other.x, other.y, 1);
    button(CUI_MOUSE_RIGHT, true);
    button(CUI_MOUSE_RIGHT, false);
    run(3);
    CHECK(!app.menu_open && text_is(pasted));
    shot("81-edit-switches");
    mods_hold(CUI_MOD_SHIFT);
    mouse(other.x, other.y, 1);
    button(CUI_MOUSE_RIGHT, true);
    button(CUI_MOUSE_RIGHT, false);
    mods_release();
    CHECK(app.menu_open);
    key(CUI_KEY_ESCAPE, 0);
    run(1);
    CHECK(!app.menu_open && text_is(pasted));
    /* a right click on the selection itself does not replace it */
    mouse(first.x, first.y, 1);
    button(CUI_MOUSE_RIGHT, true);
    button(CUI_MOUSE_RIGHT, false);
    run(3);
    CHECK(text_is("one twoone two\r\nthree four\r\nfiveone two"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source));
    opened_url[0] = 0;
    key(CUI_KEY_F8, 0);
    CHECK(opened_url[0] == 0 && status_has("There is no URL or e-mail address"));

    /* the switches are kept with the session */
    run_keyed(EC_EDIT_LOCK_INSERT_MODE);
    run_keyed(EC_EDIT_ALLOW_DRAG_DROP);
    run_keyed(EC_VIEW_URL_HIGHLIGHTING);
    run_keyed(EC_VIEW_WORD_HIGHLIGHTING);
    run_keyed(EC_VIEW_INDENT_GUIDE);
    if (ec_session_save(&app)) {
        ec_app *reopened = calloc(1, sizeof *reopened);
        CHECK(reopened != NULL);
        if (reopened) {
            ec_app_init(reopened, config);
            ec_session_load(reopened);
            CHECK(reopened->lock_insert && !reopened->allow_drag_drop && reopened->copy_on_mouse_select && reopened->paste_on_right_click);
            CHECK(reopened->copy_on_selection_only && !reopened->show_url && reopened->show_word && !reopened->show_indent_guide);
            ec_app_free(reopened);
            free(reopened);
        }
    } else CHECK(false);
close:
    clip_advanced_close(serial);
done:
    app.lock_insert = lock, app.allow_drag_drop = drop, app.copy_on_mouse_select = mouse_copy, app.paste_on_right_click = right;
    app.copy_on_selection_only = only, app.show_url = url, app.show_word = word, app.show_indent_guide = guide;
    app.open_url = was_open;
    unbind_key();
}

/* Edit > Others > Allow Drag & Drop: the selection is dragged to another place */
static void test_drag_drop(void) {
    static const char source[] = "one two\r\nthree four\r\nfive";
    static const char moved[] = "one \r\nthree fourtwo\r\nfive";
    static const char copied[] = "onefive two\r\nthree four\r\nfive";
    bool drop = app.allow_drag_drop;
    ec_document *d;
    uint64_t serial;
    cui_vec2 from, to, five, start, inside;
    if (!ec_app_open_text(&app, "drag-drop.txt", source, sizeof source - 1)) { CHECK(false); goto done; }
    serial = shown()->serial;
    d = shown();
    run(4);
    if (!p1_point(0, 5, &from) || !p1_point(1, 10, &to) || !p1_point(2, 2, &five) || !p1_point(0, 3, &start) || !p1_point(0, 4, &inside)) {
        CHECK(false);
        goto close;
    }
    CHECK(app.allow_drag_drop);
    p1_select_two();
    CHECK(selection_is(d, source, "two"));
    mouse(from.x, from.y, 1);
    button(CUI_MOUSE_LEFT, true);
    mouse(to.x, to.y, 2);
    shot("82-drag-drop");                             /* the pointer still holds the selection: where it would land is marked */
    button(CUI_MOUSE_LEFT, false);
    CHECK(text_is(moved) && selection_is(d, moved, "two") && status_has("Moved the selection"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && selection_is(d, source, "two"));

    /* Ctrl and the drag copies */
    key(CUI_KEY_END, CUI_MOD_CTRL);
    key(CUI_KEY_HOME, CUI_MOD_SHIFT);                 /* "five" */
    CHECK(selection_is(d, source, "five"));
    mouse(five.x, five.y, 1);
    button(CUI_MOUSE_LEFT, true);
    mods_hold(CUI_MOD_CTRL);
    mouse(start.x, start.y, 2);
    button(CUI_MOUSE_LEFT, false);
    mods_release();
    CHECK(text_is(copied) && selection_is(d, copied, "five") && status_has("Copied the selection"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source));

    /* dropped onto itself: nothing moves */
    p1_select_two();
    clip_advanced_drag_selection(from, inside);
    CHECK(text_is(source) && selection_is(d, source, "two"));
    /* a click on the selection, that is not a drag: the caret goes there */
    click(inside.x, inside.y);
    CHECK(text_is(source) && !ec_view_has_sel(&d->view) && d->view.caret == strlen("one "));

    /* Allow Drag & Drop off: a drag that begins on the selection makes a new selection, the text stays */
    run_keyed(EC_EDIT_ALLOW_DRAG_DROP);
    CHECK(!app.allow_drag_drop && status_has("Drag & drop off"));
    p1_select_two();
    clip_advanced_drag_selection(from, to);
    CHECK(text_is(source) && ec_view_has_sel(&d->view));
    CHECK(d->view.anchor == (size_t)(strstr(source, "two") - source) + 1);
    CHECK(d->view.caret == (size_t)(strstr(source, "three four") - source) + strlen("three four"));
close:
    clip_advanced_close(serial);
done:
    app.allow_drag_drop = drop;
    unbind_key();
}

/* Edit > Insert > Page Break (ASCII 12), with View > URL Highlighting, Word
   Highlighting and Indent Guide in a document no syntax colours */
static void test_page_break_and_highlights(void) {
    static const char code[] =
        "static int sum(int *values, int count) {\n"
        "    int total = 0;\n"
        "    for (int i = 0; i < count; i++) {\n"
        "        total += values[i];\n"
        "    }\n"
        "    return total;\n"
        "}\n";
    static const char after[] =
        "See https://example.com/path and www.example.org, or mail info@example.com.\n"
        "total\n";
    char expected[512];
    const char *eol;
    int tab = ec_app_new(&app);
    bool word = app.show_word;
    if (tab < 0) { CHECK(false); return; }
    run(3);
    type(code);
    run_keyed(EC_EDIT_INSERT_PAGE_BREAK);
    type("\n");
    type(after);
    eol = ec_eol_bytes(shown()->doc.eol);
    {
        /* what the document holds, its own line breaks for the ones that were typed */
        char body[512] = "", tail[256] = "";
        const char *p;
        for (p = code; *p; p++) {
            if (*p == '\n') strcat(body, eol);
            else { size_t n = strlen(body); body[n] = *p; body[n + 1] = 0; }
        }
        strcat(body, "\f");
        strcat(body, eol);
        for (p = after; *p; p++) {
            if (*p == '\n') strcat(tail, eol);
            else { size_t n = strlen(tail); tail[n] = *p; tail[n + 1] = 0; }
        }
        snprintf(expected, sizeof expected, "%s%s", body, tail);
    }
    CHECK(text_is(expected));
    {                                                 /* the page break is the character ASCII 12, the only one */
        char *got = text();
        size_t breaks = 0;
        if (got) for (const char *p = got; *p; p++) if (*p == '\f') breaks++;
        CHECK(got && breaks == 1);
        free(got);
    }

    run_keyed(EC_VIEW_WORD_HIGHLIGHTING);
    CHECK(app.show_word && status_has("Word highlighting on"));
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_DOWN, 0);
    for (int i = 0; i < 10; i++) key(CUI_KEY_RIGHT, 0);   /* the caret in the first "total": every one of them is marked */
    shot("83-url-word-indent-guide");
    run_keyed(EC_VIEW_WORD_HIGHLIGHTING);
    CHECK(!app.show_word);
    run_keyed(EC_VIEW_URL_HIGHLIGHTING);
    CHECK(!app.show_url && status_has("URL highlighting off"));
    run_keyed(EC_VIEW_URL_HIGHLIGHTING);
    CHECK(app.show_url);
    run_keyed(EC_VIEW_INDENT_GUIDE);
    CHECK(!app.show_indent_guide && status_has("Indent guide off"));
    run_keyed(EC_VIEW_INDENT_GUIDE);
    CHECK(app.show_indent_guide);

    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run_keyed(EC_EDIT_INSERT_PAGE_BREAK);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    {
        char *got = text();
        CHECK(got && strcmp(got, expected) == 0);      /* one step of its own */
        free(got);
    }
    app.show_word = word;
    unbind_key();
    ec_app_close_tab(&app, tab);
    run(2);
    if (app.ask == EC_ASK_CLOSE) plain_click("EditCraft", "Don't save");
    run(2);
}

/* Search > Go To > Go to URL: the URL the caret is in, else the next one,
   round the document; Ctrl+double-click opens the one under the pointer */
static void test_go_to_url(void) {
    static const char links[] = "none here\r\nsee https://a.b/x, then www.c.d\r\nmail me@e.io\r\n";
    void (*was_open)(ec_app *, const char *) = app.open_url;
    ec_document *d;
    uint64_t serial;
    cui_vec2 at;
    bool url = app.show_url;
    app.open_url = on_open_url;
    if (!ec_app_open_text(&app, "links.txt", links, sizeof links - 1)) { CHECK(false); goto done; }
    serial = shown()->serial;
    d = shown();
    run(4);
    app.show_url = false;                             /* what is highlighted does not matter to the command */
    key(CUI_KEY_F8, 0);                                /* from the top: the first one */
    CHECK(strcmp(opened_url, "https://a.b/x") == 0 && selection_is(d, links, "https://a.b/x"));
    key(CUI_KEY_F8, 0);                                /* again: the next one; www. is given its scheme */
    CHECK(strcmp(opened_url, "http://www.c.d") == 0 && selection_is(d, links, "www.c.d"));
    key(CUI_KEY_F8, 0);                                /* an address goes to the mail program */
    CHECK(strcmp(opened_url, "mailto:me@e.io") == 0 && selection_is(d, links, "me@e.io"));
    key(CUI_KEY_F8, 0);
    CHECK(strcmp(opened_url, "https://a.b/x") == 0);   /* round the document */
    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    for (int i = 0; i < 6; i++) key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_F8, 0);                                /* the caret in a URL: that one, with or without punctuation after it */
    CHECK(strcmp(opened_url, "https://a.b/x") == 0);
    if (p1_point(1, 5, &at)) {                        /* Ctrl+double-click on its scheme: the word is selected, the URL opens */
        mods_hold(CUI_MOD_CTRL);
        click(at.x, at.y);
        click(at.x, at.y);
        mods_release();
        CHECK(strcmp(opened_url, "https://a.b/x") == 0 && selection_is(d, links, "https"));
    } else CHECK(false);
    clip_advanced_close(serial);
done:
    app.show_url = url;
    app.open_url = was_open;
    unbind_key();
}

/* ---- the second batch: Set Column Marker, View in Browser, the drive list, the custom filter ---- */

static char browser_program[300], browser_url[1200];
static void on_open_in_browser(ec_app *a, const char *program, const char *url) {
    (void)a;
    snprintf(browser_program, sizeof browser_program, "%s", program ? program : "");
    snprintf(browser_url, sizeof browser_url, "%s", url);
}

/* does the file end with `text`? (A byte order mark may be ahead of it.) */
static bool file_ends_with(const char *path, const char *text) {
    size_t len = 0, n = text ? strlen(text) : 0;
    char *got = slurp(path, &len);
    bool ok = got && len >= n && (n == 0 || memcmp(got + len - n, text, n) == 0);
    if (!ok) fprintf(stderr, "     %s holds %zu bytes and does not end with the %zu wanted\n", path, len, n);
    free(got);
    return ok;
}

/* the address a file is shown at, counted here again from what a browser takes */
static void p1_file_url(const char *path, char *out, size_t cap) {
    size_t at = (size_t)snprintf(out, cap, "file://");
    if (*path != '/' && *path != '\\') out[at++] = '/';
    for (; *path && at + 4 < cap; path++) {
        if (*path == '\\') out[at++] = '/';
        else if (*path == ' ') { out[at++] = '%'; out[at++] = '2'; out[at++] = '0'; }
        else out[at++] = *path;
    }
    out[at] = 0;
}

/* a control of the window, in the scope a toolbar makes of its own (NULL: no scope) */
static bool p1_scoped_rect(const char *scope, const char *id, cui_rect *r) {
    if (scope) cui_push_id(ui, scope);
    *r = cui_get_rect(ui, cui_make_id(ui, id));
    if (scope) cui_pop_id(ui);
    return r->w > 0 && r->h > 0;
}

/* the Directory Window's File type field, in the scope its count of openings makes */
static bool p1_filter_rect(cui_rect *r) {
    cui_push_id_int(ui, (int)app.side.filter_generation);
    *r = cui_get_rect(ui, cui_make_id(ui, "directory filter"));
    cui_pop_id(ui);
    return r->w > 0 && r->h > 0;
}

/* ---- the third batch: Suggest, ... ---- */

/* the document shown holds exactly `want` (nothing is printed when it does not) */
static bool holds(const char *want) {
    char *got = text();
    bool ok = got && strcmp(got, want) == 0;
    free(got);
    return ok;
}

/* Undo until the document shown holds `want` again: what was typed to make the
 * part longer is a step of its own in front of the step that put the word in */
static bool undo_to(const char *want) {
    for (int i = 0; i < 6 && !holds(want); i++) key(CUI_KEY_Z, CUI_MOD_CTRL);
    return holds(want);
}

/* the words of the list of suggestions, separated by spaces, are `all` */
static bool suggest_shows(const char *all) {
    char got[1024] = "";
    for (int i = 0; i < app.suggest.shown_count; i++) {
        if (i) strncat(got, " ", sizeof got - strlen(got) - 1);
        strncat(got, app.suggest.words[app.suggest.shown[i]], sizeof got - strlen(got) - 1);
    }
    if (!app.suggest.open || strcmp(got, all) != 0) {
        fprintf(stderr, "     the list shows \"%s\" (open: %d), want \"%s\"\n", got, app.suggest.open, all);
        return false;
    }
    return true;
}

/* the rect of a row of the list of suggestions: the rows are laid out from
 * the first that shows, as the list lays them out */
static bool suggest_row(int row, cui_rect *r) {
    int rows = app.suggest.shown_count < EC_SUGGEST_VISIBLE ? app.suggest.shown_count : EC_SUGGEST_VISIBLE;
    int first = app.suggest.selected - 3;
    float row_h = cui_measure_text(ui, app.editor_font, app.font_size, "M", 1).height + 8;
    if (first < 0) first = 0;
    if (first > app.suggest.shown_count - rows) first = app.suggest.shown_count - rows;
    if (!p1_scoped_rect(NULL, "suggestions", r) || row < first || row >= first + rows) return false;
    r->y += (float)(row - first) * (row_h + EC_SUGGEST_GAP);
    r->h = row_h;
    return true;
}

/* Edit > Suggest: the words that begin with the part of the word before the
 * caret, from the document (F2) or from every open file (Ctrl+F2) */
static void test_suggest(void) {
    static const char source[] = "int total = 0;\r\nint tone = 1;\r\nTotal tone2\r\nto\r\n";
    static const char after[] = "int total = 0;\r\nint tone = 1;\r\nTotal tone2\r\ntone2\r\n";
    static const char other[] = "together\r\nzzz\r\n";
    int tab = -1, other_tab = -1, active = app.active;
    ec_document *d;
    uint64_t serial = 0, other_serial = 0;
    cui_rect r;
    if (!ec_app_open_text(&app, "suggest.txt", source, sizeof source - 1)) { CHECK(false); return; }
    tab = app.active;
    d = shown();
    serial = d->serial;
    if (!ec_app_open_text(&app, "other.txt", other, sizeof other - 1)) { CHECK(false); goto close; }
    other_tab = app.active;
    other_serial = shown()->serial;
    ec_app_activate(&app, tab);
    run(4);
    CHECK(shown() == d && app.active == tab);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    for (int i = 0; i < 3; i++) key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_END, 0);                               /* after "to", the last word of the document */
    CHECK(d->view.caret == strlen(source) - 2);

    /* from the document: the words that begin with "to", the part itself left out, as written before other case */
    key(CUI_KEY_F2, 0);
    run(1);
    CHECK(suggest_shows("tone tone2 total Total") && app.suggest.selected == 0 && status_has("4 words begin with \"to\""));
    shot("90-suggest");
    key(CUI_KEY_DOWN, 0);                              /* the list takes the arrow keys, the caret stays */
    CHECK(app.suggest.selected == 1 && d->view.caret == strlen(source) - 2);
    key(CUI_KEY_ENTER, 0);                             /* ... and Enter: the word replaces the part */
    CHECK(!app.suggest.open && text_is(after) && d->view.caret == strlen(after) - 2);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source));

    /* from every open file */
    key(CUI_KEY_F2, CUI_MOD_CTRL);
    run(1);
    CHECK(suggest_shows("together tone tone2 total Total"));
    key(CUI_KEY_ESCAPE, 0);
    CHECK(!app.suggest.open && text_is(source));

    /* what is typed makes the part longer or shorter, and the list follows */
    key(CUI_KEY_F2, 0);
    run(1);
    type("n");
    CHECK(suggest_shows("tone tone2") && app.suggest.selected == 0);
    key(CUI_KEY_BACKSPACE, 0);
    CHECK(suggest_shows("tone tone2 total Total"));
    type("ta");
    CHECK(suggest_shows("total Total"));
    key(CUI_KEY_TAB, 0);                               /* Tab takes the word too: no tab character goes in */
    CHECK(!app.suggest.open && strcmp(app.status, "\"total\" put in for \"tota\".") == 0);
    CHECK(text_is("int total = 0;\r\nint tone = 1;\r\nTotal tone2\r\ntotal\r\n"));
    CHECK(undo_to(source) && d->view.caret == strlen(source) - 2);
    key(CUI_KEY_F2, 0);
    run(1);
    type("z");                                         /* nothing begins with "toz": the list goes */
    CHECK(!app.suggest.open && status_has("No word begins with \"toz\"."));
    CHECK(undo_to(source));
    key(CUI_KEY_F2, 0);
    run(1);
    type(" ");                                         /* a blank ends the word */
    CHECK(!app.suggest.open);
    CHECK(undo_to(source));
    key(CUI_KEY_F2, 0);
    run(1);
    key(CUI_KEY_LEFT, CUI_MOD_CTRL);                   /* the caret leaves the word for its start: every word is offered, to go in before it */
    CHECK(suggest_shows("0 1 int to tone tone2 total Total"));
    key(CUI_KEY_ESCAPE, 0);
    CHECK(!app.suggest.open);

    /* a row taken with the pointer */
    key(CUI_KEY_END, 0);
    key(CUI_KEY_F2, 0);
    run(1);
    CHECK(suggest_shows("tone tone2 total Total"));
    {
        cui_rect second_row = { 0, 0, 0, 0 };
        CHECK(suggest_row(1, &second_row));
        CHECK(app.suggest.selected == 0 && !app.suggest.hover_armed);   /* the pointer rests where it was when the list came: that has chosen nothing */
        mouse(second_row.x + second_row.w * 0.5f, second_row.y + second_row.h * 0.5f, 2);   /* moved onto a row: that row is the one chosen */
        CHECK(app.suggest.selected == 1);
        key(CUI_KEY_DOWN, 0);                            /* a key chooses again, though the pointer stays where it is */
        CHECK(app.suggest.selected == 2 && !app.suggest.hover_armed);
        run(1);
        CHECK(app.suggest.selected == 2);
        key(CUI_KEY_UP, 0);
        key(CUI_KEY_UP, 0);
        CHECK(app.suggest.selected == 0);
    }
    if (suggest_row(1, &r)) {
        click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        run(3);
    } else CHECK(false);
    CHECK(!app.suggest.open && text_is(after) && strcmp(app.status, "\"tone2\" put in for \"to\".") == 0);
    CHECK(app.editor_focused);                           /* the list has no keyboard of its own: the editor keeps it */
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source));

    /* nothing begins with it: a message, and no list */
    ec_app_activate(&app, other_tab);
    run(4);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_END, 0);
    key(CUI_KEY_F2, 0);
    run(1);
    CHECK(!app.suggest.open && status_has("No word in the document begins with \"zzz\"."));
    key(CUI_KEY_F2, CUI_MOD_CTRL);
    run(1);
    CHECK(!app.suggest.open && status_has("No word in the open files begins with \"zzz\"."));
close:
    ec_app_activate(&app, tab >= 0 ? tab : (active >= 0 ? active : 0));
    clip_advanced_close(other_serial);
    clip_advanced_close(serial);
    ec_app_activate(&app, active >= 0 && active < app.count ? active : (app.count ? app.count - 1 : 0));
    run(2);
}

/* Edit > Hex Viewer: the document as the bytes of its file. Nothing reaches
 * the text until it is shown again: not the keys, not the commands of the Edit
 * menu (the view's Ctrl+A and Ctrl+C are its own). */
static void test_hex_viewer(void) {
    static const char source[] = "Hello, \xE4\xB8\xAD\xE6\x96\x87!\r\nsecond line\r\n";
    ec_document *d;
    uint64_t serial, seq;
    size_t n = strlen(source), units = 0;
    int tab;
    float size = app.font_size;
    for (const char *p = source; *p; p++) if (((unsigned char)*p & 0xC0) != 0x80) units++;   /* its UTF-16 units: one per character here */
    if (!ec_app_open_text(&app, "bytes.txt", source, n)) { CHECK(false); return; }
    d = shown();
    serial = d->serial;
    tab = app.active;
    run(4);
    d->doc.enc = EC_ENC_UTF8;                         /* what the bytes are is the encoding's: fixed here */
    type("x");
    CHECK(d->doc.len == n + 1);
    key(CUI_KEY_Z, CUI_MOD_CTRL);

    /* the bytes of the file: the text in the encoding it is saved with */
    run_keyed(EC_EDIT_HEX_VIEWER);
    run(2);
    CHECK(d->hex && status_has("Hex Viewer:"));
    CHECK(app.hex.bytes && app.hex.len == n && memcmp(app.hex.bytes, source, n) == 0);

    /* the view has the keyboard, as the editor had it: no click was needed */
    seq = d->doc.edit_seq;
    type("abc");
    key(CUI_KEY_DELETE, 0);
    key(CUI_KEY_BACKSPACE, 0);
    key(CUI_KEY_ENTER, 0);
    CHECK(d->doc.edit_seq == seq && text_is(source));
    key(CUI_KEY_RIGHT, 0);
    CHECK(app.hex.sel.cursor == 1 && app.hex.sel.start == 1 && app.hex.sel.length == 1);
    key(CUI_KEY_DOWN, 0);
    CHECK(app.hex.sel.cursor == 17);
    key(CUI_KEY_A, CUI_MOD_CTRL);                     /* every byte is taken, not the text */
    CHECK(app.hex.sel.length == n && !ec_view_has_sel(&d->view));
    {
        char hex[384];                                /* "48 65 6C ...": three characters to a byte, made from the text */
        size_t at = 0;
        hex[0] = 0;
        for (size_t i = 0; i < n; i++) at += (size_t)snprintf(hex + at, sizeof hex - at, i ? " %02X" : "%02X", (unsigned char)source[i]);
        clipboard[0] = 0;
        key(CUI_KEY_C, CUI_MOD_CTRL);                 /* the view copies the bytes it has taken, as hex, to the same clipboard */
        CHECK(app.hex.copied && strcmp(clipboard, hex) == 0 && text_is(source));
    }
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    key(CUI_KEY_Y, CUI_MOD_CTRL);
    key(CUI_KEY_X, CUI_MOD_CTRL);
    key(CUI_KEY_V, CUI_MOD_CTRL);
    CHECK(d->doc.edit_seq == seq && text_is(source));
    shot("91-hex-viewer");

    /* Go to Line/Offset takes an offset here: decimal, or hexadecimal with 0x */
    key(CUI_KEY_G, CUI_MOD_CTRL);
    run(2);
    CHECK(app.doc_options.go_line_open && app.doc_options.go_offset);
    dialog_field("Go to Offset", "go to line", "0x14");
    dialog_click("Go to Offset", "OK");
    run(4);
    CHECK(!app.doc_options.go_line_open && app.hex.sel.cursor == 0x14 && app.hex.sel.start == 0x14 && app.hex.sel.length == 1);
    CHECK(status_has("Offset 0x14"));
    key(CUI_KEY_G, CUI_MOD_CTRL);
    run(2);
    dialog_field("Go to Offset", "go to line", "many");
    dialog_click("Go to Offset", "OK");
    run(4);
    CHECK(app.doc_options.go_line_open && strstr(app.doc_options.error, "offset is a number"));
    dialog_click("Go to Offset", "Cancel");
    run(3);
    CHECK(!app.doc_options.go_line_open);
    key(CUI_KEY_G, CUI_MOD_CTRL);
    run(2);
    dialog_field("Go to Offset", "go to line", "9999");   /* past the end: the last byte */
    dialog_click("Go to Offset", "OK");
    run(4);
    CHECK(app.hex.sel.cursor == n - 1);

    /* the bytes follow the encoding the document is saved with; the type follows the font size */
    run_keyed(EC_DOC_ENC_UTF16LE);
    CHECK(app.hex.len == 2 + 2 * units && app.hex.bytes[0] == 0xFF && app.hex.bytes[1] == 0xFE);
    run_keyed(EC_VIEW_FONT_LARGER);
    CHECK(app.font_size == size + 1);
    run_keyed(EC_VIEW_FONT_SMALLER);
    CHECK(app.font_size == size);

    /* it is the document's, not the window's */
    {
        int other = ec_app_new(&app);
        run(3);
        CHECK(other >= 0 && shown() && !shown()->hex);
        ec_app_activate(&app, tab);
        run(3);
        CHECK(shown() == d && d->hex);
        clip_advanced_close(app.docs[other].serial);
    }

    /* the same command shows the text again, and the keys are the editor's */
    run_keyed(EC_EDIT_HEX_VIEWER);
    run(3);
    CHECK(!d->hex && status_has("Hex Viewer off") && app.editor_focused);
    type("y");
    CHECK(d->doc.len == n + 1);
    clip_advanced_close(serial);
    unbind_key();
}

/* two places of the splitter bar are the same */
static bool split_at_is(float a, float b) { return a > b - 0.001f && a < b + 0.001f; }

/* the point at a row from the top of a pane and a column of it, in the split window shown */
static bool p1_pane_point(bool lower, float row, float col, cui_vec2 *point) {
    cui_rect r;
    ec_document *d = shown();
    float top, cell, line;
    int digits;
    if (!d || !d->split || !clip_advanced_rect(app.editor_id, &r)) return false;
    top = (float)(int)((r.h - 6) * d->split_at);   /* 60 lines: two digits in the line numbers, or the minimum the layout asks for */
    cell = cui_measure_text(ui, app.editor_font, app.font_size, "M", 1).width;
    line = (float)d->view.m.line_h;
    digits = 2 > app.prefs.layout.line_number_min_digits ? 2 : app.prefs.layout.line_number_min_digits;
    *point = (cui_vec2){ r.x + (app.show_line_numbers ? (float)(int)((float)(digits + 2) * cell + 12) : 0) + (col + 0.25f) * cell,
                        r.y + (lower ? top + 6 : 0) + (app.show_ruler ? line : 0) + (row + 0.5f) * line };   /* the lower pane begins under the bar */
    return true;
}

/* Window > Splitter: Split places the bar between two panes, each with a view
 * of its own; a click in a pane, or F6, takes the keyboard there */
static void test_splitter(void) {
    char text[1100] = "", want[1200];
    ec_document *d;
    uint64_t serial;
    cui_vec2 at;
    cui_rect r;
    float before, bar;
    size_t caret, p;
    for (int i = 1; i <= 60; i++) {
        char line[16];
        snprintf(line, sizeof line, "line %02d\r\n", i);
        strcat(text, line);
    }
    if (!ec_app_open_text(&app, "panes.txt", text, strlen(text))) { CHECK(false); return; }
    d = shown();
    serial = d->serial;
    run(4);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    CHECK(!d->split && d->view.caret == 0);

    /* Split: the bar is placed first, here with the keys */
    run_keyed(EC_WINDOW_SPLIT);
    CHECK(app.split_placing.on && !d->split && split_at_is(app.split_placing.at, 0.5f) && status_has("Split: move the bar"));
    run(2);
    shot("92-split-placing");
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_UP, 0);
    CHECK(split_at_is(app.split_placing.at, 0.54f) && d->view.caret == 0);   /* the keys are the bar's: the caret stays */
    type("q");                                       /* and nothing reaches the text while the bar is placed */
    CHECK(d->doc.len == strlen(text));
    key(CUI_KEY_ENTER, 0);
    CHECK(!app.split_placing.on && d->split && split_at_is(d->split_at, 0.54f) && !d->split_active);
    CHECK(d->other.doc == &d->doc && d->other.caret == d->view.caret && d->other.top_line == d->view.top_line);
    run(3);
    shot("93-split-window");

    /* a click in the lower pane: its view is the live one, and what is typed goes there */
    CHECK(p1_pane_point(true, 3, 2, &at));
    click(at.x, at.y);
    run(2);
    CHECK(d->split_active && ec_view_caret_line(&d->view) == 3 && d->view.caret == (size_t)(strstr(text, "line 04") - text) + 2);
    CHECK(d->other.caret == 0);                      /* the upper pane keeps its own place */
    type("X");
    p = (size_t)(strstr(text, "line 04") - text);
    snprintf(want, sizeof want, "%.*sX%s", (int)(p + 2), text, text + p + 2);
    CHECK(text_is(want) && d->other.caret == 0);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(text));

    /* the wheel over the upper pane scrolls that pane alone */
    CHECK(p1_pane_point(false, 2, 2, &at));
    mouse(at.x, at.y, 2);
    cui_input_scroll(ui, 0, -3);
    run(2);
    CHECK(d->other.top_line >= 1 && d->view.top_line == 0);   /* the upper pane scrolled by itself: the lower one keeps the line the caret is on */
    CHECK(ec_view_caret_line(&d->other) == 0 && ec_view_caret_line(&d->view) == 3);

    /* Next Pane and Previous Pane: the views change places, the panes do not */
    key(CUI_KEY_F6, 0);
    CHECK(!d->split_active && ec_view_caret_line(&d->view) == 0 && ec_view_caret_line(&d->other) == 3);
    key(CUI_KEY_F6, CUI_MOD_SHIFT);
    CHECK(d->split_active && ec_view_caret_line(&d->view) == 3 && ec_view_caret_line(&d->other) == 0);

    /* the bar is dragged from where it is: the window is split where it is let go, and the caret does not move */
    before = d->split_at;
    caret = d->view.caret;
    CHECK(clip_advanced_rect(app.editor_id, &r));
    bar = r.y + (float)(int)((r.h - 6) * before) + 3;
    mouse(r.x + r.w * 0.5f, bar, 2);
    button(CUI_MOUSE_LEFT, true);
    CHECK(app.split_placing.on && app.split_placing.dragging);
    mouse(r.x + r.w * 0.5f, bar + 60, 3);
    button(CUI_MOUSE_LEFT, false);
    CHECK(!app.split_placing.on && d->split && d->split_at > before + 0.05f && d->view.caret == caret);

    /* Esc leaves the window as it was */
    before = d->split_at;
    run_keyed(EC_WINDOW_SPLIT);
    CHECK(app.split_placing.on && split_at_is(app.split_placing.at, before));
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ESCAPE, 0);
    CHECK(!app.split_placing.on && split_at_is(d->split_at, before) && d->split);

    /* the bar set at an edge: one pane again, the one with the keyboard */
    key(CUI_KEY_F6, 0);                              /* the upper pane has the keyboard: it is the view that stays */
    run_keyed(EC_WINDOW_SPLIT);
    for (int i = 0; i < 20; i++) key(CUI_KEY_UP, 0);
    CHECK(app.split_placing.on && app.split_placing.at == 0);
    key(CUI_KEY_ENTER, 0);
    CHECK(!app.split_placing.on && !d->split && ec_view_caret_line(&d->view) == 0 && status_has("one pane again"));
    run(2);
    key(CUI_KEY_F6, 0);
    CHECK(status_has("The window is not split"));
    run_keyed(EC_WINDOW_SPLIT);
    key(CUI_KEY_ENTER, 0);
    CHECK(d->split);
    clip_advanced_close(serial);
    unbind_key();
}

/* Document > Column Marker: the markers are the file type's, and they are
 * live: what Settings & Syntax keeps as the default does not change */
static void test_column_markers(void) {
    static const char source[] = "012345678901234567890123456789012345678901234567890123456789\r\nsecond line\r\n";
    int before[EC_TYPE_MARKER_MAX], type = ec_file_type_of_name_exact("Text");
    bool show = true, before_show;
    const int *markers;
    ec_document *d;
    uint64_t serial;
    if (type < 0) { CHECK(false); return; }
    markers = ec_file_type_column_markers(type, &show);
    memcpy(before, markers, sizeof before);
    before_show = show;
    if (!ec_app_open_text(&app, "columns.txt", source, sizeof source - 1)) { CHECK(false); return; }
    serial = shown()->serial;
    d = shown();
    run(4);
    CHECK(d->file_type == type);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    if (before[0] == 0 && before[1] == 0 && before[2] == 0 && before[3] == 0) {
        run_keyed(EC_DOC_COLUMN_MARKER_NEXT);             /* nothing is set yet */
        CHECK(status_has("no column marker") && d->view.caret == 0);
    }

    /* the dialog: Marker 1 - 20 are columns or nothing, Show markers */
    run_keyed(EC_DOC_COLUMN_MARKER_SET);
    CHECK(app.doc_options.markers_open);
    run(3);
    shot("84-set-column-marker");
    dialog_field("Set Column Marker", "Marker 1", "10");
    dialog_field("Set Column Marker", "Marker 2", "20");
    dialog_field("Set Column Marker", "Marker 4", "40");
    dialog_tick("Set Column Marker", "Show markers");
    dialog_click("Set Column Marker", "OK");
    run(3);
    CHECK(!app.doc_options.markers_open && status_has("3 column markers for the Text type") && app.editor_focused);
    markers = ec_file_type_column_markers(type, &show);
    CHECK(show && markers[0] == 10 && markers[1] == 20 && markers[3] == 40);
    CHECK(ec_file_type_options(type)->markers[0] == 0 && ec_file_type_options(type)->markers[1] == 0 && !ec_file_type_options(type)->show_markers);

    /* Next and Prev: the marker after (before) the caret's column, round the markers when there is none */
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run_keyed(EC_DOC_COLUMN_MARKER_NEXT);
    CHECK(ec_view_caret_col(&d->view) == 9 && status_has("Column marker at column 10"));
    run_keyed(EC_DOC_COLUMN_MARKER_NEXT);
    CHECK(ec_view_caret_col(&d->view) == 19);
    run_keyed(EC_DOC_COLUMN_MARKER_NEXT);
    CHECK(ec_view_caret_col(&d->view) == 39);
    run_keyed(EC_DOC_COLUMN_MARKER_NEXT);
    CHECK(ec_view_caret_col(&d->view) == 9);
    run_keyed(EC_DOC_COLUMN_MARKER_PREV);
    CHECK(ec_view_caret_col(&d->view) == 39);
    run_keyed(EC_DOC_COLUMN_MARKER_PREV);
    run_keyed(EC_DOC_COLUMN_MARKER_PREV);
    CHECK(ec_view_caret_col(&d->view) == 9);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run(2);
    shot("85-column-markers");

    /* Show Column Marker: on and off, for every document of the type */
    run_keyed(EC_DOC_COLUMN_MARKER_SHOW);
    ec_file_type_column_markers(type, &show);
    CHECK(!show && status_has("Column markers hidden"));
    run_keyed(EC_DOC_COLUMN_MARKER_SHOW);
    ec_file_type_column_markers(type, &show);
    CHECK(show && status_has("Column markers shown"));

    /* opened again, the dialog shows what was set; a wrong number keeps it
     * open; Cancel drops what was typed */
    run_keyed(EC_DOC_COLUMN_MARKER_SET);
    run(3);
    CHECK(strcmp(app.doc_options.marker_col[0], "10") == 0 && strcmp(app.doc_options.marker_col[3], "40") == 0 && app.doc_options.marker_show);
    dialog_field("Set Column Marker", "Marker 3", "many");
    dialog_click("Set Column Marker", "OK");
    run(4);
    CHECK(app.doc_options.markers_open && strstr(app.doc_options.error, "Marker 3:") && strstr(app.doc_options.error, "column number"));
    shot("86-set-column-marker-error");
    dialog_field("Set Column Marker", "Marker 3", "0");
    dialog_click("Set Column Marker", "Cancel");
    run(3);
    CHECK(!app.doc_options.markers_open);
    markers = ec_file_type_column_markers(type, &show);
    CHECK(markers[2] == 0 && markers[1] == 20);
    ec_file_type_set_column_markers(type, before, before_show);
    clip_advanced_close(serial);
    unbind_key();
}

/* View in Browser 1..4, the Tools page, and the Browser Toolbar */
static void test_view_in_browser(void) {
    static const char body[] = "<html><body><p>page</p></body></html>\r\n";
    char folder[1200], path[1300], expected[1500];
    void (*was)(ec_app *, const char *, const char *) = app.open_in_browser;
    ec_tools_prefs saved = app.prefs.tools;
    bool toolbar = app.show_browser_toolbar;
    int tab = -1, file_tab = -1;
    ec_document *d;
    cui_rect r;
    char *held;
    app.open_in_browser = on_open_in_browser;
    snprintf(folder, sizeof folder, "%s%cbrowser-tests", config, EC_SEP);
    EC_MKDIR(folder);
    snprintf(path, sizeof path, "%s%cpage one.html", folder, EC_SEP);
    test_fixture(path, body);
    memset(&app.prefs.tools, 0, sizeof app.prefs.tools);     /* as the program starts: the system's browser, and the document is saved before it is shown */

    /* a document without a file is shown from a copy of it, with the document's text */
    tab = ec_app_new(&app);
    if (tab < 0) { CHECK(false); goto restore; }
    run(3);
    type("nothing saved yet");
    browser_url[0] = 0;
    run_keyed(EC_VIEW_IN_BROWSER);
    held = text();
    CHECK(browser_program[0] == 0 && strncmp(browser_url, "file:///", 8) == 0 && strstr(browser_url, "preview-") && strstr(browser_url, ".txt"));
    CHECK(app.browser.folder && app.browser.written[0] && file_ends_with(app.browser.written[0], held ? held : ""));
    CHECK(status_has("Browser 1 shows file:///"));
    free(held);

    /* Browser 2 is the browser the Tools page names */
    snprintf(app.prefs.tools.browser[1], sizeof app.prefs.tools.browser[1], "C:\\Tools\\Second Browser.exe");
    run_keyed(EC_VIEW_IN_BROWSER_2);
    CHECK(strcmp(browser_program, "C:\\Tools\\Second Browser.exe") == 0 && status_has("Browser 2 shows"));

    /* a document with a file is saved first, and the file is what the browser is given */
    if (!ec_app_open(&app, path)) { CHECK(false); goto restore; }
    file_tab = app.active;
    d = shown();
    run(3);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    type("changed");
    CHECK(d->doc.modified);
    run_keyed(EC_VIEW_IN_BROWSER);
    p1_file_url(path, expected, sizeof expected);
    CHECK(!d->doc.modified && browser_program[0] == 0 && strcmp(browser_url, expected) == 0);
    CHECK(file_ends_with(path, "changed"));

    /* Use temporary file in browser preview: the changes stay in the document, the copy has them */
    app.prefs.tools.temp_file = true;
    type(" more");
    run_keyed(EC_VIEW_IN_BROWSER);
    held = text();
    CHECK(d->doc.modified && strstr(browser_url, "preview-") && strstr(browser_url, ".html"));
    CHECK(app.browser.copies >= 2 && app.browser.written[(app.browser.copies - 1) % EC_BROWSER_COPIES] != NULL);
    if (app.browser.copies >= 2) CHECK(file_ends_with(app.browser.written[(app.browser.copies - 1) % EC_BROWSER_COPIES], held ? held : ""));
    free(held);

    /* in the Web server root directory the address is the server's */
    app.prefs.tools.temp_file = false;
    type("!");
    snprintf(app.prefs.tools.web_root, sizeof app.prefs.tools.web_root, "%s", folder);
    run_keyed(EC_VIEW_IN_BROWSER);
    CHECK(!d->doc.modified && strcmp(browser_url, "http://localhost/page%20one.html") == 0);
    snprintf(app.prefs.tools.web_host, sizeof app.prefs.tools.web_host, "127.0.0.1:8080");
    run_keyed(EC_VIEW_IN_BROWSER);
    CHECK(strcmp(browser_url, "http://127.0.0.1:8080/page%20one.html") == 0);
    snprintf(app.prefs.tools.web_root, sizeof app.prefs.tools.web_root, "%s%celsewhere", config, EC_SEP);   /* not in the root: a file again */
    run_keyed(EC_VIEW_IN_BROWSER);
    CHECK(strcmp(browser_url, expected) == 0);
    /* a root whose name only begins the same way is not the file's root */
    snprintf(app.prefs.tools.web_root, sizeof app.prefs.tools.web_root, "%.*s", (int)(strlen(folder) - 1), folder);
    run_keyed(EC_VIEW_IN_BROWSER);
    CHECK(strcmp(browser_url, expected) == 0);

    /* the Browser Toolbar: Browser 1..4 and Go to URL */
    run_keyed(EC_VIEW_BROWSER_TOOLBAR);
    CHECK(app.show_browser_toolbar);
    run(3);
    shot("87-browser-toolbar");
    if (p1_scoped_rect("browser", "2", &r)) {
        click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        run(2);
    } else CHECK(false);
    CHECK(strcmp(browser_program, "C:\\Tools\\Second Browser.exe") == 0 && strcmp(browser_url, expected) == 0);
    {                                                     /* Go to URL: an icon button, whose id is mixed with its icon as cui_icon_button_ex mixes it */
        cui_rect q;
        cui_push_id(ui, "browser");
        q = cui_get_rect(ui, ec_hash(CUI_ICON_LINK, strlen(CUI_ICON_LINK), cui_make_id(ui, "Go to URL")));
        cui_pop_id(ui);
        if (q.w > 0 && q.h > 0) {
            click(q.x + q.w * 0.5f, q.y + q.h * 0.5f);
            run(3);
        } else CHECK(false);
    }
    CHECK(status_has("There is no URL or e-mail address"));
    run_keyed(EC_VIEW_BROWSER_TOOLBAR);
    CHECK(!app.show_browser_toolbar);

    /* the Tools page and the toolbar are kept with the session */
    app.show_browser_toolbar = true;
    snprintf(app.prefs.tools.web_root, sizeof app.prefs.tools.web_root, "%s", folder);
    if (ec_session_save(&app)) {
        ec_app *reopened = calloc(1, sizeof *reopened);
        CHECK(reopened != NULL);
        if (reopened) {
            ec_app_init(reopened, config);
            ec_session_load(reopened);
            CHECK(reopened->show_browser_toolbar);
            CHECK(strcmp(reopened->prefs.tools.browser[1], "C:\\Tools\\Second Browser.exe") == 0 && !reopened->prefs.tools.temp_file);
            CHECK(strcmp(reopened->prefs.tools.web_host, "127.0.0.1:8080") == 0 && strcmp(reopened->prefs.tools.web_root, folder) == 0);
            ec_app_free(reopened);
            free(reopened);
        }
    } else CHECK(false);
restore:
    app.show_browser_toolbar = toolbar;
    app.prefs.tools = saved;
    app.open_in_browser = was;
    clip_advanced_close(file_tab >= 0 && file_tab < app.count ? app.docs[file_tab].serial : 0);
    clip_advanced_close(tab >= 0 && tab < app.count ? app.docs[tab].serial : 0);
    unbind_key();
}

/* View > Toolbars/Views > Go to Drive List and Go to Custom Filter */
static void test_drive_list_and_filter(void) {
    char root[1200], drive[EC_PATH_MAX], was_folder[EC_PATH_MAX], was_masks[128];
    bool was_show = app.side.show;
    cui_rect r;
    snprintf(was_folder, sizeof was_folder, "%s", app.side.folder);
    snprintf(was_masks, sizeof was_masks, "%s", app.side.masks);
    if (!app.side.show || app.side.page != EC_SIDE_DIRECTORY) { key(CUI_KEY_3, CUI_MOD_ALT | CUI_MOD_SHIFT); run(2); }
    CHECK(app.side.show && app.side.page == EC_SIDE_DIRECTORY && !app.side.drives);

    /* the drive list takes the place of the folder's entries, and has the keyboard */
    run_keyed(EC_VIEW_GO_DRIVE_LIST);
    run(1);
    CHECK(app.side.show && app.side.page == EC_SIDE_DIRECTORY && app.side.drives && app.side.count >= 1);
    CHECK(ec_side_has_input(ui, &app) && app.side.list.selected == 0);
    CHECK(app.side.entries[0].name && strlen(app.side.entries[0].name) < 16 && app.side.entries[0].directory);
    snprintf(drive, sizeof drive, "%s", app.side.entries[0].name ? app.side.entries[0].name : "");
    shot("88-drive-list");
    key(CUI_KEY_ENTER, 0);                                /* taking one opens it */
    run(3);
    CHECK(!app.side.drives && strcmp(app.side.folder, drive) == 0);

    /* Backspace leaves the list for the folder it replaced */
    run_keyed(EC_VIEW_GO_DRIVE_LIST);
    run(1);
    CHECK(app.side.drives);
    key(CUI_KEY_BACKSPACE, 0);
    run(2);
    CHECK(!app.side.drives && strcmp(app.side.folder, drive) == 0);

    /* Go to Custom Filter: the File type field takes the keyboard, what it had selected */
    snprintf(root, sizeof root, "%s%cfind-files", config, EC_SEP);
    if (p1_scoped_rect(NULL, "directory path", &r)) {
        test_field(r.x + r.w * 0.5f, r.y + r.h * 0.5f, root);
        key(CUI_KEY_ENTER, 0);
        run(2);
    } else CHECK(false);
    CHECK(!app.side.drives && strcmp(app.side.folder, root) == 0);
    run_keyed(EC_VIEW_GO_CUSTOM_FILTER);
    run(2);
    CHECK(app.side.show && !app.side.drives && strcmp(app.side.masks, was_masks) == 0);
    CHECK(cui_focused_id(ui) == ec_side_filter_id(ui, &app));
    type("*.h");
    run(2);
    CHECK(strcmp(app.side.masks, "*.h") == 0);            /* in place of what was there, not in front of it */
    shot("89-custom-filter");
    key(CUI_KEY_ENTER, 0);                                /* the filter is given to the list */
    run(2);
    CHECK(strcmp(app.side.masks, "*.h") == 0 && app.side.count == 1 && app.side.entries[0].directory);   /* no file of the folder is .h; its sub-folder is still listed */

    /* as it was */
    if (p1_filter_rect(&r)) {
        test_field(r.x + r.w * 0.5f, r.y + r.h * 0.5f, was_masks);
        key(CUI_KEY_ENTER, 0);
        run(2);
    } else CHECK(false);
    if (p1_scoped_rect(NULL, "directory path", &r) && was_folder[0]) {
        test_field(r.x + r.w * 0.5f, r.y + r.h * 0.5f, was_folder);
        key(CUI_KEY_ENTER, 0);
        run(2);
    }
    if (strcmp(app.side.masks, was_masks) != 0 || (was_folder[0] && strcmp(app.side.folder, was_folder) != 0))
        fprintf(stderr, "     masks \"%s\" want \"%s\"; folder \"%s\" want \"%s\"\n", app.side.masks, was_masks, app.side.folder, was_folder);
    CHECK(strcmp(app.side.masks, was_masks) == 0 && (!was_folder[0] || strcmp(app.side.folder, was_folder) == 0));
    if (!was_show) {
        if (cui_focused_id(ui) == ec_side_filter_id(ui, &app) || cui_focused_id(ui) == cui_make_id(ui, "directory path")) { key(CUI_KEY_ESCAPE, 0); run(1); }
        if (app.side.show && app.side.page == EC_SIDE_DIRECTORY) { key(CUI_KEY_3, CUI_MOD_ALT | CUI_MOD_SHIFT); run(2); }
        CHECK(!app.side.show);
    }
    CHECK(!app.side.drives);
    unbind_key();
}
