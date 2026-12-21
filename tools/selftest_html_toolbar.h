/* The HTML strip uses icon + tooltip ids, and the same popup scope as the
 * menus in Customize Date/Time. Always click through the application hook. */
static void html_button(const char *name, const char *icon) {
    cui_push_id(ui, "html");
    cui_rect r = cui_get_rect(ui, ec_hash(icon, strlen(icon), cui_make_id(ui, name)));
    cui_pop_id(ui);
    CHECK(r.w > 0 && r.h > 0 && r.x >= 0 && r.x + r.w <= cui_viewport_size(ui).x);
    if (r.w > 0 && r.h > 0) dt_click_rect(r);
}

static void html_choice(const char *name, const char *icon, const char *item) {
    html_button(name, icon);
    run(4);
    CHECK(app.menu_open);
    cui_push_id(ui, "html");
    cui_push_id_int(ui, (int)(cui_make_id(ui, name) ^ 0x3E40u));
    cui_rect r = cui_get_rect(ui, cui_make_id(ui, item));
    cui_pop_id(ui);
    cui_pop_id(ui);
    CHECK(r.w > 0 && r.h > 0 && r.y >= 0 && r.y + r.h <= cui_viewport_size(ui).y);
    if (r.w > 0 && r.h > 0) dt_click_rect(r);
    run(4);
    CHECK(!app.menu_open);
}

static void test_html_toolbar(void) {
    static const char label[] = "EditCraft 中文";
    static const char bold[] = "<B>EditCraft 中文</B>";
    static const char linked[] = "<A HREF=\"docs/\">Guide</A>";
    uint64_t plain = 0, page = 0, second = 0;
    int before = app.count, exit_tab = doc_at("for-exit.txt");
    uint64_t exit_serial = exit_tab < 0 ? 0 : app.docs[exit_tab].serial;
    uint64_t exit_seq = exit_tab < 0 ? 0 : app.docs[exit_tab].doc.edit_seq;
    ec_html_toolbar original = app.html_toolbar;
    bool (*pick)(ec_app *, bool, char *, size_t) = app.pick_file;
    void (*browse)(ec_app *, const char *, const char *) = app.open_in_browser;
    bool temp = app.prefs.tools.temp_file;
    if (!rec_document("toolbar-note.txt", "note", &plain)) goto cleanup;
    run(3);
    CHECK(!ec_html_toolbar_visible(&app));
    run_keyed(EC_VIEW_HTML_TOOLBAR);
    CHECK(ec_html_toolbar_visible(&app));
    run(3);
    html_button("Italic", CUI_ICON_ITALIC);
    CHECK(app.html_toolbar.pending && text_is("note"));
    if (!rec_document("toolbar-page.html", label, &page)) goto cleanup;
    run(4);
    CHECK(ec_html_toolbar_visible(&app) && !app.html_toolbar.pending && text_is(label));  /* stale click discarded */
    run_keyed(EC_VIEW_HTML_TOOLBAR);
    CHECK(!ec_html_toolbar_visible(&app));
    if (!rec_document("toolbar-other.htm", "", &second)) goto cleanup;
    run(3);
    CHECK(!ec_html_toolbar_visible(&app));  /* a type override, not a per-tab flag */
    run_keyed(EC_VIEW_HTML_TOOLBAR);
    CHECK(ec_html_toolbar_visible(&app));
    clip_advanced_close(second);
    second = 0;
    CHECK(shown() && shown()->serial == page && ec_html_toolbar_visible(&app));
    if (!shown() || shown()->serial != page) goto cleanup;
    app.open_in_browser = on_open_in_browser;
    app.prefs.tools.temp_file = true;
    browser_url[0] = 0;
    html_button("Browse", CUI_ICON_GLOBE);
    CHECK(!browser_url[0] && app.html_toolbar.pending);
    run(2);
    CHECK(strstr(browser_url, "preview-") && strstr(browser_url, ".html") && text_is(label));
    app.open_in_browser = browse;
    app.prefs.tools.temp_file = temp;

    key(CUI_KEY_A, CUI_MOD_CTRL);
    html_button("Bold", CUI_ICON_BOLD);
    CHECK(text_is(label) && app.html_toolbar.pending);  /* release queues; it does not edit */
    run(2);
    CHECK(text_is(bold) && !app.html_toolbar.pending);
    size_t start, end;
    ec_view_sel(&shown()->view, &start, &end);
    CHECK(start == (size_t)(strstr(bold, label) - bold) && end == start + strlen(label));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(label) && ec_view_has_sel(&shown()->view));
    html_button("Anchor", CUI_ICON_LINK);
    run(2);
    CHECK(text_is("<A HREF=\"\">EditCraft 中文</A>"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(label));
    key(CUI_KEY_A, CUI_MOD_CTRL);
    html_choice("Heading", CUI_ICON_HASH, "Heading 2");
    CHECK(text_is("<H2>EditCraft 中文</H2>"));
    shot("118-html-toolbar");
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(label));
    run_keyed(EC_DOC_READ_ONLY);
    CHECK(shown()->doc.read_only);
    html_button("Bold", CUI_ICON_BOLD);
    run(2);
    CHECK(!app.html_toolbar.pending && text_is(label));
    run_keyed(EC_DOC_READ_ONLY);
    CHECK(!shown()->doc.read_only);

    key(CUI_KEY_A, CUI_MOD_CTRL);
    cui_set_viewport(ui, 420, EC_HEIGHT, 1);
    run(5);
    html_choice("More HTML tools", CUI_ICON_ELLIPSIS, "Preformatted");
    CHECK(text_is("<PRE>EditCraft 中文</PRE>"));
    cui_set_viewport(ui, EC_WIDTH, EC_HEIGHT, 1);
    run(5);
    html_button("Preformatted", CUI_ICON_TERMINAL);
    run(2);
    CHECK(text_is(label));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is("<PRE>EditCraft 中文</PRE>"));
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_BACKSPACE, 0);
    html_button("Anchor", CUI_ICON_LINK);
    run(2);
    CHECK(text_is("<A HREF=\"\"></A>") && shown()->view.caret == strlen("<A HREF=\"") && shown()->view.clip_count == 2);
    type("docs/");
    key(CUI_KEY_TAB, 0);
    type("Guide");
    key(CUI_KEY_TAB, 0);
    CHECK(text_is(linked) && !shown()->view.clip_ranges && shown()->view.caret == strlen(linked));
    app.pick_file = on_pick;
    html_button("Image", CUI_ICON_IMAGE);
    run(2);
    CHECK(text_is(linked));  /* cancelled file picker */
    mods_hold(CUI_MOD_SHIFT);
    html_button("Image", CUI_ICON_IMAGE);
    mods_release();
    run(2);
    CHECK(text_is("<A HREF=\"docs/\">Guide</A><IMG SRC=\"\" ALT=\"\">") && shown()->view.clip_ranges);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(linked));
    html_choice("Table", CUI_ICON_GRID_3X3, "2 x 2");
    CHECK(shown()->view.clip_ranges && shown()->view.clip_count == 4);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(linked));
    clip_advanced_close(page);
    page = 0;
    CHECK(shown() && shown()->serial == plain && ec_html_toolbar_visible(&app));
    if (shown() && shown()->serial == plain) {
        run_keyed(EC_VIEW_HTML_TOOLBAR);
        CHECK(!ec_html_toolbar_visible(&app) && text_is("note"));
    }
cleanup:
    app.pick_file = pick;
    app.html_toolbar = original;
    unbind_key();
    clip_advanced_close(second);
    clip_advanced_close(page);
    clip_advanced_close(plain);
    CHECK(app.count == before);
    if (exit_serial) {
        exit_tab = doc_at("for-exit.txt");
        CHECK(exit_tab >= 0 && app.docs[exit_tab].serial == exit_serial && app.docs[exit_tab].doc.modified &&
              app.docs[exit_tab].doc.edit_seq == exit_seq);
    }
    run(3);
}
