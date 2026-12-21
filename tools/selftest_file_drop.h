/* File drops arrive through CUI's per-frame path list, even when dragging
 * a text selection within the editor has been disabled. */
static void test_file_drop(void) {
    static const char source[] = "int main(void) {\n    return 0;\n}\n";
    static const char notes[] = "拖入文件\n";
    const int count = app.count;
    const bool drag = app.allow_drag_drop;
    uint64_t original = shown() ? shown()->serial : 0;
    char *first = ec_path_join(config, "drop source.c");
    char *alias = ec_path_join(config, "./drop source.c");
    char *second = ec_path_join(config, "拖放 笔记.txt");
    char *missing = ec_path_join(config, "missing-drop.txt");
    uint64_t first_id = 0, second_id = 0, blank_id = 0;
    CHECK(first && alias && second && missing);
    if (!first || !alias || !second || !missing) goto cleanup;
    test_fixture(first, source);
    test_fixture(second, notes);
    if (drag) run_keyed(EC_EDIT_ALLOW_DRAG_DROP);
    CHECK(!app.allow_drag_drop);
    key(CUI_KEY_N, CUI_MOD_CTRL);
    run(3);
    CHECK(app.count == count + 1 && shown() && !shown()->doc.path);
    if (app.count != count + 1 || !shown()) goto cleanup;
    blank_id = shown()->serial;
    cui_input_file_drop(ui, (const char *const[]){first}, 1, 240, 160);
    run(3);
    CHECK(app.count == count + 1 && text_is(source) && shown()->serial != blank_id);
    if (project_tab(first) < 0) goto cleanup;
    first_id = shown()->serial;
    CHECK(app.editor_focused && shown()->file_type == ec_file_type_of_stx("cpp"));
    CHECK(app.recent_count > 0 && !strcmp(app.recent[0], first));
    type("// local edit\n");
    CHECK(shown()->doc.modified);
    uint64_t seq = shown()->doc.edit_seq;
    size_t caret = shown()->view.caret;
    const char *batch[] = { config, first, missing, second, second };
    cui_input_file_drop(ui, batch, (int)(sizeof batch / sizeof batch[0]), 12, 12);
    run(4);
    CHECK(app.count == count + 2 && text_is(notes) && project_tab(second) == app.active);
    if (project_tab(second) < 0) goto cleanup;
    second_id = shown()->serial;
    CHECK(status_has("Opened 1, already open 2, skipped 2"));
    CHECK(app.recent_count > 0 && !strcmp(app.recent[0], second));
    CHECK(!cui_dropped_file_count(ui) && app.editor_focused);
    shot("132-file-drop");
    cui_input_file_drop(ui, (const char *const[]){alias}, 1, 200, 180);
    run(4);
    CHECK(app.count == count + 2 && shown()->serial == first_id && shown()->doc.modified);
    CHECK(shown()->view.caret == caret && shown()->doc.edit_seq == seq && status_has("Already open"));
    /* No new tab on failure, no change to the selected buffer. */
    cui_input_file_drop(ui, (const char *const[]){missing}, 1, 200, 180);
    run(2);
    CHECK(shown()->serial == first_id && status_has("missing-drop.txt") && app.count == count + 2);
    key(CUI_KEY_F4, CUI_MOD_CTRL);
    run(3);
    CHECK(app.ask == EC_ASK_CLOSE);
    if (app.ask == EC_ASK_CLOSE) {
        cui_input_file_drop(ui, (const char *const[]){second}, 1, 200, 180);
        run(3);
        CHECK(app.ask == EC_ASK_CLOSE && shown()->serial == first_id);
        plain_click("EditCraft", "Cancel");
        run(4);
        CHECK(app.ask == EC_ASK_NONE && shown()->serial == first_id);
    }
    run_keyed(EC_TOOLS_PREFERENCES);
    run(3);
    CHECK(app.preferences.open);
    cui_input_file_drop(ui, (const char *const[]){second}, 1, 100, 100);
    run(2);
    CHECK(app.preferences.open && shown()->serial == first_id);
    if (app.preferences.open) pref_button("Cancel");
    CHECK(shown()->serial == first_id && shown()->doc.edit_seq == seq);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source));
cleanup:
    if (app.allow_drag_drop != drag) run_keyed(EC_EDIT_ALLOW_DRAG_DROP);
    unbind_key();
    clip_advanced_close(second_id);
    clip_advanced_close(first_id);
    clip_advanced_close(blank_id);
    if (first) ec_host_remove(first);
    if (second) ec_host_remove(second);
    free(first); free(alias); free(second); free(missing);
    CHECK(app.count == count && (!original || (shown() && shown()->serial == original)));
}
