/* Included after selftest_p1m2_record.h and selftest_p1m2_print.h. */
static void compare_pick_previous(const char *id) {
    opening_click("Compare Files", app.compare.generation, id);
    run(2);
    key(CUI_KEY_UP, 0);
    key(CUI_KEY_ENTER, 0);
    CHECK(app.compare.pending);
    run(5);
}

static void test_compare(void) {
    static const char before[] = "[Editor]\nFont = Consolas\nSize = 12\nWrap = true\n\n[Files]\nEncoding = UTF-8\n";
    static const char after[] = "[Editor]\nFont = Consolas\nSize = 14\nWrap = true\n\n[Files]\nEncoding = UTF-8\nAutoSave = true\n";
    char long_line[1024 + 2];
    ec_compare *c = &app.compare;
    uint64_t large = 0, same = 0, base = 0, draft = 0;
    int count = app.count, exit_tab = doc_at("for-exit.txt");
    uint64_t exit_serial = exit_tab < 0 ? 0 : app.docs[exit_tab].serial;
    uint64_t exit_seq = exit_tab < 0 ? 0 : app.docs[exit_tab].doc.edit_seq;
    memset(long_line, 'x', sizeof long_line - 1);
    long_line[sizeof long_line - 1] = 0;
    if (!rec_document("compare-long.txt", long_line, &large) ||
        !rec_document("compare-copy.txt", after, &same) ||
        !rec_document("compare-base.txt", before, &base)) goto cleanup;
    run(3);
    key(CUI_KEY_N, CUI_MOD_CTRL);
    run(2);
    if (!shown() || shown()->doc.path || shown()->serial == base) { CHECK(false); goto cleanup; }
    draft = shown()->serial;
    run_keyed(EC_DOC_EOL_UNIX);  /* typed newlines follow the untitled tab's format */
    type(after);
    uint64_t seq = shown()->doc.edit_seq;
    CHECK(shown()->doc.modified && text_is(after));
    run_keyed(EC_FILE_SVN_COMPARE_FILES);
    run(5);
    CHECK(c->open && app.dialog_open && !c->pending && !c->error);
    if (!c->open) goto cleanup;
    CHECK(c->serial[0] == base && c->serial[1] == draft);
    CHECK(c->result.changes == 2 && c->result.removed == 1 && c->result.added == 2);
    shot("120-compare-files");

    compare_pick_previous("compare before");
    CHECK(c->serial[0] == same && c->serial[1] == draft && !c->error && !c->result.changes);
    compare_pick_previous("compare after");
    CHECK(c->serial[0] == same && c->serial[1] == base && c->result.removed == 2 && c->result.added == 1);
    compare_pick_previous("compare before");
    CHECK(c->serial[0] == large && c->error && strstr(c->error, "1,024") && !c->result.changes);
    opening_click("Compare Files", c->generation, "Close");
    run(4);
    CHECK(!c->open && !c->pending && !c->text[0] && !c->text[1]);
    CHECK(shown() && shown()->serial == draft && shown()->doc.modified && shown()->doc.edit_seq == seq && text_is(after));

    run_keyed(EC_FILE_SVN_COMPARE_FILES);
    run(5);
    CHECK(c->open && c->serial[0] == base && !c->error && c->result.changes == 2);
    /* A removed tab's old index now belongs to the draft, not to the base. */
    clip_advanced_close(base);
    base = 0;
    CHECK(!c->open && !c->text[0] && !c->text[1]);
cleanup:
    if (c->open) { key(CUI_KEY_ESCAPE, 0); run(3); }
    unbind_key();
    clip_advanced_close(draft);
    clip_advanced_close(base);
    clip_advanced_close(same);
    clip_advanced_close(large);
    CHECK(app.count == count);
    exit_tab = doc_at("for-exit.txt");
    CHECK(exit_tab >= 0 && app.docs[exit_tab].serial == exit_serial && app.docs[exit_tab].doc.modified &&
          app.docs[exit_tab].doc.edit_seq == exit_seq);
    run(3);
}
