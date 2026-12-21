#include "app/compare_map.h"

static cui_rect alignment_rect(const char *id, bool input) {
    cui_id scope = cui_make_id(ui, "Compare Files") ^ 0xD1A106u;
    cui_push_id_int(ui, (int)scope);
    cui_push_id_int(ui, (int)app.compare.generation);
    if (input) cui_push_id_int(ui, (int)app.compare.field_generation);
    cui_rect r = cui_get_rect(ui, cui_make_id(ui, id));
    if (input) cui_pop_id(ui);
    cui_pop_id(ui);
    cui_pop_id(ui);
    CHECK(r.w > 0 && r.h > 0);
    return r;
}

static void alignment_add(const char *left, const char *right) {
    for (int side = 0; side < 2; side++) {
        cui_rect r = alignment_rect(side ? "right line" : "left line", true);
        if (r.w > 0) test_field(r.x + r.w / 2, r.y + r.h / 2, side ? right : left);
        run(4);
    }
    compare_button("Add Pair");
}

static void alignment_jump(int index) {
    ec_compare *c = &app.compare;
    cui_rect r = alignment_rect("compare map", false);
    cui_vec2 point;
    bool ok = ec_compare_map_point(&c->data, index, r, &point);
    CHECK(ok);
    if (ok) click(point.x, point.y);
    run(4);
    CHECK(c->current == index && c->result.current == index);
}

static void test_compare_align(void) {
#define SHARED_SETTINGS "\n[editor]\nfont = Consolas\nsize = 12\nwrap = false\ntabs = 4\nindent = 4\nmargin = 80\n\n[files]\nencoding = UTF-8\n"
    static const char left[] = "[server]\nhost = localhost\nport = 8080\n" SHARED_SETTINGS "autosave = false\n";
    static const char right[] = "[server]\nregion = local\nhost = staging\nport = 8443\n" SHARED_SETTINGS "autosave = true\n";
    static const char changed[] = "[server]\nregion = local\nhost = localhost\nport = 8443\n" SHARED_SETTINGS "autosave = true\n";
#undef SHARED_SETTINGS
    int count = app.count;
    uint64_t a = 0, b = 0;
    ec_compare *c = &app.compare;
    if (!rec_document("server-base.ini", left, &a) || !rec_document("server-local.ini", right, &b)) goto cleanup;
    run(4);
    run_keyed(EC_FILE_SVN_COMPARE_FILES);
    run(5);
    CHECK(c->open && !c->error && c->data.count == 2);
    if (!c->open || c->error) goto cleanup;
    compare_button("Align");
    CHECK(c->align_open && !c->proposed.count);
    if (!c->align_open) goto cleanup;
    alignment_add("4", "5");
    alignment_add("2", "3");
    CHECK(c->proposed.count == 2 && c->proposed.pairs[0].old_line == 1 && !c->alignment.count);
    shot("133-compare-alignment");
    alignment_add("2", "2");
    CHECK(strstr(c->align_error, "only one") && c->proposed.count == 2);
    alignment_add("3", "2");
    CHECK(strstr(c->align_error, "crosses") && c->proposed.count == 2);
    alignment_add("0", "99999");
    CHECK(strstr(c->align_error, "valid") && c->proposed.count == 2);
    opening_click("Compare Files", c->generation, "Apply");
    CHECK(c->align_pending && !c->alignment.count);
    run(5);
    CHECK(!c->align_open && c->alignment.count == 2 && c->data.count == 4 && c->result.changes == 4);
    if (c->align_open || c->data.count != 4) goto cleanup;
    CHECK(c->current == 1 && c->result.hidden > 0 && c->data.hunks[1].new_start == 2);
    shot("134-compare-map");
    alignment_jump(c->data.count - 1);
    compare_toggle("Inline");
    compare_toggle("Show All");
    CHECK(c->result.mode == CUI_DIFF_INLINE && !c->result.hidden);
    alignment_jump(0);
    compare_toggle("Inline");
    compare_toggle("Show All");
    compare_button("Rules");
    compare_toggle("Ignore blank lines");
    compare_button("Apply");
    CHECK(c->rules_open && strstr(c->rule_error, "hides") && !c->rules.ignore_blank && c->alignment.count == 2);
    if (c->rules_open) compare_button("Cancel");
    compare_button("Align");
    compare_button("Remove");
    CHECK(c->proposed.count == 1 && c->proposed.pairs[0].old_line == 3);
    compare_button("Clear All");
    CHECK(!c->proposed.count);
    compare_button("Cancel");
    CHECK(c->alignment.count == 2 && c->data.count == 4);
    alignment_jump(1);
    compare_button("Copy to Right");
    CHECK(!c->alignment.count && c->undo_serial == b && compare_text(a, left) && compare_text(b, changed));
    compare_button("Undo Copy");
    CHECK(!c->undo_serial && compare_text(b, right));
    compare_button("Align");
    alignment_add("2", "3");
    compare_button("Apply");
    CHECK(c->alignment.count == 1);
    compare_button("Align");
    compare_button("Clear All");
    compare_button("Apply");
    CHECK(!c->alignment.count && c->result.changes == 2);
    compare_button("Align");
    alignment_add("2", "3");
    compare_button("Apply");
    compare_button("Swap");
    CHECK(!c->alignment.count && !c->current && c->serial[0] == b);
    compare_button("Align");
    alignment_add("3", "2");
    opening_click("Compare Files", c->generation, "Apply");
    CHECK(c->align_pending && ec_doc_insert(&shown()->doc, 0, "!", 1));
    run(5);
    CHECK(!c->align_open && !c->alignment.count && c->notice && strstr(c->notice, "cleared"));
    compare_button("Close");
    if (!rec_document("short.txt", "one\nlast", &a) || !rec_document("long.txt", "one\nother\nsuffix\n", &b)) goto cleanup;
    run(4);
    run_keyed(EC_FILE_SVN_COMPARE_FILES);
    run(5);
    compare_button("Align");
    alignment_add("2", "2");
    compare_button("Apply");
    CHECK(c->result.changes == 2);
    compare_button("Copy to Right");
    CHECK(compare_text(b, "one\nlast\nsuffix\n"));
cleanup:
    if (c->rules_open || c->align_open) compare_button("Cancel");
    if (c->open) compare_button("Close");
    unbind_key();
    clip_advanced_close(b);
    clip_advanced_close(a);
    CHECK(app.count == count);
}
