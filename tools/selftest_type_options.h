/* Settings & Syntax persistence and Refresh STX/ACP via the application input hook. */
static bool type_options_write(const char *path, const char *data, size_t size) {
    char temp[1270];
    int n = snprintf(temp, sizeof temp, "%s.tmp", path);
    return n > 0 && (size_t)n < sizeof temp && ec_host_publish(path, temp, data, size, true);
}

static cui_rect type_options_rect(const char *label, cui_id mask, bool in_form) {
    cui_id dialog = cui_make_id(ui, "Preferences") ^ 0xD1A106u;
    cui_push_id_int(ui, (int)dialog);
    if (in_form) {
        cui_push_id_int(ui, app.preferences.type_index);
        cui_push_id_int(ui, app.preferences.type_section);
    }
    cui_rect rect = cui_get_rect(ui, cui_make_id(ui, label) ^ mask);
    if (in_form) { cui_pop_id(ui); cui_pop_id(ui); }
    cui_pop_id(ui);
    return rect;
}

static void type_options_click(const char *label, cui_id mask, bool in_form) {
    cui_rect rect = type_options_rect(label, mask, in_form);
    CHECK(rect.w > 0 && rect.h > 0);
    if (rect.w > 0 && rect.h > 0) click(rect.x + rect.w * 0.5f, rect.y + rect.h * 0.5f);
    run(2);
}

static void type_options_input(const char *label, const char *value) {
    cui_rect rect = type_options_rect(label, 0, true);
    CHECK(rect.w > 0 && rect.h > 0);
    if (rect.w > 0 && rect.h > 0) test_field(rect.x + rect.w * 0.5f, rect.y + rect.h * 0.5f, value);
}

static void type_options_select(const char *label, int items_down, bool in_form) {
    type_options_click(label, 0, in_form);
    for (int i = 0; i < items_down; i++) key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    run(2);
}

static int type_options_explorer_calls;
static char type_options_explorer_extensions[EC_FILE_TYPE_MAX * EC_FILE_TYPE_EXTS_MAX];

static bool type_options_explorer(const char *extensions, char *error, size_t cap) {
    (void)error;
    (void)cap;
    type_options_explorer_calls++;
    snprintf(type_options_explorer_extensions, sizeof type_options_explorer_extensions, "%s", extensions);
    return true;
}

static void test_type_options_form(const char *acp_path, int file_type) {
    app.preferences.associate_in_explorer = type_options_explorer;
    type_options_explorer_calls = 0;
    type_options_explorer_extensions[0] = 0;
    run_keyed(EC_DOC_PERMANENT_SETTINGS);
    run(4);
    CHECK(app.preferences.open && app.dialog_open && app.preferences.page == 4 && app.preferences.all_types);
    CHECK(app.preferences.type_origins[app.preferences.type_index] == file_type);
    CHECK(!app.preferences.profile_dirty);
    type_options_click("Cancel", 0, false);
    unbind_key();
    CHECK(!app.preferences.open && !app.dialog_open);
    for (int save = 0; save <= 1; save++) {
        open_preferences();
        type_options_click("Settings & Syntax", 0x4A570005u, false);
        type_options_click("Type Settings", 0, false);
        CHECK(app.preferences.all_types && app.preferences.type_origins[app.preferences.type_index] == file_type);
        type_options_input("type completion path", acp_path);
        type_options_select("type settings section", 5, false);
        CHECK(app.preferences.type_section == 5);
        type_options_input("type filename glob", "Advanced?.script");
        type_options_input("type first line regex", save ? "[" : "^#!ec-advanced$");
        if (save) {
            type_options_click("OK", 0, false);
            CHECK(app.preferences.open && strstr(app.preferences.type_error, "First line of file"));
            CHECK(ec_file_type_of_name("Advanced1.script") == -1);
            type_options_input("type first line regex", "^#!ec-advanced$");
            run(4);
        }
        type_options_select("type default encoding", 2, true);
        type_options_click("Trim trailing spaces on save", 0xC0EC0001u, true);
        type_options_click("Add to 'Common Files'", 0xC0EC0001u, true);
        type_options_click("Associate in Explorer", 0xC0EC0001u, true);
        CHECK(app.preferences.profile_dirty);
        type_options_click(save ? "OK" : "Cancel", 0, false);
        CHECK(!app.preferences.open && type_options_explorer_calls == save);
        CHECK(ec_file_type_options(file_type)->associate_in_explorer == (save != 0));
        if (save) {
            char extensions[sizeof type_options_explorer_extensions];
            size_t length = ec_file_types_explorer_extensions(extensions, sizeof extensions);
            CHECK(length > 0 && length < sizeof extensions && strcmp(type_options_explorer_extensions, extensions) == 0);
        }
        CHECK((ec_file_type_acp(file_type, NULL) != NULL) == (save != 0));
        CHECK(ec_file_type_of_name("advanced1.script") == (save ? file_type : -1));
        CHECK(ec_file_type_default_encoding(file_type, EC_ENC_UTF16BE) == (save ? EC_ENC_UTF8_BOM : EC_ENC_UTF16BE));
        CHECK(ec_file_type_trim_on_save(file_type) == (save != 0));
        CHECK(ec_file_type_options(file_type)->common_files == (save != 0));
    }
    app.preferences.associate_in_explorer = NULL;
}

static bool type_options_write_v2(const char *tsv, const ec_type_profiles *draft) {
    char file[8192] = "# EditCraft file types, version 2\n";
    size_t used = strlen(file);
    for (size_t i = 0; i < draft->count; i++) {
        const ec_type_profile *profile = &draft->types[i];
        const ec_custom_file_type *fields = &profile->fields;
        int n = snprintf(file + used, sizeof file - used, "%d\t%s\t%s\t%s\t%s\t%s\t%s\t6 0 1 123 125 59 1 0 0 92 0",
                         profile->builtin, fields->name, fields->exts, fields->stx, fields->host, fields->comment,
                         profile->builtin == EC_FILE_TYPE_TEXT ? "legacy-text.acp" : "");
        if (n < 0 || (size_t)n >= sizeof file - used) return false;
        used += (size_t)n;
        for (int j = 0; j < EC_TYPE_MARKER_MAX + EC_TYPE_SYNTAX_COLOR_COUNT; j++) {
            if (used + 2 >= sizeof file) return false;
            file[used++] = ' ';
            file[used++] = '0';
        }
        file[used++] = '\n';
    }
    return type_options_write(tsv, file, used);
}

static void test_type_options(void) {
    static const char legacy[] = "\xEF\xBB\xBF" "# EditCraft custom file types, version 1\r\n"
                                 "Go\tgo\tcpp\t\t//\r\n自定义\teclegacy\tpython\t\t#\r\n";
    static const char stx1[] = "#TITLE=First\r\n#LINECOMMENT=//\r\n#KEYWORD=Words\r\noldword\r\n";
    static const char stx2[] = "#TITLE=Second\n#LINECOMMENT=//\n#KEYWORD=Words\nnewword\n";
    static const char acp1[] = "#TITLE=First\r\n#T=if\r\nif (^!)\r\n";
    static const char acp2[] = "\xEF\xBB\xBF" "#TITLE=更新\n#T=if\nif (^!) {}\n";
    static const char source[] = "oldword newword\n";
    char dir[1120], tsv[1200], stx_path[1200], acp_path[1200], host_path[1200], error[128];
    char *exe = ec_host_exe_dir();
    ec_type_profiles *draft = malloc(sizeof *draft);
    ec_type_profiles *restored = malloc(sizeof *restored);
    CHECK(draft && restored);
    if (!draft || !restored) { free(draft); free(restored); free(exe); return; }
    snprintf(dir, sizeof dir, "%s%ctype-options", config, EC_SEP);
    snprintf(tsv, sizeof tsv, "%s%cfiletypes.tsv", dir, EC_SEP);
    snprintf(stx_path, sizeof stx_path, "%s%cwith spaces 语法.stx", dir, EC_SEP);
    snprintf(acp_path, sizeof acp_path, "%s%cwith spaces 补全.acp", dir, EC_SEP);
    snprintf(host_path, sizeof host_path, "%s%cprofile-host.stx", dir, EC_SEP);
    CHECK(ec_host_make_dir(dir));
    CHECK(type_options_write(tsv, legacy, sizeof legacy - 1));
    CHECK(type_options_write(stx_path, stx1, sizeof stx1 - 1));
    CHECK(type_options_write(acp_path, acp1, sizeof acp1 - 1));
    CHECK(type_options_write(host_path, stx2, sizeof stx2 - 1));
    /* The self-test's temporary base may be a relative path on POSIX. */
    char *stx_abs = ec_host_full_path(stx_path), *acp_abs = ec_host_full_path(acp_path);
    CHECK(stx_abs && acp_abs);
    if (!stx_abs || !acp_abs) goto cleanup;
    ec_file_types_init_paths(dir, dir, exe);
    CHECK(ec_file_types_custom_copy(NULL, 0) == 2);
    CHECK(ec_file_type_of_name("old.eclegacy") == ec_file_type_of_name_exact("自定义"));
    CHECK(ec_file_type_of_name("legacy.go") == ec_file_type_of_name_exact("Go") && ec_file_type_of_stx("go") == -1);
    CHECK(ec_file_types_set_custom(NULL, 0, error, sizeof error));
    ec_file_types_profiles_copy(draft);
    CHECK(draft->count == EC_FILE_TYPE_BUILTIN_MAX);
    CHECK(type_options_write_v2(tsv, draft));
    ec_file_types_init_paths(dir, dir, exe);
    ec_file_types_profiles_copy(draft);
    const ec_type_profile *text = &draft->types[EC_FILE_TYPE_TEXT];
    CHECK(strcmp(text->fields.acp, "legacy-text.acp") == 0 && text->options.indent.tab_size == 6 && text->options.wrap_col == 92);
    CHECK(text->options.common_files && !text->options.trim_trailing_spaces && !text->fields.filename_glob[0] &&
          !text->fields.first_line_regex[0] && text->options.default_encoding == EC_TYPE_ENCODING_INHERIT);
    for (size_t i = 0; i < EC_FILE_TYPE_CUSTOM_MAX; i++) {
        ec_type_profile *profile = &draft->types[draft->count++];
        ec_type_profile_init(profile);
        snprintf(profile->fields.name, sizeof profile->fields.name, "Profile %zu", i);
        snprintf(profile->fields.exts, sizeof profile->fields.exts, "ectype%zu", i);
        snprintf(profile->fields.stx, sizeof profile->fields.stx, "missing-main-%zu.stx", i);
        snprintf(profile->fields.host, sizeof profile->fields.host, "missing-host-%zu.stx", i);
    }
    snprintf(draft->types[EC_FILE_TYPE_HTML].fields.name, EC_FILE_TYPE_NAME_MAX, "Web markup");
    for (size_t i = 0; i < draft->count; i++) {
        ec_type_options *o = &draft->types[i].options;
        o->indent = (ec_tab_indent){ (int)i + 1, false, false, '(', ')', ':' };
        o->wrap_method = EC_WRAP_COLUMN;
        o->wrap_on = o->wrap_save = true;
        o->wrap_col = (int)i + 71;
        o->show_markers = true;
        o->markers[EC_TYPE_MARKER_MAX - 1] = (int)i + 102;
        o->colors[EC_TOKEN_COMMENT] = (ec_type_syntax_color){ 0x123400 + (uint32_t)i, true };
    }
    ec_type_profile *profile = &draft->types[draft->count - 1];
    ec_type_profile *glob_only = &draft->types[draft->count - 2];
    glob_only->fields.exts[0] = 0;
    snprintf(glob_only->fields.filename_glob, sizeof glob_only->fields.filename_glob, "fixture-?");
    snprintf(profile->fields.filename_glob, sizeof profile->fields.filename_glob, "test-*.ecunknown");
    snprintf(profile->fields.first_line_regex, sizeof profile->fields.first_line_regex, "^#!ec-options([0-9]+)$");
    profile->options.default_encoding = EC_ENC_UTF16LE;
    profile->options.trim_trailing_spaces = profile->options.common_files = true;
    draft->types[EC_FILE_TYPE_TEXT].options.common_files = false;
    snprintf(profile->fields.stx, sizeof profile->fields.stx, "%s", stx_abs);
    snprintf(profile->fields.acp, sizeof profile->fields.acp, "%s", acp_abs);
    snprintf(profile->fields.host, sizeof profile->fields.host, "./profile-host.stx");
    CHECK(ec_file_types_set_profiles(draft, error, sizeof error));
    ec_file_types_init_paths(dir, dir, exe);
    ec_file_types_profiles_copy(restored);
    CHECK(restored->count == EC_FILE_TYPE_MAX);
    CHECK(ec_file_type_builtin_index(EC_FILE_TYPE_HTML) == ec_file_type_of_name_exact("Web markup"));
    CHECK(ec_file_type_builtin_id(ec_file_type_of_name("page.html")) == EC_FILE_TYPE_HTML);
    for (size_t i = 0; i < restored->count; i++) {
        int file_type = ec_file_type_of_name_exact(draft->types[i].fields.name);
        const ec_type_options *o = ec_file_type_options(file_type);
        CHECK(file_type >= 0 && restored->types[i].builtin == draft->types[i].builtin);
        CHECK(o->indent.tab_size == (int)i + 1 && !o->indent.insert_spaces && !o->indent.auto_indent &&
              o->indent.indent_open == '(' && o->indent.indent_close == ')' && o->indent.end_statement == ':');
        CHECK(o->wrap_on && o->wrap_save && o->wrap_col == (int)i + 71 && o->wrap_method == EC_WRAP_COLUMN);
        CHECK(o->show_markers && o->markers[EC_TYPE_MARKER_MAX - 1] == (int)i + 102);
        CHECK(o->colors[EC_TOKEN_COMMENT].enabled && o->colors[EC_TOKEN_COMMENT].rgb == 0x123400 + (uint32_t)i);
    }
    int file_type = ec_file_type_of_name_exact(profile->fields.name);
    CHECK(file_type >= EC_FILE_TYPE_BUILTIN_MAX);
    CHECK(ec_file_type_of_name("folder/TEST-文.ecunknown") == file_type);
    CHECK(ec_file_type_of_name("folder/FIXTURE-文") == ec_file_type_of_name_exact(glob_only->fields.name));
    CHECK(ec_file_type_of_name("folder/fixture-文x") == -1);
    CHECK(ec_file_type_default_encoding(file_type, EC_ENC_UTF8) == EC_ENC_UTF16LE);
    CHECK(ec_file_type_trim_on_save(file_type));
    CHECK(ec_file_type_default_encoding(-1, EC_ENC_UTF8_BOM) == EC_ENC_UTF8_BOM && !ec_file_type_trim_on_save(-1));
    char filter[1024], small_filter[] = "x";
    size_t filter_len = ec_file_types_common_filter(filter, sizeof filter);
    CHECK(filter_len == strlen(filter) && filter_len == ec_file_types_common_filter(NULL, 0));
    CHECK(ec_file_types_common_filter(small_filter, sizeof small_filter) == filter_len && !*small_filter);
    CHECK(!strstr(filter, "txt") && strstr(filter, profile->fields.exts) && strstr(filter, ";html;"));
    ec_doc doc;
    ec_doc_init(&doc);
    const char content_first[] = "#!ec-options42\r\nsecond line\n";
    const char content_second[] = "second line\n#!ec-options42\n";
    CHECK(ec_doc_set_text(&doc, content_first, sizeof content_first - 1));
    CHECK(ec_file_type_detect("unknown", &doc) == file_type);
    CHECK(ec_file_type_detect("fixture-x", &doc) == ec_file_type_of_name_exact(glob_only->fields.name));
    CHECK(ec_file_type_detect("file.html", &doc) == ec_file_type_builtin_index(EC_FILE_TYPE_HTML));
    CHECK(ec_doc_set_text(&doc, content_second, sizeof content_second - 1));
    CHECK(ec_file_type_detect("unknown", &doc) == -1);
    ec_doc_free(&doc);
    const ec_syntax *stx = ec_file_type_syntax(file_type), *host = ec_file_type_host(file_type);
    CHECK(stx && strcmp(stx->title, "First") == 0);
    CHECK(host && strcmp(host->title, "Second") == 0);
    size_t length;
    const char *acp = ec_file_type_acp(file_type, &length);
    CHECK(acp && length == sizeof acp1 - 1 && memcmp(acp, acp1, length) == 0);
    snprintf(profile->fields.acp, sizeof profile->fields.acp, "%s", "invalid\tpath");
    CHECK(!ec_file_types_set_profiles(draft, error, sizeof error));
    CHECK(ec_file_type_acp(file_type, NULL) == acp);
    ec_file_types_profiles_copy(draft);
    ec_tab_indent temp_indent = *ec_file_type_tab_indent(file_type);
    temp_indent.tab_size = 63;
    CHECK(ec_file_type_set_tab_indent(file_type, &temp_indent));
    CHECK(ec_file_type_tab_indent(file_type)->tab_size == 63 && ec_file_type_options(file_type)->indent.tab_size != 63);
    CHECK(ec_file_types_set_profiles(draft, error, sizeof error));
    CHECK(ec_file_type_tab_indent(file_type)->tab_size == 63);
    ec_file_types_init_paths(dir, dir, exe);
    CHECK(ec_file_type_tab_indent(file_type)->tab_size == profile->options.indent.tab_size);
    char source_name[120];
    snprintf(source_name, sizeof source_name, "resource-refresh-test.ectype%u", (unsigned)EC_FILE_TYPE_CUSTOM_MAX - 1);
    if (ec_app_open_text(&app, source_name, source, sizeof source - 1)) {
        ec_lexer lexer;
        ec_document *d = shown();
        CHECK(d && d->file_type == file_type && d->view.tab_size == profile->options.indent.tab_size);
        CHECK(d && d->view.wrap == profile->options.wrap_method && d->view.wrap_col == profile->options.wrap_col &&
              d->view.wrap_save == profile->options.wrap_save);
        CHECK(ec_app_lexer(&app, d, &lexer) && syntax_has_token(d, &lexer, 0, "oldword", EC_TOKEN_KEYWORD));
        acp = ec_file_type_acp(file_type, &length);
        CHECK(acp && length == sizeof acp1 - 1);
        CHECK(type_options_write(stx_path, stx2, sizeof stx2 - 1));
        CHECK(type_options_write(acp_path, acp2, sizeof acp2 - 1));
        stx = ec_file_type_syntax(file_type);
        acp = ec_file_type_acp(file_type, &length);
        CHECK(stx && strcmp(stx->title, "First") == 0 && acp && length == sizeof acp1 - 1);
        CHECK(ec_shortcut_set(&app.prefs, EC_DOC_TYPE_REFRESH, "Ctrl+Alt+F8", NULL, 0));
        key(CUI_KEY_F8, CUI_MOD_CTRL | CUI_MOD_ALT);
        CHECK(ec_app_lexer(&app, d, &lexer) && strcmp(lexer.syn->title, "Second") == 0 &&
              syntax_has_token(d, &lexer, 0, "newword", EC_TOKEN_KEYWORD) &&
              !syntax_has_token(d, &lexer, 0, "oldword", EC_TOKEN_KEYWORD));
        acp = ec_file_type_acp(file_type, &length);
        CHECK(acp && length == sizeof acp2 - 1 - 3 && memcmp(acp, acp2 + 3, length) == 0);
        CHECK(ec_host_remove(acp_path));
        key(CUI_KEY_F8, CUI_MOD_CTRL | CUI_MOD_ALT);
        CHECK(!ec_file_type_acp(file_type, &length) && length == 0);
        CHECK(ec_shortcut_set(&app.prefs, EC_DOC_TYPE_REFRESH, "", NULL, 0));
        CHECK(type_options_write(acp_path, acp2, sizeof acp2 - 1));
        profile->fields.acp[0] = profile->fields.filename_glob[0] = profile->fields.first_line_regex[0] = 0;
        profile->options.default_encoding = EC_TYPE_ENCODING_INHERIT;
        profile->options.trim_trailing_spaces = profile->options.common_files = false;
        CHECK(ec_file_types_set_profiles(draft, error, sizeof error));
        test_type_options_form(acp_abs, file_type);
        ec_file_types_init_paths(dir, dir, exe);
        CHECK(ec_file_type_of_name("advanced1.script") == file_type);
        CHECK(ec_file_type_default_encoding(file_type, EC_ENC_UTF8) == EC_ENC_UTF8_BOM);
        CHECK(ec_file_type_trim_on_save(file_type) && ec_file_type_options(file_type)->common_files);
        ec_file_types_profiles_copy(restored);
        CHECK(strcmp(restored->types[draft->count - 1].fields.first_line_regex, "^#!ec-advanced$") == 0);
        key(CUI_KEY_F4, CUI_MOD_CTRL);
    } else CHECK(false);

cleanup:
    ec_file_types_init_paths(config, ec_directories_syntax(&app.directories), exe);
    ec_host_remove(tsv);
    ec_host_remove(stx_path);
    ec_host_remove(acp_path);
    ec_host_remove(host_path);
    free(stx_abs);
    free(acp_abs);
    free(draft);
    free(restored);
    free(exe);
}
