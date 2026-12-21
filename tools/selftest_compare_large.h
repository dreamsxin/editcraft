/* Files are real, but commands, cancellation and navigation all go through
 * the application input hook. Keep the modified exit fixture untouched. */
static bool large_finish(void) {
    ec_compare *c = &app.compare;
    for (int i = 0; i < 2000 && (c->mode == EC_COMPARE_RUNNING || c->mode == EC_COMPARE_START); i++) run(1);
    run(4);
    if (c->mode != EC_COMPARE_READY) fprintf(stderr, "large comparison: mode %d, %s\n", c->mode, c->error ? c->error : "no result");
    CHECK(c->mode == EC_COMPARE_READY && !c->error && c->large.done && c->large.progress == 1);
    return c->mode == EC_COMPARE_READY;
}

static bool large_fixture(const char *path, bool revised) {
    FILE *f = ec_host_open_write(path);
    if (!f) return false;
    for (int i = 1; i <= 80000; i++) {
        const char *value = revised && (i == 25 || i == 79990) ? "updated" : "stable";
        fprintf(f, "record %06d     status: %s     region: north\n", i, value);
    }
    return fclose(f) == 0;
}

static void test_compare_large(void) {
    ec_compare *c = &app.compare;
    int count = app.count;
    uint64_t original = shown()->serial, seq = shown()->doc.edit_seq;
    char *left = ec_path_join(config, "archive-original.txt"), *right = ec_path_join(config, "archive-revised.txt");
    char *other = ec_path_join(config, "archive-short.txt");
    uint64_t a = 0, b = 0;
    CHECK(left && right && other);
    if (!left || !right || !other) goto cleanup;
    CHECK(large_fixture(left, false) && large_fixture(right, true));
    key(CUI_KEY_D, CUI_MOD_CTRL | CUI_MOD_ALT);
    run(4);
    cui_input_file_drop(ui, (const char *const[]){left, right}, 2, 180, 240);
    run(5);
    CHECK(c->open && c->mode == EC_COMPARE_OFFER && c->error && !c->data.count && app.count == count);
    if (c->mode != EC_COMPARE_OFFER) goto cleanup;
    opening_click("Compare Files", c->generation, "Compare Read-Only");
    CHECK(c->mode == EC_COMPARE_START && !c->large.state);
    run(8);
    CHECK(c->mode == EC_COMPARE_RUNNING && !c->large.done && c->large.progress > 0 && c->large.progress < 1);
    if (c->mode != EC_COMPARE_RUNNING) goto cleanup;
    shot("139-large-progress");
    compare_button("Cancel");
    CHECK(c->mode == EC_COMPARE_STOPPED && !c->large.state && !c->large.data.hunks && !c->large.done);
    CHECK(!c->data.count && !c->undo_serial && app.count == count);
    compare_button("Compare Read-Only");
    if (!large_finish()) goto cleanup;
    CHECK(c->large.data.count == 2 && c->large.data.stats.approximate && !c->data.count);
    CHECK(c->large.data.stats.old_lines == 80000 && c->large.data.stats.new_lines == 80000);
    compare_button("Next");
    CHECK(c->current == 1 && !c->preview.offset);
    shot("140-large-preview");
    compare_button("Previous");
    CHECK(!c->current);
    cui_rect map = alignment_rect("compare map", false);
    cui_vec2 point;
    bool found = ec_compare_map_point(&c->large.data, 1, map, &point);
    CHECK(found);
    if (found) click(point.x, point.y);
    run(4);
    CHECK(c->current == 1 && !c->action && !c->undo_serial);
    compare_button("Files...");
    compare_button("Cancel");
    CHECK(c->open && c->mode == EC_COMPARE_READY && c->current == 1);
    test_fixture(other, "small\n");
    compare_disk_pick("Browse Right", other);
    CHECK(c->mode == EC_COMPARE_OFFER && !c->large.data.hunks);
    compare_button("Compare Read-Only");
    if (!large_finish()) goto cleanup;
    compare_button("Page Down");
    CHECK(c->preview.first > 0);
    compare_button("Page Up");
    CHECK(!c->preview.first);
    compare_button("Close");
    CHECK(!c->large.state && !c->large.data.hunks && !c->sources.disk[0]);

    /* A difference beyond the old 1,024-byte drawing limit must not be
     * classified as equal. Replacing either input invalidates the job. */
    char line[8193];
    memset(line, 'a', sizeof line - 1);
    line[sizeof line - 1] = 0;
    if (!rec_document("long-base.txt", line, &a)) goto cleanup;
    line[sizeof line - 2] = 'b';
    if (!rec_document("long-new.txt", line, &b)) goto cleanup;
    run(4);
    key(CUI_KEY_D, CUI_MOD_CTRL | CUI_MOD_ALT);
    run(5);
    CHECK(c->mode == EC_COMPARE_OFFER && c->error && strstr(c->error, "1,024"));
    compare_button("Compare Read-Only");
    if (!large_finish()) goto cleanup;
    CHECK(c->large.data.count == 1 && c->preview.offset > 0);
    shot("141-large-long-line");
    size_t pos = c->preview.offset;
    compare_button("Earlier");
    CHECK(c->preview.offset < pos);
    compare_button("Later");
    CHECK(c->preview.offset > 0);
    compare_disk_pick("Browse Left", left);
    compare_button("Compare Read-Only");
    CHECK(c->mode == EC_COMPARE_RUNNING);
    CHECK(ec_doc_insert(&shown()->doc, 0, "!", 1));
    run(4);
    CHECK(c->mode == EC_COMPARE_OFFER && !c->large.state && !c->large.data.count);
    compare_button("Compare Read-Only");
    key(CUI_KEY_ESCAPE, 0);
    run(4);
    CHECK(!c->open && !c->large.state && !c->large.data.hunks);
cleanup:
    if (c->open) { key(CUI_KEY_ESCAPE, 0); run(4); }
    clip_advanced_close(b);
    clip_advanced_close(a);
    if (left) ec_host_remove(left);
    if (right) ec_host_remove(right);
    if (other) ec_host_remove(other);
    free(left); free(right); free(other);
    CHECK(app.count == count && shown()->serial == original && shown()->doc.edit_seq == seq && shown()->doc.modified);
}
