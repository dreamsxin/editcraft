/* Use the same process runner as a configured ctags command, with a local
 * stand-in that only writes the fixture in the test's private directory. */
static void test_tag_navigation(void) {
    static const char refs[] = "draw parse choose stale missing\nrender";
    static const char source[] = "// file\nint draw(void);\nint choose(void);\n";
    static const char other[] = "int choose(int n);\nint parse(void);\n";
    static const char records[] =
        "!_TAG_FILE_FORMAT\t2\t/extended/\n"
        "draw\tone file.c\t2;\"\tf\n"
        "parse\ttwo.c\t/^int parse(void);$/;\"\tkind:f\n"
        "choose\tone file.c\t3;\"\tf\n"
        "choose\ttwo.c\t1;\"\tf\n"
        "choose\ttwo.c\t1;\"\tf\n"
        "stale\ttwo.c\t/^does not exist$/;\"\tf\n"
        "missing\tmissing.c\t1;\"\tf\n"
        "renderFrame\tone file.c\t2\n"
        "renderFrame\ttwo.c\t1\n"
        "renderNode\ttwo.c\t1\n";
    ec_tags *t = &app.tags;
    if (!t->config) { CHECK(false); return; }
    char folder[EC_PATH_MAX], tags[EC_PATH_MAX], one[EC_PATH_MAX], two[EC_PATH_MAX], file[EC_PATH_MAX];
    snprintf(folder, sizeof folder, "%s%ctag fixtures", config, EC_SEP);
    snprintf(tags, sizeof tags, "%s%ctags", folder, EC_SEP);
    snprintf(one, sizeof one, "%s%cone file.c", folder, EC_SEP);
    snprintf(two, sizeof two, "%s%ctwo.c", folder, EC_SEP);
    snprintf(file, sizeof file, "%s%ccaller.c", folder, EC_SEP);
    CHECK(ec_host_make_dir(folder));
    test_fixture(tags, records);
    test_fixture(one, source);
    test_fixture(two, other);
    test_fixture(file, refs);
    bool nav = app.navigation.enabled;
    if (!nav) run_keyed(EC_SEARCH_GO_BACK_ENABLE);
    uint64_t original = 0;
    if (!rec_document(file, refs, &original)) goto cleanup;
    run(3);
    int before = app.count;
    key(CUI_KEY_F9, CUI_MOD_SHIFT);
    CHECK(app.count == before + 1 && text_is(source) && shown()->view.caret == (size_t)(strstr(source, "draw") - source));
    type("!");
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(shown()->serial == original && shown()->view.caret == 0);
    key(CUI_KEY_F9, CUI_MOD_SHIFT);
    CHECK(app.count == before + 1 && shown()->doc.modified && text_is("// file\nint !draw(void);\nint choose(void);\n"));
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(shown()->serial == original);
    if (shown()->serial != original) goto cleanup;
    at((size_t)(strstr(refs, "stale") - refs));
    run(2);
    key(CUI_KEY_F9, CUI_MOD_SHIFT);
    CHECK(shown()->serial == original && project_tab(two) < 0 && status_has("Cannot locate"));
    at((size_t)(strstr(refs, "missing") - refs));
    run(2);
    key(CUI_KEY_F9, CUI_MOD_SHIFT);
    CHECK(shown()->serial == original && app.count == before + 1 && status_has("Cannot locate"));
    at((size_t)(strstr(refs, "choose") - refs));
    run(2);
    key(CUI_KEY_F9, CUI_MOD_SHIFT);
    run(3);
    CHECK(t->choosing && t->hit_count == 2 && app.dialog_open);
    CHECK(status_has("Choose one of 2 definitions of choose."));
    shot("115-go-to-definition");
    key(CUI_KEY_ESCAPE, 0);
    run(4);
    CHECK(!t->choosing && !t->hits && shown()->serial == original);
    key(CUI_KEY_F9, CUI_MOD_SHIFT);
    run(3);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    run(4);
    CHECK(!t->choosing && !t->hits && text_is(other) && shown()->view.caret == (size_t)(strstr(other, "choose") - other));
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(shown()->serial == original && shown()->view.caret == (size_t)(strstr(refs, "choose") - refs));
    at((size_t)(strstr(refs, "parse") - refs));
    run(2);
    key(CUI_KEY_F9, CUI_MOD_SHIFT);
    CHECK(text_is(other) && shown()->view.caret == (size_t)(strstr(other, "parse") - other));
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(shown()->serial == original);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    key(CUI_KEY_F2, CUI_MOD_ALT);
    run(3);
    CHECK(app.suggest.open && app.suggest.shown_count == 2);
    key(CUI_KEY_ENTER, 0);
    CHECK(text_is("draw parse choose stale missing\nrenderFrame"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(refs));
    key(CUI_KEY_END, CUI_MOD_CTRL);
    run_keyed(EC_EDIT_SUGGEST_CTAGS);
    CHECK(app.suggest.open && app.suggest.shown_count == 2);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_TAB, 0);
    CHECK(text_is("draw parse choose stale missing\nrenderNode"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    ec_tag_category *c = &t->config->categories[0];
    c->count = 1;
    snprintf(c->files[0], sizeof c->files[0], "%s", tags);
    t->config->include = true;
    key(CUI_KEY_F2, 0);
    CHECK(app.suggest.open && app.suggest.shown_count == 2);
    key(CUI_KEY_ESCAPE, 0);
    test_fixture(tags, "renderChanged\ttwo.c\t1\n");
    key(CUI_KEY_F2, CUI_MOD_ALT);
    CHECK(app.suggest.open && app.suggest.shown_count == 1 && !strcmp(app.suggest.words[app.suggest.shown[0]], "renderChanged"));
    key(CUI_KEY_ESCAPE, 0);
    run_keyed(EC_SEARCH_CTAGS_RUN);
    CHECK(status_has("Choose a command") && !app.user_tools.job);
    CHECK(ec_session_save(&app));
    ec_app *fresh = calloc(1, sizeof *fresh);
    CHECK(fresh != NULL);
    if (fresh) {
        ec_app_init(fresh, config);
        ec_session_load(fresh);
        ec_tag_config *cfg = fresh->tags.config;
        CHECK(cfg && cfg->include && cfg->count == 1 && cfg->categories[0].count == 1 && !strcmp(cfg->categories[0].files[0], tags));
        ec_app_free(fresh);
        free(fresh);
    }
    c->count = 0;
    t->config->include = false;
cleanup:
    unbind_key();
    if (t->choosing) { key(CUI_KEY_ESCAPE, 0); run(3); }
    if (app.suggest.open) key(CUI_KEY_ESCAPE, 0);
    if (project_tab(two) >= 0) clip_advanced_close(app.docs[project_tab(two)].serial);
    if (project_tab(one) >= 0) clip_advanced_close(app.docs[project_tab(one)].serial);
    clip_advanced_close(original);
    if (!nav) { run_keyed(EC_SEARCH_GO_BACK_ENABLE); unbind_key(); }
    ec_host_remove(tags);
    ec_host_remove(one);
    ec_host_remove(two);
    ec_host_remove(file);
    ec_host_remove_dir(folder);
}
