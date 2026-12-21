/* The M2 workspace helpers share the real, input-driven app frames. */

static bool p0_control(const char *dialog, unsigned generation, const char *id, cui_id mark, const char *value) {
    float x, y;
    bool found = control_in(dialog, generation, id, mark, &x, &y);
    CHECK(found);
    if (found) {
        if (value) test_field(x, y, value);
        else click(x, y);
        run(3);
    }
    return found;
}

static void test_set_directories(void) {
    ec_directories original = app.directories;
    char base[EC_PATH_MAX], ini[EC_PATH_MAX], syntax[EC_PATH_MAX], ini_file[EC_PATH_MAX];
    snprintf(base, sizeof base, "%s%cdirectory-settings", config, EC_SEP);
    snprintf(ini, sizeof ini, "%s%c设置", base, EC_SEP);
    snprintf(syntax, sizeof syntax, "%s%c语法", base, EC_SEP);
    CHECK(ec_host_make_dir(base) && ec_host_make_dir(ini) && ec_host_make_dir(syntax));
    ec_directories_init(&app.directories, base);
    run_keyed(EC_TOOLS_SET_DIRECTORIES);
    CHECK(app.directories.open);
    unsigned gen = app.directories.generation;
    snprintf(ini_file, sizeof ini_file, "%s%cnot-a-folder.ini", base, EC_SEP);
    test_fixture(ini_file, "content");
    p0_control("Set Directories", gen, "INI file directory", 0, ini_file);
    p0_control("Set Directories", gen, "OK", 0, NULL);
    CHECK(app.directories.open && app.directories.error != NULL);
    run(4);
    p0_control("Set Directories", gen, "INI file directory", 0, ini);
    p0_control("Set Directories", gen, "Syntax directory", 0, syntax);
    shot("73-set-directories");
    p0_control("Set Directories", gen, "OK", 0, NULL);
    CHECK(!app.directories.open && status_has("Restart EditCraft"));
    CHECK(strcmp(ec_directories_config(&app.directories), base) == 0);
    ec_directories reopened;
    ec_directories_init(&reopened, base);
    CHECK(strcmp(ec_directories_config(&reopened), ini) == 0 && strcmp(ec_directories_syntax(&reopened), syntax) == 0);
    CHECK(ec_directories_startup_error(&reopened) == NULL);
    app.directories = original;
    unbind_key();
}

static void test_file_change_preferences(void) {
    ec_filechange_options original = app.prefs.file_changes;
    char path[EC_PATH_MAX], alternate[EC_PATH_MAX];
    snprintf(path, sizeof path, "%s%cfile-change.txt", config, EC_SEP);
    snprintf(alternate, sizeof alternate, "%s%cfile-change-other.txt", config, EC_SEP);
    test_fixture(path, "first");
    test_fixture(alternate, "another file");
    if (!ec_app_open(&app, path)) { CHECK(false); return; }
    int index = app.active;
    if (!ec_app_open(&app, alternate)) { CHECK(false); return; }
    int other = app.active;
    app.prefs.file_changes = (ec_filechange_options){ true, true, true, true, true };
    test_fixture(path, "external edit one");
    ec_app_activate(&app, index);
    cui_input_focus(ui, true);
    run(3);
    CHECK(text_is("external edit one") && !shown()->doc.modified);

    key(CUI_KEY_END, CUI_MOD_CTRL);
    type(" local");
    test_fixture(path, "newer on disk");
    key(CUI_KEY_S, CUI_MOD_CTRL);
    CHECK(app.file_changes.question == EC_FILECHANGE_OVERWRITE);
    shot("74-file-change-conflict");
    p0_control("File Change", app.file_changes.generation, "Cancel", 0, NULL);
    CHECK(text_is("external edit one local") && shown()->doc.modified);
    key(CUI_KEY_S, CUI_MOD_CTRL);
    CHECK(app.file_changes.question == EC_FILECHANGE_OVERWRITE);
    p0_control("File Change", app.file_changes.generation, "Overwrite", 0, NULL);
    CHECK(!shown()->doc.modified && app.file_changes.question == EC_FILECHANGE_NONE);

    ec_app_activate(&app, other);
    run(2);
    CHECK(ec_host_remove(path));
    ec_app_close_tab(&app, index);
    run(2);
    CHECK(app.ask == EC_ASK_CLOSE && app.ask_doc == index && app.docs[index].doc.modified);
    app.prefs.file_changes = original;
    plain_click("EditCraft", "Cancel");
    run(2);
    ec_app_close_tab(&app, index);
    run(2);
    if (app.ask == EC_ASK_CLOSE) plain_click("EditCraft", "Don't save");
    run(2);
    other = doc_at("file-change-other.txt");
    if (other >= 0) ec_app_close_tab(&app, other);
    run(2);
}

static bool preferences_control(const char *id, const char *scope, int color_scope, cui_id mark,
                                const char *value) {
    cui_id dialog = cui_make_id(ui, "Preferences") ^ 0xD1A106u;
    cui_push_id_int(ui, (int)dialog);
    if (scope) cui_push_id(ui, scope);
    if (color_scope) cui_push_id_int(ui, color_scope);
    cui_id target = cui_make_id(ui, id) ^ mark;
    cui_rect r = cui_get_rect(ui, target);
    cui_rect pages = cui_get_rect(ui, cui_make_id(ui, "preferences pages"));
    if (color_scope) cui_pop_id(ui);
    if (scope) cui_pop_id(ui);
    cui_pop_id(ui);
    if (mark == 0x4A570005u && pages.h > 0 && (r.y < pages.y || r.y + r.h > pages.y + pages.h)) {
        mouse(pages.x + pages.w * 0.5f, pages.y + pages.h * 0.5f, 1);
        cui_input_scroll(ui, 0, r.y < pages.y ? 20 : -20);
        run(16);
        r = cui_get_rect(ui, target);
    }
    bool found = r.w > 0 && r.h > 0;
    CHECK(found);
    if (found) {
        float x = r.x + r.w * 0.5f, y = r.y + r.h * 0.5f;
        if (value) test_field(x, y, value);
        else click(x, y);
        run(4);
    }
    return found;
}

static void test_colors_and_layout(void) {
    ec_colors old_colors = app.prefs.colors;
    ec_layout_prefs old_layout = app.prefs.layout;
    run_keyed(EC_TOOLS_PREFERENCES);
    run(4);
    CHECK(app.preferences.open);
    preferences_control("Colors", NULL, 0, 0x4A570005u, NULL);
    bool follow = app.prefs.colors.follow_system;
    preferences_control("Follow system dark mode", NULL, 0x434f4c, 0xC0EC0001u, NULL);
    CHECK(app.preferences.draft.colors.follow_system != follow && app.prefs.colors.follow_system == follow);
    shot("77-preferences-colors");
    preferences_control("Cancel", NULL, 0, 0, NULL);
    CHECK(!app.preferences.open && app.prefs.colors.follow_system == follow);

    run_keyed(EC_TOOLS_PREFERENCES);
    run(4);
    preferences_control("Layout", NULL, 0, 0x4A570005u, NULL);
    preferences_control("line number digits", "layout", 0, 0, "4");
    preferences_control("Show full path in the title bar", "layout", 0, 0xC0EC0001u, NULL);
    shot("78-preferences-layout");
    preferences_control("OK", NULL, 0, 0, NULL);
    CHECK(!app.preferences.open && app.prefs.layout.line_number_min_digits == 4 && app.prefs.layout.title_full_path);
    CHECK(ec_session_save(&app));
    ec_app *reopened = calloc(1, sizeof *reopened);
    CHECK(reopened != NULL);
    if (reopened) {
        ec_app_init(reopened, config);
        ec_session_load(reopened);
        CHECK(reopened->prefs.layout.line_number_min_digits == 4 && reopened->prefs.layout.title_full_path);
        ec_app_free(reopened);
        free(reopened);
    }
    app.prefs.colors = old_colors;
    app.prefs.layout = old_layout;
    app.preferences.page = 0;
    unbind_key();
}

static void test_advanced_file_types(void) {
    static const unsigned char no_bom[] = { 'X', 0, ' ', 0, '\t', 0, '\r', 0, '\n', 0, 'Y', 0, ' ', 0 };
    static const unsigned char trimmed[] = { 0xFF, 0xFE, 'X', 0, '\r', 0, '\n', 0, 'Y', 0, 'Z', 0 };
    char path[EC_PATH_MAX], alternate[EC_PATH_MAX], error[128];
    ec_type_profiles *base = malloc(sizeof *base), *draft = malloc(sizeof *draft);
    CHECK(base && draft);
    if (!base || !draft) { free(base); free(draft); return; }
    ec_file_types_profiles_copy(base);
    *draft = *base;
    CHECK(draft->count < EC_FILE_TYPE_MAX);
    if (draft->count >= EC_FILE_TYPE_MAX) { free(base); free(draft); return; }
    ec_type_profile *p = &draft->types[draft->count++];
    ec_type_profile_init(p);
    snprintf(p->fields.name, sizeof p->fields.name, "Advanced fixture");
    snprintf(p->fields.exts, sizeof p->fields.exts, "exadv");
    snprintf(p->fields.filename_glob, sizeof p->fields.filename_glob, "Makefile.advanced*");
    snprintf(p->fields.first_line_regex, sizeof p->fields.first_line_regex, "^!advanced$");
    p->options.default_encoding = EC_ENC_UTF16LE;
    p->options.trim_trailing_spaces = true;
    CHECK(ec_file_types_set_profiles(draft, error, sizeof error));
    snprintf(path, sizeof path, "%s%cexample.exadv", config, EC_SEP);
    snprintf(alternate, sizeof alternate, "%s%cMakefile.advanced", config, EC_SEP);
    test_bytes(path, no_bom, sizeof no_bom);
    test_bytes(alternate, "\xef\xbb\xbf" "BOM wins", sizeof "\xef\xbb\xbf" "BOM wins" - 1);
    if (ec_app_open(&app, path)) {
        int index = app.active;
        CHECK(shown()->doc.enc == EC_ENC_UTF16LE && text_is("X \t\r\nY "));
        run(3);
        key(CUI_KEY_END, CUI_MOD_CTRL);
        key(CUI_KEY_BACKSPACE, 0);
        type("Z \t");
        key(CUI_KEY_S, CUI_MOD_CTRL);
        run(2);
        size_t length = 0;
        char *disk = slurp(path, &length);
        CHECK(disk && length == sizeof trimmed && memcmp(disk, trimmed, sizeof trimmed) == 0);
        free(disk);
        CHECK(text_is("X \t\r\nYZ \t") && !shown()->doc.modified);
        ec_app_close_tab(&app, index);
        run(2);
    } else CHECK(false);
    if (ec_app_open(&app, alternate)) {
        const ec_file_type *types = ec_file_types(NULL);
        CHECK(shown()->doc.enc == EC_ENC_UTF8_BOM && text_is("BOM wins"));
        CHECK(shown()->file_type >= 0 && strcmp(types[shown()->file_type].name, "Advanced fixture") == 0);
        ec_app_close_tab(&app, app.active);
        run(2);
    } else CHECK(false);
    CHECK(ec_file_types_set_profiles(base, error, sizeof error));
    free(base);
    free(draft);
}

static void test_new_html_encoding(void) {
    int encoding = app.prefs.encoding, eol = app.prefs.eol;
    app.prefs.encoding = EC_ENC_UTF16LE;
    app.prefs.eol = EC_EOL_CRLF;
    key(CUI_KEY_N, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    run(2);
    ec_document *d = shown();
    CHECK(d && d->doc.enc == EC_ENC_UTF8 && d->doc.eol == EC_EOL_CRLF);
    CHECK(d && d->file_type >= 0 && d->file_type == ec_file_type_builtin_index(EC_FILE_TYPE_HTML));
    if (d) {
        char *html = text();
        const char *body = html ? strstr(html, "<body>\r\n") : NULL;
        CHECK(html && strstr(html, "<!DOCTYPE html>") == html && strstr(html, "charset=\"UTF-8\""));
        CHECK(body && d->view.caret == (size_t)(body - html) + strlen("<body>\r\n"));
        free(html);
        ec_app_close_tab(&app, app.active);
        run(2);
        if (app.ask == EC_ASK_CLOSE) plain_click("EditCraft", "Don't save");
        run(2);
    }
    app.prefs.encoding = encoding;
    app.prefs.eol = eol;
}

static void test_marker_commands(void) {
    int tab = ec_app_new(&app);
    if (tab < 0) { CHECK(false); return; }
    run(3);
    type("repeat\nkeep\nrepeat");
    run_keyed(EC_EDIT_SET_MARKER_DUP_LINES);
    CHECK(ec_doc_marker_count(&shown()->doc) == 2 && ec_doc_marker_has(&shown()->doc, 0) && ec_doc_marker_has(&shown()->doc, 2));
    run_keyed(EC_SEARCH_MARKER_INVERT);
    CHECK(ec_doc_marker_count(&shown()->doc) == 1 && ec_doc_marker_has(&shown()->doc, 1));
    run_keyed(EC_EDIT_DELETE_UNMARKED_LINES);
    CHECK(text_is("keep"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is("repeat\nkeep\nrepeat"));
    run_keyed(EC_EDIT_SET_MARKER_DUP_LINES);
    run_keyed(EC_EDIT_DELETE_MARKED_LINES);
    CHECK(text_is("keep"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is("repeat\nkeep\nrepeat"));
    unbind_key();
    ec_app_close_tab(&app, tab);
    run(2);
    if (app.ask == EC_ASK_CLOSE) plain_click("EditCraft", "Don't save");
    run(2);
}

static void test_char_code_encoding(void) {
    int tab = ec_app_new(&app);
    if (tab < 0) { CHECK(false); return; }
    run(3);
    type("😀");
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run_keyed(EC_DOC_ENC_UTF16LE);
    run_keyed(EC_EDIT_CHAR_CODE);
    CHECK(status_has("U+1F600") && status_has("3D D8 00 DE"));
    unbind_key();
    ec_app_close_tab(&app, tab);
    run(2);
    if (app.ask == EC_ASK_CLOSE) plain_click("EditCraft", "Don't save");
    run(2);
}

static bool tool_control(const char *id, int scope, const char *value) {
    cui_rect rect;
    cui_id dialog = cui_make_id(ui, "User Tools") ^ 0xD1A106u;
    cui_push_id_int(ui, (int)dialog);
    cui_push_id_int(ui, (int)app.user_tools.generation);
    if (scope >= 0) cui_push_id_int(ui, scope);
    rect = cui_get_rect(ui, cui_make_id(ui, id));
    if (scope >= 0) cui_pop_id(ui);
    cui_pop_id(ui);
    cui_pop_id(ui);
    bool found = rect.w > 0 && rect.h > 0;
    CHECK(found);
    if (found) {
        float x = rect.x + rect.w * 0.5f, y = rect.y + rect.h * 0.5f;
        if (value) test_field(x, y, value);
        else click(x, y);
        run(3);
    }
    return found;
}

static void test_user_tools(void) {
    char *folder = ec_host_exe_dir();
#ifdef _WIN32
    const char *executable = "ec_selftest.exe";
#else
    const char *executable = "ec_selftest";
#endif
    char *program = folder ? ec_path_join(folder, executable) : NULL;
    char *cfg = ec_path_join(config, "user-tools.cfg");
    CHECK(program && cfg && ec_host_exists(program));
    if (!program || !cfg || !ec_host_exists(program)) { free(folder); free(program); free(cfg); return; }
    run_keyed(EC_TOOLS_USER_GROUP_10);
    CHECK(ec_user_tools_active_group(&app) == 9);
    run_keyed(EC_TOOLS_CONFIGURE_USER_TOOLS);
    CHECK(app.user_tools.open);
    tool_control("Add", app.user_tools.group, NULL);
    if (app.user_tools.entry >= 0) {
        tool_control("tool menu text", app.user_tools.entry, "Fixture output");
        tool_control("tool command", app.user_tools.entry, program);
        tool_control("tool argument", app.user_tools.entry, "--fixture-user-tool $(CurSel)|$(ProjectName)|$(ProjectDir)");
        tool_control("tool initial directory", app.user_tools.entry, config);
        shot("75-configure-user-tools");
        tool_control("OK", -1, NULL);
    }
    CHECK(!app.user_tools.open && ec_user_tools_count(&app) == 1);
    if (app.user_tools.open) key(CUI_KEY_ESCAPE, 0);
    int tab = ec_app_new(&app);
    if (tab >= 0) {
        run(3);
        type("literal & $(FilePath)");
        key(CUI_KEY_A, CUI_MOD_CTRL);
        key(CUI_KEY_1, CUI_MOD_CTRL);
        CHECK(app.user_tools.job != NULL);
        for (int i = 0; app.user_tools.job && i < 500; i++) {
            EC_TEST_PAUSE_MS(10);
            run(1);
        }
        if (app.user_tools.job || !app.output.count)
            fprintf(stderr, "User Tools fixture: %s (%s)\n", app.status, app.output.summary);
        CHECK(!app.user_tools.job && app.output.count > 0 && app.output.show);
        bool seen = false;
        for (int i = 0; i < app.output.count; i++) {
            if (app.output.rows[i].text && strstr(app.output.rows[i].text, "literal & $(FilePath)|Default|") &&
                strstr(app.output.rows[i].text, ec_path_name(config))) seen = true;
        }
        CHECK(seen);
        shot("76-user-tool-output");
        run_keyed(EC_VIEW_USER_TOOLBAR);
        CHECK(app.show_user_toolbar);
        run_keyed(EC_VIEW_USER_TOOLBAR);
        CHECK(!app.show_user_toolbar);
        ec_app_close_tab(&app, tab);
        run(2);
        if (app.ask == EC_ASK_CLOSE) plain_click("EditCraft", "Don't save");
        run(2);
    } else CHECK(false);
    ec_app *reopened = calloc(1, sizeof *reopened);
    CHECK(reopened != NULL);
    if (reopened) {
        ec_app_init(reopened, config);
        CHECK(ec_user_tools_active_group(reopened) == 9 && ec_user_tools_count(reopened) == 1);
        ec_app_free(reopened);
        free(reopened);
    }
    app.output.show = false;
    ec_output_clear(&app.output);
    ec_user_tools_free(&app);
    ec_host_remove(cfg);
    ec_user_tools_init(&app);
    unbind_key();
    free(folder);
    free(program);
    free(cfg);
}
