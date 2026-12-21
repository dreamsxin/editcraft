/* Exercise both directions through the dialog; edits must not run from
 * the click callback. The left tab is intentionally not the active one. */
static void compare_button(const char *id) {
    opening_click("Compare Files", app.compare.generation, id);
    run(4);
}

static void compare_toggle(const char *label) {
    opening_tick("Compare Files", app.compare.generation, label, false, 0);
    run(4);
}

static bool compare_text(uint64_t serial, const char *expect) {
    for (int i = 0; i < app.count; i++) if (app.docs[i].serial == serial) {
        ec_doc *doc = &app.docs[i].doc;
        char *actual = ec_doc_slice(doc, 0, doc->len);
        bool equal = actual && !strcmp(actual, expect);
        if (!equal) fprintf(stderr, "Compare: expected [%s], got [%s]\n", expect, actual ? actual : "(null)");
        free(actual);
        return equal;
    }
    return false;
}

static void test_compare_rules(void) {
    static const char left[] = "Name = 甲\r\n \t\nBUILD123\r\n[editor]\nmode=old\rend=乙\n";
    static const char right[] = "name=甲\nbuild456\n[editor]\nmode=new\nend=乙\n";
    static const char pattern[] = "build[0-9]+";
    ec_compare *c = &app.compare;
    uint64_t a = 0, b = 0;
    if (!rec_document("profile-base.ini", left, &a) || !rec_document("profile-draft.ini", right, &b)) goto cleanup;
    run(4);
    run_keyed(EC_FILE_SVN_COMPARE_FILES);
    run(5);
    CHECK(c->open && !c->error && c->data.bare_cr && c->result.changes == 2);
    if (!c->open || c->error) goto cleanup;
    compare_button("Next");
    compare_button("Rules");
    CHECK(c->rules_open);
    if (!c->rules_open) goto cleanup;
    type("(");
    compare_toggle("Ignore spaces and tabs");
    compare_toggle("Ignore ASCII case (including regex matches)");
    compare_toggle("Ignore blank lines");
    compare_toggle("Ignore EOL");
    compare_button("Apply");
    CHECK(c->rules_open && c->rule_error[0] && !strcmp(c->draft.pattern, "("));
    CHECK(!c->error && !ec_diff_filtered(&c->rules) && !c->rules.ignore_eol && c->current == 1);
    if (!c->rules_open) goto cleanup;
    type(pattern); /* the invalid pattern is selected for correction */
    run(4);
    opening_click("Compare Files", c->generation, "Apply");
    CHECK(c->rules_pending && !ec_diff_filtered(&c->rules) && c->result.changes == 2);
    run(5);
    CHECK(!c->rules_open && !c->rule_error[0] && !c->error && !strcmp(c->rules.pattern, pattern));
    if (c->rules_open || c->error) goto cleanup;
    CHECK(c->rules.ignore_space && c->rules.ignore_case && c->rules.ignore_blank && c->rules.ignore_eol);
    CHECK(c->data.ignored[0] == 2 && c->data.ignored[1] == 1 && c->result.changes == 1 && c->current == 0);
    CHECK(c->text[0] && !strcmp(c->text[0], "name=甲\r\n[editor]\nmode=old\nend=乙\n"));
    CHECK(c->text[1] && !strcmp(c->text[1], "name=甲\n[editor]\nmode=new\nend=乙\n"));
    shot("131-compare-rules");
    compare_button("Copy to Left");
    compare_button("Copy to Right");
    CHECK(!c->undo_serial && compare_text(a, left) && compare_text(b, right));
    compare_button("Rules");
    compare_button("Reset");
    CHECK(!ec_diff_filtered(&c->draft) && !c->draft.ignore_eol && ec_diff_filtered(&c->rules));
    compare_button("Cancel");
    CHECK(!c->rules_open && c->result.changes == 1 && !strcmp(c->rules.pattern, pattern));
    compare_button("Show Original");
    CHECK(!ec_diff_filtered(&c->rules) && !c->rules.ignore_eol && c->result.changes == 2 && c->current == 1);
    compare_button("Copy to Right");
    CHECK(c->undo_serial == b && compare_text(b, "name=甲\nbuild456\n[editor]\nmode=old\rend=乙\n"));
    compare_button("Undo Copy");
    CHECK(compare_text(a, left) && compare_text(b, right));
cleanup:
    if (c->rules_open) compare_button("Cancel");
    if (c->open) compare_button("Close");
    clip_advanced_close(b);
    clip_advanced_close(a);
}

static void test_compare_merge(void) {
    static const char left[] = "[build]\nname = EditCraft\nversion = 1\nplatform = windows\n\n[editor]\nfont = Consolas\nsize = 12\nwrap = false\n\n[files]\nencoding = UTF-8\n";
    static const char right[] = "[build]\nname = EditCraft\nversion = 2\nplatform = windows\n\n[editor]\nfont = Consolas\nsize = 14\nwrap = true\n\n[files]\nencoding = UTF-8\nautosave = true\n";
    static const char changed[] = "[build]\nname = EditCraft\nversion = 2\nplatform = windows\n\n[editor]\nfont = Consolas\nsize = 12\nwrap = false\n\n[files]\nencoding = UTF-8\n";
    uint64_t a = 0, b = 0;
    int count = app.count;
    ec_compare *c = &app.compare;
    if (!rec_document("settings-base.ini", left, &a) || !rec_document("settings-draft.ini", right, &b)) goto cleanup;
    run(4);
    run_keyed(EC_FILE_SVN_COMPARE_FILES);
    run(5);
    CHECK(c->open && c->result.changes == 3 && c->current == 0);
    if (!c->open) goto cleanup;
    compare_button("Next");
    CHECK(c->current == 1 && c->result.current == 1);
    shot("125-compare-merge");
    compare_button("Previous");
    CHECK(c->current == 0);
    compare_button("Swap");
    CHECK(c->serial[0] == b && c->serial[1] == a);
    compare_button("Swap");
    CHECK(c->serial[0] == a && c->serial[1] == b);
    opening_click("Compare Files", c->generation, "Copy to Left");
    CHECK(c->action && compare_text(a, left));
    run(4);
    CHECK(compare_text(a, changed) && compare_text(b, right) && c->undo_serial == a && c->result.changes == 2);
    CHECK(shown()->serial == b && !shown()->doc.modified);
    compare_button("Undo Copy");
    CHECK(!c->undo_serial && compare_text(a, left) && c->result.changes == 3);
    compare_button("Next");
    compare_button("Next");
    CHECK(c->current == 2);
    compare_toggle("Inline");
    CHECK(c->result.mode == CUI_DIFF_INLINE);
    compare_toggle("Show All");
    CHECK(c->show_all && !c->result.hidden);
    shown()->doc.read_only = true;
    compare_button("Copy to Right");
    CHECK(compare_text(b, right) && !c->undo_serial);
    shown()->doc.read_only = false;
    run(3);
    compare_button("Copy to Right");  /* an empty source removes the extra line */
    CHECK(c->undo_serial == b && c->result.changes == 2 && shown()->doc.modified);
    CHECK(shown()->doc.len == (size_t)(strstr(right, "autosave") - right));
    compare_toggle("Inline");
    compare_toggle("Show All");
    compare_button("Close");
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(right));
    key(CUI_KEY_Y, CUI_MOD_CTRL);
    CHECK(shown()->doc.len == (size_t)(strstr(right, "autosave") - right));
    clip_advanced_close(b); b = 0;
    clip_advanced_close(a); a = 0;

    /* Ignoring line endings keeps an insertion at EOF separate even when
     * the destination's last line did not have a terminator. */
    if (!rec_document("left-eol.txt", "甲\r\n乙\r\n丙", &a) || !rec_document("right-eol.txt", "甲\n乙", &b)) goto cleanup;
    run(4);
    run_keyed(EC_FILE_SVN_COMPARE_FILES);
    run(5);
    if (!c->open) { CHECK(false); goto cleanup; }
    compare_toggle("Ignore EOL");
    CHECK(c->rules.ignore_eol && c->result.changes == 1 && c->result.added == 0);
    compare_button("Copy to Right");
    CHECK(text_is("甲\n乙\n丙") && !c->result.changes);
    compare_button("Undo Copy");
    CHECK(text_is("甲\n乙") && c->result.changes == 1);
    compare_toggle("Ignore EOL");
    opening_click("Compare Files", c->generation, "Copy to Left");
    CHECK(c->action);
    /* An independent edit between the button and the next frame cancels the copy. */
    CHECK(ec_doc_insert(&shown()->doc, 0, "!", 1));
    run(4);
    CHECK(c->notice && strstr(c->notice, "cancelled") && compare_text(a, "甲\r\n乙\r\n丙") && text_is("!甲\n乙"));
    compare_button("Close");
    clip_advanced_close(b); b = 0;
    clip_advanced_close(a); a = 0;
    test_compare_rules();
cleanup:
    if (c->open) compare_button("Close");
    unbind_key();
    clip_advanced_close(b);
    clip_advanced_close(a);
    CHECK(app.count == count);
}
