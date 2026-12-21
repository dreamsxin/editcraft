/* Included after the other self-test headers. No process is ever started:
 * the override identifies this executable and launch only inspects argv. */
static struct {
    int calls;
    bool fail;
    char command[64], target[EC_PATH_MAX + sizeof "/path:"];
} vcs_seen;

static bool vcs_test_launch(const char *const *argv, const char *cwd, char *error, size_t cap) {
    vcs_seen.calls++;
    CHECK(argv[0] && argv[1] && argv[2] && !argv[3]);
    if (!argv[0] || !argv[1] || !argv[2]) return false;
    char *folder = ec_host_exe_dir();
    CHECK(folder && !strcmp(cwd, folder));
    free(folder);
#ifdef _WIN32
    CHECK(!_stricmp(ec_path_name(argv[0]), "ec_selftest.exe"));
#else
    CHECK(!strcmp(ec_path_name(argv[0]), "ec_selftest"));
#endif
    snprintf(vcs_seen.command, sizeof vcs_seen.command, "%s", argv[1]);
    snprintf(vcs_seen.target, sizeof vcs_seen.target, "%s", argv[2]);
    if (vcs_seen.fail) snprintf(error, cap, "Simulated launch failure.");
    return !vcs_seen.fail;
}

static void vcs_test_actions(bool git, const char *file, const char *directory) {
    static const struct { int cmd; const char *svn, *git_verb; bool directory, confirm; } cases[] = {
        { EC_FILE_SVN_UPDATE,       "/command:update",   "/command:pull",   false, true  },
        { EC_FILE_SVN_COMMIT,       "/command:commit",   "/command:commit", false, true  },
        { EC_FILE_SVN_SHOW_LOG,     "/command:log",      "/command:log",    false, false },
        { EC_FILE_SVN_DIFF,         "/command:diff",     "/command:diff",   false, false },
        { EC_FILE_SVN_CHECKOUT,     "/command:checkout", "/command:switch", true,  true  },
        { EC_FILE_SVN_UPDATE_DIR,   "/command:update",   "/command:pull",   true,  true  },
        { EC_FILE_SVN_COMMIT_DIR,   "/command:commit",   "/command:commit", true,  true  },
        { EC_FILE_SVN_SHOW_LOG_DIR, "/command:log",      "/command:log",    true,  false }
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int before = vcs_seen.calls;
        bool folder = cases[i].directory || (git && cases[i].cmd == EC_FILE_SVN_UPDATE);
        char target[sizeof vcs_seen.target];
        snprintf(target, sizeof target, "/path:%s", folder ? directory : file);
        CHECK(ec_vcs_can_run(&app, cases[i].cmd));
        run_keyed(cases[i].cmd);
        run(4);
        CHECK(app.vcs.open == cases[i].confirm);
        if (app.vcs.open != cases[i].confirm) return;
        if (cases[i].confirm) {
            CHECK(app.dialog_open && vcs_seen.calls == before);
            if (git && cases[i].cmd == EC_FILE_SVN_UPDATE) shot("122-vcs-confirm");
            opening_click("Confirm Git/SVN", app.vcs.generation, "Continue");
            CHECK(!app.vcs.open && vcs_seen.calls == before);
            run(3);
        }
        CHECK(!app.vcs.request && !app.vcs.children && vcs_seen.calls == before + 1);
        CHECK(!strcmp(vcs_seen.command, git ? cases[i].git_verb : cases[i].svn));
        CHECK(!strcmp(vcs_seen.target, target));
    }

    int before = vcs_seen.calls;
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    run_keyed(EC_FILE_SVN_COMMIT);
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    run(4);
    CHECK(app.vcs.open && !app.record.on && app.record.n == 1);
    if (!app.vcs.open) return;
    opening_click("Confirm Git/SVN", app.vcs.generation, "Cancel");
    run(3);
    CHECK(!app.vcs.request && !app.vcs.open && vcs_seen.calls == before);
    key(CUI_KEY_1, CUI_MOD_ALT);
    CHECK(rec_wait() && !app.vcs.open && !app.vcs.request && vcs_seen.calls == before);

    /* Queue Commit and Playback together. Playback must also invalidate an
     * already-open question before any recorded key can answer it. */
    cui_input_key(ui, CUI_KEY_F10, true, CUI_MOD_CTRL | CUI_MOD_ALT);
    cui_input_key(ui, CUI_KEY_F10, false, CUI_MOD_CTRL | CUI_MOD_ALT);
    key(CUI_KEY_1, CUI_MOD_ALT);
    CHECK(rec_wait() && !app.vcs.open && !app.vcs.request && vcs_seen.calls == before);
    vcs_seen.fail = true;
    run_keyed(EC_FILE_SVN_DIFF);
    run(2);
    CHECK(status_has("Simulated launch failure") && vcs_seen.calls == before + 1 && !app.vcs.request);
    vcs_seen.fail = false;
}

static void vcs_test_backend(bool git, const char *file, const char *directory) {
    run_keyed(git ? EC_FILE_SVN_USE_TORTOISEGIT : EC_FILE_SVN_USE_TORTOISESVN);
    CHECK(!app.vcs.cli && app.vcs.git == git);
    if (app.vcs.cli || app.vcs.git != git) return;
    int before = vcs_seen.calls;
    const char *name = git ? "EDITCRAFT_TORTOISEGIT" : "EDITCRAFT_TORTOISESVN";
#ifdef _WIN32
    const wchar_t *variable = git ? L"EDITCRAFT_TORTOISEGIT" : L"EDITCRAFT_TORTOISESVN";
    wchar_t *saved = NULL, program[EC_PATH_MAX];
    DWORD length = GetModuleFileNameW(NULL, program, EC_PATH_MAX);
    bool ready = length && length < EC_PATH_MAX && !_wdupenv_s(&saved, NULL, variable) &&
                 !_wputenv_s(variable, L"ec_selftest.exe");
#else
    const char *value = getenv(name);
    char *saved = value ? ec_path_join("", value) : NULL;
    char *folder = ec_host_exe_dir();
    char *program = folder ? ec_path_join(folder, "ec_selftest") : NULL;
    free(folder);
    bool ready = (!value || saved) && program && !setenv(name, "ec_selftest", 1);
#endif
    CHECK(ready);
    if (ready) {
        run_keyed(EC_FILE_SVN_DIFF);
        CHECK(status_has(name) && vcs_seen.calls == before && !app.vcs.request);
#ifdef _WIN32
        bool configured = !_wputenv_s(variable, program);
#else
        bool configured = !setenv(name, program, 1);
#endif
        CHECK(configured);
        if (configured) vcs_test_actions(git, file, directory);
#ifdef _WIN32
        CHECK(!_wputenv_s(variable, saved ? saved : L""));
#else
        CHECK(!(saved ? setenv(name, saved, 1) : unsetenv(name)));
#endif
    }
#ifndef _WIN32
    free(program);
#endif
    free(saved);
}

static void test_vcs(void) {
    int before = app.count, exit_tab = doc_at("for-exit.txt");
    uint64_t exit_serial = exit_tab >= 0 ? app.docs[exit_tab].serial : 0;
    uint64_t exit_seq = exit_tab >= 0 ? app.docs[exit_tab].doc.edit_seq : 0;
    ec_vcs old_vcs = app.vcs;
    ec_record old_record = app.record;
    bool (*old_picker)(ec_app *, bool, char *, size_t) = app.pick_file;
    char old_path[sizeof picked];
    memcpy(old_path, picked, sizeof picked);
    app.vcs = (ec_vcs){ .git = old_vcs.git, .cli = old_vcs.cli, .launch = vcs_test_launch };
    app.record = (ec_record){ 0 };
    memset(&vcs_seen, 0, sizeof vcs_seen);
    char *path = ec_path_join(config, "VCS 中文 & test.txt");
    char *file = path && tool_help_fixture(path) ? ec_host_full_path(path) : NULL;
    char *directory = file ? ec_path_parent(file) : NULL;
    uint64_t serial = 0;
    CHECK(directory && strlen(file) < EC_PATH_MAX);
    if (!directory || strlen(file) >= EC_PATH_MAX) goto cleanup;
    app.pick_file = on_pick_path;
    snprintf(picked, sizeof picked, "%s", file);
    key(CUI_KEY_O, CUI_MOD_CTRL);
    run(3);
    if (!shown() || !shown()->doc.path || strcmp(shown()->doc.path, file)) { CHECK(false); goto cleanup; }
    serial = shown()->serial;
    CHECK(!ec_vcs_can_run(&app, EC_FILE_SVN_COMPARE_FILES));
    type("unsaved");
    uint64_t seq = shown()->doc.edit_seq;
    vcs_test_backend(false, file, directory);
    vcs_test_backend(true, file, directory);
    CHECK(shown() && shown()->serial == serial && shown()->doc.modified && shown()->doc.edit_seq == seq);
cleanup:
    ec_vcs_free(&app);
    ec_record_free(&app);
    app.record = old_record;
    app.pick_file = old_picker;
    memcpy(picked, old_path, sizeof picked);
    unbind_key();
    clip_advanced_close(serial);
    app.vcs = old_vcs;
    if (path) ec_host_remove(path);
    free(path); free(file); free(directory);
    CHECK(app.count == before);
    if (exit_serial) {
        exit_tab = doc_at("for-exit.txt");
        CHECK(exit_tab >= 0 && app.docs[exit_tab].serial == exit_serial && app.docs[exit_tab].doc.modified &&
              app.docs[exit_tab].doc.edit_seq == exit_seq);
    }
    run(3);
}
