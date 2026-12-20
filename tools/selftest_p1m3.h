/* File > Others > Open Header and Edit > Clipboard > Copy URL. */
static void test_open_header(void) {
    char source[EC_PATH_MAX], header[EC_PATH_MAX], alternate[EC_PATH_MAX];
    int active = app.active, count = app.count;
    uint64_t src = 0, h = 0, hpp = 0;
    snprintf(source, sizeof source, "%s%cmulti.part.CPP", config, EC_SEP);
    snprintf(header, sizeof header, "%s%cmulti.part.h", config, EC_SEP);
    snprintf(alternate, sizeof alternate, "%s%cmulti.part.hpp", config, EC_SEP);
    test_fixture(source, "int main() {}\n");
    if (!ec_app_open(&app, source)) { CHECK(false); goto cleanup; }
    src = shown()->serial;
    run(3);
    key(CUI_KEY_H, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    CHECK(shown()->serial == src && status_has("No matching header") && !ec_host_exists(header));
    test_fixture(alternate, "// C++\n");
    key(CUI_KEY_H, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    CHECK(shown()->doc.path && !strcmp(shown()->doc.path, alternate) && text_is("// C++\n"));
    if (shown()->serial == src) goto cleanup;
    hpp = shown()->serial;
    test_fixture(header, "// C\n");
    CHECK(ec_app_open(&app, source));
    key(CUI_KEY_H, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    CHECK(shown()->doc.path && !strcmp(shown()->doc.path, header) && text_is("// C\n"));
    if (shown()->serial == src || shown()->serial == hpp) goto cleanup;
    h = shown()->serial;
    type("!");
    CHECK(ec_app_open(&app, source));
    int before = app.count;
    key(CUI_KEY_H, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    CHECK(app.count == before && shown()->serial == h && shown()->doc.modified && text_is("!// C\n"));
    key(CUI_KEY_H, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    CHECK(shown()->serial == h && status_has("local C or C++"));
cleanup:
    clip_advanced_close(h);
    clip_advanced_close(hpp);
    clip_advanced_close(src);
    ec_host_remove(source);
    ec_host_remove(header);
    ec_host_remove(alternate);
    if (app.count == count && active >= 0) ec_app_activate(&app, active);
    run(2);
}

static void test_copy_url(void) {
    static const char links[] = "No link here.\nSee https://a.b/x, www.c.d and me@e.io.\n";
    bool highlight = app.show_url;
    void (*was_open)(ec_app *, const char *) = app.open_url;
    if (!ec_app_open_text(&app, "copy-url.txt", links, sizeof links - 1)) { CHECK(false); return; }
    ec_document *d = shown();
    app.show_url = false;
    app.open_url = on_open_url;
    opened_url[0] = 0;
    d->doc.read_only = true;
    run(3);
    cui_set_clipboard_text(ui, "unchanged");
    run_keyed(EC_EDIT_COPY_URL);
    CHECK(!strcmp(clipboard, "unchanged") && status_has("Place the caret"));
    size_t pos = (size_t)(strstr(links, "/x") - links);
    ec_view_select(&d->view, pos, pos);
    run_keyed(EC_EDIT_COPY_URL);
    CHECK(!strcmp(clipboard, "https://a.b/x") && d->view.caret == pos && d->view.anchor == pos);
    pos = (size_t)(strstr(links, "www.") - links);
    ec_view_select(&d->view, pos, pos + strlen("www.c.d"));
    run_keyed(EC_EDIT_COPY_URL);
    CHECK(!strcmp(clipboard, "www.c.d") && selection_is(d, links, "www.c.d"));
    pos = (size_t)(strstr(links, "@e.io") - links);
    ec_view_select(&d->view, pos, pos);
    run_keyed(EC_EDIT_COPY_URL);
    CHECK(!strcmp(clipboard, "me@e.io") && !opened_url[0] && !d->doc.modified && text_is(links));
    app.open_url = was_open;
    app.show_url = highlight;
    unbind_key();
    clip_advanced_close(d->serial);
}
