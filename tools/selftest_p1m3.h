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

static void test_go_to_file(void) {
    static const char lines[] = "  \"target file.c\"  \r\n\"target file.c\"(2,3): error\r\ntarget file.c:1:2: warning\r\nno path";
    static const char contents[] = "abc\nhello\n";
    char path[EC_PATH_MAX], source[EC_PATH_MAX];
    uint64_t target = 0, original = 0;
    snprintf(path, sizeof path, "%s%ctarget file.c", config, EC_SEP);
    snprintf(source, sizeof source, "%s%creport.log", config, EC_SEP);
    test_fixture(path, contents);
    if (!ec_app_open_text(&app, source, lines, sizeof lines - 1)) { CHECK(false); goto cleanup; }
    original = shown()->serial;
    run(3);
    int index = app.active;
    ec_view_select(&shown()->view, 0, (size_t)(strstr(lines, "\r\n") - lines));
    key(CUI_KEY_F7, 0);
    CHECK(text_is(contents) && shown()->serial != original);
    if (shown()->serial == original) goto cleanup;
    target = shown()->serial;
    key(CUI_KEY_END, CUI_MOD_CTRL);
    type("unsaved");
    int count = app.count;
    ec_app_activate(&app, index);
    ec_view_move(&shown()->view, (size_t)(strstr(lines, "error") - lines), false);
    key(CUI_KEY_F7, 0);
    CHECK(shown()->doc.modified && text_is("abc\nhello\nunsaved"));
    CHECK(shown()->serial == target && app.count == count && shown()->view.caret == (size_t)(strstr(contents, "llo") - contents));
    ec_app_activate(&app, index);
    ec_view_move(&shown()->view, (size_t)(strstr(lines, "warning") - lines), false);
    key(CUI_KEY_F7, 0);
    CHECK(shown()->serial == target && shown()->view.caret == (size_t)(strstr(contents, "bc") - contents));
    ec_app_activate(&app, index);
    ec_view_move(&shown()->view, strlen(lines), false);
    key(CUI_KEY_F7, 0);
    CHECK(shown()->serial == original && status_has("Select a file name"));
    ec_view_select_all(&shown()->view);
    key(CUI_KEY_F7, 0);
    CHECK(shown()->serial == original && app.count == count && text_is(lines));
cleanup:
    clip_advanced_close(target);
    clip_advanced_close(original);
    ec_host_remove(path);
}

static void test_word_all_and_html(void) {
    static const char words[] = "item Item item_id\nitem.item";
    static const char plain[] = "skip <b>&\"'中文\r\n\tend skip";
    static const char code[] = "int i = 1; /* comment\ncontinued */\n";
    if (!ec_app_open_text(&app, "word-all.txt", words, sizeof words - 1)) { CHECK(false); return; }
    ec_view *v = &shown()->view;
    ec_view_move(v, (size_t)(strstr(words, "item.") - words), false);
    run_keyed(EC_EDIT_SELECT_WORD_ALL);
    CHECK(ec_view_word_count(v) == 3 && status_has("Selected 3"));
    shot("107-select-word-all");
    key(CUI_KEY_C, CUI_MOD_CTRL);
    CHECK(!strcmp(clipboard, "item\nitem\nitem"));
    type("值");
    CHECK(text_is("值 Item item_id\n值.值") && ec_view_word_count(v) == 3);
    key(CUI_KEY_ESCAPE, 0);
    CHECK(!ec_view_word_count(v));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(words));
    run_keyed(EC_EDIT_SELECT_WORD_ALL);
    key(CUI_KEY_DELETE, 0);
    CHECK(text_is(" Item item_id\n."));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(words));
    clip_advanced_close(shown()->serial);
    if (!ec_app_open_text(&app, "plain.txt", plain, sizeof plain - 1)) { CHECK(false); return; }
    v = &shown()->view;
    v->doc->read_only = true;
    cui_set_clipboard_text(ui, "unchanged");
    run_keyed(EC_EDIT_COPY_AS_HTML);
    CHECK(!strcmp(clipboard, "unchanged"));
    size_t start = (size_t)(strstr(plain, "<b>") - plain), end = (size_t)(strstr(plain, " skip") - plain);
    ec_view_select(v, end, start);
    run_keyed(EC_EDIT_COPY_AS_HTML);
    CHECK(!strcmp(clipboard, "<pre><code>&lt;b&gt;&amp;&quot;&#39;中文\r\n\tend</code></pre>"));
    CHECK(v->anchor == end && v->caret == start && !v->doc->modified && text_is(plain));
    clip_advanced_close(shown()->serial);
    if (!ec_app_open_text(&app, "snippet.c", code, sizeof code - 1)) { CHECK(false); return; }
    v = &shown()->view;
    ec_view_select(v, (size_t)(strstr(code, "continued") - code), (size_t)(strstr(code, " */") - code));
    run_keyed(EC_EDIT_COPY_AS_HTML);
    CHECK(strstr(clipboard, "<span style=\"color:#") && strstr(clipboard, ">continued</span>") && !strstr(clipboard, "comment"));
    key(CUI_KEY_A, CUI_MOD_CTRL);
    char many[2048] = "";
    for (int i = 0; i < 300; i++) strcat(many, "int ");
    strcat(many, "return");
    cui_set_clipboard_text(ui, many);
    key(CUI_KEY_V, CUI_MOD_CTRL);
    CHECK(text_is(many));
    ec_view_select(v, (size_t)(strstr(many, "return") - many), strlen(many));
    run_keyed(EC_EDIT_COPY_AS_HTML);
    CHECK(strstr(clipboard, ">return</span>") && !strstr(clipboard, "int "));
    clip_advanced_close(shown()->serial);
    unbind_key();
}

static void test_text_utilities(void) {
    static const char source[] = "<b>café</b> 中文";
    if (!ec_app_open_text(&app, "entities.txt", source, sizeof source - 1)) { CHECK(false); return; }
    run(3);
    key(CUI_KEY_P, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    CHECK(text_is("café 中文"));
    run_keyed(EC_EDIT_ANSI_TO_ENTITY);
    CHECK(text_is("caf&eacute; 中文"));
    run_keyed(EC_EDIT_ENTITY_TO_ANSI);
    CHECK(text_is("café 中文"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is("caf&eacute; 中文"));
    clip_advanced_close(shown()->serial);

    static const char json[] = "before [1,2] after";
    if (!ec_app_open_text(&app, "beautify.txt", json, sizeof json - 1)) { CHECK(false); return; }
    ec_view *v = &shown()->view;
    size_t start = (size_t)(strstr(json, "[") - json), end = (size_t)(strstr(json, " after") - json);
    v->use_tabs = false;
    v->tab_size = 2;
    v->doc->eol = EC_EOL_LF;
    ec_view_select(v, start, end);
    run_keyed(EC_EDIT_JSON_BEAUTIFY);
    CHECK(text_is("before [\n  1,\n  2\n] after"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(json) && v->anchor == start && v->caret == end);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    run_keyed(EC_EDIT_JSON_BEAUTIFY);
    CHECK(text_is(json) && status_has("No change"));
    type("\"\\u4E2D\\u6587\\n\\t\"");
    run_keyed(EC_EDIT_JSON_UNESCAPE);
    CHECK(text_is("中文\n\t"));
    unbind_key();
    clip_advanced_close(shown()->serial);
}

static void filter_control(const char *id, const char *value) {
    float x, y;
    bool found = control_in("Paste with Filter", app.paste_filter.generation, id, 0, &x, &y);
    CHECK(found);
    if (!found) return;
    if (value) test_field(x, y, value);
    else click(x, y);
    run(4);
}

static void test_filtered_paste(void) {
    static const char base[] = "  here", clip[] = "id12\r\nid34";
    if (!ec_app_open_text(&app, "filtered.txt", base, sizeof base - 1)) { CHECK(false); return; }
    ec_view *v = &shown()->view;
    ec_paste_filter *f = &app.paste_filter;
    v->doc->eol = EC_EOL_LF;
    bool was = app.indent_on_paste;
    if (!was) run_keyed(EC_EDIT_AUTO_INDENT_ON_PASTE);
    CHECK(app.indent_on_paste && v->indent_on_paste);
    size_t start = (size_t)(strstr(base, "here") - base);
    ec_view_select(v, start, strlen(base));
    cui_set_clipboard_text(ui, clip);
    key(CUI_KEY_V, CUI_MOD_CTRL);
    CHECK(text_is("  id12\n  id34"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(base) && v->anchor == start && v->caret == strlen(base));
    run_keyed(EC_EDIT_PASTE_WITH_FILTER);
    run(4);
    CHECK(f->open && app.dialog_open && f->clipboard && !strcmp(f->clipboard, clip));
    filter_control("filter pattern", "[");
    filter_control("Paste", NULL);
    CHECK(f->open && f->error[0] && text_is(base));
    filter_control("filter pattern", "id([0-9]+)");
    filter_control("filter replacement", "item-$1");
    shot("108-paste-with-filter");
    filter_control("Cancel", NULL);
    CHECK(!f->open && !f->clipboard && text_is(base) && !strcmp(clipboard, clip));
    run_keyed(EC_EDIT_PASTE_WITH_FILTER);
    run(4);
    CHECK(f->open && !strcmp(f->pattern, "id([0-9]+)"));
    cui_set_clipboard_text(ui, "changed in another program");
    filter_control("Paste", NULL);
    CHECK(!f->open && !f->clipboard && text_is("  item-12\n  item-34") && !strcmp(clipboard, "changed in another program"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(base) && v->anchor == start && v->caret == strlen(base));
    cui_set_clipboard_text(ui, "id12");
    run_keyed(EC_EDIT_PASTE_WITH_FILTER);
    run(4);
    filter_control("filter replacement", "");
    filter_control("Paste", NULL);
    CHECK(f->open && f->error[0] && text_is(base));
    filter_control("Cancel", NULL);
    cui_set_clipboard_text(ui, "id56");
    run_keyed(EC_EDIT_PASTE_WITH_FILTER);
    run(4);
    filter_control("filter replacement", "ignored");
    ec_view_move(v, 0, false);                      /* a changed destination must not receive the old paste */
    filter_control("Paste", NULL);
    CHECK(!f->open && !f->clipboard && text_is(base) && status_has("destination changed"));
    if (!was) run_keyed(EC_EDIT_AUTO_INDENT_ON_PASTE);
    CHECK(v->indent_on_paste == was);
    unbind_key();
    clip_advanced_close(shown()->serial);
}

/* The Find panel and Paste with Filter use the same adapter. Group 0 is
 * the complete match, not the first tagged expression. */
static void test_replace_captures(void) {
    static const char original[] = "xabcdefghi xabcdefghi";
    if (!ec_app_open_text(&app, "captures.txt", original, sizeof original - 1)) { CHECK(false); return; }
    ec_find saved = app.find;
    run(2);
    key(CUI_KEY_H, CUI_MOD_CTRL);
    run(3);
    CHECK(app.find.open && app.find.replace);
    app.find.regex = app.find.dirty = true;
    app.find.whole_word = false;
    strcpy(app.find.what, "x(a)(b)(c)(d)(e)(f)(g)(h)(i)");
    strcpy(app.find.with, "$9-$1-\\2-$0");
    run(4);
    cui_rect r = cui_get_rect(ui, cui_make_id(ui, "Replace All"));
    CHECK(r.w > 0 && r.h > 0 && app.find.matcher.ok && app.find.count == 2);
    if (r.w > 0 && r.h > 0) click(r.x + r.w / 2, r.y + r.h / 2);
    run(2);
    CHECK(text_is("i-a-b-xabcdefghi i-a-b-xabcdefghi"));
    for (int i = 0; i < 3 && app.find.open; i++) { key(CUI_KEY_ESCAPE, 0); run(2); }
    CHECK(!app.find.open);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(original));
    app.find = saved;
    app.find.dirty = true;
    app.find.count_doc = NULL;
    clip_advanced_close(shown()->serial);
}

static void test_line_number_commands(void) {
    static const char text[] = "12,345.50\r\nsecond\nfirst";
    if (!ec_app_open_text(&app, "batch4.txt", text, sizeof text - 1)) { CHECK(false); return; }
    ec_document *d = shown();
    bool was = app.extend_number;
    run(3);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    run_keyed(EC_EDIT_REVERSE_LINES);
    CHECK(text_is("first\r\nsecond\n12,345.50"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(text));
    key(CUI_KEY_A, CUI_MOD_CTRL);
    run_keyed(EC_EDIT_JOIN_LINES_SPACES);
    CHECK(text_is("12,345.50 second first"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(text));
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    if (!was) run_keyed(EC_EDIT_EXTEND_NUMBER_SELECTION);
    cui_vec2 point;
    if (p1_point(0, (float)strlen("12,3"), &point)) {
        click(point.x, point.y);
        click(point.x, point.y);
        CHECK(selection_is(d, text, "12,345.50"));
    } else CHECK(false);
    cui_set_clipboard_text(ui, "keep me");
    d->doc.read_only = true;
    run_keyed(EC_TOOLS_SUM);
    CHECK(status_has("Sum: 12345.5 (1 number)") && !strcmp(clipboard, "keep me") && text_is(text));
    shot("109-number-sum");
    if (!was) run_keyed(EC_EDIT_EXTEND_NUMBER_SELECTION);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run_keyed(EC_TOOLS_SUM);
    CHECK(status_has("Select numbers"));
    d->doc.read_only = false;
    unbind_key();
    clip_advanced_close(d->serial);
}

static void test_navigation_history(void) {
    static const char text[] = "one\ntwo\nthree\nlast";
    bool enabled = app.navigation.enabled;
    if (enabled) run_keyed(EC_SEARCH_GO_BACK_ENABLE);
    if (!ec_app_open_text(&app, "nav-a.txt", text, sizeof text - 1)) { CHECK(false); return; }
    uint64_t first = shown()->serial;
    run_keyed(EC_SEARCH_GO_BACK_ENABLE);
    CHECK(app.navigation.enabled && !ec_navigation_available(&app, false));
    key(CUI_KEY_G, CUI_MOD_CTRL);
    run(3);
    type("3");
    key(CUI_KEY_ENTER, 0);
    run(3);
    size_t third = (size_t)(strstr(text, "three") - text);
    CHECK(shown()->view.caret == third && ec_navigation_available(&app, false));
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(!shown()->view.caret && ec_navigation_available(&app, true));
    key(CUI_KEY_PERIOD, CUI_MOD_ALT);
    CHECK(shown()->view.caret == third);
    key(CUI_KEY_N, CUI_MOD_CTRL);
    uint64_t second = shown()->serial;
    CHECK(first != second);
    type("another tab");
    run(3);
    ec_app_move_tab(&app, app.active, 0);
    run(2);
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(shown()->serial == first && shown()->view.caret == third);
    key(CUI_KEY_PERIOD, CUI_MOD_ALT);
    CHECK(shown()->serial == second && shown()->view.caret == strlen("another tab"));
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    CHECK(shown()->serial == first && shown()->view.caret == strlen(text) && !ec_navigation_available(&app, true));
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(shown()->view.caret == third);
    run_keyed(EC_SEARCH_GO_BACK_ENABLE);
    CHECK(!app.navigation.enabled && !ec_navigation_available(&app, true));
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(shown()->view.caret == third && status_has("Enable Go Back/Forward"));
    bool was = app.extend_number;
    if (!was) run_keyed(EC_EDIT_EXTEND_NUMBER_SELECTION);
    ec_app *fresh = calloc(1, sizeof *fresh);
    CHECK(fresh && ec_session_save(&app));
    if (fresh) {
        ec_app_init(fresh, config);
        ec_session_load(fresh);
        CHECK(fresh->extend_number && !fresh->navigation.enabled && !fresh->navigation.count);
        ec_app_free(fresh);
        free(fresh);
    }
    if (!was) run_keyed(EC_EDIT_EXTEND_NUMBER_SELECTION);
    run_keyed(EC_SEARCH_GO_BACK_ENABLE);
    /* A -> B -> A (end): closing B must not strand the earlier A. */
    run_keyed(EC_WINDOW_LAST_VISITED);
    CHECK(shown()->serial == second);
    /* Closing a dirty tab activates its neighbour after the save prompt. */
    ec_app_move_tab(&app, app.active, app.count - 1);
    run(2);
    run_keyed(EC_WINDOW_LAST_VISITED);
    CHECK(shown()->serial == first);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    clip_advanced_close(second);
    CHECK(shown()->serial == first && shown()->view.caret == strlen(text));
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(shown()->serial == first && shown()->view.caret == third);
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    CHECK(status_has("No earlier location") && !ec_navigation_available(&app, false));
    key(CUI_KEY_PERIOD, CUI_MOD_ALT);
    CHECK(shown()->serial == first && shown()->view.caret == strlen(text));
    key(CUI_KEY_COMMA, CUI_MOD_ALT);
    type("!");
    CHECK(!ec_navigation_available(&app, true));
    if (!enabled) run_keyed(EC_SEARCH_GO_BACK_ENABLE);
    unbind_key();
    clip_advanced_close(first);
}
