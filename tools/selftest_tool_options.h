/* The child appends to the marker in Initial directory. This records both
 * ordering and the exact argv independently of what Output Window displays. */
static int tool_options_fixture(int argc, char **argv) {
    if (argc != 4 || strcmp(argv[1], "--fixture-user-tool-phase") != 0) return -1;
    FILE *marker = fopen("tool-options.log", "ab");
    if (!marker) return 98;
    bool written = fprintf(marker, "%s: %s\n", argv[2], argv[3]) > 0;
    if (fclose(marker) != 0 || !written) return 99;
    printf("%s: %s\n", argv[2], argv[3]);
    if (strcmp(argv[2], "main") == 0) puts("fixture.c(7, 2); fixture diagnostic");
    fflush(stdout);
    if (strcmp(argv[2], "fail") == 0) return 23;
    if (strcmp(argv[2], "wait") == 0) EC_TEST_PAUSE_MS(15000);
    return 0;
}

static bool tool_options_marker(const char *path, const char *expected) {
    FILE *file = ec_host_open_read(path);
    if (!file) return false;
    char bytes[512];
    size_t size = fread(bytes, 1, sizeof bytes, file);
    fclose(file);
    return size == strlen(expected) && memcmp(bytes, expected, size) == 0;
}

static bool tool_options_output(const char *text) {
    for (int i = 0; i < app.output.count; i++)
        if (strcmp(app.output.rows[i].text, text) == 0) return true;
    return false;
}

static void tool_options_configure(const char *program, const char *argument) {
    run_keyed(EC_TOOLS_CONFIGURE_USER_TOOLS);
    CHECK(app.user_tools.open && app.user_tools.entry == 0);
    if (!app.user_tools.open || app.user_tools.entry < 0) return;
    tool_control("Pre-run", app.user_tools.entry, NULL);
    CHECK(app.user_tools.pre_open);
    if (program) tool_control("pre-run command", -1, program);
    tool_control("pre-run argument", -1, argument);
    tool_control("Back", -1, NULL);
    CHECK(!app.user_tools.pre_open);
    tool_control("OK", -1, NULL);
    CHECK(!app.user_tools.open);
}

static void tool_options_wait(void) {
    for (int i = 0; app.user_tools.job && i < 500; i++) {
        EC_TEST_PAUSE_MS(10);
        run(1);
    }
    CHECK(!app.user_tools.job);
}

static void tool_options_select(const char *id, int scope, int item, const char *label) {
    if (!tool_control(id, scope, NULL)) return;
    cui_id dialog = cui_make_id(ui, "User Tools") ^ 0xD1A106u;
    cui_push_id_int(ui, (int)dialog);
    cui_push_id_int(ui, (int)app.user_tools.generation);
    if (scope >= 0) cui_push_id_int(ui, scope);
    cui_id popup = cui_make_id(ui, id) ^ 0x5E1Eu;
    cui_push_id_int(ui, (int)popup);
    cui_push_id_int(ui, item);
    cui_rect row = cui_get_rect(ui, cui_make_id(ui, label));
    cui_pop_id(ui);
    cui_pop_id(ui);
    if (scope >= 0) cui_pop_id(ui);
    cui_pop_id(ui);
    cui_pop_id(ui);
    CHECK(row.w > 0 && row.h > 0);
    if (row.w > 0 && row.h > 0) click(row.x + row.w * 0.5f, row.y + row.h * 0.5f);
    run(3);
}

static int tool_help_calls;
static bool tool_help_accept;
static char tool_help_path[EC_PATH_MAX];

static bool tool_help_open(const char *path) {
    tool_help_calls++;
    snprintf(tool_help_path, sizeof tool_help_path, "%s", path);
    return tool_help_accept;
}

static bool tool_help_fixture(const char *path) {
    FILE *file = ec_host_open_write(path);
    if (!file) return false;
    bool ok = fputs("Help dispatch fixture\n", file) >= 0;
    return fclose(file) == 0 && ok;
}

static void test_user_tool_help(const char *cfg, const char *program) {
    char *folder = ec_host_full_path(config);
    char *hlp = folder ? ec_path_join(folder, "guide \xe4\xb8\xad &.HLP") : NULL;
    char *chm = folder ? ec_path_join(folder, "HTML guide.chm") : NULL;
    char *directory = folder ? ec_path_join(folder, "directory.chm") : NULL;
    free(folder);
    bool ready = hlp && chm && directory && tool_help_fixture(hlp) && tool_help_fixture(chm) && ec_host_make_dir(directory);
    CHECK(ready);
    if (!ready) goto cleanup;

    /* Existing v2 Program records retain their icon and location. */
    FILE *file = ec_host_open_write(cfg);
    CHECK(file != NULL);
    if (!file) goto cleanup;
    bool written = fprintf(file, "EditCraft.UserTools.2\t0\ngroup\tGroup 1\n"
                           "tool\tKnown program\t%s\t\t\t\t1\t0\t0\t1\t2\t0\t\t\t1\n", program) > 0;
    for (int i = 1; i < EC_TOOL_GROUPS; i++)
        if (fprintf(file, "group\tGroup %d\n", i + 1) < 0) written = false;
    CHECK(fclose(file) == 0 && written);
    ec_user_tools_free(&app);
    app.user_tools.open_help_file = tool_help_open;
    ec_user_tools_init(&app);
    tool_help_calls = 0;
    tool_help_accept = true;
    const char *glyph = ec_user_tools_icon(&app, 0);
    CHECK(ec_user_tools_count(&app) == 1 && glyph && strcmp(glyph, CUI_ICON_TERMINAL) == 0);
    run_keyed(EC_TOOLS_CONFIGURE_USER_TOOLS);
    CHECK(app.user_tools.open);
    if (!app.user_tools.open) goto cleanup;
    tool_control("Add", app.user_tools.group, NULL);
    tool_options_select("tool type", app.user_tools.entry, 1, "Help file");
    tool_control("tool menu text", app.user_tools.entry, "Local guide");
    tool_control("tool command", app.user_tools.entry, "https://example.invalid/guide.hlp");
    tool_control("OK", -1, NULL);
    CHECK(app.user_tools.open && strstr(app.user_tools.error, "full local .hlp file path"));
    if (!app.user_tools.open) goto cleanup;
    run(4);
    tool_control("tool command", app.user_tools.entry, "relative.hlp");
    tool_control("OK", -1, NULL);
    CHECK(app.user_tools.open && strstr(app.user_tools.error, "full local .hlp file path"));
    if (!app.user_tools.open) goto cleanup;
    run(4);
    tool_control("tool command", app.user_tools.entry, chm);
    tool_control("OK", -1, NULL);
    CHECK(app.user_tools.open && strstr(app.user_tools.error, "full local .hlp file path"));
    if (!app.user_tools.open) goto cleanup;
    run(4);
    tool_control("tool command", app.user_tools.entry, hlp);
    tool_options_select("tool icon", app.user_tools.entry, 1, "Terminal");
    tool_control("Add", app.user_tools.group, NULL);
    tool_options_select("tool type", app.user_tools.entry, 2, "HTML help");
    tool_control("tool menu text", app.user_tools.entry, "Local HTML guide");
    tool_control("tool command", app.user_tools.entry, chm);
    tool_control("Add", app.user_tools.group, NULL);
    tool_options_select("tool type", app.user_tools.entry, 2, "HTML help");
    tool_control("tool menu text", app.user_tools.entry, "Directory instead of help");
    tool_control("tool command", app.user_tools.entry, directory);
    tool_control("OK", -1, NULL);
    CHECK(!app.user_tools.open && ec_user_tools_count(&app) == 4 && tool_help_calls == 0);
    if (app.user_tools.open || ec_user_tools_count(&app) != 4) goto cleanup;
    ec_user_tools_free(&app);
    app.user_tools.open_help_file = tool_help_open;
    ec_user_tools_init(&app);
    run(3);
    glyph = ec_user_tools_icon(&app, 1);
    CHECK(ec_user_tools_count(&app) == 4 && glyph && strcmp(glyph, CUI_ICON_TERMINAL) == 0 && tool_help_calls == 0);
    if (ec_user_tools_count(&app) != 4) goto cleanup;
    run_keyed(EC_TOOLS_USER_TOOL_2);
    CHECK(tool_help_calls == 1 && strcmp(tool_help_path, hlp) == 0 && status_has("Local guide | Requested"));
    CHECK(!app.user_tools.job && !app.user_tools.background && !app.user_tools.prompt_open);
    tool_help_accept = false;
    run_keyed(EC_TOOLS_USER_TOOL_3);
    CHECK(tool_help_calls == 2 && strcmp(tool_help_path, chm) == 0 && status_has("Could not open with the system default viewer"));
    run_keyed(EC_TOOLS_USER_TOOL_4);
    CHECK(tool_help_calls == 2 && status_has("missing or is not a regular file"));
    CHECK(ec_host_remove(chm));
    run_keyed(EC_TOOLS_USER_TOOL_3);
    CHECK(tool_help_calls == 2 && status_has("missing or is not a regular file"));

    /* A hand-edited configuration can bypass the dialog's path validator. */
    file = ec_host_open_write(cfg);
    CHECK(file != NULL);
    if (!file) goto cleanup;
    written = fputs("EditCraft.UserTools.3\t0\ngroup\tGroup 1\n"
                    "html-help\tInvalid target\thttps://example.invalid/guide.chm\t0\n", file) >= 0;
    for (int i = 1; i < EC_TOOL_GROUPS; i++)
        if (fprintf(file, "group\tGroup %d\n", i + 1) < 0) written = false;
    CHECK(fclose(file) == 0 && written);
    ec_user_tools_free(&app);
    app.user_tools.open_help_file = tool_help_open;
    ec_user_tools_init(&app);
    CHECK(ec_user_tools_count(&app) == 1);
    run_keyed(EC_TOOLS_USER_TOOLS);
    CHECK(tool_help_calls == 2 && status_has("Expected a full local help file path"));

cleanup:
    if (hlp) ec_host_remove(hlp);
    if (chm) ec_host_remove(chm);
    if (directory) ec_host_remove_dir(directory);
    free(hlp); free(chm); free(directory);
}

static void test_user_tool_options(void) {
    static const char selected_text[] = "one & $(FilePath) \"two words\"";
    static const char both[] = "pre: one & $(FilePath) \"two words\"\nmain: one & $(FilePath) \"two words\"\n";
    char *folder = ec_host_exe_dir();
#ifdef _WIN32
    char *program = folder ? ec_path_join(folder, "ec_selftest.exe") : NULL;
#else
    char *program = folder ? ec_path_join(folder, "ec_selftest") : NULL;
#endif
    char *missing = folder ? ec_path_join(folder, "missing-user-tool-fixture.exe") : NULL;
    char *cfg = ec_path_join(config, "user-tools.cfg");
    char *marker = ec_path_join(config, "tool-options.log");
    int tab = -1;
    CHECK(program && cfg && marker && missing && ec_host_exists(program));
    if (!program || !cfg || !marker || !missing || !ec_host_exists(program)) goto cleanup;
    FILE *file = ec_host_open_write(cfg);
    CHECK(file != NULL);
    if (!file) goto cleanup;
    /* Start with a v1 record to exercise upgrades and default icon behavior. */
    bool written = fprintf(file, "EditCraft.UserTools.1\t0\ngroup\tGroup 1\n"
                           "tool\tTwo stages\t%s\t--fixture-user-tool-phase main $(CurSel)\t%s\t\t1\t0\t0\t1\t2\t0\n",
                           program, config) > 0;
    for (int i = 1; i < EC_TOOL_GROUPS; i++)
        if (fprintf(file, "group\tGroup %d\n", i + 1) < 0) written = false;
    CHECK(fclose(file) == 0 && written);
    ec_user_tools_free(&app);
    ec_user_tools_init(&app);
    CHECK(ec_user_tools_count(&app) == 1 && ec_user_tools_icon(&app, 0) == NULL);
    tool_options_configure(program, "--fixture-user-tool-phase pre $(CurSel)");
    run_keyed(EC_TOOLS_CONFIGURE_USER_TOOLS);
    tool_options_select("tool icon", app.user_tools.entry, 1, "Terminal");
    tool_control("Output Pattern", app.user_tools.entry, NULL);
    tool_options_select("tool output preset", -1, 4, "Microsoft with column");
    tool_control("Back", -1, NULL);
    tool_control("OK", -1, NULL);
    CHECK(!app.user_tools.open);
    ec_user_tools_free(&app);
    ec_user_tools_init(&app);
    CHECK(ec_user_tools_count(&app) == 1);
    const char *glyph = ec_user_tools_icon(&app, 0);
    CHECK(glyph && strcmp(glyph, CUI_ICON_TERMINAL) == 0);
    tab = ec_app_new(&app);
    CHECK(tab >= 0);
    if (tab < 0) goto cleanup;
    run(3);
    type(selected_text);
    key(CUI_KEY_A, CUI_MOD_CTRL);

    ec_host_remove(marker);
    key(CUI_KEY_1, CUI_MOD_CTRL);
    CHECK(app.user_tools.job && strstr(app.output.summary, "Pre-run for Two stages"));
    tool_options_wait();
    CHECK(tool_options_marker(marker, both));
    CHECK(tool_options_output("main: one & $(FilePath) \"two words\""));
    bool diagnostic = false;
    for (int i = 0; i < app.output.count; i++) {
        const ec_output_row *row = &app.output.rows[i];
        if (row->path && strcmp(ec_path_name(row->path), "fixture.c") == 0 && row->line == 7 && row->column == 2)
            diagnostic = true;
    }
    CHECK(diagnostic);
    CHECK(strstr(app.output.summary, "Exit code 0") != NULL);

    tool_options_configure(NULL, "--fixture-user-tool-phase fail $(CurSel)");
    ec_host_remove(marker);
    key(CUI_KEY_1, CUI_MOD_CTRL);
    tool_options_wait();
    CHECK(tool_options_marker(marker, "fail: one & $(FilePath) \"two words\"\n"));
    CHECK(tool_options_output("fail: one & $(FilePath) \"two words\""));
    CHECK(strstr(app.output.summary, "Pre-run | Exit code 23") != NULL);

    tool_options_configure(missing, "--fixture-user-tool-phase pre $(CurSel)");
    ec_host_remove(marker);
    key(CUI_KEY_1, CUI_MOD_CTRL);
    tool_options_wait();
    CHECK(!ec_host_exists(marker));
    CHECK(strstr(app.output.summary, "Pre-run | Could not start") != NULL);

    tool_options_configure(program, "--fixture-user-tool-phase wait $(CurSel)");
    key(CUI_KEY_1, CUI_MOD_CTRL);
    for (int i = 0; !ec_host_exists(marker) && app.user_tools.job && i < 300; i++) {
        EC_TEST_PAUSE_MS(10);
        run(1);
    }
    CHECK(app.user_tools.job && ec_host_exists(marker));
    cui_rect stop = cui_get_rect(ui, cui_make_id(ui, "Stop"));
    CHECK(stop.w > 0 && stop.h > 0);
    if (stop.w > 0 && stop.h > 0) click(stop.x + stop.w * 0.5f, stop.y + stop.h * 0.5f);
    tool_options_wait();
    CHECK(tool_options_marker(marker, "wait: one & $(FilePath) \"two words\"\n"));
    CHECK(strstr(app.output.summary, "Pre-run") && strstr(app.output.summary, "Stopped"));

    test_user_tool_help(cfg, program);

cleanup:
    if (tab >= 0) {
        ec_app_close_tab(&app, tab);
        run(2);
        if (app.ask == EC_ASK_CLOSE) plain_click("EditCraft", "Don't save");
        run(2);
    }
    ec_user_tools_free(&app);
    if (cfg) ec_host_remove(cfg);
    if (marker) ec_host_remove(marker);
    ec_user_tools_init(&app);
    app.output.show = false;
    ec_output_clear(&app.output);
    unbind_key();
    free(folder); free(program); free(missing); free(cfg); free(marker);
}
