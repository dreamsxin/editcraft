/* Cliptext context menus and drag/drop through the frame's CUI input path. */
static bool clip_advanced_rect(cui_id id, cui_rect *r) {
    *r = cui_get_rect(ui, id);
    bool found = r->w > 0 && r->h > 0;
    CHECK(found);
    return found;
}

static cui_id clip_advanced_row(int row) {
    cui_push_id_int(ui, row);
    cui_id id = cui_make_id(ui, "entry");
    cui_pop_id(ui);
    return id;
}

static bool clip_advanced_popup(cui_id id) {
    cui_rect r;
    if (!clip_advanced_rect(id, &r)) return false;
    mouse(r.x + 25, r.y + r.h * 0.5f, 1);
    button(CUI_MOUSE_RIGHT, true);
    button(CUI_MOUSE_RIGHT, false);
    run(3);
    return true;
}

static void clip_advanced_context(cui_id id, const char *menu, const char *item) {
    cui_rect r;
    if (!clip_advanced_popup(id)) return;
    cui_push_id_int(ui, (int)(cui_make_id(ui, menu) ^ 0xC7Cu));
    bool found = clip_advanced_rect(cui_make_id(ui, item), &r);
    cui_pop_id(ui);
    if (found) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    run(4);
}

static void clip_advanced_list_menu(int row, const char *item) {
    cui_id id = row >= 0 ? clip_advanced_row(row) : cui_make_id(ui, "cliptext list background");
    clip_advanced_context(id, "cliptext entries menu", item);
}

static void clip_advanced_combo(const char *item) {
    clip_advanced_context(app.cliptext.library_selector, "cliptext library menu", item);
}

static void clip_advanced_location(void) {
    if (!clip_advanced_popup(cui_make_id(ui, "cliptext list background"))) return;
    cui_rect r;
    cui_push_id_int(ui, (int)(cui_make_id(ui, "cliptext entries menu") ^ 0xC7Cu));
    cui_id location = cui_make_id(ui, "Location");
    bool found = clip_advanced_rect(location, &r);
    cui_pop_id(ui);
    if (!found) return;
    click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    run(3);
    cui_push_id_int(ui, (int)(cui_make_id(ui, "cliptext entries menu") ^ 0xC7Cu));
    cui_push_id_int(ui, (int)(location ^ 0x5C4D656Eu));
    found = clip_advanced_rect(cui_make_id(ui, "Layout Options"), &r);
    cui_pop_id(ui);
    cui_pop_id(ui);
    if (found) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    run(4);
    CHECK(app.preferences.open && app.preferences.page == 7);
    key(CUI_KEY_ESCAPE, 0);
    run(3);
    CHECK(!app.preferences.open);
}

static void clip_advanced_dialog(const char *dialog, const char *control, const char *value) {
    cui_rect r;
    cui_push_id_int(ui, 71);
    cui_push_id_int(ui, (int)app.cliptext.dialog_id);
    cui_push_id_int(ui, (int)(cui_make_id(ui, dialog) ^ 0xD1A106u));
    bool found = clip_advanced_rect(cui_make_id(ui, control), &r);
    cui_pop_id(ui);
    cui_pop_id(ui);
    cui_pop_id(ui);
    if (found) {
        if (value) test_field(r.x + r.w * 0.5f, r.y + r.h * 0.5f, value);
        else click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    }
    run(4);
}

static void clip_advanced_drag(int row, float x, float y) {
    cui_rect r;
    if (!clip_advanced_rect(clip_advanced_row(row), &r)) return;
    mouse(r.x + 32, r.y + r.h * 0.5f, 1);
    button(CUI_MOUSE_LEFT, true);
    mouse(x, y, 2);
    button(CUI_MOUSE_LEFT, false);
    run(3);
}

static char clip_advanced_new_path[EC_PATH_MAX];

static bool clip_advanced_pick(ec_app *a, bool saving, char *path, size_t cap) {
    (void)a;
    CHECK(saving);
    return snprintf(path, cap, "%s", clip_advanced_new_path) > 0;
}

static void clip_advanced_close(uint64_t serial) {
    if (!serial) return;
    for (int i = 0; i < app.count; i++) {
        if (app.docs[i].serial != serial) continue;
        ec_app_close_tab(&app, i);
        run(3);
        if (app.ask == EC_ASK_CLOSE) {
            plain_click("EditCraft", "Don't save");
            run(3);
        }
        break;
    }
}

static bool clip_advanced_editor_point(int row, float col, cui_vec2 *point) {
    cui_rect r;
    if (!clip_advanced_rect(app.editor_id, &r)) return false;
    float cell = cui_measure_text(ui, app.editor_font, app.font_size, "M", 1).width;
    float line = (float)shown()->view.m.line_h;
    int digits = app.prefs.layout.line_number_min_digits;
    if (digits < 1) digits = 1;  /* the fixture has fewer than ten lines */
    float gutter = app.show_line_numbers ? (float)(int)((float)(digits + 2) * cell + 12) : 0;
    *point = (cui_vec2){r.x + gutter + col * cell - (float)shown()->view.scroll_x,
                       r.y + (app.show_ruler ? line : 0) + ((float)row + 0.5f) * line};
    return true;
}

static void clip_advanced_drag_selection(cui_vec2 from, cui_vec2 to) {
    mouse(from.x, from.y, 1);
    button(CUI_MOUSE_LEFT, true);
    mouse(to.x, to.y, 2);
    button(CUI_MOUSE_LEFT, false);
}

static void clip_advanced_reverse(void) {
    static const char source[] = "alpha beta gamma\r\nshort";
    static const char block[] = "lp\r\nho";
    int original_tab = app.active;
    int original_side = app.prefs.layout.side_panel;
    bool drag_drop = app.allow_drag_drop;
    /* The Cliptext window's own drag: with Allow Drag & Drop off, a press on
       the selection does not carry it, and a drag makes a new selection */
    app.allow_drag_drop = false;
    if (!ec_app_open_text(&app, "clip-reverse-source.txt", source, sizeof source - 1)) {
        CHECK(false);
        return;
    }
    uint64_t serial = shown()->serial;
    ec_document *d = shown();
    cui_vec2 first, last, drop;
    cui_rect list, field;
    run(4);
    if (!clip_advanced_editor_point(0, 1.25f, &first) || !clip_advanced_editor_point(0, 3.25f, &last) ||
        !clip_advanced_rect(cui_make_id(ui, "cliptext entries"), &list) ||
        !clip_advanced_rect(cui_make_id(ui, "cliptext library path"), &field)) goto done;
    drop = (cui_vec2){list.x + list.w * 0.5f, list.y + list.h * 0.5f};

    /* Selecting by drag and clicking inside the result still work. A drag
     * released over the editor also selects from the original press point. */
    clip_advanced_drag_selection(first, last);
    CHECK(d->view.anchor == (size_t)(strstr(source, "lpha") - source));
    CHECK(d->view.caret == (size_t)(strstr(source, "ha beta") - source));
    run(26);
    click(first.x, first.y);
    CHECK(!ec_view_has_sel(&d->view));
    key(CUI_KEY_A, CUI_MOD_CTRL);
    run(26);
    clip_advanced_drag_selection(first, last);
    CHECK(d->view.anchor == (size_t)(strstr(source, "lpha") - source));
    CHECK(d->view.caret == (size_t)(strstr(source, "ha beta") - source));

    key(CUI_KEY_A, CUI_MOD_CTRL);
    clip_advanced_drag_selection(first, (cui_vec2){field.x + field.w * 0.5f, field.y + field.h * 0.5f});
    run(3);
    CHECK(!app.cliptext.dialog && app.cliptext.library.count == 0 && ec_view_has_sel(&d->view));

    clip_advanced_drag_selection(first, drop);
    CHECK(!app.cliptext.dialog && app.cliptext.library.count == 0);  /* only queued on release */
    run(4);
    CHECK(app.cliptext.dialog && strcmp(app.cliptext.body, source) == 0 && !app.cliptext.title[0]);
    CHECK(d->view.anchor == 0 && d->view.caret == sizeof source - 1);
    clip_advanced_dialog("Add Cliptext Item", "Cancel", NULL);
    CHECK(!app.cliptext.dialog && app.cliptext.library.count == 0 && text_is(source) && !ec_doc_can_undo(&d->doc));

    /* A pointer below EOF hits the caret's last row for ordinary editing,
     * but cannot start a drag of selected text. */
    if (clip_advanced_editor_point(5, 1.25f, &last)) clip_advanced_drag_selection(last, drop);
    run(3);
    CHECK(!app.cliptext.dialog && app.cliptext.library.count == 0);
    key(CUI_KEY_A, CUI_MOD_CTRL);

    /* A queued drop is invalid if the document is revised or the tab changes
     * before the next frame. Simulate the edit through the input hook. */
    clip_advanced_drag_selection(first, drop);
    type("changed");
    CHECK(!app.cliptext.dialog && app.cliptext.library.count == 0 && text_is("changed"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(source) && !ec_doc_can_undo(&d->doc));
    key(CUI_KEY_A, CUI_MOD_CTRL);
    clip_advanced_drag_selection(first, drop);
    key(CUI_KEY_F12, 0);  /* Window > Last Visited */
    run(4);
    CHECK(app.active == original_tab && !app.cliptext.dialog && app.cliptext.library.count == 0);
    key(CUI_KEY_F12, 0);
    run(4);
    CHECK(shown()->serial == serial);
    if (shown()->serial != serial) goto done;

    /* A wrapped row can initiate a copy from a read-only source. Use right
     * docking so the editor builds before the Cliptext target. */
    app.prefs.layout.side_panel = EC_LAYOUT_SIDE_RIGHT;
    d->view.wrap = EC_WRAP_COLUMN;
    d->view.wrap_col = 6;
    d->doc.read_only = true;
    key(CUI_KEY_A, CUI_MOD_CTRL);
    run(4);
    CHECK(ec_view_row_count(&d->view, 0) > 1);
    if (!clip_advanced_editor_point(1, 1.25f, &first) ||
        !clip_advanced_rect(cui_make_id(ui, "cliptext entries"), &list)) goto done;
    drop = (cui_vec2){list.x + list.w * 0.5f, list.y + list.h * 0.5f};
    cui_set_clipboard_text(ui, "clip reverse sentinel");
    clip_advanced_drag_selection(first, drop);
    run(4);
    CHECK(app.cliptext.dialog && strcmp(app.cliptext.body, source) == 0);
    type("Wrapped selection");
    clip_advanced_dialog("Add Cliptext Item", "OK", NULL);
    CHECK(app.cliptext.library.count == 1 && strcmp(app.cliptext.library.entries[0].name, "Wrapped selection") == 0 &&
          strcmp(app.cliptext.library.entries[0].body, source) == 0);
    CHECK(d->doc.read_only && text_is(source) && !ec_doc_can_undo(&d->doc) && ec_view_has_sel(&d->view));
    CHECK(strcmp(clipboard, "clip reverse sentinel") == 0);

    d->doc.read_only = false;
    d->view.wrap = EC_WRAP_OFF;
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run(4);
    if (!clip_advanced_editor_point(0, 1.25f, &first) || !clip_advanced_editor_point(1, 3.25f, &last) ||
        !clip_advanced_rect(clip_advanced_row(0), &list)) goto done;
    /* Alt starts a rectangle, and a later unmodified press on it can copy it
     * onto an occupied row without triggering insertion or row movement. */
    cui_input_key(ui, CUI_KEY_NONE, false, CUI_MOD_ALT);
    clip_advanced_drag_selection(first, last);
    cui_input_key(ui, CUI_KEY_NONE, false, 0);
    CHECK(ec_view_column_mode(&d->view) == EC_COLUMN_SELECTED);
    drop = (cui_vec2){list.x + 30, list.y + list.h * 0.5f};
    clip_advanced_drag_selection(first, drop);
    run(4);
    CHECK(app.cliptext.dialog && strcmp(app.cliptext.body, block) == 0);
    type("Column selection");
    clip_advanced_dialog("Add Cliptext Item", "OK", NULL);
    CHECK(app.cliptext.library.count == 2 && strcmp(app.cliptext.library.entries[1].body, block) == 0);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(ec_view_column_mode(&d->view) == EC_COLUMN_SELECTED && text_is(source) && !ec_doc_can_undo(&d->doc));
done:
    app.allow_drag_drop = drag_drop;
    app.prefs.layout.side_panel = original_side;
    clip_advanced_close(serial);
    ec_app_activate(&app, original_tab);
    run(4);
}

static void test_cliptext_advanced(void) {
    static const char initial[] = "\xEF\xBB\xBF#TITLE=Advanced library\r\n#INFO=Retain\r\nHeader metadata\r\n#T=Wrap\r\n<^!>\r\n#T=One\r\nX\r\n";
    const char *target = "first\r\ntail";
    char path[EC_PATH_MAX], temporary[EC_PATH_MAX + 12], created[EC_PATH_MAX + 8] = "";
    uint64_t original = shown() ? shown()->serial : 0, destination = 0, inserted = 0, library = 0;
    uint64_t last_before = app.next_document_serial;
    int original_side_page = app.side.page;
    bool original_side_show = app.side.show, original_float = app.side_floating;
    snprintf(path, sizeof path, "%s%cadvanced clips.ctl", config, EC_SEP);
    snprintf(temporary, sizeof temporary, "%s.tmp", path);
    cui_rect r;
    CHECK(ec_host_publish(path, temporary, initial, sizeof initial - 1, false));
    bool opened = ec_app_open_text(&app, "clip-advanced-destination.txt", target, strlen(target));
    CHECK(opened);
    if (!opened) goto cleanup;
    destination = shown()->serial;
    run(3);
    if (!app.side.show || app.side.page != EC_SIDE_CLIPTEXT) key(CUI_KEY_1, CUI_MOD_ALT | CUI_MOD_SHIFT);
    run(3);
    if (clip_advanced_rect(cui_make_id(ui, "cliptext library path"), &r))
        test_field(r.x + r.w * 0.5f, r.y + r.h * 0.5f, path);
    key(CUI_KEY_ENTER, 0);
    run(4);
    CHECK(app.cliptext.library.count == 2);
    if (app.cliptext.library.count != 2) goto cleanup;

    clip_advanced_list_menu(-1, "Add");
    CHECK(app.cliptext.dialog);
    type("New entry");
    clip_advanced_dialog("Add Cliptext Item", "cliptext item body", "Line one");
    key(CUI_KEY_ENTER, 0);
    type("#T=Literal");
    clip_advanced_dialog("Add Cliptext Item", "OK", NULL);
    const char *added_body = app.cliptext.library.count == 3 ? app.cliptext.library.entries[2].body : "(missing)";
    if (strcmp(added_body, "Line one\r\n^#T=Literal") != 0) fprintf(stderr, "     added clip body: <%s>\n", added_body);
    CHECK(strcmp(added_body, "Line one\r\n^#T=Literal") == 0);
    size_t len;
    char *saved = slurp(path, &len);
    CHECK(saved && len > sizeof initial - 1 && memcmp(saved, initial, sizeof initial - 1) == 0);
    free(saved);

    clip_advanced_list_menu(2, "Edit");
    CHECK(app.cliptext.dialog);
    type("Altered");
    clip_advanced_dialog("Edit Cliptext Item", "OK", NULL);
    CHECK(app.cliptext.library.count == 3 && strcmp(app.cliptext.library.entries[2].name, "Altered") == 0);
    clip_advanced_list_menu(0, "Sort");
    CHECK(app.cliptext.sorted && strcmp(app.cliptext.library.entries[0].name, "Altered") == 0);
    if (clip_advanced_rect(clip_advanced_row(1), &r)) clip_advanced_drag(0, r.x + 32, r.y + r.h * 0.5f);
    CHECK(app.cliptext.sorted && strcmp(app.cliptext.library.entries[0].name, "Altered") == 0);
    clip_advanced_list_menu(0, "Remove");
    clip_advanced_dialog("Remove Cliptext Item", "Remove", NULL);
    CHECK(app.cliptext.library.count == 2 && strcmp(app.cliptext.library.entries[0].name, "One") == 0);
    clip_advanced_list_menu(0, "Sort");
    CHECK(!app.cliptext.sorted && strcmp(app.cliptext.library.entries[0].name, "Wrap") == 0);

    if (clip_advanced_rect(clip_advanced_row(1), &r)) clip_advanced_drag(0, r.x + 32, r.y + r.h * 0.5f);
    CHECK(strcmp(app.cliptext.library.entries[0].name, "One") == 0);
    if (clip_advanced_rect(app.editor_id, &r)) {
        ec_document *d = shown();
        float cell = cui_measure_text(ui, app.editor_font, app.font_size, "M", 1).width;
        float gutter = app.show_line_numbers ? (float)(int)(3 * cell + 12) : 0;
        float line = (float)d->view.m.line_h;
        float x = r.x + gutter + 2.25f * cell, y = r.y + (app.show_ruler ? line : 0) + 1.5f * line;
        clip_advanced_drag(0, x, y);
        CHECK(text_is("first\r\ntaXil"));
        key(CUI_KEY_Z, CUI_MOD_CTRL);
        CHECK(text_is(target));
        key(CUI_KEY_A, CUI_MOD_CTRL);
        clip_advanced_drag(1, x, y);
        CHECK(text_is("<first\r\ntail>") && ec_view_has_sel(&shown()->view));
        key(CUI_KEY_Z, CUI_MOD_CTRL);
        CHECK(text_is(target));
        d->doc.read_only = true;
        clip_advanced_drag(0, x, y);
        CHECK(text_is(target));
        d->doc.read_only = false;
    }
    clip_advanced_list_menu(0, "Insert as New");
    CHECK(text_is("X") && !shown()->doc.path);
    if (shown() && !shown()->doc.path && shown()->serial > last_before && shown()->serial != destination)
        inserted = shown()->serial;
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(""));
    clip_advanced_close(inserted);

    clip_advanced_combo("Edit");
    bool editing = shown() && shown()->doc.path && strcmp(shown()->doc.path, path) == 0;
    CHECK(editing);
    if (!editing) goto cleanup;
    library = shown()->serial;
    key(CUI_KEY_A, CUI_MOD_CTRL);
    type("#TITLE=Saved from editor\n#T=Only\n");
    clip_advanced_combo("Save");
    CHECK(app.cliptext.library.count == 1 && strcmp(app.cliptext.library.title, "Saved from editor") == 0);

    bool (*previous_pick)(ec_app *, bool, char *, size_t) = app.pick_file;
    snprintf(clip_advanced_new_path, sizeof clip_advanced_new_path, "%s%cnew clips", config, EC_SEP);
    snprintf(created, sizeof created, "%s.ctl", clip_advanced_new_path);
    app.pick_file = clip_advanced_pick;
    clip_advanced_combo("New");
    app.pick_file = previous_pick;
    CHECK(ec_host_exists(created) && app.cliptext.library.count == 0 && strcmp(app.cliptext.library.title, "new clips") == 0);
    if (app.cliptext.library.count == 0) clip_advanced_reverse();

    clip_advanced_list_menu(-1, "Float");
    CHECK(app.side_floating && app.side.show);
    CHECK(clip_advanced_rect(cui_make_id(ui, "floating side title"), &r));
    if (r.w > 0 && r.h > 0) {
        float before_x = app.side.float_x, before_y = app.side.float_y;
        float x = r.x + r.w * 0.5f, y = r.y + r.h * 0.5f;
        mouse(x, y, 1);
        button(CUI_MOUSE_LEFT, true);
        mouse(x + 100, y + 60, 3);
        button(CUI_MOUSE_LEFT, false);
        run(2);
        CHECK(app.side.float_x > before_x + 20 && app.side.float_y > before_y + 20);
        shot("79-floating-cliptext");
    }
    clip_advanced_list_menu(-1, "Float");
    CHECK(!app.side_floating && app.side.show);
    clip_advanced_location();

    /* Restore the library registry for the following tests. */
    if (clip_advanced_rect(cui_make_id(ui, "Remove"), &r)) {
        click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        run(3);
    }
    if (clip_advanced_rect(cui_make_id(ui, "cliptext library path"), &r))
        test_field(r.x + r.w * 0.5f, r.y + r.h * 0.5f, path);
    key(CUI_KEY_ENTER, 0);
    run(3);
    if (clip_advanced_rect(cui_make_id(ui, "Remove"), &r)) {
        click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        run(3);
    }
    CHECK(app.cliptext.active < 0 && strcmp(app.cliptext.library.title, "Examples") == 0);
    cui_vec2 point;
    if (clip_advanced_editor_point(0, 1.25f, &point) && clip_advanced_rect(clip_advanced_row(0), &r)) {
        click(point.x, point.y);
        key(CUI_KEY_HOME, CUI_MOD_CTRL);
        key(CUI_KEY_A, CUI_MOD_CTRL);
        size_t count = app.cliptext.library.count;
        uint64_t seq = shown()->doc.edit_seq;
        clip_advanced_drag_selection(point, (cui_vec2){r.x + 30, r.y + r.h * 0.5f});
        run(4);
        CHECK(!app.cliptext.dialog && app.cliptext.library.count == count && shown()->doc.edit_seq == seq &&
              ec_view_has_sel(&shown()->view));
    }
    clip_advanced_list_menu(-1, "Hide");
    CHECK(!app.side.show);
cleanup:
    for (int i = 0; i < 4 && (app.preferences.open || app.cliptext.dialog || app.menu_open); i++) {
        key(CUI_KEY_ESCAPE, 0);
        run(2);
    }
    CHECK(!app.preferences.open && !app.cliptext.dialog && !app.menu_open);
    clip_advanced_close(inserted);
    clip_advanced_close(library);
    clip_advanced_close(destination);
    CHECK(app.ask == EC_ASK_NONE);
    app.side.page = original_side_page;
    app.side.show = original_side_show;
    app.side_floating = original_float;
    for (int i = 0; i < app.count; i++) {
        if (app.docs[i].serial == original) {
            ec_app_activate(&app, i);
            break;
        }
    }
    app.cliptext.list.owner = 0;
    app.editor_focus_request = true;
    run(4);
    CHECK(!shown() || app.editor_focused);
    ec_host_remove(path);
    if (created[0]) ec_host_remove(created);
}
