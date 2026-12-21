/* Exercise the real menu, shortcut, input capture and local help chooser. */
static void test_context_help(void) {
    int before = app.count, exit_tab = doc_at("for-exit.txt");
    uint64_t exit_serial = exit_tab >= 0 ? app.docs[exit_tab].serial : 0;
    uint64_t exit_seq = exit_tab >= 0 ? app.docs[exit_tab].doc.edit_seq : 0;
    bool toolbar = app.show_toolbar;
    float x, y;
    key(CUI_KEY_N, CUI_MOD_CTRL);
    run(3);
    if (!shown() || app.count != before + 1) { CHECK(false); return; }
    uint64_t serial = shown()->serial;
    type("Context Help fixture");
    key(CUI_KEY_A, CUI_MOD_CTRL);
    if (!toolbar) { run_keyed(EC_VIEW_TOOLBAR); unbind_key(); }
    run(4);
    size_t caret = shown()->view.caret, anchor = shown()->view.anchor;
    uint64_t seq = shown()->doc.edit_seq;
    CHECK(caret != anchor);

    cui_push_id(ui, "menu");
    cui_id help_id = cui_make_id(ui, "Help");
    cui_push_id_int(ui, (int)(help_id ^ 0x3E40B4u));
    cui_id item_id = cui_make_id(ui, "Context Help");
    cui_pop_id(ui);
    cui_pop_id(ui);
    cui_rect menu = cui_get_rect(ui, help_id);
    CHECK(menu.w > 0 && menu.h > 0);
    click(menu.x + menu.w / 2, menu.y + menu.h / 2);
    run(4);
    cui_rect item = cui_get_rect(ui, item_id);
    CHECK(app.menu_open && item.w > 0 && item.h > 0);
    if (item.w > 0 && item.h > 0) click(item.x + item.w / 2, item.y + item.h / 2);
    run(4);
    CHECK(app.help.open && app.help.command == EC_HELP_CONTEXT && app.help.picking);
    key(CUI_KEY_ESCAPE, 0);
    run(4);
    CHECK(!app.help.open && !app.help.picking && !app.menu_open);

    /* The entire gesture can arrive before the frame executes Shift+F1. */
    cui_push_id(ui, "standard");
    cui_push_id(ui, "New");
    cui_rect create = cui_get_rect(ui, cui_make_id(ui, CUI_ICON_FILE));
    cui_pop_id(ui);
    cui_pop_id(ui);
    CHECK(create.w > 0 && create.h > 0);
    cui_input_key(ui, CUI_KEY_F1, true, CUI_MOD_SHIFT);
    cui_input_key(ui, CUI_KEY_F1, false, CUI_MOD_SHIFT);
    cui_input_mouse_move(ui, create.x + create.w / 2, create.y + create.h / 2);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);
    run(6);
    CHECK(app.help.open && !app.help.picking && app.help.context_command == EC_FILE_NEW_TEXT);
    CHECK(app.count == before + 1 && shown() && shown()->serial == serial);
    shot("127-context-help");
    key(CUI_KEY_ESCAPE, 0);
    run(4);

    key(CUI_KEY_F1, CUI_MOD_SHIFT);
    CHECK(app.help.picking);
    if (app.help.picking) type("ignored");
    cui_rect editor = cui_get_rect(ui, app.editor_id);
    CHECK(editor.w > 0 && editor.h > 0);
    click(editor.x + editor.w / 2, editor.y + editor.h / 2);
    run(4);
    CHECK(app.help.open && !app.help.picking && app.help.context_command == EC_CMD_NONE && app.help.context_menu < 0);
    CHECK(shown() && shown()->view.caret == caret && shown()->view.anchor == anchor && shown()->doc.edit_seq == seq);
    key(CUI_KEY_ESCAPE, 0);
    run(4);

    /* Selecting a menu opens a local list, not the live menu. */
    key(CUI_KEY_F1, CUI_MOD_SHIFT);
    click(menu.x + menu.w / 2, menu.y + menu.h / 2);
    run(4);
    CHECK(!app.menu_open && app.help.open && app.help.context_command == EC_HELP_TOPICS);
    if (control_in("Context Help", app.help.generation, "context command", 0, &x, &y)) {
        click(x, y);
        run(3);
        key(CUI_KEY_DOWN, 0);
        key(CUI_KEY_ENTER, 0);
        run(3);
        CHECK(app.help.context_command == EC_HELP_CONTEXT && !app.help.picking);
    } else CHECK(false);
    key(CUI_KEY_ESCAPE, 0);
    run(4);
    CHECK(!app.help.open && !app.help.open_issue_tracker);

    key(CUI_KEY_F1, CUI_MOD_SHIFT);
    key(CUI_KEY_N, CUI_MOD_CTRL);
    run(4);
    CHECK(app.help.open && app.help.context_command == EC_FILE_NEW_TEXT && app.count == before + 1);
    key(CUI_KEY_ESCAPE, 0);
    run(4);
    CHECK(!app.help.open && shown() && shown()->serial == serial && shown()->doc.edit_seq == seq);
    if (!toolbar) { run_keyed(EC_VIEW_TOOLBAR); unbind_key(); }
    if (shown() && shown()->serial == serial) {
        key(CUI_KEY_F4, CUI_MOD_CTRL);
        run(4);
        if (app.ask == EC_ASK_CLOSE) plain_click("EditCraft", "Don't save");
        run(4);
    }
    CHECK(app.count == before && app.ask == EC_ASK_NONE);
    if (exit_serial) {
        exit_tab = doc_at("for-exit.txt");
        CHECK(exit_tab >= 0 && app.docs[exit_tab].serial == exit_serial && app.docs[exit_tab].doc.modified &&
              app.docs[exit_tab].doc.edit_seq == exit_seq);
    }
}
