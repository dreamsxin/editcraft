/* Capture the complete command before it reaches the OS. Mutating requests
 * always use this hook. The optional Git fixture only exercises log/diff. */
static struct {
    int calls, count;
    char args[16][1024], cwd[EC_PATH_MAX];
} git_seen;

static bool git_capture_argv(const char *const *args, const char *cwd, char *error, size_t cap) {
    (void)error; (void)cap;
    git_seen.calls++;
    git_seen.count = 0;
    snprintf(git_seen.cwd, sizeof git_seen.cwd, "%s", cwd);
    while (git_seen.count < 16 && args[git_seen.count]) {
        int i = git_seen.count++;
        snprintf(git_seen.args[i], sizeof git_seen.args[i], "%s", args[i]);
    }
    CHECK(git_seen.count >= 7 && !strcmp(args[1], "--no-pager") && !strcmp(args[2], "--literal-pathspecs"));
    return true;
}

static void git_real_read(const char *path) {
    CHECK(ec_app_open(&app, path));
    run(4);
    if (!shown() || !shown()->doc.path || strcmp(shown()->doc.path, path)) { CHECK(false); return; }
    uint64_t serial = shown()->serial;
    for (int i = 0; i < 2; i++) {
        run_keyed(i ? EC_FILE_SVN_DIFF : EC_FILE_SVN_SHOW_LOG);
        for (int wait = 0; wait < 500 && app.git_cli.job; wait++) { EC_TEST_PAUSE_MS(10); run(1); }
        CHECK(!app.git_cli.job && app.output.show && app.output.count && strstr(app.output.summary, "Done (exit 0)"));
        if (i) CHECK(tool_options_output("+EditCraft Git test"));
        fprintf(stderr, "Git fixture: %s, %d output rows\n", app.output.summary, app.output.count);
    }
    app.output.show = false;
    ec_output_clear(&app.output);
    clip_advanced_close(serial);
}

static void test_git_cli(void) {
    static const char message[] = "fix: keep & literal 中文";
    int base = app.count;
    bool cli = app.vcs.cli, git = app.vcs.git;
    CHECK(cli);
    char *path = ec_path_join(config, "-example [1] & 中文.txt");
    if (!path) { CHECK(false); return; }
    test_fixture(path, "test\n");
    CHECK(ec_app_open(&app, path));
    run(3);
    if (app.count != base + 1) { free(path); CHECK(false); return; }
    uint64_t serial = shown()->serial;
    app.vcs.launch = git_capture_argv;
    run_keyed(EC_FILE_SVN_USE_TORTOISESVN);
    CHECK(!app.vcs.cli && !app.vcs.git);
    run_keyed(EC_FILE_USE_GIT_CLI);
    CHECK(app.vcs.cli);
#ifdef _WIN32
    wchar_t *saved = NULL, program[EC_PATH_MAX];
    DWORD length = GetModuleFileNameW(NULL, program, EC_PATH_MAX);
    bool configured = length && length < EC_PATH_MAX && !_wdupenv_s(&saved, NULL, L"EDITCRAFT_GIT") &&
                      !_wputenv_s(L"EDITCRAFT_GIT", program);
#else
    char *folder = ec_host_exe_dir();
    char *program = folder ? ec_path_join(folder, "ec_selftest") : NULL;
    const char *current = getenv("EDITCRAFT_GIT");
    char *saved = current ? ec_path_join("", current) : NULL;
    bool configured = (!current || saved) && program && !setenv("EDITCRAFT_GIT", program, 1);
    free(folder); free(program);
#endif
    CHECK(configured);
    if (configured) {
        const int cmds[] = { EC_FILE_SVN_SHOW_LOG, EC_FILE_SVN_SHOW_LOG_DIR, EC_FILE_SVN_DIFF, EC_FILE_SVN_UPDATE,
                             EC_FILE_SVN_UPDATE_DIR, EC_FILE_SVN_CHECKOUT, EC_FILE_SVN_COMMIT, EC_FILE_SVN_COMMIT_DIR };
        const char *verbs[] = { "log", "log", "diff", "pull", "pull", "switch", "commit", "commit" };
        for (int i = 0; i < 8; i++) {
            int before = git_seen.calls;
            run_keyed(cmds[i]);
            run(4);
            CHECK(app.git_cli.open == (i >= 3));
            if (app.git_cli.open) {
                CHECK(app.dialog_open && git_seen.calls == before);
                if (i == 5) type("topic/test");
                if (i >= 6) type(message);
                if (i == 6) shot("124-git-commit");
                opening_click("Confirm Git", app.git_cli.generation, i == 5 ? "Switch" : i >= 6 ? "Commit" : "Pull");
                CHECK(git_seen.calls == before);
                run(4);
            }
            CHECK(git_seen.calls == before + 1 && !app.git_cli.job);
            int n = git_seen.count;
            if (n < 7 || app.git_cli.job) break;
            CHECK(!strcmp(git_seen.args[5], verbs[i]) && ec_host_filechange_same_path(git_seen.cwd, config));
            if (i == 3 || i == 4) CHECK(n == 7 && !strcmp(git_seen.args[6], "--ff-only"));
            else {
                CHECK(!strcmp(git_seen.args[n - 2], "--"));
                const char *expected = i == 5 ? "topic/test" : i == 1 || i == 7 ? "." : ec_path_name(path);
                CHECK(!strcmp(git_seen.args[n - 1], expected));
                if (i >= 6) CHECK(!strcmp(git_seen.args[6], "--only") && !strcmp(git_seen.args[8], message));
            }
        }
        int calls = git_seen.calls;
        run_keyed(EC_FILE_SVN_CHECKOUT);
        run(4);
        type("--discard-changes");
        opening_click("Confirm Git", app.git_cli.generation, "Switch");
        run(3);
        CHECK(app.git_cli.open && git_seen.calls == calls);
        opening_click("Confirm Git", app.git_cli.generation, "Cancel");
        run(4);
        CHECK(!app.git_cli.job && git_seen.calls == calls);
#ifdef _WIN32
        CHECK(!_wputenv_s(L"EDITCRAFT_GIT", saved ? saved : L""));
#else
        CHECK(!(saved ? setenv("EDITCRAFT_GIT", saved, 1) : unsetenv("EDITCRAFT_GIT")));
#endif
    }
    free(saved);
    ec_git_free(&app);
    app.vcs.launch = NULL;
    clip_advanced_close(serial);
    ec_host_remove(path);
    free(path);
    const char *fixture = getenv("EC_TEST_GIT_FILE");
    if (fixture && *fixture) git_real_read(fixture);
    run_keyed(EC_FILE_SVN_USE_TORTOISEGIT);
    unbind_key();
    CHECK(ec_session_save(&app));
    ec_app *fresh = calloc(1, sizeof *fresh);
    CHECK(fresh != NULL);
    if (fresh) {
        ec_app_init(fresh, config);
        ec_session_load(fresh);
        CHECK(!fresh->vcs.cli && fresh->vcs.git);
        ec_app_free(fresh);
        free(fresh);
    }
    app.vcs.cli = cli;
    app.vcs.git = git;
    CHECK(app.count == base && ec_session_save(&app));
}
