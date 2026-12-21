/* The entire category tree should fit even in a 640 x 480 viewport. */
static cui_rect pref_rect(const char *label, bool category) {
    cui_id dialog = cui_make_id(ui, "Preferences") ^ 0xD1A106u;
    cui_push_id_int(ui, (int)dialog);
    if (category) cui_push_id(ui, "categories");
    cui_rect r = cui_get_rect(ui, cui_make_id(ui, label));
    if (category) cui_pop_id(ui);
    cui_pop_id(ui);
    return r;
}

static void check_preferences_tree(void) {
    static const char *const labels[] = {
        "General", "Fonts", "Colors", "Print", "File", "Settings & Syntax", "Templates",
        "Tools", "User tools", "Keyboard", "Spell checker", "Toolbar", "Layout"
    };
    cui_rect pages = pref_rect("preferences pages", false);
    float last = pages.y;
    float size = cui_theme_get(ui)->text_body * cui_theme_get(ui)->font_scale;
    for (size_t i = 0; i < sizeof labels / sizeof labels[0]; i++) {
        cui_rect r = pref_rect(labels[i], true);
        float text_width = cui_measure_text(ui, CUI_FONT_MEDIUM, size, labels[i], -1).width;
        CHECK(r.w >= text_width + 42 && r.h >= size);
        CHECK(r.y >= last - 1 && r.y + r.h <= pages.y + pages.h + 1);
        last = r.y + r.h;
    }
    cui_rect ok = pref_rect("OK", false);
    CHECK(ok.y >= last && ok.y + ok.h <= cui_viewport_size(ui).y - 24);
    cui_push_id_int(ui, (int)(cui_make_id(ui, "Preferences") ^ 0xD1A106u));
    cui_rect home = cui_get_rect(ui, cui_make_id(ui, "HOME key goes to first non-space character") ^ 0xC0EC0001u);
    cui_pop_id(ui);
    CHECK(home.h > 0 && home.y + home.h <= pages.y + pages.h + 1);
}

static void test_preferences_tree(void) {
    int old_page = app.preferences.page;
    bool home = app.prefs.smart_home, restore = app.prefs.restore_place;
    int limit = app.prefs.recent_limit;
    app.preferences.page = 0;
    run_keyed(EC_TOOLS_PREFERENCES);
    run(6);
    CHECK(app.preferences.open);
    if (!app.preferences.open) return;
    check_preferences_tree();
    cui_rect general = pref_rect("General", true);
    click(general.x + 12, general.y + general.h / 2);
    run(4);
    CHECK(app.preferences.collapsed[0] && pref_rect("File", true).y < general.y + general.h * 2);
    click(general.x + 12, general.y + general.h / 2);
    run(4);
    CHECK(!app.preferences.collapsed[0]);
    pref_page("Settings & Syntax");
    CHECK(app.preferences.page == 4 && pref_rect("General", true).y == general.y);
    pref_page("General");
    key(CUI_KEY_LEFT, 0);
    CHECK(app.preferences.collapsed[0]);
    key(CUI_KEY_DOWN, 0);
    CHECK(app.preferences.page == 2);
    key(CUI_KEY_UP, 0);
    key(CUI_KEY_RIGHT, 0);
    CHECK(app.preferences.page == 0 && !app.preferences.collapsed[0]);
    cui_set_viewport(ui, 640, 480, 1);
    run(10);
    check_preferences_tree();
    shot("129-preferences-compact");
    cui_set_viewport(ui, 640, 450, 1);
    run(8);
    check_preferences_tree();
    pref_page("Layout");
    CHECK(app.preferences.page == 7);
    pref_page("General");
    cui_set_viewport(ui, EC_WIDTH, EC_HEIGHT, 1);
    run(8);
    pref_tick("Restore cursor and scroll position");
    pref_tick("HOME key goes to first non-space character");
    cui_rect number = pref_rect("recent file limit", false);
    /* The last 56 points are the stepper buttons. */
    test_field(number.x + 18, number.y + number.h / 2, "20");
    CHECK(app.preferences.draft.recent_limit == 20);
    pref_button("Apply");
    CHECK(app.preferences.open && !app.prefs.smart_home && !app.prefs.restore_place && app.prefs.recent_limit == 20);
    pref_tick("HOME key goes to first non-space character");
    pref_button("Cancel");
    CHECK(!app.preferences.open && !app.prefs.smart_home);
    unbind_key();
    CHECK(ec_session_save(&app));
    ec_app *fresh = calloc(1, sizeof *fresh);
    CHECK(fresh != NULL);
    if (fresh) {
        ec_app_init(fresh, config);
        ec_session_load(fresh);
        CHECK(!fresh->prefs.smart_home && !fresh->prefs.restore_place && fresh->prefs.recent_limit == 20);
        CHECK(fresh->recent_count <= fresh->prefs.recent_limit);
        ec_app_free(fresh);
        free(fresh);
    }
    uint64_t serial = 0;
    if (rec_document("pref-home.txt", "   word", &serial)) {
        run(3);
        key(CUI_KEY_END, 0);
        key(CUI_KEY_HOME, CUI_MOD_SHIFT);
        CHECK(shown()->view.caret == 0 && shown()->view.anchor == strlen("   word"));
        app.prefs.smart_home = true;
        key(CUI_KEY_END, 0);
        key(CUI_KEY_HOME, 0);
        CHECK(shown()->view.caret == strlen("   "));
        clip_advanced_close(serial);
    }
    app.prefs.smart_home = home;
    app.prefs.restore_place = restore;
    app.prefs.recent_limit = limit;
    app.preferences.page = old_page;
    CHECK(ec_session_save(&app));
}
