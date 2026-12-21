/* The fourth batch C: FTP > Open Remote, Save As Remote and Disconnect. The
 * stand-in for curl (remote_fixture, run as a child process the way curl would
 * be) answers a listing, a download and the upload of a Save. What is opened
 * from the server is edited as a local copy in a private folder; File > Save
 * writes the copy and uploads it. Each transfer is a process of its own:
 * Disconnect has no connection to close, only transfers to stop. */

static const char remote_password[] = "secret" "\\\"" "& : value";                          /* a backslash and a quote: what the Settings field takes */
static const char remote_config[] = "user = \"test user:secret" "\\\\" "\\\"" "& : value\"\n";   /* and what curl is given through its standard input */
static const char remote_slow[] = "ftp://127.0.0.1:2121/slow/";
static const char remote_hello[] = "ftp://127.0.0.1:2121/site/hello%20remote.txt";
static const char remote_pushed[] = "ftp://127.0.0.1:2121/site/pushed.txt";
static const char remote_slow_file[] = "ftp://127.0.0.1:2121/site/slow.txt";
static const char remote_delayed[] = "ftp://127.0.0.1:2121/site/delayed.txt";
static const unsigned char remote_wide[] = { 0xff, 0xfe, 'A', 0, 0xe9, 0, 0xe5, 0x65, '\n', 0 };
static const char remote_renamed[] = "ftp://127.0.0.1:2121/site/renamed.txt";

/* the invocations that are a listing, a download, or the upload of a Save (the upload of a batch is the business of uploads_fixture) */
static bool remote_fixture_wants(const char *const *argv, int argc) {
    static const char *const saved[] = { remote_hello, remote_pushed, remote_slow_file, remote_renamed, remote_delayed };
    if (argc < 17 || strcmp(argv[13], "--url") == 0) return argc >= 17;   /* a listing */
    if (argc >= 19 && strcmp(argv[13], "--output") == 0) return true;      /* a download */
    if (argc < 19 || strcmp(argv[13], "--upload-file") != 0) return false; /* the upload of a batch is uploads_fixture's */
    for (size_t i = 0; i < sizeof saved / sizeof saved[0]; i++) if (strcmp(argv[16], saved[i]) == 0) return true;
    return false;
}

static bool remote_fixture_config(void) {
    char bytes[128];
    size_t len = fread(bytes, 1, sizeof bytes, stdin);
    return len == sizeof remote_config - 1 && memcmp(bytes, remote_config, len) == 0;
}

/* the options every transfer is given, up to the time it may take */
static bool remote_fixture_options(const char *const *argv, const char *seconds) {
    static const char *const options[] = { "--disable", "--silent", "--globoff", "--noproxy", "*", "--proto", "=ftp", "--connect-timeout", "15", "--max-time" };
    for (int i = 1; i <= 10; i++) if (strcmp(argv[i], options[i - 1]) != 0) return false;
    return strcmp(argv[11], seconds) == 0 && strcmp(argv[12], "--ftp-skip-pasv-ip") == 0;
}

static int remote_fixture(int argc, char **argv) {
    static const char unix_listing[] =
        "total 3\n"
        "drwxr-xr-x    2 3003     3003         4096 Dec 13  2013 docs\n"
        "-rw-r--r--    1 3003     3003           13 Dec 20 05:45 hello remote.txt\n"
        "-rw-r--r--    1 3003     3003            0 Dec 20 05:45 missing.txt\n";
    static const char dos_listing[] =
        "11-13-13  09:23AM       <DIR>          images\n"
        "01-25-01  12:00PM               1492 =README\n";
    const char *url = argv[14], *last = argv[argc - 1], *text = "";
    FILE *file;
    bool slow = false;
    if (!remote_fixture_config()) return 94;
    if (strcmp(last, "-") != 0 && strcmp(last, "--ssl-reqd") != 0) return 93;
    if (strcmp(argv[13], "--url") == 0) {                 /* the listing of a directory */
        if ((argc != 17 && argc != 18) || strcmp(argv[15], "--config") || strcmp(argv[16], "-") || !remote_fixture_options(argv, "60")) return 92;
        if (strncmp(url, remote_slow, sizeof remote_slow - 1) == 0) slow = true;
        else if (strcmp(url, "ftp://127.0.0.1:2121/denied/") == 0) return 67;
        else if (strcmp(url, "ftp://127.0.0.1:2121/site/") == 0) text = unix_listing;
        else if (strcmp(url, "ftp://127.0.0.1:2121/dos/") == 0) text = dos_listing;
        else text = "";                                    /* a directory with nothing in it */
        if (!slow) return fputs(text, stdout) < 0 || fflush(stdout) != 0 ? 23 : 0;
    } else {
        if ((argc != 19 && argc != 20) || strcmp(argv[15], "--url") || strcmp(argv[17], "--config") || strcmp(argv[18], "-") || !remote_fixture_options(argv, "300")) return 92;
        url = argv[16];
        if (strcmp(argv[13], "--output") == 0) {          /* the download of a file */
            if (strcmp(url, remote_hello) != 0) return 78;   /* what is not on the server is not brought down */
            file = ec_host_open_write(argv[14]);
            if (!file) return 23;
            fputs("remote bytes\n", file);
            return fclose(file) == 0 ? 0 : 23;
        }
        /* the upload of a Save: the snapshot holds what was saved */
        text = strcmp(url, remote_slow_file) == 0 ? "slow text\n" : "edited remote bytes\n";
        file = ec_host_open_read(argv[14]);
        if (!file) return 95;
        char bytes[128];
        size_t len = fread(bytes, 1, sizeof bytes, file);
        fclose(file);
        if (strcmp(url, remote_pushed) == 0)
            return len == sizeof remote_wide && memcmp(bytes, remote_wide, len) == 0 ? 0 : 96;
        if (strcmp(url, remote_delayed) == 0) {
            if (len == sizeof "!slow text\n" - 1 && memcmp(bytes, "!slow text\n", len) == 0) return 0;
            if (len != sizeof "slow text\n" - 1 || memcmp(bytes, "slow text\n", len)) return 96;
            for (int i = 0; i < 1000; i++) {
                if (ec_host_remove("fixture-finish")) return 0;
                EC_TEST_PAUSE_MS(10);
            }
            return 28;
        }
        if (len != strlen(text) || memcmp(bytes, text, len) != 0) return 96;
        if (strcmp(url, remote_slow_file) == 0 && ec_host_remove("fixture-reject")) return 25;
        if (strcmp(url, remote_slow_file) != 0) return 0;
    }
    /* one that takes its time: says so by a file, then holds the transfer open */
    file = ec_host_open_write("fixture-ready");
    if (!file || fclose(file) != 0) return 97;
    EC_TEST_PAUSE_MS(15000);
    return 0;
}

static bool remote_control(const char *id, cui_id mark, const char *value) {
    const ec_uploads *u = &app.uploads;
    const char *dialog = u->settings_open ? "FTP Settings" : u->remote.saving ? "Save As Remote File" : "Open Remote File";
    unsigned generation = u->settings_open ? u->settings_generation : u->remote.generation;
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

/* a row of the list of the remote files, by its title */
static bool remote_row(const char *row) {
    float x = 0, y = 0;
    bool found = control_in(app.uploads.remote.saving ? "Save As Remote File" : "Open Remote File", app.uploads.remote.generation, row, 0x115E0008u, &x, &y);
    CHECK(found);
    if (found) click(x, y);
    run(2);
    return found;
}

/* lets the listing, the download and the uploads of Saves end */
static void remote_quiet(void) {
    for (int i = 0; ec_uploads_remote_busy(&app) && i < 300; i++) {
        EC_TEST_PAUSE_MS(10);
        run(1);
    }
    CHECK(!ec_uploads_remote_busy(&app));
}

/* Connect, and the listing over with */
static void remote_connect(void) {
    remote_control("Connect", 0, NULL);
    remote_quiet();
}

static void test_remote_files(void) {
    ec_uploads *u = &app.uploads;
    ec_remote_state *r = &u->remote;
    char *folder = ec_host_exe_dir(), *program = NULL, *copy = NULL, *got = NULL, *ready = NULL;
    char url[2400], path[1200];
    ec_document *d, *second, *third;
    size_t len = 0;
    int active = app.active, count, index;
    bool (*was_pick)(ec_app *, bool, char *, size_t) = app.pick_file;
#ifdef _WIN32
    const char *exe = "ec_selftest.exe";
#else
    const char *exe = "ec_selftest";
#endif
    program = folder ? ec_path_join(folder, exe) : NULL;
    CHECK(program && ec_host_exists(program));
    if (!program || !ec_host_exists(program)) goto cleanup;
    /* the account, as FTP Settings keeps it; the stand-in is curl */
    snprintf(u->account.server, sizeof u->account.server, "127.0.0.1");
    snprintf(u->account.port, sizeof u->account.port, "2121");
    snprintf(u->account.username, sizeof u->account.username, "test user");
    snprintf(u->account.password, sizeof u->account.password, "%s", remote_password);
    snprintf(u->account.directory, sizeof u->account.directory, "site");
    snprintf(u->account.curl_path, sizeof u->account.curl_path, "%s", program);
    u->account.plain = true;

    /* Open Remote: the dialog, the listing of the account's directory */
    run_keyed(EC_FILE_FTP_OPEN_REMOTE);
    CHECK(r->open && !r->saving && ec_uploads_dialog_open(&app) && strcmp(r->directory, "site") == 0);
    run(3);
    remote_connect();
    CHECK(!r->error && r->count == 3 && strcmp(r->note, "3 entries.") == 0);
    CHECK(r->entry && r->entry[0].dir && strcmp(r->entry[0].name, "docs") == 0 &&
          !r->entry[1].dir && strcmp(r->entry[1].name, "hello remote.txt") == 0 && strcmp(r->entry[2].name, "missing.txt") == 0);
    run(2);
    shot("105-open-remote");
    /* a directory of the list is listed; Up goes back */
    remote_row("docs/");
    CHECK(r->child && strcmp(r->directory, "site/docs") == 0);
    remote_quiet();
    CHECK(!r->error && r->count == 0 && strcmp(r->note, "The directory is empty.") == 0);
    remote_control("Up", 0, NULL);
    remote_quiet();
    CHECK(!r->error && strcmp(r->directory, "site") == 0 && r->count == 3);
    /* a directory the server refuses, and one listed in the style of MS-DOS servers */
    remote_control("remote directory", 0, "denied");
    remote_connect();
    CHECK(r->count == 0 && r->error && strcmp(r->error, "The directory could not be listed: the server rejected the login.") == 0);
    remote_control("remote directory", 0, "dos");
    remote_connect();
    CHECK(!r->error && r->count == 2 && r->entry[0].dir && strcmp(r->entry[0].name, "images") == 0 && !r->entry[1].dir && strcmp(r->entry[1].name, "=README") == 0);
    /* a listing that takes its time is canceled from the dialog */
    remote_control("remote directory", 0, "slow");
    remote_control("Connect", 0, NULL);
    CHECK(r->child && r->job == EC_REMOTE_JOB_LISTING && r->note[0]);
    ready = r->folder ? ec_path_join(r->folder, "fixture-ready") : NULL;
    CHECK(ready != NULL);
    for (int i = 0; ready && r->child && i < 300; i++) {
        if (ec_host_remove(ready)) break;
        EC_TEST_PAUSE_MS(10);
        run(1);
    }
    remote_control("Cancel Transfer", 0, NULL);
    CHECK(r->cancel);
    remote_quiet();
    CHECK(!r->child && r->error && strcmp(r->error, "Canceled.") == 0);
    remote_control("Close", 0, NULL);                 /* the dialog has the keyboard: the menu's Disconnect is reached once it is gone */
    CHECK(!r->open);
    run(3);
    run_keyed(EC_FILE_FTP_DISCONNECT);                /* no transfer goes on: there is no connection to close */
    CHECK(status_has("There is no FTP connection to close"));

    /* a file of the list is brought down and opened: a document of the server's */
    run_keyed(EC_FILE_FTP_OPEN_REMOTE);
    CHECK(r->open && strcmp(r->directory, "site") == 0);
    remote_connect();
    CHECK(!r->error && r->count == 3);
    remote_row("hello remote.txt");
    CHECK(r->selected == 1 && strcmp(r->name, "hello remote.txt") == 0);
    count = app.count;
    remote_control("Open", 0, NULL);
    remote_quiet();
    d = shown();
    CHECK(!r->child && !r->error && !r->open && app.count == count + 1 && d->remote);
    CHECK(d->remote && strcmp(d->remote->name, "hello remote.txt") == 0 && strcmp(d->remote->directory, "site") == 0 &&
          strcmp(d->remote->account.server, "127.0.0.1") == 0);
    CHECK(d->remote && d->remote->copy && d->doc.path && strcmp(d->doc.path, d->remote->copy) == 0 && strcmp(d->doc.name, "hello remote.txt") == 0);
    CHECK(text_is("remote bytes\n") && !d->doc.modified && !r->target && !r->target_folder);
    ec_remote_url(d, url, sizeof url);
    CHECK(strcmp(url, remote_hello) == 0 && status_has("Opened ftp://127.0.0.1:2121/site/hello%20remote.txt"));
    for (int i = 0; d->remote && i < app.recent_count; i++) CHECK(strcmp(app.recent[i], d->doc.path) != 0);   /* the copy is no file to open again */
    index = (int)(d - app.docs);

    /* File > Save writes the copy, and uploads it */
    type("edited ");
    key(CUI_KEY_S, CUI_MOD_CTRL);
    CHECK(d->doc.modified == ec_uploads_remote_busy(&app));
    remote_quiet();
    CHECK(!d->doc.modified && !ec_uploads_remote_busy(&app) && strcmp(app.status, "Saved hello remote.txt to ftp://127.0.0.1:2121/site/hello%20remote.txt.") == 0);
    got = slurp(d->doc.path, &len);
    CHECK(got && strcmp(got, "edited remote bytes\n") == 0);
    free(got);
    got = NULL;
    /* the same file again: it is open already */
    run_keyed(EC_FILE_FTP_OPEN_REMOTE);
    CHECK(r->open);
    remote_connect();
    remote_row("hello remote.txt");
    remote_control("Open", 0, NULL);
    CHECK(!r->child && !r->open && app.count == count + 1 && shown() == d && strcmp(r->note, "It is open already.") == 0);
    /* one that is not on the server */
    run_keyed(EC_FILE_FTP_OPEN_REMOTE);
    remote_connect();
    remote_row("missing.txt");
    remote_control("Open", 0, NULL);
    remote_quiet();
    CHECK(!r->child && r->open && r->error && strcmp(r->error, "The file could not be downloaded: the file is not on the server.") == 0);
    CHECK(app.count == count + 1 && !r->target && !r->target_folder);
    remote_control("Close", 0, NULL);
    CHECK(!r->open);
    run(2);

    /* Save As Remote: the document shown takes the local copy, and is uploaded */
    static const char pushed[] = "A\xC3\xA9\xE6\x97\xA5\n", later[] = "slow text\n";
    if (!ec_app_open_text(&app, "local.txt", pushed, sizeof pushed - 1)) { CHECK(false); goto cleanup; }
    second = shown();
    second->doc.enc = EC_ENC_UTF16LE;              /* also checked byte-for-byte by the upload child */
    run_keyed(EC_FILE_FTP_SAVE_AS_REMOTE);
    CHECK(r->open && r->saving);
    run(3);
    shot("106-save-as-remote");
    remote_control("remote directory", 0, "site");
    remote_control("remote name", 0, "pushed.txt");
    remote_control("Save", 0, NULL);
    CHECK(!r->open && second->remote && strcmp(second->remote->name, "pushed.txt") == 0 && strcmp(second->doc.name, "pushed.txt") == 0);
    CHECK(second->remote && second->doc.path && strcmp(second->doc.path, second->remote->copy) == 0);
    remote_quiet();
    CHECK(!second->doc.modified && strcmp(app.status, "Saved pushed.txt to ftp://127.0.0.1:2121/site/pushed.txt.") == 0);
    got = slurp(second->doc.path, &len);
    CHECK(got && len == sizeof remote_wide && memcmp(got, remote_wide, len) == 0);
    free(got);
    got = NULL;

    /* an upload of a Save that takes its time is stopped by Disconnect */
    if (!ec_app_open_text(&app, "later.txt", later, sizeof later - 1)) { CHECK(false); goto cleanup; }
    third = shown();
    run_keyed(EC_FILE_FTP_SAVE_AS_REMOTE);
    remote_control("remote name", 0, "slow.txt");
    remote_control("Save", 0, NULL);
    CHECK(!r->open && third->remote && ec_uploads_remote_busy(&app));
    for (int i = 0; ready && ec_uploads_remote_busy(&app) && i < 300; i++) {
        if (ec_host_remove(ready)) break;
        EC_TEST_PAUSE_MS(10);
        run(1);
    }
    quit_called = false;
    count = app.count;
    key(CUI_KEY_S, CUI_MOD_CTRL);                   /* no overlapping writes to the same destination */
    CHECK(third->doc.modified && status_has("Upload in progress"));
    key(CUI_KEY_F4, CUI_MOD_CTRL);
    CHECK(app.count == count && app.ask == EC_ASK_NONE && shown() == third && ec_host_exists(third->doc.path));
    run_keyed(EC_FILE_EXIT);
    CHECK(!quit_called && app.ask == EC_ASK_NONE && !app.exit_discard_dirty && status_has("Upload in progress"));
    run_keyed(EC_FILE_EXIT_WITHOUT_WORKSPACE);
    CHECK(!quit_called && !app.skip_session && app.ask == EC_ASK_NONE);
    run_keyed(EC_FILE_SAVE_EXIT);
    CHECK(!quit_called && ec_uploads_remote_busy(&app) && status_has("Upload in progress"));
    run_keyed(EC_FILE_FTP_DISCONNECT);
    CHECK(status_has("Disconnected: the transfers going on are stopped."));
    remote_quiet();
    CHECK(!ec_uploads_remote_busy(&app) && status_has("slow.txt was saved on this computer, but not on the server: canceled."));

    CHECK(third->doc.modified && ec_host_exists(third->doc.path));

    /* Save from the close prompt must not throw away the tab, even on server rejection. */
    char *reject = ec_path_join(r->folder, "fixture-reject");
    CHECK(reject != NULL);
    if (!reject) goto cleanup;
    test_fixture(reject, "reject");
    key(CUI_KEY_F4, CUI_MOD_CTRL);
    CHECK(app.ask == EC_ASK_CLOSE);
    run(3);
    plain_click("EditCraft", "Save");
    run(2);
    remote_quiet();
    CHECK(app.ask == EC_ASK_NONE && app.count == count && shown() == third && third->doc.modified);
    CHECK(status_has("server rejected the upload") && !ec_host_exists(reject));
    ec_host_remove(reject);
    free(reject);

    /* A launch failure leaves the buffer eligible for recovery, too. */
    snprintf(third->remote->account.curl_path, sizeof third->remote->account.curl_path, "%s", "missing-curl-for-test.exe");
    key(CUI_KEY_S, CUI_MOD_CTRL);
    CHECK(third->doc.modified && !ec_uploads_remote_busy(&app) && status_has("not on the server"));
    snprintf(third->remote->account.curl_path, sizeof third->remote->account.curl_path, "%s", program);

    /* Even a successful upload cannot mark a later edit as saved. */
    run_keyed(EC_FILE_FTP_SAVE_AS_REMOTE);
    remote_control("remote name", 0, "delayed.txt");
    remote_control("Save", 0, NULL);
    CHECK(!r->open && third->doc.modified && ec_uploads_remote_busy(&app));
    type("!");
    CHECK(text_is("!slow text\n"));
    char *finish = ec_path_join(r->folder, "fixture-finish");
    CHECK(finish != NULL);
    if (!finish) goto cleanup;
    test_fixture(finish, "go");
    remote_quiet();
    CHECK(third->doc.modified && status_has("Later changes are still unsaved"));
    run_keyed(EC_EDIT_UNDO_REDO_LAST_SAVE);
    CHECK(third->doc.modified && text_is("!slow text\n") && !ec_doc_can_to_saved(&third->doc));
    free(finish);
    key(CUI_KEY_S, CUI_MOD_CTRL);
    remote_quiet();
    CHECK(!third->doc.modified && status_has("Saved delayed.txt to"));

    /* File > Save As to a file of the disk: the document is the server's no longer, and its copy goes */
    snprintf(picked, sizeof picked, "%s%csaved-remote.txt", config, EC_SEP);
    app.pick_file = on_pick_path;
    ec_app_activate(&app, (int)(second - app.docs));
    copy = second->remote ? ec_path_join("", second->remote->copy) : NULL;
    run_keyed(EC_FILE_SAVE_AS);
    CHECK(!second->remote && second->doc.path && strcmp(second->doc.path, picked) == 0 && copy && !ec_host_exists(copy));
    free(copy);
    copy = NULL;
    app.pick_file = was_pick;
    ec_app_activate(&app, index);

    /* File > Rename of a document of the server's: the next save goes under the new name there */
    run_keyed(EC_FILE_RENAME);
    CHECK(app.doc_options.rename_open && strcmp(app.doc_options.rename_name, "hello remote.txt") == 0);
    dialog_field("Rename", "new name", "renamed.txt");
    dialog_click("Rename", "OK");
    run(2);
    CHECK(!app.doc_options.rename_open && shown() == d);
    CHECK(d->remote && strcmp(d->remote->name, "renamed.txt") == 0 && strcmp(d->remote->copy, d->doc.path) == 0);
    key(CUI_KEY_S, CUI_MOD_CTRL);
    remote_quiet();
    CHECK(strcmp(app.status, "Saved renamed.txt to ftp://127.0.0.1:2121/site/renamed.txt.") == 0);

    /* the session: the copy is no file to open again; what was not saved comes back under the file's name */
    type("more");
    CHECK(d->doc.modified && ec_session_save(&app));
    snprintf(path, sizeof path, "%s%csession.ini", config, EC_SEP);
    got = slurp(path, &len);
    CHECK(got && !strstr(got, d->doc.path));
    free(got);
    got = NULL;
    snprintf(path, sizeof path, "%s%crecover%csession.ini", config, EC_SEP, EC_SEP);
    got = slurp(path, &len);
    CHECK(got && strstr(got, "name=renamed.txt") != NULL);
    free(got);
    got = NULL;

    /* the document closes: its copy goes with it */
    copy = ec_path_join("", d->doc.path);
    clip_advanced_close(d->serial);
    CHECK(copy && !ec_host_exists(copy));
    d = NULL;

cleanup:
    if (ready) ec_host_remove(ready);
    for (int i = app.count - 1; i >= 0; i--) {         /* what the test opened and left */
        const char *name = app.docs[i].doc.name;
        if (!app.docs[i].remote && (!name || (strcmp(name, "local.txt") && strcmp(name, "later.txt") && strcmp(name, "saved-remote.txt")))) continue;
        ec_app_close_tab(&app, i);
        if (app.ask == EC_ASK_CLOSE) { run(3); plain_click("EditCraft", "Don't save"); }
        run(2);
    }
    snprintf(path, sizeof path, "%s%csaved-remote.txt", config, EC_SEP);
    ec_host_remove(path);
    free(copy);
    free(got);
    free(ready);
    unbind_key();
    if (app.count > 0) ec_app_activate(&app, active >= 0 && active < app.count ? active : app.count - 1);
    run(2);
    free(program);
    free(folder);
}
