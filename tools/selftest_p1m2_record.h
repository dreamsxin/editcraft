/* The fourth batch B: Tools > Record. Record Keystrokes takes down the keys and
 * the text the input hook sees; the key that ends the recording is not among
 * them, and a letter pressed on its own is not either (its text is). Playback
 * feeds them in again: into the editor, and into a dialog the recording opened.
 * Playback Multiple asks for a count and can stop at the end of the file. The
 * recording is kept in a text file (*.mac) by Export and brought back by
 * Import; EditPlus' own files are not in that format. */

static const char rec_hand[] = "; a comment, as a hand-written file may have\r\n\r\nversion 1\r\nkey Ctrl+Home\r\ntext hi\r\nkey End\r\n";
static const char rec_foreign[] = "EditPlus keystroke recording\r\n";
static const char rec_bad[] = "version 1\nkey Nope\n";
static const char rec_spaced[] = "\n\nversion 1\n\n\r\nkey End\r\ntext\r\n";
static const char rec_tricky[] = "a\\b\tc\nd\x01\"q\" 中文 \x7f";

/* a text typed as the keyboard types it: one text event for each character */
static void type_chars(const char *text) {
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        size_t n = *p < 0x80 ? 1 : *p < 0xE0 ? 2 : *p < 0xF0 ? 3 : 4, i;
        char one[5];
        for (i = 0; i < n && p[i]; i++) one[i] = (char)p[i];
        one[i] = 0;
        cui_input_text(ui, one);
        p += i;
    }
    run(1);
}

/* the event `at` of the recording is this one */
static bool rec_is(size_t at, int kind, int key, int mods, const char *text) {
    const ec_rec_event *e = at < app.record.n ? &app.record.event[at] : NULL;
    bool ok;
    if (!e) { fprintf(stderr, "     the recording has %lu events, not one at %lu\n", (unsigned long)app.record.n, (unsigned long)at); return false; }
    if (kind == EC_REC_TEXT) ok = e->kind == kind && e->text && strcmp(e->text, text) == 0;
    else ok = e->kind == kind && e->key == key && e->mods == mods;
    if (!ok) fprintf(stderr, "     event %lu is %s, not the one wanted\n", (unsigned long)at,
                     e->kind == EC_REC_TEXT ? (e->text ? e->text : "(no text)") : cui_key_name((cui_key)e->key));
    return ok;
}

/* lets the playback go on until it is over */
static bool rec_wait(void) {
    int frames = 0;
    while (app.record.playing && frames < 3000) { run(1); frames++; }
    if (app.record.playing) fprintf(stderr, "     the playback is still going after %d frames\n", frames);
    return !app.record.playing;
}

/* a document for the recording tests: the one of the tests before is closed without saving */
static bool rec_document(const char *name, const char *text, uint64_t *serial) {
    if (*serial) clip_advanced_close(*serial);
    *serial = 0;
    if (!ec_app_open_text(&app, name, text, strlen(text))) { CHECK(false); return false; }
    *serial = shown()->serial;
    CHECK(text_is(text));
    return true;
}

static void test_recording(void) {
    static const char lines[] = "alpha\nbravo\ncharlie\n";
    static const char four[] = "one\ntwo\nthree\nfour\n";
    static const char typed[] = "helloalpha\n>bravo\ncharlie\n";
    char path[1200], exported[1200], want[2048], line[400];
    char *got = NULL;
    size_t len = 0;
    ec_record copy;
    ec_document *d;
    uint64_t serial = 0;
    int active = app.active, fed;
    bool (*was_pick)(ec_app *, bool, char *, size_t) = app.pick_recording;
    bool (*was_file_pick)(ec_app *, bool, char *, size_t) = app.pick_file;
    cui_input_event ev;
    if (!rec_document("rec.txt", lines, &serial)) return;
    d = shown();
    CHECK(!app.record.on && app.record.n == 0);

    /* nothing recorded: playback has nothing to play */
    run_keyed(EC_TOOLS_RECORD_PLAYBACK);
    CHECK(!app.record.playing && status_has("No keystrokes have been recorded."));

    /* Record Keystrokes: the key that begins it and the key that ends it are not recorded */
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    CHECK(app.record.on && app.record.n == 0 && status_has("Recording keystrokes."));
    run(2);
    shot("102-recording");                           /* REC in the status bar while a recording goes on */
    type_chars("hello");
    CHECK(app.record.n == 5 && app.record.bytes == 5);   /* five texts, and no key for the letters: the hook did not take them */
    for (int i = 0; i < 5; i++) { char one[2] = { "hello"[i], 0 }; CHECK(rec_is((size_t)i, EC_REC_TEXT, 0, 0, one)); }
    key(CUI_KEY_END, 0);
    CHECK(rec_is(5, EC_REC_KEY, CUI_KEY_END, 0, NULL));
    /* a dialog: its key, the keys its field takes (the hook leaves them to the interface), and its text */
    key(CUI_KEY_G, CUI_MOD_CTRL);
    CHECK(rec_is(6, EC_REC_KEY, CUI_KEY_G, CUI_MOD_CTRL, NULL) && app.doc_options.go_line_open);
    run(2);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_BACKSPACE, 0);
    CHECK(rec_is(7, EC_REC_KEY, CUI_KEY_A, CUI_MOD_CTRL, NULL) && rec_is(8, EC_REC_KEY, CUI_KEY_BACKSPACE, 0, NULL));
    type_chars("2");
    CHECK(rec_is(9, EC_REC_TEXT, 0, 0, "2"));
    key(CUI_KEY_ENTER, 0);
    CHECK(rec_is(10, EC_REC_KEY, CUI_KEY_ENTER, 0, NULL) && !app.doc_options.go_line_open);
    CHECK(ec_view_caret_line(&d->view) == 1);
    key(CUI_KEY_HOME, 0);
    type_chars(">");
    CHECK(rec_is(11, EC_REC_KEY, CUI_KEY_HOME, 0, NULL) && rec_is(12, EC_REC_TEXT, 0, 0, ">") && app.record.n == 13);
    CHECK(text_is(typed));
    run(2);
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    CHECK(!app.record.on && app.record.n == 13 && strcmp(app.status, "Recording stopped: 13 keystrokes.") == 0);

    /* View Recording: one line for each */
    ec_record_describe(&app, &app.record.event[0], line, sizeof line);
    CHECK(strcmp(line, "Type \"h\"") == 0);
    ec_record_describe(&app, &app.record.event[5], line, sizeof line);
    CHECK(strcmp(line, "End") == 0);
    ec_record_describe(&app, &app.record.event[6], line, sizeof line);
    CHECK(strcmp(line, "Ctrl+G   Go to Line/Offset") == 0);
    run_keyed(EC_TOOLS_RECORD_VIEW);
    CHECK(app.record.view);
    run(3);
    shot("103-view-recording");
    opening_click("View Recording", app.record.generation, "Close");
    CHECK(!app.record.view);

    /* Playback Recording (Alt+1): the same keys and text again, into the same text, give the same result */
    if (!rec_document("rec.txt", lines, &serial)) return;
    d = shown();
    key(CUI_KEY_1, CUI_MOD_ALT);
    CHECK(app.record.playing && strcmp(app.status, "Playing the recording.") == 0);
    CHECK(rec_wait());
    CHECK(strcmp(app.status, "Played the recording.") == 0);
    snprintf(want, sizeof want, "%s", typed);
    CHECK(text_is(want));
    CHECK(d->view.caret == (size_t)(strstr(want, ">bravo") - want) + 1);

    /* the user's own input stops it: what went in before stays, the rest never comes. The stop comes at once:
     * a frame later the next key would open the dialog the recording began with */
    if (!rec_document("rec.txt", lines, &serial)) return;
    d = shown();
    key(CUI_KEY_1, CUI_MOD_ALT);
    CHECK(app.record.playing);
    CHECK(text_is("helloalpha\nbravo\ncharlie\n"));
    key(CUI_KEY_ESCAPE, 0);
    CHECK(!app.record.playing && strcmp(app.status, "The playback was stopped.") == 0);
    run(30);
    CHECK(text_is("helloalpha\nbravo\ncharlie\n"));
    /* Alt+2 to Alt+0 play back as well */
    key(CUI_KEY_5, CUI_MOD_ALT);
    CHECK(app.record.playing);
    key(CUI_KEY_ESCAPE, 0);
    CHECK(!app.record.playing);
    key(CUI_KEY_0, CUI_MOD_ALT);
    CHECK(app.record.playing && strcmp(app.status, "Playing the recording.") == 0);
    key(CUI_KEY_ESCAPE, 0);
    CHECK(!app.record.playing);

    /* a recording to play back several times: Home, a letter, Down */
    if (!rec_document("multi.txt", four, &serial)) return;
    d = shown();
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    key(CUI_KEY_HOME, 0);
    type_chars("x");
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    CHECK(!app.record.on && app.record.n == 3 && rec_is(0, EC_REC_KEY, CUI_KEY_HOME, 0, NULL) && rec_is(1, EC_REC_TEXT, 0, 0, "x") &&
          rec_is(2, EC_REC_KEY, CUI_KEY_DOWN, 0, NULL));
    CHECK(text_is("xone\ntwo\nthree\nfour\n"));

    /* Playback Multiple: the count, and its error */
    if (!rec_document("multi.txt", four, &serial)) return;
    d = shown();
    run_keyed(EC_TOOLS_RECORD_PLAYBACK_MULTIPLE);
    CHECK(app.record.ask);
    run(3);
    shot("104-playback-multiple");
    opening_field("Playback Multiple", app.record.generation, "repeat count", "0");
    opening_click("Playback Multiple", app.record.generation, "OK");
    run(4);
    CHECK(app.record.ask && !app.record.playing);
    snprintf(want, sizeof want, "The repeat count is a whole number from 1 to %d.", EC_RECORD_TIMES_MAX);
    CHECK(strcmp(app.record.error, want) == 0);
    opening_field("Playback Multiple", app.record.generation, "repeat count", "3");
    opening_click("Playback Multiple", app.record.generation, "OK");
    CHECK(!app.record.ask && app.record.playing && strcmp(app.status, "Playing the recording 3 times.") == 0);
    CHECK(rec_wait());
    CHECK(strcmp(app.status, "Played the recording 3 times.") == 0);
    CHECK(text_is("xone\nxtwo\nxthree\nfour\n") && app.record.passes == 3);
    /* Cancel plays nothing */
    run_keyed(EC_TOOLS_RECORD_PLAYBACK_MULTIPLE);
    CHECK(app.record.ask);
    run(3);
    opening_click("Playback Multiple", app.record.generation, "Cancel");
    CHECK(!app.record.ask && !app.record.playing);

    /* Stop at the end of file: the playback goes on while the caret is not at the end of the document */
    if (!rec_document("multi.txt", four, &serial)) return;
    d = shown();
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_DOWN, 0);
    CHECK(ec_view_caret_line(&d->view) == 2);
    run_keyed(EC_TOOLS_RECORD_PLAYBACK_MULTIPLE);
    CHECK(app.record.ask);
    run(3);
    opening_field("Playback Multiple", app.record.generation, "repeat count", "5");
    opening_tick("Playback Multiple", app.record.generation, "Stop at the end of file", false, 0);
    opening_click("Playback Multiple", app.record.generation, "OK");
    CHECK(app.record.playing && strcmp(app.status, "Playing the recording up to 5 times, stopping at the end of the file.") == 0);
    CHECK(rec_wait());
    CHECK(strcmp(app.status, "Stopped at the end of the file, after 2 times.") == 0);
    CHECK(text_is("one\ntwo\nxthree\nxfour\n"));
    /* the box stays as it was left; without it the count is what ends the playback */
    if (!rec_document("multi.txt", four, &serial)) return;
    d = shown();
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_DOWN, 0);
    run_keyed(EC_TOOLS_RECORD_PLAYBACK_MULTIPLE);
    CHECK(app.record.ask && app.record.until_end);
    run(3);
    opening_tick("Playback Multiple", app.record.generation, "Stop at the end of file", false, 0);   /* off again */
    opening_field("Playback Multiple", app.record.generation, "repeat count", "5");
    opening_click("Playback Multiple", app.record.generation, "OK");
    CHECK(app.record.playing && strcmp(app.status, "Playing the recording 5 times.") == 0);
    CHECK(rec_wait());
    CHECK(strcmp(app.status, "Played the recording 5 times.") == 0 && app.record.passes == 5);

    /* Export keeps the recording in a file that reads as it was written down */
    snprintf(exported, sizeof exported, "%s%crec.mac", config, EC_SEP);
    snprintf(path, sizeof path, "%s%chand.mac", config, EC_SEP);
    remove(exported);
    remove(path);
    snprintf(picked, sizeof picked, "%s", exported);
    app.pick_recording = on_pick_path;
    run_keyed(EC_TOOLS_RECORD_EXPORT);
    got = slurp(exported, &len);
    snprintf(want, sizeof want, "; EditCraft keystroke recording\nversion 1\nkey Home\ntext x\nkey Down\n");
    CHECK(got && strcmp(got, want) == 0);
    if (!got || strcmp(got, want) != 0) fprintf(stderr, "     the file holds:\n%s\n--- not:\n%s\n", got ? got : "(nothing)", want);
    free(got);
    got = NULL;
    snprintf(want, sizeof want, "Exported the recording (3 keystrokes) to %s", exported);
    CHECK(status_has(want));
    /* Export and Import ask through their own file dialog, and through the ordinary one where there is none of their own */
    app.pick_recording = NULL;
    app.pick_file = on_pick_path;
    run_keyed(EC_TOOLS_RECORD_IMPORT);              /* the file Export just wrote: the same recording again */
    CHECK(app.record.n == 3 && status_has("Imported a recording of 3 keystrokes."));
    app.pick_file = was_file_pick;

    /* a hand-written file: comments, empty lines, line ends of Windows */
    test_bytes(path, rec_hand, sizeof rec_hand - 1);
    snprintf(picked, sizeof picked, "%s", path);
    app.pick_recording = on_pick_path;
    run_keyed(EC_TOOLS_RECORD_IMPORT);
    CHECK(app.record.n == 3 && rec_is(0, EC_REC_KEY, CUI_KEY_HOME, CUI_MOD_CTRL, NULL) && rec_is(1, EC_REC_TEXT, 0, 0, "hi") &&
          rec_is(2, EC_REC_KEY, CUI_KEY_END, 0, NULL));
    if (!rec_document("rec.txt", lines, &serial)) return;
    d = shown();
    key(CUI_KEY_1, CUI_MOD_ALT);
    CHECK(rec_wait() && text_is("hialpha\nbravo\ncharlie\n") && d->view.caret == strlen("hialpha"));

    /* files that are no recording: what was recorded stays */
    test_bytes(path, rec_foreign, sizeof rec_foreign - 1);
    run_keyed(EC_TOOLS_RECORD_IMPORT);
    CHECK(app.record.n == 3 && status_has("EditPlus' own recording files cannot be read."));
    test_bytes(path, rec_bad, sizeof rec_bad - 1);
    run_keyed(EC_TOOLS_RECORD_IMPORT);
    CHECK(app.record.n == 3 && strcmp(app.status, "Line 2 of the file is not one a recording is made of.") == 0);
    test_bytes(path, rec_spaced, sizeof rec_spaced - 1);
    run_keyed(EC_TOOLS_RECORD_IMPORT);
    CHECK(app.record.n == 2 && rec_is(0, EC_REC_KEY, CUI_KEY_END, 0, NULL) && rec_is(1, EC_REC_TEXT, 0, 0, ""));
    snprintf(picked, sizeof picked, "%s%cnot-there.mac", config, EC_SEP);
    run_keyed(EC_TOOLS_RECORD_IMPORT);
    CHECK(app.record.n == 2 && status_has("The file could not be read"));
    snprintf(picked, sizeof picked, "%s", exported);   /* the recording of the file again */
    run_keyed(EC_TOOLS_RECORD_IMPORT);
    CHECK(app.record.n == 3);

    /* what the file keeps of a text: the backslash, the line break, the tab, the other control characters, and every other byte as it is */
    key(CUI_KEY_Q, CUI_MOD_CTRL);                    /* a recording with nothing in it: what follows is the whole of it */
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    memset(&ev, 0, sizeof ev);
    app.record.on = true;
    ev.kind = CUI_INPUT_TEXT;
    ev.text = rec_tricky;
    ec_record_take(&app, &ev, true);
    ev.kind = CUI_INPUT_KEY;
    ev.key = CUI_KEY_HOME;
    ev.down = true;
    ev.mods = CUI_MOD_CTRL | CUI_MOD_SHIFT;
    ec_record_take(&app, &ev, true);
    ev.key = CUI_KEY_A;
    ev.mods = 0;
    ec_record_take(&app, &ev, false);               /* a letter the hook left to the interface: what it typed is its record */
    ec_record_take(&app, &ev, true);                /* one the hook took */
    ev.mods = CUI_MOD_ALT;
    ec_record_take(&app, &ev, false);               /* with Alt it is a shortcut of something: recorded */
    ev.key = CUI_KEY_NONE;
    ec_record_take(&app, &ev, true);                /* a modifier on its own */
    app.record.on = false;
    CHECK(app.record.n == 4 && rec_is(0, EC_REC_TEXT, 0, 0, rec_tricky) && rec_is(1, EC_REC_KEY, CUI_KEY_HOME, CUI_MOD_CTRL | CUI_MOD_SHIFT, NULL) &&
          rec_is(2, EC_REC_KEY, CUI_KEY_A, 0, NULL) && rec_is(3, EC_REC_KEY, CUI_KEY_A, CUI_MOD_ALT, NULL));
    run_keyed(EC_TOOLS_RECORD_EXPORT);
    got = slurp(exported, &len);
    snprintf(want, sizeof want, "; EditCraft keystroke recording\nversion 1\ntext a\\\\b\\tc\\nd\\x01\"q\" 中文 \\x7F\nkey Ctrl+Shift+Home\nkey A\nkey Alt+A\n");
    CHECK(got && strcmp(got, want) == 0);
    if (!got || strcmp(got, want) != 0) fprintf(stderr, "     the file holds:\n%s\n--- not:\n%s\n", got ? got : "(nothing)", want);
    /* and back: every event as it was */
    memset(&copy, 0, sizeof copy);
    CHECK(got && ec_record_read(&copy, got, len, line, sizeof line));
    CHECK(copy.n == 4 && copy.event && copy.event[0].kind == EC_REC_TEXT && strcmp(copy.event[0].text, rec_tricky) == 0 &&
          copy.event[1].kind == EC_REC_KEY && copy.event[1].key == CUI_KEY_HOME && copy.event[1].mods == (CUI_MOD_CTRL | CUI_MOD_SHIFT) &&
          copy.event[2].key == CUI_KEY_A && copy.event[2].mods == 0 && copy.event[3].key == CUI_KEY_A && copy.event[3].mods == CUI_MOD_ALT);
    ec_record_discard(&copy);
    free(got);
    got = NULL;

    /* a text longer than what goes in in one frame: it comes in whole, over several frames */
    if (!rec_document("long.txt", "", &serial)) return;
    d = shown();
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    for (int i = 0; i < 250; i++) cui_input_text(ui, "ab");
    run(1);
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    CHECK(!app.record.on && app.record.n == 250);
    if (!rec_document("long.txt", "", &serial)) return;
    d = shown();
    fed = 0;
    key(CUI_KEY_1, CUI_MOD_ALT);
    while (app.record.playing && fed < 3000) { run(1); fed++; }
    CHECK(!app.record.playing && fed >= 4 && fed <= 40);   /* 200 bytes a frame make four of them, and the settling after */
    if (fed > 40) fprintf(stderr, "     the playback took %d frames\n", fed);
    snprintf(want, sizeof want, "ab");
    for (int i = 1; i < 250; i++) snprintf(want + strlen(want), sizeof want - strlen(want), "ab");
    CHECK(text_is(want));

    /* the key that ends a recording is the application's while a dialog has the keyboard */
    if (!rec_document("rec.txt", lines, &serial)) return;
    d = shown();
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    key(CUI_KEY_G, CUI_MOD_CTRL);
    CHECK(app.record.on && app.doc_options.go_line_open && app.record.n == 1);
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    CHECK(!app.record.on && app.doc_options.go_line_open && app.record.n == 1 && strcmp(app.status, "Recording stopped: 1 keystroke.") == 0);
    run(2);
    dialog_click("Go to Line/Offset", "Cancel");
    CHECK(!app.doc_options.go_line_open);
    run(2);                                          /* the frame the button was pressed in still counts as one with a dialog */
    CHECK(text_is(lines));

    /* a playback of what was recorded ends the recording going on, without a word */
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    key(CUI_KEY_G, 0);                               /* the letter key itself, as the keyboard delivers it before the text: the editor does not take it, and it is not recorded */
    key(CUI_KEY_G, CUI_MOD_SHIFT);
    CHECK(app.record.on && app.record.n == 0);
    type_chars("g");
    CHECK(app.record.on && app.record.n == 1);
    key(CUI_KEY_1, CUI_MOD_ALT);
    CHECK(!app.record.on && app.record.playing && strcmp(app.status, "Playing the recording.") == 0);
    CHECK(rec_wait() && text_is("ggalpha\nbravo\ncharlie\n"));
    /* and so does an import; one that fails leaves the recording going on */
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    type_chars("k");
    test_bytes(path, rec_foreign, sizeof rec_foreign - 1);   /* the file that is no recording */
    snprintf(picked, sizeof picked, "%s", path);
    run_keyed(EC_TOOLS_RECORD_IMPORT);
    CHECK(app.record.on && app.record.n == 2 && rec_is(1, EC_REC_KEY, CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT, NULL));   /* the key that ran Import was recorded too */
    snprintf(picked, sizeof picked, "%s", exported);
    run_keyed(EC_TOOLS_RECORD_IMPORT);
    CHECK(!app.record.on && app.record.n == 4);
    /* a recording with nothing in it, and nothing to export */
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    key(CUI_KEY_Q, CUI_MOD_CTRL);
    CHECK(!app.record.on && app.record.n == 0 && strcmp(app.status, "Recording stopped: nothing came in.") == 0);
    run_keyed(EC_TOOLS_RECORD_EXPORT);
    CHECK(status_has("Nothing has been recorded to export."));

    /* nothing is taken down while nothing is recorded; what was is let go of with the application */
    memset(&ev, 0, sizeof ev);
    {
        ec_app *other = calloc(1, sizeof *other);
        CHECK(other != NULL);
        if (other) {
            ec_app_init(other, config);
            ev.kind = CUI_INPUT_KEY;
            ev.key = CUI_KEY_HOME;
            ev.down = true;
            ec_record_take(other, &ev, true);
            CHECK(other->record.n == 0);
            ec_app_free(other);
            free(other);
        }
    }

    remove(exported);
    remove(path);
    app.pick_recording = was_pick;
    if (serial) clip_advanced_close(serial);
    unbind_key();
    if (app.count > 0) ec_app_activate(&app, active >= 0 && active < app.count ? active : app.count - 1);
    run(2);
}
