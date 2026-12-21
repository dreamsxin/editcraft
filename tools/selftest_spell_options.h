/* Open the last Preferences page through the same shortcut and navigation as a user. */
static void test_spell_options(void) {
    const ec_spell_options original = app.prefs.spell;
    int old_page = app.preferences.page;
    bool (*old_picker)(ec_app *, bool, char *, size_t) = app.pick_file;
    char old_picked[sizeof picked];
    memcpy(old_picked, picked, sizeof picked);
    const cui_id tick = 0xC0EC0001u;
#ifdef _WIN32
    const char *first = "C:\\Word lists\\English.txt", *second = "C:\\Word lists\\补充.txt";
    app.prefs.spell = (ec_spell_options){ .system = true, .language = { "en-US" } };
#else
    const char *first = "/tmp/Word lists/English.txt", *second = "/tmp/Word lists/补充.txt";
    app.prefs.spell = (ec_spell_options){ 0 };
#endif
    app.preferences.page = 0;
    run_keyed(EC_TOOLS_PREFERENCES);
    run(16);
    preferences_control("Spell checker", NULL, 0, 0x4A570005u, NULL);
    CHECK(app.preferences.open && app.preferences.page == 11);
    ec_spell_options *draft = &app.preferences.draft.spell;
    preferences_control("Skip HTML tags", NULL, 0, tick, NULL);
    CHECK(draft->skip_html && !app.prefs.spell.skip_html);
#ifdef _WIN32
    preferences_control("Language 2", NULL, (int)app.preferences.spell_generation, 0, "en-GB");
    CHECK(draft->system && !strcmp(draft->language[1], "en-GB"));
#endif
    preferences_control("Cancel", NULL, 0, 0, NULL);
    CHECK(!app.preferences.open && !app.prefs.spell.skip_html && !app.prefs.spell.language[1][0]);

    run_keyed(EC_TOOLS_PREFERENCES);
    run(4);
    CHECK(app.preferences.open && app.preferences.page == 11 && !draft->skip_html);
#ifdef _WIN32
    preferences_control("Use system Spell Checker API", NULL, 0, tick, NULL);
    CHECK(!draft->system && !draft->language[0][0]);
#endif
    preferences_control("Ignore URLs and E-mail addresses", NULL, 0, tick, NULL);
    preferences_control("Ignore all-caps words", NULL, 0, tick, NULL);
    preferences_control("Ignore mixed case", NULL, 0, tick, NULL);
    preferences_control("Skip HTML tags", NULL, 0, tick, NULL);
    preferences_control("Check the Latin alphabet only", NULL, 0, tick, NULL);
    preferences_control("Language 1", NULL, (int)app.preferences.spell_generation, 0, "relative.txt");
    preferences_control("OK", NULL, 0, 0, NULL);
    CHECK(app.preferences.open && app.preferences.spell_error[0]);
    app.pick_file = on_pick_path;
    snprintf(picked, sizeof picked, "%s\ninvalid", first);
    preferences_control("Browse", "Language 1", 0, 0, NULL);
    CHECK(app.preferences.spell_error[0] && !strcmp(draft->language[0], "relative.txt"));
    snprintf(picked, sizeof picked, "%s", first);
    preferences_control("Browse", "Language 1", 0, 0, NULL);
    CHECK(!app.preferences.spell_error[0] && !strcmp(draft->language[0], first));
    preferences_control("Language 2", NULL, (int)app.preferences.spell_generation, 0, second);
    CHECK(!strcmp(draft->language[1], second) && !app.prefs.spell.language[1][0]);
    shot("123-spell-options");
    preferences_control("OK", NULL, 0, 0, NULL);
    CHECK(!app.preferences.open && !app.prefs.spell.system && app.prefs.spell.ignore_urls &&
          app.prefs.spell.ignore_caps && app.prefs.spell.ignore_mixed && app.prefs.spell.skip_html && app.prefs.spell.latin_only);
    CHECK(!strcmp(app.prefs.spell.language[0], first) && !strcmp(app.prefs.spell.language[1], second));
    unbind_key();
    CHECK(ec_session_save(&app));
    ec_app *fresh = calloc(1, sizeof *fresh);
    CHECK(fresh != NULL);
    if (fresh) {
        ec_app_init(fresh, config);
        fresh->prefs.spell = (ec_spell_options){ .system = true };
        ec_session_load(fresh);
        const ec_spell_options *saved = &fresh->prefs.spell;
        CHECK(!saved->system && saved->ignore_urls && saved->ignore_caps && saved->ignore_mixed && saved->skip_html && saved->latin_only);
        CHECK(!strcmp(saved->language[0], first) && !strcmp(saved->language[1], second));
        ec_app_free(fresh);
        free(fresh);
    }
    app.pick_file = old_picker;
    memcpy(picked, old_picked, sizeof picked);
    app.preferences.page = old_page;
    app.prefs.spell = original;
    CHECK(ec_session_save(&app));
}
