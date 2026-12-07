/* Included by selftest.c after the shared input, file and modal helpers. */
static char *workspace_file_text(const char *path) {
    FILE *file = ec_host_open_read(path);
    long size;
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) != 0 || (size = ftell(file)) < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    char *text = malloc((size_t)size + 1);
    if (text && fread(text, 1, (size_t)size, file) == (size_t)size) {
        text[size] = 0;
    } else {
        free(text);
        text = NULL;
    }
    fclose(file);
    return text;
}

static void test_workspace_session(void) {
    static const char original_a[] = "First tab\n";
    static const char original_b[] = "zero\nstart selection\nfinish selection\nlast line\n";
    static const char edited_a[] = "First tab\nsaved!";
    static const char untitled[] = "unsaved untitled";
    static const char changed_b[] = "from disk, externally edited";
    char root[1100], first[1150], second[1150], exported[1150], session[1150], recovery[1150], copy[1150], missing[1150];
    char malformed[1300], unavailable[1300];
    char *old_config = app.config_dir;
    bool old_user_toolbar = app.show_user_toolbar, old_reload_files = app.prefs.reload_files;
    bool (*old_pick_workspace)(ec_app *, bool, char *, size_t) = app.pick_workspace;
    bool (*old_pick_file)(ec_app *, bool, char *, size_t) = app.pick_file;
    size_t anchor = (size_t)(strstr(original_b, "start") - original_b);
    size_t caret = (size_t)(strstr(original_b, "last") - original_b);
    char *ini, *checkpoint;
    uint64_t first_serial, dirty_serial;
    int active;

    CHECK(app.count == 0);
    if (app.count) return;
    snprintf(root, sizeof root, "%s%cworkspace-测试", config, EC_SEP);
    CHECK(ec_host_make_dir(root));
    snprintf(first, sizeof first, "%s%cfirst.txt", root, EC_SEP);
    snprintf(second, sizeof second, "%s%csecond=测试.txt", root, EC_SEP);
    snprintf(exported, sizeof exported, "%s%cworkspace-测试.ini", root, EC_SEP);
    snprintf(session, sizeof session, "%s%csession.ini", root, EC_SEP);
    snprintf(recovery, sizeof recovery, "%s%crecover%csession.ini", root, EC_SEP, EC_SEP);
    snprintf(copy, sizeof copy, "%s%crecover%c1.txt", root, EC_SEP, EC_SEP);
    snprintf(missing, sizeof missing, "%s%cmissing.txt", root, EC_SEP);
    test_fixture(first, original_a);
    test_fixture(second, original_b);
    app.config_dir = root;
    app.pick_workspace = on_pick_path;
    app.pick_file = on_pick;
    CHECK(ec_app_open(&app, first));
    CHECK(ec_app_open(&app, second));
    if (app.count != 2) goto done;
    ec_view_select(&app.docs[1].view, anchor, caret);
    app.docs[1].view.top_line = 1;
    app.show_user_toolbar = true;
    app.prefs.reload_files = true;
    CHECK(ec_session_save(&app));
    checkpoint = workspace_file_text(session);
    CHECK(checkpoint && strstr(checkpoint, "user_toolbar=1\n"));
    {
        ec_app restored;
        ec_app_init(&restored, root);
        CHECK(ec_session_load(&restored));
        CHECK(restored.show_user_toolbar && restored.count == 2);
        ec_app_free(&restored);
    }
    app.show_user_toolbar = false;
    app.prefs.reload_files = false;

    CHECK(ec_app_new(&app) == 2);
    if (app.count != 3) { free(checkpoint); goto done; }
    run(3);
    type(untitled);
    CHECK(shown()->doc.modified && text_is(untitled));
    ec_app_activate(&app, 1);
    snprintf(picked, sizeof picked, "%s", exported);
    run_keyed(EC_FILE_EXPORT_WORKSPACE);
    CHECK(status_has("exported"));
    ini = workspace_file_text(exported);
    CHECK(ini && strstr(ini, "[workspace]\nactive=1") && strstr(ini, "[files]") && strstr(ini, "second=测试.txt"));
    CHECK(ini && !strstr(ini, "[window]") && !strstr(ini, "[preferences]") && !strstr(ini, "[recent]") &&
          !strstr(ini, "[recover]") && !strstr(ini, untitled) && !strstr(ini, "3.path="));
    free(ini);
    ini = workspace_file_text(session);
    CHECK(ini && checkpoint && strcmp(ini, checkpoint) == 0);
    free(ini);

    ec_app_close_tab(&app, 1);
    first_serial = app.docs[0].serial;
    dirty_serial = app.docs[1].serial;
    snprintf(malformed, sizeof malformed, "[files]\n1.path=%s\n2.caret=bad\n", second);
    test_fixture(recovery, malformed);
    snprintf(picked, sizeof picked, "%s", recovery);
    run_keyed(EC_FILE_IMPORT_WORKSPACE);
    CHECK(status_has("Could not read") && app.count == 2 && text_is(untitled));
    CHECK(app.docs[0].serial == first_serial && app.docs[1].serial == dirty_serial);

    snprintf(picked, sizeof picked, "%s", exported);
    run_keyed(EC_FILE_IMPORT_WORKSPACE);
    CHECK(status_has("Imported 2") && app.count == 3 && app.active == 2);
    CHECK(app.docs[0].serial == first_serial && app.docs[1].serial == dirty_serial && app.docs[1].doc.modified);
    if (app.count != 3) { free(checkpoint); goto done; }
    CHECK(shown()->view.anchor == anchor && shown()->view.caret == caret && shown()->view.top_line == 1);
    CHECK(!app.show_user_toolbar && !app.prefs.reload_files);

    snprintf(unavailable, sizeof unavailable, "[window]\nactive=0\n[files]\n1.path=%s\n2.path=%s\n", first, missing);
    test_fixture(session, unavailable);
    /* With a dirty buffer, the missing file error follows consent, and no tab closes. */
    run_keyed(EC_FILE_RELOAD_WORKSPACE);
    run(2);
    CHECK(app.ask == EC_ASK_RELOAD_WORKSPACE && app.ask_doc == 1);
    plain_click("EditCraft", "Don't save");
    run(3);
    CHECK(app.ask == EC_ASK_NONE && status_has("Could not reload") && app.count == 3 && app.docs[1].doc.modified);
    CHECK(checkpoint != NULL);
    if (checkpoint) test_fixture(session, checkpoint);
    free(checkpoint);
    {
        char map[1300];
        snprintf(map, sizeof map, "[recover]\n1.path=%s\n1.file=1.txt\n", second);
        test_fixture(recovery, map);
        test_fixture(copy, "Private recovery text");
    }
    test_fixture(second, changed_b);

    ec_app_activate(&app, 0);
    run(3);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    type("saved!");
    CHECK(shown()->doc.modified && text_is(edited_a));
    ec_app_activate(&app, 2);
    active = app.active;
    run_keyed(EC_FILE_RELOAD_WORKSPACE);
    run(2);
    CHECK(app.ask == EC_ASK_RELOAD_WORKSPACE && app.ask_doc == 0 && app.count == 3);
    plain_click("EditCraft", "Save");
    run(3);
    CHECK(app.ask == EC_ASK_RELOAD_WORKSPACE && app.ask_doc == 1 && app.docs[0].doc.modified);
    plain_click("EditCraft", "Cancel");
    run(3);
    CHECK(app.ask == EC_ASK_NONE && !app.workspace_session.reload && app.count == 3 && app.active == active);
    CHECK(app.docs[0].serial == first_serial && app.docs[0].doc.modified);
    CHECK(app.docs[1].serial == dirty_serial && app.docs[1].doc.modified);
    ini = workspace_file_text(first);
    CHECK(ini && strcmp(ini, original_a) == 0);
    free(ini);

    run_keyed(EC_FILE_RELOAD_WORKSPACE);
    run(2);
    plain_click("EditCraft", "Don't save");
    run(3);
    CHECK(app.ask == EC_ASK_RELOAD_WORKSPACE && app.ask_doc == 1);
    plain_click("EditCraft", "Save");    /* the untitled document's Save As is cancelled */
    run(3);
    CHECK(app.ask == EC_ASK_NONE && app.count == 3 && app.active == active && app.docs[1].doc.modified && !app.docs[1].doc.path);

    run_keyed(EC_FILE_RELOAD_WORKSPACE);
    run(2);
    plain_click("EditCraft", "Save");
    run(3);
    CHECK(app.ask == EC_ASK_RELOAD_WORKSPACE && app.ask_doc == 1);
    plain_click("EditCraft", "Don't save");
    run(3);
    if (app.ask != EC_ASK_NONE || app.workspace_session.reload || app.count != 2 || app.active != 1)
        fprintf(stderr, "     reload ended at ask=%d, count=%d, active=%d: %s\n", app.ask, app.count, app.active, app.status);
    CHECK(app.ask == EC_ASK_NONE && !app.workspace_session.reload && app.count == 2 && app.active == 1);
    CHECK(text_is(changed_b) && shown()->view.anchor == anchor && shown()->view.caret == strlen(changed_b));
    CHECK(!app.show_user_toolbar && !app.prefs.reload_files);
    if (app.count == 2) {
        CHECK(app.docs[0].serial != first_serial && !app.docs[0].doc.modified);
        ec_app_activate(&app, 0);
        CHECK(text_is(edited_a));
    }
    ini = workspace_file_text(first);
    CHECK(ini && strcmp(ini, edited_a) == 0);
    free(ini);

done:
    unbind_key();
    app.config_dir = old_config;
    app.show_user_toolbar = old_user_toolbar;
    app.prefs.reload_files = old_reload_files;
    app.pick_workspace = old_pick_workspace;
    app.pick_file = old_pick_file;
    ec_workspace_session_free(&app);
    for (int i = 0; app.count && i < 8; i++) {
        ec_app_close_tab(&app, app.count - 1);
        if (app.ask != EC_ASK_NONE) { run(2); plain_click("EditCraft", "Don't save"); }
        run(1);
    }
    CHECK(app.count == 0);
}
