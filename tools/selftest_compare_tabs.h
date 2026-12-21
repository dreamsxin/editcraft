/* Right-click a background tab and stop on the menu item's release frame.
 * The comparison request must still be queued at that point. */
static bool compare_tab_click(uint64_t serial, const char *item) {
    cui_id tab = 0;
    for (int i = 0; i < app.count; i++) {
        if (app.docs[i].serial != serial) continue;
        char label[EC_PATH_MAX + 32];
        if (ec_layout_tabs_native(&app.prefs.layout)) {
            snprintf(label, sizeof label, "%s##%d", app.docs[i].doc.name, i);
            cui_push_id(ui, "docs");
            tab = cui_make_id(ui, label);
            cui_pop_id(ui);
        } else {
            snprintf(label, sizeof label, "doc-tab-%llu", (unsigned long long)serial);
            tab = cui_make_id(ui, label);
        }
        break;
    }
    if (!clip_advanced_popup(tab)) return false;
    CHECK(app.menu_open);
    if (!app.menu_open) return false;
    cui_rect r;
    cui_push_id_int(ui, (int)(cui_make_id(ui, "document tab compare") ^ 0xC7Cu));
    bool found = clip_advanced_rect(cui_make_id(ui, item), &r);
    cui_pop_id(ui);
    if (found) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    return found;
}

static int compare_tab_picks;
static bool compare_tab_cancel(ec_app *a, bool saving, char *path, size_t cap) {
    CHECK(!saving);
    compare_tab_picks++;
    return on_pick(a, saving, path, cap);
}

static void test_compare_tabs(void) {
    ec_compare *c = &app.compare;
    ec_layout_prefs layout = app.prefs.layout;
    bool tabs = app.show_tabs;
    bool (*picker)(ec_app *, bool, char *, size_t) = app.pick_file;
    int before = app.count, exit_tab = doc_at("for-exit.txt");
    uint64_t exit_serial = exit_tab < 0 ? 0 : app.docs[exit_tab].serial;
    uint64_t exit_seq = exit_tab < 0 ? 0 : app.docs[exit_tab].doc.edit_seq;
    uint64_t left = 0, right = 0, active = 0;
    char *path = ec_path_join(config, "tab-left.txt");
    CHECK(path != NULL);
    if (!path) return;
    app.show_tabs = true;
    app.prefs.layout = ec_layout_defaults();
    app.pick_file = compare_tab_cancel;
    compare_tab_picks = 0;
    test_fixture(path, "saved\n");
    if (!rec_document(path, "saved\n", &left)) goto cleanup;
    run(3);
    type("!");
    CHECK(shown()->doc.modified && text_is("!saved\n"));
    if (!rec_document("tab-right.txt", "other\n", &right) ||
        !rec_document("tab-active.txt", "unrelated\n", &active)) goto cleanup;
    run(4);
    if (!compare_tab_click(left, "Select for Compare")) goto cleanup;
    run(3);
    CHECK(c->marked == left && shown()->serial == active && !c->open);
    if (!compare_tab_click(left, "Compare with Selected")) goto cleanup;
    CHECK(!c->requested[0] && !c->requested[1]);  /* self-comparison is disabled */
    key(CUI_KEY_ESCAPE, 0);
    run(3);
    if (!compare_tab_click(right, "Compare with Selected")) goto cleanup;
    CHECK(!c->open && c->requested[0] == left && c->requested[1] == right);
    run(5);
    CHECK(c->open && !c->error && c->serial[0] == left && c->serial[1] == right);
    CHECK(!c->requested[0] && !c->requested[1] && !compare_tab_picks);
    if (!c->open) goto cleanup;
    compare_button("Close");

    app.prefs.layout.tab_min_rows = app.prefs.layout.tab_max_rows = 2;
    run(4);
    if (!compare_tab_click(right, "Compare with File...")) goto cleanup;
    CHECK(!compare_tab_picks && c->requested[0] == right && !c->requested[1]);
    run(4);
    CHECK(compare_tab_picks == 1 && !c->requested[0] && !c->requested[1] && c->sources.choosing);
    CHECK(c->sources.draft[0].serial == right && !c->sources.draft[1].serial);
    if (c->sources.choosing) compare_button("Cancel");
    CHECK(!c->open && !c->sources.choosing);
    if (!compare_tab_click(left, "Compare with Saved Version")) goto cleanup;
    CHECK(!c->open && c->requested[0] == left && c->requested[1] == left);
    run(5);
    CHECK(c->open && !c->error && !c->serial[0] && c->serial[1] == left && c->result.changes == 1);
    CHECK(c->sources.disk[0] && c->sources.disk[0]->doc.read_only && !c->sources.disk[1]);
    CHECK(compare_tab_picks == 1 && compare_text(left, "!saved\n"));
    if (c->open) compare_button("Close");
    if (!compare_tab_click(right, "Select for Compare")) goto cleanup;
    run(3);
    CHECK(c->marked == right);
    clip_advanced_close(right);
    right = 0;
    CHECK(!c->marked);
cleanup:
    if (app.menu_open) { key(CUI_KEY_ESCAPE, 0); run(3); }
    if (c->open) compare_button("Close");
    clip_advanced_close(active);
    clip_advanced_close(right);
    clip_advanced_close(left);
    app.pick_file = picker;
    app.prefs.layout = layout;
    app.show_tabs = tabs;
    ec_host_remove(path);
    free(path);
    run(3);
    CHECK(app.count == before);
    exit_tab = doc_at("for-exit.txt");
    CHECK(exit_tab >= 0 && app.docs[exit_tab].serial == exit_serial && app.docs[exit_tab].doc.modified &&
          app.docs[exit_tab].doc.edit_seq == exit_seq);
}
