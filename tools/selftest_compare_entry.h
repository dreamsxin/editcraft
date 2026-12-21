/* Start with the main menu visible, no dialog, and default shortcuts. This
 * also runs with no documents or just the modified exit fixture. */
static void test_compare_entry(void) {
    int count = app.count, active = app.active;
    uint64_t serial = shown() ? shown()->serial : 0;
    uint64_t seq = shown() ? shown()->doc.edit_seq : 0;
    CHECK(ec_command_lookup(CUI_MOD_CTRL | CUI_MOD_ALT, CUI_KEY_D) == EC_FILE_SVN_COMPARE_FILES);
    CHECK(ec_shortcut_lookup(&app.prefs, CUI_MOD_CTRL | CUI_MOD_ALT, CUI_KEY_D) == EC_FILE_SVN_COMPARE_FILES);
    if (!count) {
        CHECK(ec_shortcut_set(&app.prefs, EC_FILE_OPEN, "Ctrl+Alt+D", NULL, 0));
        CHECK(ec_shortcut_lookup(&app.prefs, CUI_MOD_CTRL | CUI_MOD_ALT, CUI_KEY_D) == EC_FILE_OPEN);
        CHECK(!*ec_shortcut_display(&app, EC_FILE_SVN_COMPARE_FILES));
        CHECK(ec_shortcut_set(&app.prefs, EC_FILE_OPEN, "", NULL, 0));
    }
    run(4);
    CHECK(!app.menu_open && !app.dialog_open && !app.compare.open);
    if (app.menu_open || app.dialog_open || app.compare.open) return;

    /* Use the File popup's own scope, not the identically named Git/SVN item. */
    cui_push_id(ui, "menu");
    cui_id file = cui_make_id(ui, "File");
    cui_push_id_int(ui, (int)(file ^ 0x3E40B4u));
    cui_id compare = cui_make_id(ui, "Compare Files");
    cui_id open_file = cui_make_id(ui, "Open");
    cui_id close_file = cui_make_id(ui, "Close");
    cui_pop_id(ui);
    cui_pop_id(ui);
    cui_rect title_rect = cui_get_rect(ui, file);
    CHECK(title_rect.w > 0 && title_rect.h > 0);
    if (title_rect.w > 0 && title_rect.h > 0) click(title_rect.x + title_rect.w / 2, title_rect.y + title_rect.h / 2);
    run(4);
    cui_rect item = cui_get_rect(ui, compare);
    CHECK(app.menu_open && item.w > 0 && item.h > 0);
    CHECK(cui_get_rect(ui, open_file).y < item.y && item.y < cui_get_rect(ui, close_file).y);
    if (!count) shot("137-compare-entry");
    if (app.menu_open && item.w > 0 && item.h > 0) click(item.x + item.w / 2, item.y + item.h / 2);
    CHECK(!app.compare.open);   /* release queues the command for the next frame */
    run(4);
    CHECK(!app.menu_open && app.compare.open && app.dialog_open);
    for (int i = 0; i < 2 && (app.compare.open || app.menu_open); i++) { key(CUI_KEY_ESCAPE, 0); run(4); }
    CHECK(!app.menu_open && !app.compare.open && !app.dialog_open);

    key(CUI_KEY_D, CUI_MOD_CTRL | CUI_MOD_ALT);
    run(4);
    CHECK(app.compare.open && app.dialog_open);
    for (int i = 0; i < 2 && app.compare.open; i++) { key(CUI_KEY_ESCAPE, 0); run(4); }
    CHECK(!app.compare.open && !app.dialog_open && app.count == count && app.active == active);
    if (serial) CHECK(shown() && shown()->serial == serial && shown()->doc.edit_seq == seq);
}
