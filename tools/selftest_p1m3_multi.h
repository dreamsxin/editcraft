/* Batch commands run through the input hook. The fixtures are the last rows
 * of a list that may also contain documents from earlier tests. */
static void multi_test_pick(const char *dialog) {
    float x = 0, y = 0;
    CHECK(app.multi.open && app.dialog_open && app.multi.count == app.count);
    dialog_click(dialog, "None");
    CHECK(control(dialog, "documents", 0, &x, &y));
    mouse(x, y, 1);
    for (int i = 0; i < app.count; i++) cui_input_scroll(ui, 0, -5);
    run(3);
}

static void test_multi_documents(void) {
    static const char source[] = "a\tb\r\n\tc\r\n";
    static const char tabs[] = "Tabs to Spaces in Files", format[] = "File Format Multiple", types[] = "File Type Multiple";
    int active = app.active, keep, locked, second, first;
    uint64_t ignored = 0, read_only = 0, other = 0, current = 0;
    char path[EC_PATH_MAX], disk[128];
    snprintf(path, sizeof path, "%s%cmulti-first.txt", config, EC_SEP);
    test_bytes(path, source, sizeof source - 1);
    if (!rec_document("multi-keep.txt", source, &ignored)) goto cleanup;
    keep = app.active;
    if (!rec_document("multi-locked.txt", source, &read_only)) goto cleanup;
    locked = app.active;
    run_keyed(EC_DOC_READ_ONLY);
    CHECK(shown()->doc.read_only);
    if (!rec_document("multi-second.txt", source, &other)) goto cleanup;
    second = app.active;
    if (!rec_document(path, source, &current)) goto cleanup;
    first = app.active;
    if (app.count > EC_MULTI_MAX) { CHECK(false); goto cleanup; }
    int original_type = shown()->file_type;
    run_keyed(EC_DOC_TYPE_MULTIPLE);
    run(3);
    CHECK(app.multi.checked[locked] && app.multi.checked[first]);
    multi_test_pick(types);
    dialog_tick(types, "multi-locked.txt (Text) [read only]");
    dialog_tick(types, doc_row(path, "Text"));
    dialog_click(types, "file type");
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    run(3);
    int target = app.multi.choice;
    CHECK(target == original_type + 1 && app.multi.checked[first] && app.multi.checked[locked]);
    shot("111-file-type-multiple");
    dialog_click(types, "OK");
    run(3);
    CHECK(!app.multi.open && shown()->file_type == target && app.docs[locked].file_type == target);
    CHECK(app.docs[keep].file_type == original_type && app.docs[second].file_type == original_type);
    CHECK(shown()->view.tab_size == ec_file_type_tab_indent(target)->tab_size);
    CHECK(text_is(source) && !shown()->doc.modified && !app.docs[locked].doc.modified && !ec_doc_can_undo(&shown()->doc));

    /* A partial selection must not restrict the operation to its first line. */
    shown()->view.tab_size = 4;
    app.docs[second].view.tab_size = 2;
    key(CUI_KEY_RIGHT, CUI_MOD_SHIFT);
    CHECK(ec_view_has_sel(&shown()->view));
    run_keyed(EC_EDIT_TABS_TO_SPACES_IN_FILES);
    run(3);
    CHECK(!app.multi.checked[locked] && app.multi.checked[first]);
    dialog_click(tabs, "None");
    dialog_click(tabs, "All");
    CHECK(!app.multi.checked[locked] && app.multi.checked[first] && app.multi.checked[second]);
    dialog_click(tabs, "Cancel");
    run(3);
    CHECK(!app.multi.open && text_is(source) && !shown()->doc.modified && ec_view_has_sel(&shown()->view));
    run_keyed(EC_EDIT_TABS_TO_SPACES_IN_FILES);
    run(3);
    multi_test_pick(tabs);
    dialog_tick(tabs, doc_row("multi-second.txt", "Tab size 2"));
    dialog_tick(tabs, doc_row(path, "Tab size 4"));
    dialog_click(tabs, "OK");
    CHECK(app.multi.pending && text_is(source));
    ec_app_move_tab(&app, second, keep);       /* queued picks must follow the documents */
    run(3);
    ec_app_move_tab(&app, keep, second);
    run(2);
    CHECK(shown()->serial == current && text_is("a   b\r\n    c\r\n") && shown()->doc.modified);
    CHECK(!app.docs[keep].doc.modified && !app.docs[locked].doc.modified);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && !ec_doc_can_undo(&shown()->doc));
    CHECK(shown()->view.anchor == 0 && shown()->view.caret == strlen("a"));
    ec_app_activate(&app, second);
    run(2);
    CHECK(shown()->serial == other && text_is("a b\r\n  c\r\n"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && !ec_doc_can_undo(&shown()->doc));

    run_keyed(EC_DOC_FORMAT_MULTIPLE);
    run(3);
    CHECK(!app.multi.checked[locked] && app.multi.choice == EC_EOL_CRLF);
    multi_test_pick(format);
    dialog_tick(format, doc_row(path, "PC"));
    dialog_tick(format, doc_row("multi-second.txt", "PC"));
    dialog_radio(format, "UNIX", EC_EOL_LF);
    dialog_click(format, "OK");
    run(3);
    CHECK(text_is("a\tb\n\tc\n") && shown()->doc.eol == EC_EOL_LF && shown()->doc.modified);
    CHECK(app.docs[keep].doc.eol == EC_EOL_CRLF && app.docs[locked].doc.eol == EC_EOL_CRLF);
    CHECK(!ec_doc_can_undo(&app.docs[keep].doc) && !ec_doc_can_undo(&app.docs[locked].doc));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && !ec_doc_can_undo(&shown()->doc) && shown()->doc.eol == EC_EOL_CRLF);
    ec_app_activate(&app, first);
    run(2);
    CHECK(text_is("a\tb\n\tc\n") && shown()->doc.eol == EC_EOL_LF);
    CHECK(read_probe(path, disk, sizeof disk) == sizeof source - 1 && !strcmp(disk, source));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && !ec_doc_can_undo(&shown()->doc));
cleanup:
    unbind_key();
    clip_advanced_close(current);
    clip_advanced_close(other);
    clip_advanced_close(read_only);
    clip_advanced_close(ignored);
    ec_host_remove(path);
    if (active >= 0 && active < app.count) ec_app_activate(&app, active);
    run(2);
}
