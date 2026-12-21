/* Include after selftest_git_cli.h. The only browser here is a URL capture. */
static struct {
    int calls;
    char url[sizeof app.web_search.url];
} web_seen;

static void web_capture(ec_app *a, const char *url) {
    CHECK(a == &app && !a->web_search.open && !a->record.playing && !a->record.injecting);
    web_seen.calls++;
    snprintf(web_seen.url, sizeof web_seen.url, "%s", url);
}

static void test_search_web(void) {
    static const char source[] = "alpha C++ & 中文\r\n~a-Z_9.%2F/?#=!\t";
    static const char selected[] = "https://duckduckgo.com/?q=alpha%20C%2B%2B%20%26%20%E4%B8%AD%E6%96%87"
                                   "%0D%0A~a-Z_9.%252F%2F%3F%23%3D%21%09";
    static const char edited[] = "https://duckduckgo.com/?q=%E7%BC%96%E8%BE%91%20%2B%26%3D%2F%25%23%3F";
    ec_search_web *w = &app.web_search;
    void (*saved_open)(ec_app *, const char *) = app.open_url;
    ec_record saved_record = app.record;
    uint64_t serial = 0;
    char large[EC_SEARCH_WEB_MAX + 2];
    memset(&app.record, 0, sizeof app.record);
    memset(&web_seen, 0, sizeof web_seen);
    app.open_url = web_capture;
    if (!rec_document("search-web.txt", source, &serial)) goto cleanup;
    run(4);
    CHECK(ec_command_info(EC_SEARCH_WEB)->ready);
    CHECK(ec_shortcut_lookup(&app.prefs, CUI_MOD_SHIFT, CUI_KEY_F8) == EC_SEARCH_WEB);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_F8, CUI_MOD_SHIFT);
    run(4);
    CHECK(w->open && app.dialog_open && !w->approved && !web_seen.calls);
    if (!w->open) goto cleanup;
    CHECK(!strcmp(w->query, source) && !strcmp(w->url, selected));
    shot("126-search-web");
    opening_click("Search Web", w->generation, "Search");
    CHECK(!w->open && w->approved && !web_seen.calls);
    run(4);
    CHECK(!w->approved && web_seen.calls == 1 && !strcmp(web_seen.url, selected));
    CHECK(text_is(source) && shown()->view.anchor == 0 && shown()->view.caret == strlen(source));

    /* With no selection, editing replaces the preselected word in the dialog. */
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_F8, CUI_MOD_SHIFT);
    run(4);
    CHECK(w->open && !strcmp(w->query, "alpha"));
    if (!w->open) goto cleanup;
    type("编辑 +&=/%#?");
    run(4);
    CHECK(!strcmp(w->url, edited) && web_seen.calls == 1);
    opening_click("Search Web", w->generation, "Search");
    CHECK(w->approved && web_seen.calls == 1);
    run(4);
    CHECK(web_seen.calls == 2 && !strcmp(web_seen.url, edited));
    CHECK(text_is(source) && !shown()->view.caret && !shown()->view.anchor);

    key(CUI_KEY_F8, CUI_MOD_SHIFT);
    run(4);
    if (!w->open) { CHECK(false); goto cleanup; }
    type("   ");
    run(4);
    CHECK(!w->url[0]);
    opening_click("Search Web", w->generation, "Search");
    run(4);
    CHECK(w->open && !w->approved && web_seen.calls == 2);
    opening_click("Search Web", w->generation, "Cancel");
    run(4);
    CHECK(!w->open && !w->approved && web_seen.calls == 2);

    /* Record the actual shortcut. Playback must neither open a new question
     * nor answer one queued in the same frame as Playback Recording. */
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    key(CUI_KEY_F8, CUI_MOD_SHIFT);
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    run(4);
    CHECK(w->open && !app.record.on && app.record.n == 1);
    if (!w->open) goto cleanup;
    opening_click("Search Web", w->generation, "Cancel");
    run(4);
    CHECK(!w->open && !w->approved && web_seen.calls == 2);
    key(CUI_KEY_1, CUI_MOD_ALT);
    CHECK(rec_wait() && app.record.passes == 1 && !w->open && !w->approved && web_seen.calls == 2);
    cui_input_key(ui, CUI_KEY_F8, true, CUI_MOD_SHIFT);
    cui_input_key(ui, CUI_KEY_F8, false, CUI_MOD_SHIFT);
    key(CUI_KEY_1, CUI_MOD_ALT);
    CHECK(rec_wait() && !w->open && !w->approved && web_seen.calls == 2);
    run(4);

    /* Neither a missing handler nor an oversized selection may send a prefix. */
    app.open_url = NULL;
    key(CUI_KEY_F8, CUI_MOD_SHIFT);
    run(3);
    CHECK(!w->open && !w->approved && status_has("cannot be opened"));
    app.open_url = web_capture;
    memset(large, 'x', sizeof large - 1);
    large[sizeof large - 1] = 0;
    if (!rec_document("search-large.txt", large, &serial)) goto cleanup;
    run(4);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_F8, CUI_MOD_SHIFT);
    run(4);
    CHECK(!w->open && !w->approved && status_has("512 UTF-8 bytes") && web_seen.calls == 2);

cleanup:
    if (w->open) {
        opening_click("Search Web", w->generation, "Cancel");
        run(4);
    }
    clip_advanced_close(serial);
    ec_record_free(&app);
    app.record = saved_record;
    app.open_url = saved_open;
}
