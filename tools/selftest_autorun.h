/* Include after selftest_tool_options.h. Seed only known child invocations;
 * even if a UI edit misses its target, no real application should be run. */
static bool autorun_fixture(const char *cfg, const char *program) {
    FILE *file = ec_host_open_write(cfg);
    if (!file) return false;
    bool ok = fputs("EditCraft.UserTools.4\t0\n", file) >= 0;
    for (int i = 0; i < EC_TOOL_GROUPS; i++)
        if (fprintf(file, "group\tGroup %d\n", i + 1) < 0) ok = false;
    if (fprintf(file, "auto-open\tOn Open\n"
                      "tool\tOpen fixture\t%s\t--fixture-user-tool opened\t\t\t1\t0\t0\t1\t2\t0\t\t\t0\n"
                      "auto-save\tOn Save\n"
                      "tool\tSave fixture\t%s\t--fixture-user-tool saved\t\t\t1\t0\t0\t1\t2\t0\t\t\t0\n",
                program, program) < 0) ok = false;
    return fclose(file) == 0 && ok;
}

static void test_autorun(void) {
    char *folder = ec_host_exe_dir();
#ifdef _WIN32
    char *program = folder ? ec_path_join(folder, "ec_selftest.exe") : NULL;
#else
    char *program = folder ? ec_path_join(folder, "ec_selftest") : NULL;
#endif
    char *cfg = ec_path_join(config, "user-tools.cfg");
    char *path = ec_path_join(config, "auto run.txt");
    bool (*old_picker)(ec_app *, bool, char *, size_t) = app.pick_file;
    char old_path[sizeof picked];
    memcpy(old_path, picked, sizeof picked);
    int tab = -1;
    bool ready = program && cfg && path && ec_host_exists(program) && autorun_fixture(cfg, program) && tool_help_fixture(path);
    CHECK(ready);
    if (!ready) goto cleanup;
    ec_user_tools_free(&app);
    ec_user_tools_init(&app);
    CHECK(!app.user_tools.auto_enabled && ec_user_tools_count(&app) == 0);
    CHECK(!ec_user_tools_group_name(&app, EC_TOOL_GROUPS));
    run_keyed(EC_TOOLS_CONFIGURE_USER_TOOLS);
    tool_options_select("tool trigger", -1, 1, "Auto Run: Open");
    CHECK(app.user_tools.group == EC_TOOL_GROUPS && app.user_tools.entry == 0);
    if (app.user_tools.group != EC_TOOL_GROUPS || app.user_tools.entry != 0) goto cleanup;
    tool_control("tool menu text", 0, "Check after open");
    tool_options_select("tool trigger", -1, 2, "Auto Run: Save");
    CHECK(app.user_tools.group == EC_TOOL_GROUPS + 1 && app.user_tools.entry == 0);
    if (app.user_tools.group != EC_TOOL_GROUPS + 1 || app.user_tools.entry != 0) goto cleanup;
    tool_control("tool menu text", 0, "Check after save");
    shot("119-auto-run-groups");
    tool_control("OK", -1, NULL);
    CHECK(!app.user_tools.open && !app.user_tools.auto_enabled && ec_user_tools_count(&app) == 0);
    if (app.user_tools.open) goto cleanup;
    ec_user_tools_free(&app);
    ec_user_tools_init(&app);
    run_keyed(EC_TOOLS_USER_TOOLS);
    CHECK(!app.user_tools.job && status_has("No User Tool"));
    app.pick_file = on_pick_path;
    snprintf(picked, sizeof picked, "%s", path);
    key(CUI_KEY_O, CUI_MOD_CTRL);
    bool opened = shown() && shown()->doc.path && strcmp(shown()->doc.path, path) == 0;
    CHECK(opened && !app.user_tools.job && !app.user_tools.auto_serial);
    if (!opened) goto cleanup;
    tab = app.active;
    type("first");
    key(CUI_KEY_S, CUI_MOD_CTRL);
    CHECK(!shown()->doc.modified && !app.user_tools.job && !app.user_tools.auto_serial);
    key(CUI_KEY_F4, CUI_MOD_CTRL);
    run(2);
    tab = -1;
    run_keyed(EC_TOOLS_AUTO_RUN_GROUPS);
    CHECK(app.user_tools.auto_enabled && !app.user_tools.job);
    key(CUI_KEY_O, CUI_MOD_CTRL);
    opened = shown() && shown()->doc.path && strcmp(shown()->doc.path, path) == 0;
    CHECK(opened && app.user_tools.job);
    if (!opened) goto cleanup;
    tab = app.active;
    /* Save reaches the input queue before the next process poll. A busy
     * capture must drop this event rather than replacing or queuing output. */
    key(CUI_KEY_S, CUI_MOD_CTRL);
    tool_options_wait();
    CHECK(tool_options_output("opened") && strstr(app.output.summary, "Check after open"));
    key(CUI_KEY_O, CUI_MOD_CTRL); /* activating the same tab is not a second open */
    CHECK(!app.user_tools.job && !app.user_tools.auto_serial);
    type("second");
    key(CUI_KEY_S, CUI_MOD_CTRL);
    CHECK(!shown()->doc.modified && app.user_tools.job);
    tool_options_wait();
    CHECK(tool_options_output("saved") && strstr(app.output.summary, "Check after save"));
    run_keyed(EC_TOOLS_AUTO_RUN_GROUPS);
    CHECK(!app.user_tools.auto_enabled);
    type("third");
    key(CUI_KEY_S, CUI_MOD_CTRL);
    CHECK(!shown()->doc.modified && !app.user_tools.job && !app.user_tools.auto_serial);

    run_keyed(EC_TOOLS_AUTO_RUN_GROUPS);
    CHECK(app.user_tools.auto_enabled);
    ec_user_tools_free(&app);
    ec_user_tools_init(&app);
    CHECK(!app.user_tools.auto_enabled && !app.user_tools.auto_serial);
    run_keyed(EC_TOOLS_CONFIGURE_USER_TOOLS);
    tool_options_select("tool trigger", -1, 2, "Auto Run: Save");
    tool_control("tool argument", 0, "--fixture-user-tool $(ProjectName)");
    tool_control("OK", -1, NULL);
    CHECK(app.user_tools.open && strstr(app.user_tools.error, "macros"));

cleanup:
    if (app.user_tools.open) { run(4); tool_control("Cancel", -1, NULL); }
    ec_user_tools_free(&app);
    if (cfg) ec_host_remove(cfg);
    ec_user_tools_init(&app);
    if (tab >= 0) {
        ec_app_close_tab(&app, tab);
        run(2);
        if (app.ask == EC_ASK_CLOSE) plain_click("EditCraft", "Don't save");
    }
    app.pick_file = old_picker;
    memcpy(picked, old_path, sizeof picked);
    app.output.show = false;
    ec_output_clear(&app.output);
    unbind_key();
    if (path) ec_host_remove(path);
    free(path); free(cfg); free(program); free(folder);
}
