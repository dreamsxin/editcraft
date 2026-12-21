/* Included by selftest.c. Run the real filter transport, with this executable
 * in place of Tidy. Dispatch before interpreting argv[1] as a screenshot dir. */
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <wchar.h>
#endif

static const char tidy_html[] = "<p>中文 & café\r\n<br></p>";
static const char tidy_fragment[] = "<b>café";
static const char tidy_xml[] = "<r><x/></r>";

static int tidy_fixture(int argc, char **argv) {
    if (argc < 3 || strcmp(argv[1], "-quiet") || strcmp(argv[2], "-utf8")) return -1;
    if ((argc != 5 && argc != 7) || strcmp(argv[3], "-indent")) return 10;
    bool xml = !strcmp(argv[4], "-xml");
    if (!xml && strcmp(argv[4], "-ashtml")) return 11;
    if (argc == 7 && (xml || strcmp(argv[5], "--show-body-only") || strcmp(argv[6], "auto"))) return 12;
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) < 0 || _setmode(_fileno(stdout), _O_BINARY) < 0) return 13;
#endif
    char input[512];
    size_t len = fread(input, 1, sizeof input - 1, stdin);
    if (ferror(stdin) || !feof(stdin) || memchr(input, 0, len)) return 14;
    input[len] = 0;
    if (xml && !strcmp(input, tidy_xml)) {
        fputs("<r>\r\n  <x />\r</r>\n", stdout);
        return 0;
    }
    if (xml) return 15;
    if (argc == 7 && !strcmp(input, tidy_fragment)) {
        fputs("<b>café</b>", stdout);
        fputs("fixture warning: missing end tag\n", stderr);
        return 1;
    }
    if (argc != 5) return 16;
    if (!strcmp(input, tidy_html)) {
        fputs("\xef\xbb\xbf<p>中文 &amp; café\n  <br>\n</p>\n", stdout);
        return 0;
    }
    if (!strcmp(input, "<bad>")) {
        fputs("partial output must be discarded", stdout);
        fputs("fixture error: broken HTML\n", stderr);
        return 2;
    }
    if (!strcmp(input, "<invalid>")) { fputs("bad\xc0\x80", stdout); return 0; }
    if (!strcmp(input, "<nul>")) { fputc(0, stdout); fputs("bad", stdout); return 1; }
    if (!strcmp(input, "<empty>")) return 0;
    if (!strcmp(input, "<same>")) { fputs(input, stdout); return 0; }
    if (!strcmp(input, "<slow>")) {
        EC_TEST_PAUSE_MS(500);
        fputs("<stale />", stdout);
        return 0;
    }
    return 17;
}

static void tidy_wait(void) {
    for (int i = 0; i < 400 && app.tidy.job; i++) {
        EC_TEST_PAUSE_MS(10);
        run(1);
    }
    CHECK(!app.tidy.job);
}

static void tidy_test_filters(void) {
    static const char formatted[] = "<p>中文 &amp; café\r\n  <br>\r\n</p>\r\n";
    if (!ec_app_open_text(&app, "tidy.html", tidy_html, strlen(tidy_html))) { CHECK(false); return; }
    ec_document *d = shown();
    size_t caret = (size_t)(strstr(tidy_html, "中文") - tidy_html);
    at(caret);
    run_keyed(EC_EDIT_HTML_TIDY_HTML);
    tidy_wait();
    CHECK(text_is(formatted) && d->doc.modified && d->doc.eol == EC_EOL_CRLF);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(tidy_html) && d->view.anchor == caret && d->view.caret == caret && !ec_doc_can_undo(&d->doc));
    key(CUI_KEY_Y, CUI_MOD_CTRL);
    CHECK(text_is(formatted));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    type("!");
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(tidy_html) && d->view.caret == caret);
    clip_advanced_close(d->serial);

    static const char source[] = "before <b>café after";
    if (!ec_app_open_text(&app, "fragment.html", source, strlen(source))) { CHECK(false); return; }
    d = shown();
    size_t from = (size_t)(strstr(source, tidy_fragment) - source), to = from + strlen(tidy_fragment);
    ec_view_select(&d->view, to, from);
    run_keyed(EC_EDIT_HTML_TIDY_HTML);
    tidy_wait();
    CHECK(text_is("before <b>café</b> after") && status_has("Warnings"));
    CHECK(app.output.show && app.output.count == 1 && strstr(app.output.rows[0].text, "fixture warning"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && d->view.anchor == to && d->view.caret == from && !ec_doc_can_undo(&d->doc));
    clip_advanced_close(d->serial);

    if (!ec_app_open_text(&app, "tidy.xml", tidy_xml, strlen(tidy_xml))) { CHECK(false); return; }
    d = shown();
    d->doc.eol = EC_EOL_LF;
    run_keyed(EC_EDIT_HTML_TIDY_XML);
    tidy_wait();
    CHECK(text_is("<r>\n  <x />\n</r>\n") && d->doc.eol == EC_EOL_LF);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(tidy_xml) && !ec_doc_can_undo(&d->doc));
    clip_advanced_close(d->serial);

    static const struct { const char *input, *message; } cases[] = {
        { "<bad>", "Exit code 2" }, { "<invalid>", "Invalid UTF-8" }, { "<nul>", "NUL" },
        { "<empty>", "Empty output" }, { "<same>", "No change" }
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        if (!ec_app_open_text(&app, "unchanged.html", cases[i].input, strlen(cases[i].input))) { CHECK(false); return; }
        d = shown();
        uint64_t seq = d->doc.edit_seq;
        run_keyed(EC_EDIT_HTML_TIDY_HTML);
        tidy_wait();
        CHECK(status_has(cases[i].message) && text_is(cases[i].input));
        CHECK(d->doc.edit_seq == seq && !d->doc.modified && !ec_doc_can_undo(&d->doc));
        if (!i) CHECK(app.output.show && app.output.count == 1 && strstr(app.output.rows[0].text, "fixture error"));
        clip_advanced_close(d->serial);
    }

    if (!ec_app_open_text(&app, "slow.html", "<slow>", strlen("<slow>"))) { CHECK(false); return; }
    d = shown();
    at(d->doc.len);
    run_keyed(EC_EDIT_HTML_TIDY_HTML);
    CHECK(app.tidy.job);
    type("!");
    tidy_wait();
    CHECK(text_is("<slow>!") && status_has("discarded"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is("<slow>") && !ec_doc_can_undo(&d->doc));
    run_keyed(EC_EDIT_HTML_TIDY_HTML);
    CHECK(app.tidy.job);
    ec_tidy_free(&app);  /* exit while the child is still running */
    CHECK(!app.tidy.job && text_is("<slow>"));
    clip_advanced_close(d->serial);
}

static void test_tidy(void) {
    bool visible = app.output.show;
    if (!ec_app_open_text(&app, "relative.html", tidy_html, strlen(tidy_html))) { CHECK(false); return; }
#ifdef _WIN32
    wchar_t *saved = NULL, program[EC_PATH_MAX];
    DWORD length = GetModuleFileNameW(NULL, program, EC_PATH_MAX);
    bool ready = length && length < EC_PATH_MAX && !_wdupenv_s(&saved, NULL, L"EDITCRAFT_TIDY");
    bool relative = ready && !_wputenv_s(L"EDITCRAFT_TIDY", L"ec_selftest.exe");
#else
    const char *value = getenv("EDITCRAFT_TIDY");
    char *saved = value ? ec_path_join("", value) : NULL;
    char *folder = ec_host_exe_dir();
    char *program = folder ? ec_path_join(folder, "ec_selftest") : NULL;
    free(folder);
    bool ready = (!value || saved) && program && ec_host_exists(program);
    bool relative = ready && !setenv("EDITCRAFT_TIDY", "ec_selftest", 1);
#endif
    CHECK(relative);
    if (relative) {
        run_keyed(EC_EDIT_HTML_TIDY_HTML);
        CHECK(!app.tidy.job && status_has("EDITCRAFT_TIDY") && text_is(tidy_html));
    }
    clip_advanced_close(shown()->serial);
#ifdef _WIN32
    bool configured = relative && !_wputenv_s(L"EDITCRAFT_TIDY", program);
#else
    bool configured = relative && !setenv("EDITCRAFT_TIDY", program, 1);
    free(program);
#endif
    CHECK(configured);
    if (configured) tidy_test_filters();
    ec_tidy_free(&app);
    unbind_key();
    if (relative) {
#ifdef _WIN32
        CHECK(!_wputenv_s(L"EDITCRAFT_TIDY", saved ? saved : L""));
#else
        CHECK(!(saved ? setenv("EDITCRAFT_TIDY", saved, 1) : unsetenv("EDITCRAFT_TIDY")));
#endif
    }
    free(saved);
    ec_output_clear(&app.output);
    app.output.show = visible;
    run(2);
}
