#include <cui/cui_icons.h>

/* Project menus and the saved project book, exercised through queued keys. */
static void project_field_submit(int cmd, const char *value) {
    run_keyed(cmd);
    run(4);
    CHECK(app.projects.open && app.projects.dialog == cmd && app.dialog_open);
    if (!app.projects.open) return;
    float x = 0, y = 0;
    bool found = control_in(ec_command_info(cmd)->label, app.projects.generation, "project value", 0, &x, &y);
    CHECK(found);
    if (found) test_field(x, y, value);
    CHECK(!strcmp(value, app.projects.value));
    key(CUI_KEY_ENTER, 0);
    run(5);
}

static void project_button(const char *name) {
    float x = 0, y = 0;
    bool found = control_in(ec_command_info(app.projects.dialog)->label, app.projects.generation, name, 0, &x, &y);
    CHECK(found);
    if (found) click(x, y);
    run(4);
}

static int project_tab(const char *path) {
    for (int i = 0; i < app.count; i++)
        if (app.docs[i].doc.path && ec_host_filechange_same_path(app.docs[i].doc.path, path)) return i;
    return -1;
}

static void project_tabs_popup(void) {
    bool tabs = app.show_tabs;
    app.show_tabs = true;
    run(4);
    cui_push_id(ui, "tab project menu");
    cui_id id = ec_hash(CUI_ICON_FOLDER, strlen(CUI_ICON_FOLDER), cui_make_id(ui, "Project"));
    cui_rect r = cui_get_rect(ui, id);
    cui_pop_id(ui);
    CHECK(r.w > 0 && r.h > 0);
    if (r.w > 0 && r.h > 0) {
        click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        run(3);
        CHECK(app.menu_open);
        key(CUI_KEY_ESCAPE, 0);
        run(3);
        CHECK(!app.menu_open);
        mouse(r.x + r.w * 0.5f, r.y + r.h * 0.5f, 2);
        button(CUI_MOUSE_RIGHT, true);
        button(CUI_MOUSE_RIGHT, false);
        run(3);
        CHECK(app.menu_open);
        key(CUI_KEY_ESCAPE, 0);
        run(3);
        CHECK(!app.menu_open);
    }
    app.show_tabs = tabs;
}

static void test_projects(void) {
    char ini[EC_PATH_MAX], bad[EC_PATH_MAX], file[EC_PATH_MAX], folder[EC_PATH_MAX], child[EC_PATH_MAX], error[256];
    const char *description = "Demo = 示例";
    const char *foreign = "[Other]\nTitle=unrelated\n";
    snprintf(ini, sizeof ini, "%s%ctest projects.ini", config, EC_SEP);
    snprintf(bad, sizeof bad, "%s%cother format.ini", config, EC_SEP);
    snprintf(file, sizeof file, "%s%cproject file.txt", config, EC_SEP);
    snprintf(folder, sizeof folder, "%s%cproject-dir", config, EC_SEP);
    snprintf(child, sizeof child, "%s%cmember.txt", folder, EC_SEP);
    CHECK(ec_host_make_dir(folder));
    test_fixture(file, "document\n");
    test_fixture(child, "member\n");
    test_fixture(bad, foreign);
    ec_project_book fixture = { 0 };
    CHECK(ec_project_book_load(&fixture, ini, true, error, sizeof error));
    CHECK(ec_project_book_add(&fixture, "Demo", -1));
    if (fixture.count != 2) goto cleanup;
    ec_project *demo = &fixture.projects[1];
    snprintf(demo->base, sizeof demo->base, ".");
    demo->tool_group = 1;
    snprintf(demo->tag_category, sizeof demo->tag_category, "Demo tags");
    CHECK(app.tags.config && app.tags.config->count == 1);
    if (!app.tags.config) goto cleanup;
    app.tags.config->count = 2;
    app.tags.config->categories[1].tool = -1;
    strcpy(app.tags.config->categories[1].name, "Demo tags");
    demo->show_title = true;
    CHECK(ec_project_item_add(demo, "project file.txt", false));
    CHECK(ec_project_item_add(demo, "project-dir", true));
    CHECK(ec_project_book_save(&fixture, error, sizeof error));
    ec_projects *p = &app.projects;
    int count = app.count;
    char original_ini[EC_PATH_MAX];
    snprintf(original_ini, sizeof original_ini, "%s", p->book.path);
    project_tabs_popup();
    project_field_submit(EC_PROJECT_INI_FILE, bad);
    CHECK(p->open && p->error[0] && project_store_bytes(bad, foreign, strlen(foreign)));
    if (p->open) project_button("Cancel");
    project_field_submit(EC_PROJECT_INI_FILE, ini);
    CHECK(!p->open && p->book.count == 2 && ec_host_filechange_same_path(p->book.path, ini));
    if (p->open || p->book.count != 2 || !ec_host_filechange_same_path(p->book.path, ini)) goto cleanup;
    run_keyed(EC_PROJECT_INI_DESCRIPTION);
    run(4);
    project_button("Cancel");
    CHECK(!p->book.description[0] && !p->open);
    project_field_submit(EC_PROJECT_INI_DESCRIPTION, description);
    CHECK(!p->open && !strcmp(p->book.description, description));
    run_keyed(EC_PROJECT_NEXT);
    CHECK(p->book.active == 1 && strstr(title, "Demo") && ec_user_tools_active_group(&app) == 1);
    CHECK(app.tags.config->active == 1);
    run_keyed(EC_PROJECT_PREV);
    CHECK(p->book.active == 0 && !strstr(title, "Demo"));
    run_keyed(EC_PROJECT_SELECT);
    run(4);
    CHECK(p->open && p->row == 0);
    key(CUI_KEY_DOWN, 0);
    CHECK(p->row == 1);
    key(CUI_KEY_ENTER, 0);
    run(4);
    CHECK(!p->open && p->book.active == 1 && app.count == count);
    if (p->open || p->book.active != 1) goto cleanup;
    run_keyed(EC_PROJECT_FILE);
    run(4);
    CHECK(p->open && p->row == 0);
    shot("113-project-file");
    project_button("Open");
    CHECK(!p->open && text_is("document\n") && app.count == count + 1);
    if (project_tab(file) < 0) goto cleanup;
    type("changed ");
    CHECK(text_is("changed document\n"));
    run_keyed(EC_PROJECT_ADD);
    CHECK(ec_projects_active(&app)->count == 2);
    run_keyed(EC_PROJECT_REMOVE);
    CHECK(ec_projects_active(&app)->count == 1 && text_is("changed document\n"));
    run_keyed(EC_PROJECT_ADD);
    CHECK(ec_projects_active(&app)->count == 2 && !strcmp(ec_projects_active(&app)->items[1].path, "project file.txt"));
    run_keyed(EC_PROJECT_LOAD);
    CHECK(project_tab(file) >= 0 && project_tab(child) >= 0 && app.count == count + 2);
    CHECK(text_is("changed document\n") && shown()->doc.modified);
    run_keyed(EC_PROJECT_CLOSE);
    run(4);
    CHECK(app.ask == EC_ASK_CLOSE_PROJECT && text_is("changed document\n"));
    if (app.ask == EC_ASK_CLOSE_PROJECT) plain_click("EditCraft", "Cancel");
    run(3);
    CHECK(app.ask == EC_ASK_NONE && project_tab(file) >= 0 && project_tab(child) >= 0);
    run_keyed(EC_PROJECT_CLOSE);
    run(4);
    if (app.ask == EC_ASK_CLOSE_PROJECT) plain_click("EditCraft", "Don't save");
    run(4);
    CHECK(app.ask == EC_ASK_NONE && app.count == count && project_tab(child) < 0 && project_tab(file) < 0);
    CHECK(project_store_bytes(file, "document\n", strlen("document\n")));
    CHECK(ec_session_save(&app));
    ec_app *restored = calloc(1, sizeof *restored);
    CHECK(restored != NULL);
    if (restored) {
        ec_app_init(restored, config);
        ec_session_load(restored);
        CHECK(restored->projects.book.active == 1 && !strcmp(restored->projects.book.description, description));
        CHECK(ec_projects_start(restored, ini, "Demo", true));
        CHECK(restored->active >= 0 && restored->docs[restored->active].doc.path &&
              ec_host_filechange_same_path(restored->docs[restored->active].doc.path, file));
        CHECK(!ec_projects_start(restored, NULL, "no such project", false));
        ec_app_free(restored);
        free(restored);
    }
    run_keyed(EC_PROJECT_NEXT);
    CHECK(p->book.active == 0);
    CHECK(ec_app_open(&app, file));
    CHECK(ec_app_open(&app, child));
    run_keyed(EC_PROJECT_ADD_ALL);
    int total = ec_projects_active(&app)->count;
    CHECK(total >= 2);
    run_keyed(EC_PROJECT_ADD_ALL);
    CHECK(ec_projects_active(&app)->count == total);
    /* Unsaved changes to the INI itself must block even a project switch. */
    CHECK(ec_app_open(&app, ini));
    if (project_tab(ini) >= 0) {
        type("!");
        run_keyed(EC_PROJECT_NEXT);
        CHECK(p->book.active == 0 && status_has("unsaved changes"));
        clip_advanced_close(app.docs[project_tab(ini)].serial);
    }
    test_fixture(ini, foreign);
    run_keyed(EC_PROJECT_REMOVE);
    CHECK(ec_projects_active(&app)->count == total && project_store_bytes(ini, foreign, strlen(foreign)));
    char created[EC_PATH_MAX];
    snprintf(created, sizeof created, "%s%cfresh projects.ini", config, EC_SEP);
    project_field_submit(EC_PROJECT_INI_FILE, created);
    CHECK(!p->open && p->book.count == 1 && ec_host_exists(created));
    project_field_submit(EC_PROJECT_INI_FILE, original_ini);
    CHECK(!p->open && p->book.active == 0 && ec_host_filechange_same_path(p->book.path, original_ini));
    ec_host_remove(created);
cleanup:
    if (app.projects.open) project_button("Cancel");
    if (project_tab(file) >= 0) clip_advanced_close(app.docs[project_tab(file)].serial);
    if (project_tab(child) >= 0) clip_advanced_close(app.docs[project_tab(child)].serial);
    unbind_key();
    if (app.tags.config) {
        app.tags.config->active = 0;
        app.tags.config->count = 1;
        memset(&app.tags.config->categories[1], 0, sizeof app.tags.config->categories[1]);
    }
    ec_project_book_free(&fixture);
    ec_host_remove(child);
    ec_host_remove_dir(folder);
    ec_host_remove(file);
    ec_host_remove(bad);
    ec_host_remove(ini);
    run(2);
}
