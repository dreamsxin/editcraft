/* Include after selftest_p0m2.h. Prefer actual button IDs here: the same
 * IDs are how Context Help locates the original standard buttons. */
static cui_rect standard_button_rect(const char *tip, const char *icon) {
    cui_push_id(ui, "standard");
    cui_push_id(ui, tip);
    cui_rect rect = cui_get_rect(ui, cui_make_id(ui, icon));
    cui_pop_id(ui);
    cui_pop_id(ui);
    return rect;
}

static void toolbar_setting(const char *name, cui_id mark, const char *value) {
    preferences_control(name, NULL, (int)app.preferences.toolbar.generation, mark, value);
}

static void toolbar_select_row(const char *list, const char *label) {
    cui_id dialog = cui_make_id(ui, "Preferences") ^ 0xD1A106u;
    cui_push_id_int(ui, (int)dialog);
    cui_push_id_int(ui, (int)app.preferences.toolbar.generation);
    cui_rect view = cui_get_rect(ui, cui_make_id(ui, list));
    cui_push_id(ui, list);
    cui_rect row = cui_get_rect(ui, cui_make_id(ui, label) ^ 0x115E0008u);
    cui_pop_id(ui);
    cui_pop_id(ui);
    cui_pop_id(ui);
    bool visible = row.w > 0 && row.h > 0 && row.y >= view.y && row.y + row.h <= view.y + view.h;
    CHECK(visible);
    if (visible) click(row.x + row.w / 2, row.y + row.h / 2);
    run(4);
}

static void test_toolbar_settings(void) {
    const ec_toolbar_config original = app.prefs.toolbar;
    const bool visible = app.show_toolbar, ruler = app.show_ruler;
    const int page = app.preferences.page;
    const cui_id tick = 0xC0EC0001u;
    ec_toolbar_config *draft = &app.preferences.draft.toolbar;
    int count;
    app.prefs.toolbar = (ec_toolbar_config){ 0 };
    const ec_toolbar_item *defaults = ec_toolbar_items(&app.prefs.toolbar, &count);
    CHECK(defaults[0].command == EC_FILE_NEW_TEXT && defaults[1].command == EC_FILE_OPEN);
    CHECK(defaults[count - 1].command == EC_VIEW_FONT_SMALLER);
    if (!visible) { run_keyed(EC_VIEW_TOOLBAR); unbind_key(); }
    run(4);
    cui_rect create = standard_button_rect("New", CUI_ICON_FILE);
    cui_rect open = standard_button_rect("Open", CUI_ICON_FOLDER_OPEN);
    CHECK(create.w > 0 && open.x > create.x);

    app.preferences.page = 0;
    run_keyed(EC_TOOLS_PREFERENCES);
    run(16);
    pref_page("Toolbar");
    run(8);
    CHECK(app.preferences.open && app.preferences.page == 12);
    toolbar_setting("Remove", 0, NULL);
    CHECK(draft->count == count - 1 && draft->items[0].command == EC_FILE_OPEN && !app.prefs.toolbar.custom);
    toolbar_setting("toolbar filter", 0, "compare");
    toolbar_select_row("Commands", "Compare Files");
    toolbar_setting("Add", 0, NULL);
    CHECK(draft->count == count && draft->items[count - 1].command == EC_FILE_SVN_COMPARE_FILES);
    preferences_control("Cancel", NULL, 0, 0, NULL);
    CHECK(!app.preferences.open && !app.prefs.toolbar.custom);

    run_keyed(EC_TOOLS_PREFERENCES);
    run(8);
    CHECK(app.preferences.open && app.preferences.page == 12 && !draft->custom);
    toolbar_select_row("Toolbar", "Open");
    toolbar_setting("Show button", tick, NULL);
    CHECK(draft->items[1].hidden && !app.prefs.toolbar.custom);
    toolbar_setting("toolbar filter", 0, "ruler");
    toolbar_select_row("Commands", "Ruler");
    toolbar_setting("Add", 0, NULL);
    CHECK(draft->count == count + 1 && draft->items[count].command == EC_VIEW_RULER);
    toolbar_setting("Move Up", 0, NULL);
    CHECK(draft->items[count - 1].command == EC_VIEW_RULER);
    toolbar_setting("Move Down", 0, NULL);
    CHECK(draft->items[count].command == EC_VIEW_RULER);
    toolbar_setting("Move Up", 0, NULL);
    toolbar_setting("Separator before", tick, NULL);
    toolbar_setting("toolbar filter", 0, "");
    run(16);
    CHECK(draft->items[count - 1].separator && !app.prefs.toolbar.custom);
    shot("130-toolbar-settings");
    preferences_control("OK", NULL, 0, 0, NULL);
    unbind_key();
    CHECK(!app.preferences.open && app.prefs.toolbar.count == count + 1 && app.prefs.toolbar.items[1].hidden);
    cui_rect save = standard_button_rect("Save", CUI_ICON_SAVE);
    cui_rect added = standard_button_rect("Ruler", CUI_ICON_GRIP_VERTICAL);
    cui_rect smaller = standard_button_rect("Smaller font", CUI_ICON_ZOOM_OUT);
    CHECK(save.x == open.x && added.w > 0 && added.x < smaller.x);
    if (added.w > 0) {
        key(CUI_KEY_F1, CUI_MOD_SHIFT);
        click(added.x + added.w / 2, added.y + added.h / 2);
        run(4);
        CHECK(app.help.open && app.help.context_command == EC_VIEW_RULER && app.show_ruler == ruler);
        key(CUI_KEY_ESCAPE, 0);
        run(4);
        click(added.x + added.w / 2, added.y + added.h / 2);
        CHECK(app.show_ruler == ruler);     /* the release queued it */
        run(4);
        CHECK(app.show_ruler != ruler);
        click(added.x + added.w / 2, added.y + added.h / 2);
        run(4);
        CHECK(app.show_ruler == ruler);
    }

    CHECK(ec_session_save(&app));
    ec_app *fresh = calloc(1, sizeof *fresh);
    CHECK(fresh != NULL);
    if (fresh) {
        ec_app_init(fresh, config);
        ec_session_load(fresh);
        const ec_toolbar_config *saved = &fresh->prefs.toolbar;
        CHECK(saved->custom && saved->count == count + 1);
        CHECK(saved->items[1].command == EC_FILE_OPEN && saved->items[1].hidden);
        CHECK(saved->items[count - 1].command == EC_VIEW_RULER && saved->items[count - 1].separator);
        CHECK(saved->items[count].command == EC_VIEW_FONT_SMALLER);
        ec_app_free(fresh);
        free(fresh);
    }

    /* A bad tail cannot install even the otherwise valid first command. */
    ec_toolbar_config parsed = { 0 };
    ec_toolbar_read(&parsed, "EC_SEARCH_FIND,|!EC_VIEW_RULER");
    CHECK(parsed.count == 2 && parsed.items[0].command == EC_SEARCH_FIND && parsed.items[1].hidden && parsed.items[1].separator);
    static const char *const bad[] = { "", "1", "EC_FILE_OPEN,", "EC_FILE_OPEN,,EC_FILE_SAVE", "EC_FILE_OPEN,unknown",
        "EC_FILE_OPEN,!EC_FILE_OPEN", "EC_FILE_OPEN,EC_FILE_DELETE_FILE", "EC_FILE_OPEN,EC_TOOLS_USER_TOOLS",
        "EC_FILE_OPEN,EC_FILE_NEW_BROWSER", "EC_FILE_OPEN,!!EC_EDIT_COPY" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        ec_toolbar_read(&parsed, bad[i]);
        CHECK(parsed.count == 2 && parsed.items[0].command == EC_SEARCH_FIND && parsed.items[1].command == EC_VIEW_RULER);
    }
    ec_toolbar_read(&parsed, "EC_FILE_OPEN,|!EC_FILE_SVN_COMPARE_FILES,EC_FILE_SAVE");
    CHECK(parsed.custom && parsed.count == 3 && parsed.items[0].command == EC_FILE_OPEN &&
          parsed.items[1].command == EC_FILE_SVN_COMPARE_FILES && parsed.items[1].hidden &&
          parsed.items[1].separator && parsed.items[2].command == EC_FILE_SAVE);
    ec_toolbar_read(&parsed, "none");
    CHECK(parsed.custom && !parsed.count);

    run_keyed(EC_TOOLS_PREFERENCES);
    run(8);
    toolbar_setting("Reset Default", 0, NULL);
    CHECK(!draft->custom && app.prefs.toolbar.custom);
    preferences_control("OK", NULL, 0, 0, NULL);
    unbind_key();
    CHECK(!app.preferences.open && !app.prefs.toolbar.custom);
    CHECK(standard_button_rect("New", CUI_ICON_FILE).x == create.x && standard_button_rect("Open", CUI_ICON_FOLDER_OPEN).x == open.x);
    if (!visible) { run_keyed(EC_VIEW_TOOLBAR); unbind_key(); }
    app.preferences.page = page;
    app.prefs.toolbar = original;
    CHECK(ec_session_save(&app));
    run(3);
}
