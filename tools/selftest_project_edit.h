/* Project > Edit Projects: use native picker stubs and a temporary Ctags config. */
static bool project_edit_file(ec_app *a, bool saving, char *path, size_t cap) {
    (void)a;
    CHECK(!saving);
    snprintf(path, cap, "%s", EC_SOURCE_DIR "/CMakeLists.txt");
    return true;
}

static bool project_edit_dir(ec_app *a, char *path, size_t cap) {
    (void)a;
    snprintf(path, cap, "%s", EC_SOURCE_DIR "/src");
    return true;
}

static cui_rect project_edit_rect(const char *id, cui_id mark) {
    ec_project_edit *e = &app.projects.edit;
    cui_rect r;
    cui_push_id_int(ui, (int)(cui_make_id(ui, "Edit Projects") ^ 0xD1A106u));
    cui_push_id_int(ui, (int)e->generation);
    if (mark == 0x115E0008u) cui_push_id(ui, "projects");
    else if (!strcmp(id, "project base")) cui_push_id_int(ui, (int)e->fields);
    r = cui_get_rect(ui, cui_make_id(ui, id) ^ mark);
    if (mark == 0x115E0008u || !strcmp(id, "project base")) cui_pop_id(ui);
    cui_pop_id(ui);
    cui_pop_id(ui);
    return r;
}

/* The outer scroll area has padding to the left of the two virtual lists.
 * Wheel there so that a list under the pointer cannot steal the scroll. */
static void project_edit_control(const char *id, cui_id mark) {
    cui_rect body = project_edit_rect("project form", 0), r = project_edit_rect(id, mark);
    for (int i = 0; i < 24 && (r.y < body.y || r.y + r.h > body.y + body.h); i++) {
        mouse(body.x + 2, body.y + body.h * 0.5f, 1);
        cui_input_scroll(ui, 0, r.y < body.y ? 1 : -1);
        run(3);
        r = project_edit_rect(id, mark);
    }
    CHECK(r.w > 0 && r.h > 0 && r.x >= body.x && r.x + r.w <= body.x + body.w + 1);
    CHECK(r.y >= body.y && r.y + r.h <= body.y + body.h + 1);
    if (r.w > 0 && r.h > 0) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    run(4);
}

static void project_edit_click(const char *id) { project_edit_control(id, 0); }

static void project_edit_footer(const char *id) {
    opening_click("Edit Projects", app.projects.edit.generation, id);
    run(4);
}

static void project_edit_name(const char *button_id, const char *name) {
    project_edit_click(button_id);
    CHECK(app.projects.edit.naming);
    type(name);                    /* prefilled Copy Project and Rename must replace the selection */
    project_edit_footer("OK##name");
    CHECK(!app.projects.edit.naming);
}

/* Losing the configuration must not discard the chosen name. Only selecting
 * (None) clears the association. Restore the config before leaving the draft. */
static void project_edit_category(const ec_project *p) {
    ec_tag_config *saved = app.tags.config, *tags = calloc(1, sizeof *tags);
    CHECK(tags != NULL);
    if (!tags) return;
    tags->count = 1;
    memcpy(tags->categories[0].name, "Local", sizeof "Local");
    app.tags.config = tags;
    run(4);
    project_edit_click("project tags");
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    run(4);
    CHECK(!strcmp(p->tag_category, "Local"));
    app.tags.config = NULL;
    run(4);
    CHECK(!strcmp(p->tag_category, "Local"));
    project_edit_click("project tags");
    key(CUI_KEY_UP, 0);
    key(CUI_KEY_ENTER, 0);
    run(4);
    CHECK(!p->tag_category[0]);
    app.tags.config = saved;
    free(tags);
}

static void test_project_edit(void) {
    ec_project_edit *e = &app.projects.edit;
    ec_project_book *live = &app.projects.book, *b = &e->draft;
    bool (*old_file)(ec_app *, bool, char *, size_t) = app.pick_file;
    bool (*old_dir)(ec_app *, char *, size_t) = app.pick_folder;
    app.pick_file = project_edit_file;
    app.pick_folder = project_edit_dir;

    run_keyed(EC_PROJECT_EDIT);
    run(4);
    CHECK(e->open && b->count == 1 && !b->active && b->projects != live->projects);
    if (!e->open || b->count != 1) goto finish;
    project_edit_name("Add Project", "Discard me");
    CHECK(b->count == 2 && live->count == 1);
    if (b->count == 2) project_edit_category(&b->projects[1]);
    project_edit_footer("Cancel");
    CHECK(!e->open && !b->projects && live->count == 1 && live->active == 0);

    run_keyed(EC_PROJECT_EDIT);
    run(4);
    project_edit_name("Add Project", "Sources");
    CHECK(b->count == 2 && b->active == 1);
    if (b->count != 2) goto finish;
    project_edit_click("project base");
    type(EC_SOURCE_DIR);
    CHECK(!strcmp(b->projects[1].base, EC_SOURCE_DIR));
    project_edit_click("Add Dir");
    project_edit_click("Add File");
    CHECK(b->projects[1].count == 2 && e->item == 1);
    if (b->projects[1].count != 2) goto finish;
    project_edit_click("Sort");
    CHECK(e->item == 0 && !strcmp(b->projects[1].items[0].path, "CMakeLists.txt"));
    CHECK(b->projects[1].items[1].dir && !strcmp(b->projects[1].items[1].path, "src"));
    project_edit_click("Down##item");
    CHECK(e->item == 1 && b->projects[1].items[0].dir);
    project_edit_click("Up##item");
    CHECK(e->item == 0 && b->projects[1].items[1].dir);
    project_edit_control("Show project name on the title bar", 0xC0EC0001u);
    project_edit_control("Load files when project is selected", 0xC0EC0001u);
    project_edit_click("project tools");
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    run(4);
    CHECK(b->projects[1].tool_group == 0 && b->projects[1].show_title && b->projects[1].auto_load);
    project_edit_name("Copy Project", "Working copy");
    CHECK(b->count == 3 && b->active == 2);
    if (b->count != 3) goto finish;
    CHECK(!strcmp(b->projects[2].name, "Working copy") && b->projects[2].count == 2);
    CHECK(b->projects[2].items != b->projects[1].items && b->projects[2].tool_group == 0);
    project_edit_name("Rename", "Sandbox");
    project_edit_click("Up##project");
    CHECK(b->active == 1 && !strcmp(b->projects[1].name, "Sandbox"));
    project_edit_click("Down##project");
    CHECK(b->active == 2 && !strcmp(b->projects[2].name, "Sandbox"));
    mouse(10, 10, 2);
    shot("112-edit-projects");
    project_edit_click("Remove##item");
    CHECK(b->projects[2].count == 1 && b->projects[1].count == 2);
    project_edit_click("Remove##project");
    CHECK(b->count == 2 && b->active == 1 && live->count == 1);
    if (b->count != 2) goto finish;
    project_edit_click("Up##project");            /* cannot displace Default */
    CHECK(b->active == 1);
    project_edit_control("Default", 0x115E0008u);
    project_edit_click("Down##project");
    project_edit_click("Remove##project");
    CHECK(b->active == 0 && b->count == 2 && !strcmp(b->projects[0].name, "Default"));
    if (b->active != 0) goto finish;               /* do not auto-load the source directory */
    project_edit_footer("OK");
    CHECK(!e->open && !b->projects && live->count == 2 && live->active == 0);
    if (live->count != 2) goto finish;
    CHECK(!strcmp(live->projects[1].name, "Sources") && !strcmp(live->projects[1].base, EC_SOURCE_DIR));
    CHECK(live->projects[1].count == 2 && live->projects[1].tool_group == 0);
    CHECK(live->projects[1].show_title && live->projects[1].auto_load);

    /* A short, narrow viewport stacks the lists and keeps the footer in reach. */
    cui_set_viewport(ui, 520, 480, 1);
    run_keyed(EC_PROJECT_EDIT);
    run(4);
    project_edit_control("Sources", 0x115E0008u);
    project_edit_click("Remove##item");
    CHECK(b->count == 2 && b->projects[1].count == 1 && live->projects[1].count == 2);
    project_edit_footer("Cancel");
    CHECK(!e->open && live->active == 0 && live->projects[1].count == 2);
    cui_set_viewport(ui, EC_WIDTH, EC_HEIGHT, 1);
finish:
    app.pick_file = old_file;
    app.pick_folder = old_dir;
    if (e->open && e->naming) project_edit_footer("Cancel##name");
    if (e->open) project_edit_footer("Cancel");
    unbind_key();
}
