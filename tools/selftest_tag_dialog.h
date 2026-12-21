/* Search > Ctags. Only the native Open dialog is replaced. */
static const char *tag_dialog_path;
static int tag_dialog_picks;

static bool tag_dialog_pick(ec_app *a, bool saving, char *path, size_t cap) {
    (void)a;
    CHECK(!saving);
    tag_dialog_picks++;
    if (!tag_dialog_path) return false;
    snprintf(path, cap, "%s", tag_dialog_path);
    return true;
}

static void tag_dialog_button(const char *id) {
    opening_click(ec_command_info(app.tags.dialog)->label, app.tags.generation, id);
    run(4);
}

static cui_rect tag_dialog_rect(const char *id, cui_id mark) {
    cui_rect r;
    cui_push_id_int(ui, (int)(cui_make_id(ui, "Configure Tag Files") ^ 0xD1A106u));
    cui_push_id_int(ui, (int)app.tags.generation);
    r = cui_get_rect(ui, cui_make_id(ui, id) ^ mark);
    cui_pop_id(ui);
    cui_pop_id(ui);
    return r;
}

/* Scroll the outer form by its left padding, outside both list viewports. */
static void tag_dialog_control(const char *id, cui_id mark) {
    cui_rect body = tag_dialog_rect("tag form", 0), r = tag_dialog_rect(id, mark);
    for (int i = 0; i < 24 && (r.y < body.y || r.y + r.h > body.y + body.h + 1); i++) {
        mouse(body.x + 2, body.y + body.h * 0.5f, 1);
        cui_input_scroll(ui, 0, r.y < body.y ? 1 : -1);
        run(3);
        r = tag_dialog_rect(id, mark);
    }
    CHECK(r.w > 0 && r.h > 0 && r.y >= body.y && r.y + r.h <= body.y + body.h + 1);
    if (r.w > 0 && r.h > 0) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

static void tag_dialog_click(const char *id) {
    tag_dialog_control(id, 0);
    run(4);
}

static void tag_dialog_add(const char *path) {
    int before = tag_dialog_picks;
    tag_dialog_path = path;
    tag_dialog_control("Add File", 0);
    CHECK(tag_dialog_picks == before && app.tags.action);
    run(1);
    CHECK(tag_dialog_picks == before + 1 && !app.tags.action);
    tag_dialog_path = NULL;
    run(4);
}

static void tag_dialog_name(const char *button_id, const char *name) {
    tag_dialog_click(button_id);
    CHECK(app.tags.naming);
    type(name);                 /* Rename must select the prefilled value. */
    tag_dialog_button("OK##name");
}

static void test_tag_dialog(void) {
    ec_tags *t = &app.tags;
    bool (*old_pick)(ec_app *, bool, char *, size_t) = app.pick_file;
    bool temporary_tool = !ec_user_tools_count(&app);
    char first[EC_PATH_MAX], second[EC_PATH_MAX];
    CHECK(t->config && t->config->count == 1 && !t->config->active && !strcmp(t->config->categories[0].name, "Default"));
    if (!t->config || t->config->count != 1) return;
    bool include = t->config->include;
    snprintf(first, sizeof first, "%s%cfrontend.tags", config, EC_SEP);
    snprintf(second, sizeof second, "%s%cbackend.tags", config, EC_SEP);
    test_fixture(first, "draw\tui.c\t1;\"\tf\n");
    test_fixture(second, "parse\tparser.c\t2;\"\tf\n");
    app.pick_file = tag_dialog_pick;

    run_keyed(EC_SEARCH_CTAGS_CONFIGURE);
    run(4);
    CHECK(t->open && t->draft && t->draft != t->config && !t->row && t->file == -1);
    if (!t->open || !t->draft) goto done;
    tag_dialog_click("Remove");
    CHECK(t->draft->count == 1);
    tag_dialog_name("Rename", "Discarded");
    CHECK(!t->naming && !strcmp(t->draft->categories[0].name, "Discarded"));
    tag_dialog_button("Cancel");
    CHECK(!t->open && !t->draft && !strcmp(t->config->categories[0].name, "Default"));

    run_keyed(EC_SEARCH_CTAGS_CONFIGURE);
    run(4);
    if (!t->open || !t->draft) { CHECK(t->open && t->draft); goto done; }
    tag_dialog_name("Add Category", "Default");
    CHECK(t->naming && t->error[0] && t->draft->count == 1);
    tag_dialog_button("Cancel##name");
    tag_dialog_name("Add Category", "Source");
    CHECK(!t->naming && t->row == 1 && t->draft->count == 2 && t->draft->categories[1].tool == -1);
    if (t->naming || t->row != 1) goto done;
    tag_dialog_name("Rename", "C/C++");
    ec_tag_category *c = &t->draft->categories[1];
    CHECK(!t->naming && !strcmp(c->name, "C/C++"));
    tag_dialog_add(NULL);
    CHECK(!c->count && t->file == -1);
    tag_dialog_add(first);
    tag_dialog_add(second);
    CHECK(c->count == 2 && t->file == 1 && !strcmp(c->files[0], first) && !strcmp(c->files[1], second));
    tag_dialog_add(first);
    CHECK(c->count == 2 && t->file == 0 && t->error[0]);
    tag_dialog_click("Remove File");
    CHECK(c->count == 1 && !strcmp(c->files[0], second));
    tag_dialog_add(first);
    tag_dialog_control("Include ctags", 0xC0EC0001u);
    run(4);
    CHECK(t->draft->include != include && t->config->include == include);

    /* Configure must preserve the tag draft and refresh the command list.
     * Only our own temporary test command may be executed. */
    tag_dialog_click("Configure");
    CHECK(app.user_tools.open && t->open && t->draft);
    if (!app.user_tools.open) goto done;
    if (temporary_tool) {
        tool_control("Add", app.user_tools.group, NULL);
        tool_control("tool menu text", app.user_tools.entry, "Generate tags");
        char *exe_dir = ec_host_exe_dir();
#ifdef _WIN32
        char *program = exe_dir ? ec_path_join(exe_dir, "ec_selftest.exe") : NULL;
#else
        char *program = exe_dir ? ec_path_join(exe_dir, "ec_selftest") : NULL;
#endif
        CHECK(program && ec_host_exists(program));
        if (program) tool_control("tool command", app.user_tools.entry, program);
        free(program);
        free(exe_dir);
        tool_control("tool argument", app.user_tools.entry, "--fixture-generate-tags");
        tool_control("tool initial directory", app.user_tools.entry, config);
        tool_control("OK", -1, NULL);
    } else tool_control("Cancel", -1, NULL);
    run(4);
    CHECK(!app.user_tools.open && t->open && t->draft && ec_user_tools_count(&app) > 0);
    if (app.user_tools.open || !t->draft || !ec_user_tools_count(&app)) goto done;
    tag_dialog_click("tag command");
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    run(4);
    CHECK(c->tool == 0 && c->group == ec_user_tools_active_group(&app) && !strcmp(c->command_name, ec_user_tools_label(&app, 0)));
    CHECK(c->count == 2 && t->config->count == 1);
    mouse(10, 10, 2);
    shot("114-configure-tag-files");
    opening_click("Configure Tag Files", t->generation, "OK");
    CHECK(t->open && t->action && t->config->count == 1);
    run(4);
    CHECK(!t->open && !t->draft && t->config->count == 2 && t->config->active == 1 && t->config->include != include);
    if (t->open || t->config->count != 2) goto done;
    c = &t->config->categories[1];
    CHECK(!strcmp(c->name, "C/C++") && c->count == 2 && !strcmp(c->files[0], second) && !strcmp(c->files[1], first));
    CHECK(c->tool == 0 && c->group == ec_user_tools_active_group(&app) && !strcmp(c->command_name, ec_user_tools_label(&app, 0)));

    CHECK(temporary_tool);
    if (temporary_tool && ec_user_tools_count(&app) == 1 && !strcmp(ec_user_tools_label(&app, 0), "Generate tags")) {
        char generated[EC_PATH_MAX];
        snprintf(generated, sizeof generated, "%s%cgenerated.tags", config, EC_SEP);
        CHECK(!ec_host_exists(generated));
        int group = ec_user_tools_active_group(&app);
        run_keyed(EC_TOOLS_USER_TOOL_GROUPS + (group + 1) % EC_TOOL_GROUPS);
        run_keyed(EC_SEARCH_CTAGS_RUN);
        CHECK(!app.user_tools.job && !ec_host_exists(generated) && status_has("Choose a command"));
        run_keyed(EC_TOOLS_USER_TOOL_GROUPS + group);
        run_keyed(EC_SEARCH_CTAGS_RUN);
        for (int i = 0; app.user_tools.job && i < 500; i++) {
            EC_TEST_PAUSE_MS(10);
            run(1);
        }
        CHECK(!app.user_tools.job && ec_host_exists(generated));
        app.output.show = false;
        ec_output_clear(&app.output);
        run(3);
        CHECK(ec_session_save(&app));
        ec_app *fresh = calloc(1, sizeof *fresh);
        CHECK(fresh != NULL);
        if (fresh) {
            ec_app_init(fresh, config);
            ec_session_load(fresh);
            const ec_tag_config *saved = fresh->tags.config;
            CHECK(saved && saved->count == 2 && saved->active == 1 && saved->include == !include);
            CHECK(saved && saved->categories[1].group == group && saved->categories[1].tool == 0 &&
                  !strcmp(saved->categories[1].command_name, "Generate tags") && saved->categories[1].count == 2);
            ec_app_free(fresh);
            free(fresh);
        }
        ec_host_remove(generated);
    }
    run_keyed(EC_SEARCH_CTAGS_CATEGORY);
    run(4);
    CHECK(t->open && t->row == 1);
    key(CUI_KEY_HOME, 0);
    CHECK(t->row == 0 && t->config->active == 1);
    tag_dialog_button("Cancel");
    CHECK(!t->open && !t->draft && t->config->active == 1);
    run_keyed(EC_SEARCH_CTAGS_CATEGORY);
    run(4);
    key(CUI_KEY_UP, 0);
    key(CUI_KEY_ENTER, 0);
    run(4);
    CHECK(!t->open && !t->draft && !t->config->active);

    run_keyed(EC_SEARCH_CTAGS_CONFIGURE);
    run(4);
    if (!t->open || !t->draft) { CHECK(t->open && t->draft); goto done; }
    tag_dialog_control("C/C++", 0x115E0008u);
    run(4);
    CHECK(t->row == 1 && t->file == 0);
    tag_dialog_click("Remove");
    CHECK(!t->row && t->draft->count == 1 && t->config->count == 2);
    tag_dialog_control("Include ctags", 0xC0EC0001u);
    run(4);
    tag_dialog_button("OK");
    CHECK(!t->open && !t->draft && t->config->count == 1 && !t->config->active && t->config->include == include);

done:
    app.pick_file = old_pick;
    if (app.user_tools.open) tool_control("Cancel", -1, NULL);
    if (t->open && t->naming) tag_dialog_button("Cancel##name");
    if (t->open) tag_dialog_button("Cancel");
    if (temporary_tool && ec_user_tools_count(&app) == 1) {
        run_keyed(EC_TOOLS_CONFIGURE_USER_TOOLS);
        run(4);
        tool_control("Remove", app.user_tools.group, NULL);
        tool_control("OK", -1, NULL);
        CHECK(!ec_user_tools_count(&app));
    }
    unbind_key();
    ec_host_remove(first);
    ec_host_remove(second);
}
