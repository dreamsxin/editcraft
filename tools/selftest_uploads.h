/* Open Remote and Save As Remote (selftest_p1m2_remote.h): their curl invocations have this stand-in too */
static int remote_fixture(int argc, char **argv);
static bool remote_fixture_wants(const char *const *argv, int argc);

/* This child receives the curl invocation instead of making any connection. */
static int uploads_fixture(int argc, char **argv) {
    if (argc < 2 || strcmp(argv[1], "--disable") != 0) return -1;
    if (remote_fixture_wants(argv, argc)) return remote_fixture(argc, argv);
    static const char *const options[] = {
        "--disable", "--silent", "--globoff", "--noproxy", "*", "--proto", "=ftp",
        "--connect-timeout", "15", "--max-time", "300", "--ftp-skip-pasv-ip", "--upload-file"
    };
    if (argc != 19 && argc != 20) return 90;
    for (int i = 1; i <= (int)(sizeof options / sizeof options[0]); i++)
        if (strcmp(argv[i], options[i - 1]) != 0) return 91;
    if (strcmp(argv[15], "--url") || strcmp(argv[17], "--config") || strcmp(argv[18], "-")) return 92;
    static const char first_url[] = "ftp://127.0.0.1:2121/folder%20%5Bdraft%5D/x%23y/upload%20space%20%26%20%23.txt";
    static const char second_url[] = "ftp://127.0.0.1:2121/folder%20%5Bdraft%5D/x%23y/upload-wait.txt";
    static const char failed_url[] = "ftp://127.0.0.1:2121/denied/upload%20space%20%26%20%23.txt";
    bool wait = strcmp(argv[16], second_url) == 0, fail = strcmp(argv[16], failed_url) == 0;
    if (wait ? argc != 19 : (argc != 20 || strcmp(argv[19], "--ssl-reqd") || (!fail && strcmp(argv[16], first_url)))) return 93;
    static const char expected_config[] = "user = \"test user:secret" "\\\\" "\\\"" "& : value\"\n";
    char bytes[128];
    size_t len = fread(bytes, 1, sizeof bytes, stdin);
    if (len != sizeof expected_config - 1 || memcmp(bytes, expected_config, len) != 0) return 94;
    FILE *snapshot = ec_host_open_read(argv[14]);
    if (!snapshot) return 95;
    len = fread(bytes, 1, sizeof bytes, snapshot);
    fclose(snapshot);
    const char *expected_snapshot = wait ? "wait\n" : "\xEF\xBB\xBF" "edited bytes\n";
    if (len != strlen(expected_snapshot) || memcmp(bytes, expected_snapshot, len) != 0) return 96;
    if (wait) {
        FILE *ready = ec_host_open_write("fixture-ready");
        if (!ready || fclose(ready) != 0) return 97;
        EC_TEST_PAUSE_MS(15000);
    }
    return fail ? 67 : 0;
}

static bool uploads_control(const char *id, cui_id mark, const char *value) {
    const ec_uploads *u = &app.uploads;
    const char *dialog = u->settings_open ? "FTP Settings" : "Upload Multiple";
    unsigned generation = u->settings_open ? u->settings_generation : u->generation;
    float x = 0, y = 0;
    bool found = control_in(dialog, generation, id, mark, &x, &y);
    CHECK(found);
    if (found) {
        if (value) test_field(x, y, value);
        else click(x, y);
        run(3);
    }
    return found;
}

static void uploads_wait(void) {
    for (int i = 0; app.uploads.running && i < 300; i++) {
        EC_TEST_PAUSE_MS(10);
        run(1);
    }
    CHECK(!app.uploads.running);
}

static void test_uploads(void) {
    ec_uploads *u = &app.uploads;
    char *folder = ec_host_exe_dir();
#ifdef _WIN32
    const char *exe = "ec_selftest.exe";
#else
    const char *exe = "ec_selftest";
#endif
    char *program = folder ? ec_path_join(folder, exe) : NULL;
    char *path = ec_path_join(config, "upload space & #.txt");
    char *second = ec_path_join(config, "upload-wait.txt");
    char *temp = NULL, *ready = NULL;
    CHECK(program && path && second && ec_host_exists(program));
    if (!program || !path || !second || !ec_host_exists(program)) goto cleanup;
    test_fixture(path, "\xEF\xBB\xBF" "disk bytes\n");
    test_fixture(second, "wait\n");
    CHECK(ec_app_open(&app, path));
    ec_document *doc = shown();
    if (!doc || !doc->doc.path || strcmp(doc->doc.path, path) != 0) goto cleanup;
    run(3);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    type("edited bytes\n");
    CHECK(doc->doc.modified && doc->doc.enc == EC_ENC_UTF8_BOM);
    uint64_t first_serial = doc->serial;

    run_keyed(EC_FILE_FTP_UPLOAD);
    CHECK(u->open && u->count == 1 && u->files[0].serial == first_serial && !u->running);
    uploads_control("Settings", 0, NULL);
    CHECK(u->settings_open && !u->running);
    uploads_control("upload description", 0, "Loopback fake runner");
    uploads_control("upload server", 0, "127.0.0.1");
    uploads_control("upload port", 0, "2121");
    uploads_control("upload username", 0, "test user");
    uploads_control("upload password", 0, "secret\\\"& : value");
    uploads_control("upload default directory", 0, "folder [draft]/x#y");
    uploads_control("upload curl", 0, program);
    uploads_control("OK", 0, NULL);
    CHECK(!u->settings_open && !u->running && !u->child && u->account.server[0]);
    key(CUI_KEY_ENTER, 0);
    run(3);
    CHECK(u->open && !u->child && !u->running && u->files[0].result == EC_UPLOAD_READY);
    uploads_control("Upload", 0, NULL);
    uploads_wait();
    CHECK(u->open && u->files[0].result == EC_UPLOAD_OK && !u->temp_dir);
    if (u->open && u->files[0].result == EC_UPLOAD_OK) shot("80-upload-multiple");
    CHECK(doc->doc.modified && doc->doc.path && strcmp(doc->doc.path, path) == 0 && text_is("edited bytes\n"));
    FILE *original = ec_host_open_read(path);
    CHECK(original != NULL);
    if (original) {
        char bytes[64];
        static const char expected[] = "\xEF\xBB\xBF" "disk bytes\n";
        size_t len = fread(bytes, 1, sizeof bytes, original);
        fclose(original);
        CHECK(len == sizeof expected - 1 && memcmp(bytes, expected, len) == 0);
    }
    uploads_control("upload directory", 0, "denied");
    CHECK(u->open && u->files[0].result == EC_UPLOAD_OK && !u->running);
    uploads_control("Upload", 0, NULL);
    uploads_wait();
    CHECK(u->open && u->files[0].result == EC_UPLOAD_FAILED && u->files[0].curl_code == 67 && !u->temp_dir);
    uploads_control("Close", 0, NULL);

    CHECK(ec_app_open(&app, second));
    if (!shown() || !shown()->doc.path || strcmp(shown()->doc.path, second) != 0) goto cleanup;
    uint64_t second_serial = shown()->serial;
    run_keyed(EC_FILE_FTP_UPLOAD_ALL);
    CHECK(u->open && u->count == (size_t)app.count && !u->running);
    uploads_control("Close", 0, NULL);
    run_keyed(EC_FILE_FTP_SETTINGS);
    CHECK(u->settings_open);
    uploads_control("Allow plain FTP without encryption", 0xC0EC0001u, NULL);
    uploads_control("OK", 0, NULL);
    CHECK(u->account.plain && !u->running);
    run_keyed(EC_WINDOW_LIST);
    CHECK(app.winlist.open);
    window_click("Upload");
    run(4);
    CHECK(!app.winlist.open && u->open && u->count == 1 && u->files[0].serial == second_serial && !u->running);
    uploads_control("Upload", 0, NULL);
    CHECK(u->running && u->child && u->files[0].result == EC_UPLOAD_SENDING && u->temp_dir);
    temp = u->temp_dir ? ec_path_join("", u->temp_dir) : NULL;
    ready = temp ? ec_path_join(temp, "fixture-ready") : NULL;
    bool fixture_ready = false;
    for (int i = 0; ready && u->running && i < 300; i++) {
        if (ec_host_remove(ready)) { fixture_ready = true; break; }
        EC_TEST_PAUSE_MS(10);
        run(1);
    }
    CHECK(fixture_ready);
    uploads_control("Cancel Upload", 0, NULL);
    uploads_wait();
    CHECK(u->open && u->files[0].result == EC_UPLOAD_CANCELED && !u->temp_dir);
    CHECK(temp && !ec_host_exists(temp));
    uploads_control("Close", 0, NULL);

cleanup:
    if (ready) ec_host_remove(ready);
    ec_uploads_free(&app);
    for (int i = app.count - 1; i >= 0; i--) {
        const char *open_path = app.docs[i].doc.path;
        if (!open_path || ((!path || strcmp(open_path, path) != 0) && (!second || strcmp(open_path, second) != 0))) continue;
        ec_app_close_tab(&app, i);
        if (app.ask == EC_ASK_CLOSE) { run(3); plain_click("EditCraft", "Don't save"); }
        run(2);
    }
    if (path) ec_host_remove(path);
    if (second) ec_host_remove(second);
    unbind_key();
    free(ready);
    free(temp);
    free(second);
    free(path);
    free(program);
    free(folder);
}
