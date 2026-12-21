/* Window > Others (Always on Top, Minimize as Tray Icon, Scroll Sync, Next/Prev Document Row), File > Others
 * (Lock Files, Properties), View > Cursor Indicator and Edit > Clipboard > Undo/Redo to Last Save. There is no
 * window in the self-test: what it is asked of the system is answered by stand-ins, as Full Screen is. The locks
 * are the system's own, and "another program" is a file opened by the test outside of the application. */

static int top_calls, tray_calls, properties_calls;
static bool last_top, last_tray, host_minimized;
static char properties_path[EC_PATH_MAX];

static bool on_stay_on_top(ec_app *a, bool on) { (void)a; top_calls++; last_top = on; return true; }
static bool on_minimized(ec_app *a) { (void)a; return host_minimized; }
static bool on_tray(ec_app *a, bool on) { (void)a; tray_calls++; last_tray = on; return true; }
static bool on_properties(ec_app *a, const char *path) {
    (void)a;
    properties_calls++;
    snprintf(properties_path, sizeof properties_path, "%s", path);
    return true;
}

/* how many pixels of the picture are of this colour */
static int pixels_of(cui_color color) {
    const cui_draw_data *dd;
    unsigned char *px;
    int w, h, n = 0;
    run(2);
    dd = cui_get_draw_data(ui);
    w = dd->width_px;
    h = dd->height_px;
    px = (unsigned char *)malloc((size_t)w * h * 4);
    if (!px) return -1;
    cui_sw_render(renderer, dd, px, w, h, w * 4, CUI_SW_RGBA);
    for (size_t i = 0; i < (size_t)w * h; i++)
        if (px[i * 4] == color.r && px[i * 4 + 1] == color.g && px[i * 4 + 2] == color.b) n++;
    free(px);
    return n;
}

static void test_window_commands(void) {
    static const char alpha[] = "alpha\nbeta\n";
    static const char saved[] = "alpha\nbeta\ntail";
    static const char ten[] = "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n";
    char folder[EC_PATH_MAX], one[EC_PATH_MAX], two[EC_PATH_MAX], three[EC_PATH_MAX], four[EC_PATH_MAX];
    char renamed[EC_PATH_MAX], long_file[EC_PATH_MAX], other_file[EC_PATH_MAX], lines[1200], row[16];
    uint64_t serial[6] = {0};
    ec_layout_prefs layout = app.prefs.layout;
    bool was_top = app.always_on_top, was_tray = app.tray_icon, was_sync = app.scroll_sync, was_indicator = app.show_cursor_indicator;
    bool tabs = app.show_tabs, ruler = app.show_ruler, numbers = app.show_line_numbers;
    FILE *other;
    int base = app.count, one_tab, long_tab, other_tab, before, after;
    ec_document *a, *b;
    cui_color danger = cui_color_of(ui, CUI_COLOR_DANGER);
    CHECK(base == 1);
    if (base != 1) return;
    app.show_tabs = app.show_ruler = app.show_line_numbers = true;
    snprintf(folder, sizeof folder, "%s%cwindow fixtures", config, EC_SEP);
    snprintf(one, sizeof one, "%s%cone.txt", folder, EC_SEP);
    snprintf(two, sizeof two, "%s%ctwo.txt", folder, EC_SEP);
    snprintf(three, sizeof three, "%s%cthree.txt", folder, EC_SEP);
    snprintf(four, sizeof four, "%s%cfour.txt", folder, EC_SEP);
    snprintf(renamed, sizeof renamed, "%s%crenamed-lock.txt", folder, EC_SEP);
    snprintf(long_file, sizeof long_file, "%s%clong.txt", folder, EC_SEP);
    snprintf(other_file, sizeof other_file, "%s%cother.txt", folder, EC_SEP);
    CHECK(ec_host_make_dir(folder));
    test_fixture(one, alpha);
    test_fixture(two, ten);
    test_fixture(three, "third\n");
    lines[0] = 0;
    for (int i = 0; i < 60; i++) { snprintf(row, sizeof row, "line %02d\n", i); strcat(lines, row); }
    test_fixture(long_file, lines);
    test_fixture(other_file, lines);

    /* ---- Edit > Clipboard > Undo/Redo to Last Save ---- */
    CHECK(ec_app_open(&app, one));
    run(3);
    serial[0] = shown()->serial;
    one_tab = app.active;
    key(CUI_KEY_END, CUI_MOD_CTRL);
    type("tail");
    run_keyed(EC_FILE_SAVE);                                 /* the place to come back to */
    CHECK(text_is(saved) && !shown()->doc.modified);
    type("!");
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    type("x");
    CHECK(text_is("xalpha\nbeta\ntail!") && shown()->doc.modified);
    run_keyed(EC_EDIT_UNDO_REDO_LAST_SAVE);
    CHECK(text_is(saved) && !shown()->doc.modified && status_has("Undone back to the last save of one.txt"));
    run_keyed(EC_EDIT_UNDO_REDO_LAST_SAVE);
    CHECK(text_is(saved) && status_has("one.txt is as it was last saved"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(alpha) && shown()->doc.modified);          /* undone by hand past the save: forward to it again */
    run_keyed(EC_EDIT_UNDO_REDO_LAST_SAVE);
    CHECK(text_is(saved) && !shown()->doc.modified && status_has("Redone up to the last save of one.txt"));
    CHECK(shown()->view.caret == strlen(saved));              /* where the saved step ended */
    key(CUI_KEY_Y, CUI_MOD_CTRL);
    key(CUI_KEY_Y, CUI_MOD_CTRL);
    CHECK(text_is("xalpha\nbeta\ntail!") && shown()->doc.modified);   /* the changes are to be had again with Redo */
    key(CUI_KEY_END, CUI_MOD_CTRL);

    /* A branch before the save drops that state, even at the same history depth. */
    run_keyed(EC_EDIT_UNDO_REDO_LAST_SAVE);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    type("branch");
    CHECK(shown()->doc.modified && !ec_doc_can_to_saved(&shown()->doc));
    run_keyed(EC_EDIT_UNDO_REDO_LAST_SAVE);
    CHECK(shown()->doc.modified && text_is("alpha\nbeta\nbranch") && status_has("Cannot reach"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(alpha) && shown()->view.caret <= shown()->doc.len);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    type("tail!");
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    type("x");
    key(CUI_KEY_END, CUI_MOD_CTRL);

    /* ---- File > Others > Lock Files ---- */
    CHECK(!app.lock_files && !shown()->lock);
    run_keyed(EC_FILE_LOCK_FILES);
    CHECK(app.lock_files && shown()->lock && status_has("Lock Files on: 1 locked"));   /* the document without a file is not counted */
    CHECK(app.docs[base - 1].lock == NULL);
#ifdef _WIN32
    other = fopen(one, "r+b");                                /* another program */
    CHECK(other == NULL);
    if (other) fclose(other);
    CHECK(!ec_host_remove(one) && ec_host_exists(one));
#endif
    type("?");
    run_keyed(EC_FILE_SAVE);                                 /* this program goes on saving it, and holds it again */
    CHECK(!shown()->doc.modified && text_is("xalpha\nbeta\ntail!?") && shown()->lock);
    other = fopen(one, "rb");                                /* reading is left to everyone */
    CHECK(other != NULL);
    if (other) fclose(other);
    CHECK(ec_app_open(&app, two));                           /* a file opened from now on is held too */
    run(3);
    serial[1] = shown()->serial;
    CHECK(shown()->lock);
    CHECK(ec_app_open(&app, three));
    run(3);
    serial[2] = shown()->serial;
    CHECK(shown()->lock && app.count == base + 3);
    /* Rename lets the file go for a moment, and holds it again under its new name */
    run_keyed(EC_WINDOW_1 + one_tab);
    CHECK(app.active == one_tab && shown()->lock);
    run_keyed(EC_FILE_RENAME);
    dialog_field("Rename", "new name", "renamed-lock.txt");
    dialog_click("Rename", "OK");
    run(4);
    CHECK(!app.doc_options.rename_open && !ec_host_exists(one) && ec_host_exists(renamed) && shown()->lock);
    test_fixture(four, "busy");
#ifdef _WIN32
    other = fopen(renamed, "r+b");
    CHECK(other == NULL);
    if (other) fclose(other);
    other = fopen(four, "r+b");
    CHECK(other != NULL);
#else
    ec_host_lock *busy = ec_host_lock_file(four);
    CHECK(busy != NULL);
#endif
    CHECK(ec_app_open(&app, four));
    run(3);
    serial[3] = shown()->serial;
    CHECK(!shown()->lock && status_has("could not lock"));
    run_keyed(EC_FILE_LOCK_FILES);
    run_keyed(EC_FILE_LOCK_FILES);
    CHECK(app.lock_files && status_has("3 locked, 1 failed") && !shown()->lock);
#ifdef _WIN32
    if (other) fclose(other);
#else
    ec_host_unlock(busy);
#endif
    run_keyed(EC_WINDOW_1 + one_tab);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    type("#");
    run_keyed(EC_FILE_SAVE);
    CHECK(!shown()->doc.modified && shown()->lock);
    /* a closed document lets its file go */
#ifdef _WIN32
    other = fopen(two, "r+b");
    CHECK(other == NULL);
    if (other) fclose(other);
#endif
    clip_advanced_close(serial[1]);
    serial[1] = 0;
    other = fopen(two, "wb");
    CHECK(other != NULL);
    if (other) fputs(ten, other);
    if (other) fclose(other);
    CHECK(app.count == base + 3);
    CHECK(ec_app_open(&app, two));                           /* and opened again, it is held again */
    run(3);
    serial[1] = shown()->serial;
    CHECK(shown()->lock);
    run_keyed(EC_FILE_LOCK_FILES);                           /* off: all of them */
    CHECK(!app.lock_files && !shown()->lock && status_has("Lock Files off"));
    other = fopen(renamed, "r+b");
    CHECK(other != NULL);
    if (other) fclose(other);
    other = fopen(two, "wb");
    CHECK(other != NULL);
    if (other) fputs(ten, other);
    if (other) fclose(other);

    /* ---- File > Others > Properties: the system's sheet of the document's file ---- */
    run_keyed(EC_WINDOW_1 + one_tab);
    app.file_properties = on_properties;
    run_keyed(EC_FILE_PROPERTIES);
    CHECK(properties_calls == 1 && !strcmp(properties_path, renamed));
    app.file_properties = NULL;

    /* ---- Window > Others > Scroll Sync ---- */
    CHECK(ec_app_open(&app, long_file));
    run(3);
    serial[4] = shown()->serial;
    CHECK(ec_app_open(&app, other_file));
    run(3);
    serial[5] = shown()->serial;
    long_tab = project_tab(long_file);
    other_tab = project_tab(other_file);
    CHECK(long_tab >= 0 && other_tab >= 0 && long_tab < 9 && other_tab < 9);
    if (long_tab < 0 || other_tab < 0 || long_tab >= 9 || other_tab >= 9) goto cleanup;
    run_keyed(EC_WINDOW_1 + long_tab);
    a = &app.docs[long_tab];
    b = &app.docs[other_tab];
    key(CUI_KEY_PAGE_DOWN, 0);
    key(CUI_KEY_PAGE_DOWN, 0);
    CHECK(a->view.top_line > 5 && b->view.top_line == 0);    /* the other document stays where it is */
    run_keyed(EC_WINDOW_SCROLL_SYNC);
    CHECK(app.scroll_sync && status_has("Scroll Sync on"));
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    CHECK(a->view.top_line == 0 && b->view.top_line == 0 && b->view.top_row == 0);   /* the place of the one shown is everyone's */
    run_keyed(EC_WINDOW_1 + other_tab);
    key(CUI_KEY_PAGE_DOWN, 0);
    key(CUI_KEY_PAGE_DOWN, 0);
    CHECK(b->view.top_line > 5 && a->view.top_line == b->view.top_line && a->view.top_row == b->view.top_row);   /* it goes both ways */
    size_t scrolled = b->view.top_line;
    CHECK(app.docs[one_tab].view.top_line == ec_doc_line_count(&app.docs[one_tab].doc) - 1);
    run_keyed(EC_WINDOW_1 + long_tab);
    CHECK(shown()->view.top_line == scrolled && !shown()->view.caret);
    cui_rect editor = cui_get_rect(ui, app.editor_id);
    mouse(editor.x + editor.w / 2, editor.y + editor.h / 2, 2);
    cui_input_scroll(ui, 0, 2);
    run(1);
    CHECK(a->view.top_line < scrolled && a->view.top_line == b->view.top_line);
    scrolled = a->view.top_line;
    run_keyed(EC_WINDOW_1 + other_tab);
    run_keyed(EC_WINDOW_SCROLL_SYNC);
    CHECK(!app.scroll_sync);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    CHECK(b->view.top_line == 0 && a->view.top_line == scrolled);   /* off: each stays where it is */

    /* ---- Window > Others > Next Document Row, Prev Document Row: the tab at the same place in the row under or over ---- */
    app.prefs.layout = ec_layout_defaults();
    app.prefs.layout.tab_min_rows = app.prefs.layout.tab_max_rows = 2;
    run_keyed(EC_WINDOW_1 + other_tab);
    int first_row = (app.count + 1) / 2;
    CHECK(app.tab_rows.count == 2 && app.tab_rows.ends[0] == first_row && app.tab_rows.ends[1] == app.count);
    run_keyed(EC_WINDOW_PREV_ROW);
    CHECK(app.active == other_tab - first_row);
    run_keyed(EC_WINDOW_PREV_ROW);
    CHECK(app.active == other_tab - first_row);
    run_keyed(EC_WINDOW_NEXT_ROW);
    CHECK(app.active == other_tab);
    run_keyed(EC_WINDOW_NEXT_ROW);
    CHECK(app.active == other_tab);
    run_keyed(EC_WINDOW_1 + first_row - 1);
    run_keyed(EC_WINDOW_NEXT_ROW);  /* the shorter row ends one column earlier */
    CHECK(app.active == other_tab);
    shot("116-document-rows");
    app.prefs.layout = ec_layout_defaults();
    run(4);
    CHECK(!ec_window_can_run(&app, EC_WINDOW_PREV_ROW) && !ec_window_can_run(&app, EC_WINDOW_NEXT_ROW));
    app.prefs.layout = layout;

    /* ---- View > Cursor Indicator: the caret's column in the ruler and its row beside the line numbers ---- */
    run_keyed(EC_WINDOW_1 + long_tab);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_DOWN, 0);
    for (int i = 0; i < 5; i++) key(CUI_KEY_RIGHT, 0);
    unbind_key();
    before = pixels_of(danger);
    CHECK(!app.show_cursor_indicator);
    key(CUI_KEY_C, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(app.show_cursor_indicator && status_has("Cursor indicator on"));
    after = pixels_of(danger);
    CHECK(after > before + 40);                              /* two triangles of the indicator's colour */
    shot("117-cursor-indicator");
    run_keyed(EC_VIEW_RULER);
    int gutter_only = pixels_of(danger);
    CHECK(gutter_only > before && gutter_only < after);
    run_keyed(EC_VIEW_RULER);
    unbind_key();
    key(CUI_KEY_C, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(!app.show_cursor_indicator && pixels_of(danger) <= before + 8);

    /* ---- Always on Top and Minimize as Tray Icon: what the window is asked ---- */
    app.stay_on_top = on_stay_on_top;
    run_keyed(EC_WINDOW_ALWAYS_ON_TOP);
    CHECK(app.always_on_top && top_calls == 1 && last_top);
    run_keyed(EC_WINDOW_ALWAYS_ON_TOP);
    CHECK(!app.always_on_top && top_calls == 2 && !last_top);
    app.stay_on_top = NULL;
    run_keyed(EC_WINDOW_ALWAYS_ON_TOP);                      /* nowhere to ask: not changed */
    CHECK(!app.always_on_top && top_calls == 2 && status_has("could not be changed"));
    app.window_minimized = on_minimized;
    app.window_tray = on_tray;
    run_keyed(EC_WINDOW_TRAY_ICON);
    CHECK(app.tray_icon && tray_calls == 0);                 /* on: nothing until the window is minimized */
    host_minimized = true;
    run(2);
    CHECK(app.tray_hidden && tray_calls == 1 && last_tray);
    host_minimized = false;                                  /* the icon was clicked: the window is back */
    run(2);
    CHECK(!app.tray_hidden && tray_calls == 2 && !last_tray);
    run_keyed(EC_WINDOW_TRAY_ICON);
    CHECK(!app.tray_icon);
    host_minimized = true;
    run(2);
    CHECK(!app.tray_hidden && tray_calls == 2);              /* off: minimized as any window */
    host_minimized = false;
    run(1);
    app.window_minimized = NULL;
    app.window_tray = NULL;

    /* the session keeps the settings (Lock Files is for this running of the program only) */
    app.always_on_top = app.tray_icon = app.scroll_sync = app.show_cursor_indicator = true;
    CHECK(ec_session_save(&app));
    ec_app *fresh = calloc(1, sizeof *fresh);
    CHECK(fresh != NULL);
    if (fresh) {
        ec_app_init(fresh, config);
        ec_session_load(fresh);
        CHECK(fresh->always_on_top && fresh->tray_icon && fresh->scroll_sync && fresh->show_cursor_indicator && !fresh->lock_files);
        CHECK(fresh->count == base + 6);
        ec_app_free(fresh);
        free(fresh);
    }
cleanup:
    app.prefs.layout = layout;
    app.always_on_top = was_top;
    app.tray_icon = was_tray;
    app.scroll_sync = was_sync;
    app.show_cursor_indicator = was_indicator;
    app.show_tabs = tabs;
    app.show_ruler = ruler;
    app.show_line_numbers = numbers;
    if (app.lock_files) run_keyed(EC_FILE_LOCK_FILES);
    app.stay_on_top = NULL;
    app.window_tray = NULL;
    app.window_minimized = NULL;
    for (int i = 0; i < 6; i++) clip_advanced_close(serial[i]);
    unbind_key();
    run(4);
    CHECK(app.count == base);
    CHECK(ec_session_save(&app));
    ec_host_remove(one);
    ec_host_remove(two);
    ec_host_remove(three);
    ec_host_remove(four);
    ec_host_remove(renamed);
    ec_host_remove(long_file);
    ec_host_remove(other_file);
    CHECK(ec_host_remove_dir(folder));
}
