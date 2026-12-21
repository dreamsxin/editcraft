/* Tools > Spell Check: real command queue, text input and dialog clicks. */
static void spell_click(const char *id, cui_id mark) {
    float x = 0, y = 0;
    bool found = app.spell.open && control_in("Spell Checker", app.spell.generation, id, mark, &x, &y);
    CHECK(found);
    if (found) click(x, y);
    run(5);
}

static bool spell_selected(const char *word) {
    char actual[128];
    ec_document *d = shown();
    if (!app.spell.open || !d || d->view.anchor > d->view.caret) return false;
    size_t n = ec_doc_copy(&d->doc, d->view.anchor, d->view.caret, actual, sizeof actual);
    return n == strlen(word) && !strcmp(actual, word);
}

static void spell_start(void) {
    run_keyed(EC_TOOLS_SPELL_CHECK);
    run(5);
}

static void spell_edits(void) {
    static const char source[] = "<p title=\"helo > tip\">中文 HELLO ScanDisk ABC https://helo.test me@helo.test</p>\r\n"
                                 "helo helo world\r\nhelo <b id='helo'>hello</b> mistakennn";
    static const char replaced[] = "<p title=\"helo > tip\">中文 HELLO ScanDisk ABC https://helo.test me@helo.test</p>\r\n"
                                   "helo help world\r\nhelp <b id='helo'>hello</b> mistakennn";
    static const char corrected[] = "<p title=\"helo > tip\">中文 HELLO ScanDisk ABC https://helo.test me@helo.test</p>\r\n"
                                    "helo help world\r\nhelp <b id='helo'>hello</b> world";
    if (!ec_app_open_text(&app, "spell.html", source, strlen(source))) { CHECK(false); return; }
    uint64_t serial = shown()->serial;
    spell_start();
    CHECK(spell_selected("helo") && shown()->view.anchor == (size_t)(strstr(source, "helo helo") - source));
    spell_click("Ignore", 0);
    CHECK(spell_selected("helo") && shown()->view.anchor == (size_t)(strstr(source, "helo world") - source));
    shot("121-spell-checker");
    spell_click("help", 0x115E0008u);
    spell_click("Replace All", 0);
    CHECK(text_is(replaced) && spell_selected("mistakennn"));
    /* No suggestion: Replace is disabled until Change to is edited. */
    spell_click("Replace", 0);
    CHECK(text_is(replaced) && spell_selected("mistakennn"));
    float x = 0, y = 0;
    bool found = control_in("Spell Checker", app.spell.generation, "spell change", 0, &x, &y);
    CHECK(found);
    if (found) test_field(x, y, "world");
    spell_click("Replace", 0);
    CHECK(!app.spell.open && text_is(corrected));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(replaced));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && !ec_doc_can_undo(&shown()->doc));
    type("new");
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && shown()->view.caret <= shown()->doc.len);
    clip_advanced_close(serial);
}

static void spell_user_words(void) {
    static const char source[] = "Northwind Northwind northwind Fabrikam fabrikam skippable skippable";
    if (!ec_app_open_text(&app, "spell.txt", source, strlen(source))) { CHECK(false); return; }
    uint64_t serial = shown()->serial;
    spell_start();
    CHECK(spell_selected("Northwind"));
    spell_click("Add", 0);
    CHECK(spell_selected("northwind"));
    spell_click("Ignore", 0);
    CHECK(spell_selected("Fabrikam"));
    spell_click("Add uncap", 0);
    CHECK(spell_selected("skippable"));
    spell_click("Ignore All", 0);
    CHECK(!app.spell.open && text_is(source) && !shown()->doc.modified);
    /* Reopen: exact and folded words came back from disk, ignores did not. */
    spell_start();
    CHECK(spell_selected("northwind"));
    spell_click("Ignore", 0);
    CHECK(spell_selected("skippable"));
    spell_click("Close", 0);
    CHECK(!app.spell.open);
    clip_advanced_close(serial);
}

static void spell_batches(void) {
    static const char line[] = "hello world\n";
    char source[400 * (sizeof line - 1) + 520 * (sizeof "helo\n" - 1) + 1];
    char corrected[400 * (sizeof line - 1) + 520 * (sizeof "hello\n" - 1) + 1];
    size_t pos = 0;
    for (int i = 0; i < 400; i++) {
        memcpy(source + pos, line, sizeof line - 1);
        pos += sizeof line - 1;
    }
    memcpy(corrected, source, pos);
    for (size_t i = 0; i < 520; i++) {
        memcpy(source + pos + i * (sizeof "helo\n" - 1), "helo\n", sizeof "helo\n");
        memcpy(corrected + pos + i * (sizeof "hello\n" - 1), "hello\n", sizeof "hello\n");
    }
    if (!ec_app_open_text(&app, "spell-read-only.txt", source, strlen(source))) { CHECK(false); return; }
    ec_document *d = shown();
    d->doc.read_only = true;
    run_keyed(EC_TOOLS_SPELL_CHECK);
    CHECK(app.spell.open && d->view.anchor != pos);
    run(8);
    CHECK(spell_selected("helo") && d->view.anchor == pos);
    spell_click("Replace All", 0);
    CHECK(spell_selected("helo") && text_is(source) && !ec_doc_can_undo(&d->doc));
    spell_click("Ignore All", 0);
    CHECK(!app.spell.open);
    d->doc.read_only = false;
    spell_start();
    CHECK(spell_selected("helo"));
    spell_click("Replace All", 0);
    run(6);
    CHECK(!app.spell.open && text_is(corrected));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && !ec_doc_can_undo(&d->doc));
    clip_advanced_close(d->serial);
}

static void test_spell(void) {
    ec_spell_options saved = app.prefs.spell;
    int before = app.count, exit_tab = doc_at("for-exit.txt");
    uint64_t exit_serial = exit_tab < 0 ? 0 : app.docs[exit_tab].serial;
    uint64_t exit_seq = exit_tab < 0 ? 0 : app.docs[exit_tab].doc.edit_seq;
    char *path = ec_path_join(config, "spell-english.txt");
    char *user = ec_path_join(app.config_dir, "spell-user.txt");
    if (!path || !user || ec_host_exists(user)) { CHECK(false); free(path); free(user); return; }
    test_fixture(path, "hello\nhelp\nworld\n");
    char *absolute = ec_host_full_path(path);
    if (absolute && strlen(absolute) < sizeof app.prefs.spell.language[0]) {
        app.prefs.spell = (ec_spell_options){ .ignore_urls = true, .ignore_caps = true, .ignore_mixed = true,
                                           .skip_html = true, .latin_only = true, .system = false };
        memcpy(app.prefs.spell.language[0], absolute, strlen(absolute) + 1);
        spell_edits();
        spell_batches();
        spell_user_words();
        CHECK(ec_host_remove(user));
        CHECK(ec_host_remove(path));
        /* Missing dictionary still offers the Preferences page. */
        if (ec_app_open_text(&app, "spell-missing.txt", "hello", strlen("hello"))) {
            uint64_t serial = shown()->serial;
            spell_start();
            CHECK(app.spell.open);
            spell_click("Options", 0);
            CHECK(!app.spell.open && app.preferences.open && app.preferences.page == 11);
            if (app.preferences.open) plain_click("Preferences", "Cancel");
            run(5);
            CHECK(!app.preferences.open);
            clip_advanced_close(serial);
        } else CHECK(false);
    } else { CHECK(false); ec_host_remove(path); }
    app.prefs.spell = saved;
    unbind_key();
    CHECK(app.count == before);
    if (exit_serial) {
        exit_tab = doc_at("for-exit.txt");
        CHECK(exit_tab >= 0 && app.docs[exit_tab].serial == exit_serial && app.docs[exit_tab].doc.edit_seq == exit_seq);
    }
    free(absolute);
    free(path);
    free(user);
}
