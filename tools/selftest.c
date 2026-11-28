/* ec_selftest: the application without a window.
 *
 *   ec_selftest [directory for the pictures]
 *
 * Frames are built as the program builds them, with the same ec_app_frame.
 * Input is fed the way the platform feeds it (cui_input_key, cui_input_text,
 * cui_input_mouse_*), so the input hook, the command table, the editor and the
 * menus are the ones the program runs. What the document must have come to is
 * checked after each step, and pictures of the interface are written as PNG
 * files to be looked at. The exit code says whether a check failed. */
#include "app/app.h"
#include "app/host.h"

#include <cui/cui.h>
#include <cui/cui_render.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define EC_SEP '\\'
#include <direct.h>
#define EC_MKDIR(path) _mkdir(path)
#else
#define EC_SEP '/'
#include <sys/stat.h>
#define EC_MKDIR(path) mkdir(path, 0700)
#endif

#define EC_WIDTH 1100
#define EC_HEIGHT 720

static int checks, failed;
#define CHECK(condition) do { checks++; if (!(condition)) { failed++; \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static char pictures[1024];      /* where the pictures go; none when empty */
static char config[1024];        /* a configuration directory of this run */
static char file_path[1200];     /* the file the test saves to */
static char title[1024];
static char clipboard[8192];
static bool quit_called;

static void clip_set(void *user, const char *text) { (void)user; snprintf(clipboard, sizeof clipboard, "%s", text); }
static const char *clip_get(void *user) { (void)user; return clipboard; }

static void on_title(ec_app *a, const char *text) { (void)a; snprintf(title, sizeof title, "%s", text); }
static void on_quit(ec_app *a) { (void)a; quit_called = true; }

/* No file dialogs here: a document gets its name from the test. */
static bool on_pick(ec_app *a, bool saving, char *path, size_t cap) {
    (void)a;
    (void)saving;
    (void)cap;
    path[0] = 0;
    return false;
}

/* ---- driving the application ---- */
static cui_ctx *ui;
static cui_sw_renderer *renderer;
static ec_app app;

static void run(int frames) {
    for (int i = 0; i < frames; i++) {
        cui_begin_frame(ui, 1.0f / 60.0f);
        ec_app_frame(ui, &app);
        cui_end_frame(ui);
    }
}

static void key(cui_key k, int mods) {
    cui_input_key(ui, k, true, mods);
    cui_input_key(ui, k, false, mods);
    run(1);
}

static void type(const char *text) {
    cui_input_text(ui, text);
    run(1);
}

static void mouse(float x, float y, int frames) {
    cui_input_mouse_move(ui, x, y);
    run(frames);
}

static void button(cui_mouse_button which, bool down) {
    cui_input_mouse_button(ui, which, down);
    run(1);
}

static void click(float x, float y) {
    mouse(x, y, 1);
    button(CUI_MOUSE_LEFT, true);
    button(CUI_MOUSE_LEFT, false);
}

static ec_document *shown(void) { return app.active >= 0 && app.active < app.count ? &app.docs[app.active] : NULL; }

static char *text(void) {
    ec_document *d = shown();
    return d ? ec_doc_slice(&d->doc, 0, d->doc.len) : NULL;
}

static bool text_is(const char *want) {
    char *got = text();
    bool ok = got && strcmp(got, want) == 0;
    if (!ok) fprintf(stderr, "     the document holds \"%s\", not \"%s\"\n", got ? got : "(none)", want);
    free(got);
    return ok;
}

static void shot(const char *name) {
    char path[2048];
    const cui_draw_data *dd;
    unsigned char *px;
    int w, h;
    if (!pictures[0]) return;
    run(2);                                           /* let the layout catch up with the state */
    dd = cui_get_draw_data(ui);
    w = dd->width_px;
    h = dd->height_px;
    px = (unsigned char *)malloc((size_t)w * h * 4);
    if (!px) return;
    cui_sw_render(renderer, dd, px, w, h, w * 4, CUI_SW_RGBA);
    snprintf(path, sizeof path, "%s%c%s.png", pictures, EC_SEP, name);
    if (!cui_write_png(path, px, w, h, w * 4)) fprintf(stderr, "could not write %s\n", path);
    else printf("picture: %s\n", path);
    free(px);
}

static char *slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    long size;
    char *text;
    *len = 0;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    text = (char *)malloc((size_t)size + 1);
    if (text) { *len = fread(text, 1, (size_t)size, f); text[*len] = 0; }
    fclose(f);
    return text;
}

static const char *const sample =
    "/* EditCraft: a document for the self test */\n"
    "#include <stdio.h>\n"
    "\n"
    "static int sum(int *values, int count) {\n"
    "    int total = 0;\n"
    "    for (int i = 0; i < count; i++) total += values[i];\n"
    "    return total;\n"
    "}\n"
    "\n"
    "int main(void) {\n"
    "    int values[] = { 1, 2, 3, 4, 5 };\n"
    "    printf(\"%d\\n\", sum(values, 5));\n"
    "    return 0;\n"
    "}\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "A wide character takes two cells: \xe4\xb8\xad\xe6\x96\x87 \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "A long line, to show how the text goes on past the edge of the window: "
    "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua.\n";

/* ------------------------------------------------------------ the tests ---- */

/* Walk the rows [from, to) of a menu, into its submenus: the structure must
 * be closed, and every command it names must be in the command table. */
static void walk_rows(const ec_menu *menu, int from, int to, int *commands, int *submenus) {
    for (int i = from; i < to; ) {
        const ec_menu_row *row = &menu->rows[i];
        int next = ec_menu_row_end(menu, i);
        CHECK(next > i && next <= to);                                /* the walk goes on, and stays inside the menu */
        if (row->flags & EC_MF_SEP) CHECK(row->cmd == EC_CMD_NONE);
        else if (row->flags & EC_MF_SUB) {
            CHECK(row->label != NULL);
            CHECK(menu->rows[next - 1].flags & EC_MF_END);           /* the menu it opens ends where the walk says */
            (*submenus)++;
            walk_rows(menu, i + 1, next - 1, commands, submenus);
        } else {
            CHECK(row->cmd > EC_CMD_NONE && row->cmd < EC_CMD_COUNT);
            CHECK(ec_command_info(row->cmd)->label && *ec_command_info(row->cmd)->label);
            (*commands)++;
        }
        i = next;
    }
}

/* The menu tree is the EditPlus one: every menu is well formed, and every
 * command it names is in the command table with a label. */
static void test_menu_tree(void) {
    int commands = 0, submenus = 0, ready = 0;
    for (int m = 0; m < ec_menu_count; m++) {
        CHECK(ec_menus[m].title && ec_menus[m].count > 0);
        walk_rows(&ec_menus[m], 0, ec_menus[m].count, &commands, &submenus);
    }
    CHECK(ec_menu_count == 9);                                      /* File, Edit, View, Search, Document, Project, Tools, Window, Help */
    CHECK(commands > 250 && submenus > 25);
    for (int cmd = EC_CMD_NONE + 1; cmd < EC_CMD_COUNT; cmd++) if (ec_command_info(cmd)->ready) ready++;
    CHECK(ready > 80);                                              /* what this build can run already */
    printf("menu tree: %d menus, %d commands, %d submenus; %d commands ready in this build\n", ec_menu_count, commands, submenus, ready);
}

/* The keys EditPlus gives its commands, as cui_key names spell them: found
 * through the table, with exactly those modifiers. */
static void test_shortcuts(void) {
    static const struct { const char *key; int cmd; } keys[] = {
        { "Ctrl+N", EC_FILE_NEW_TEXT }, { "Ctrl+O", EC_FILE_OPEN }, { "Ctrl+S", EC_FILE_SAVE }, { "Ctrl+F4", EC_FILE_CLOSE },
        { "Alt+F4", EC_FILE_EXIT }, { "Ctrl+Shift+S", EC_FILE_FTP_UPLOAD }, { "Alt+Backspace", EC_EDIT_UNDO },
        { "Ctrl+W", EC_EDIT_SELECT_WORD }, { "Ctrl+R", EC_EDIT_SELECT_LINE }, { "Ctrl+A", EC_EDIT_SELECT_ALL },
        { "Alt+C", EC_EDIT_COLUMN_SELECT }, { "Alt+Shift+Delete", EC_EDIT_DELETE_LINE }, { "Ctrl+Backspace", EC_EDIT_DELETE_WORD_BACK },
        { "Ctrl+K", EC_EDIT_INVERT_CASE }, { "Ctrl+-", EC_EDIT_DUPLICATE_CHAR }, { "Ctrl+=", EC_EDIT_DUPLICATE_SELECTION },
        { "Alt+Shift+Up", EC_EDIT_MOVE_UP }, { "Alt+Shift+Down", EC_EDIT_MOVE_DOWN }, { "F2", EC_EDIT_SUGGEST_DOCUMENT },
        { "Ctrl+D", EC_EDIT_DATE }, { "Ctrl+Shift+P", EC_EDIT_STRIP_HTML }, { "Ctrl+J", EC_EDIT_DUPLICATE_LINE }, { "Ctrl+T", EC_EDIT_TRANSPOSE },
        { "Alt+Shift+1", EC_VIEW_CLIPTEXT_WINDOW }, { "Alt+Shift+3", EC_VIEW_DIRECTORY_WINDOW }, { "Alt+Shift+Num +", EC_VIEW_FONT_LARGER },
        { "Alt+Shift+Num -", EC_VIEW_FONT_SMALLER }, { "Alt+Shift+R", EC_VIEW_RULER }, { "Ctrl+Shift+L", EC_VIEW_LINE_NUMBER },
        { "Ctrl+Num -", EC_VIEW_FOLDING_COLLAPSE }, { "Ctrl+Num +", EC_VIEW_FOLDING_EXPAND }, { "Ctrl+Num *", EC_VIEW_FOLDING_TOGGLE },
        { "Ctrl+Shift+Num -", EC_VIEW_FOLDING_COLLAPSE_LEVEL }, { "Ctrl+Alt+Num +", EC_VIEW_FOLDING_EXPAND_ALL },
        { "Alt+Shift+0", EC_VIEW_FULL_SCREEN }, { "Ctrl+B", EC_VIEW_IN_BROWSER },
        { "Ctrl+F", EC_SEARCH_FIND }, { "Ctrl+H", EC_SEARCH_REPLACE }, { "F3", EC_SEARCH_FIND_NEXT }, { "Shift+F3", EC_SEARCH_FIND_PREVIOUS },
        { "Ctrl+Shift+F", EC_SEARCH_FIND_IN_FILES }, { "Ctrl+G", EC_SEARCH_GO_LINE }, { "F8", EC_SEARCH_GO_URL },
        { "Alt+,", EC_SEARCH_GO_BACK }, { "Alt+.", EC_SEARCH_GO_FORWARD }, { "F9", EC_SEARCH_MARKER_TOGGLE }, { "F4", EC_SEARCH_MARKER_NEXT },
        { "Ctrl+]", EC_SEARCH_MATCH_BRACE }, { "Ctrl+Shift+]", EC_SEARCH_SELECT_BRACE }, { "Ctrl+[", EC_SEARCH_MATCH_TAG },
        { "Ctrl+Shift+[", EC_SEARCH_SELECT_TAG }, { "Alt+F11", EC_SEARCH_NEXT_FUNCTION }, { "Alt+Shift+F11", EC_SEARCH_PREV_FUNCTION },
        { "Ctrl+Shift+W", EC_DOC_WORD_WRAP }, { "Ctrl+Q", EC_TOOLS_RECORD }, { "Alt+1", EC_TOOLS_RECORD_PLAYBACK }, { "Ctrl+1", EC_TOOLS_USER_TOOLS },
        { "Ctrl+Tab", EC_WINDOW_NEXT }, { "Ctrl+Shift+Tab", EC_WINDOW_PREV }, { "F12", EC_WINDOW_LAST_VISITED },
        { "F6", EC_WINDOW_NEXT_PANE }, { "F11", EC_WINDOW_LIST }, { "Shift+F1", EC_HELP_CONTEXT },
    };
    int bound = 0;
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        int mods, key;
        if (!ec_command_parse_key(keys[i].key, &mods, &key)) { fprintf(stderr, "     the key \"%s\" is not one CUI knows\n", keys[i].key); CHECK(false); continue; }
        if (ec_command_lookup(mods, key) != keys[i].cmd) {
            fprintf(stderr, "     \"%s\" gives %d (%s), not %d (%s)\n", keys[i].key, ec_command_lookup(mods, key),
                    ec_command_info(ec_command_lookup(mods, key))->label, keys[i].cmd, ec_command_info(keys[i].cmd)->label);
            CHECK(false);
        }
        bound++;
    }
    CHECK(bound == (int)(sizeof keys / sizeof keys[0]));
    /* the decisions of docs/02 section 7 */
    CHECK(ec_command_lookup(0, CUI_KEY_F10) == EC_CMD_NONE);                  /* F10 is the menu bar's, as in Windows; Match Tag has no key */
    CHECK(ec_command_lookup(CUI_MOD_CTRL, CUI_KEY_J) != EC_CMD_NONE && ec_command_lookup(CUI_MOD_CTRL, CUI_KEY_KP_SUBTRACT) != EC_CMD_NONE);
    /* the keys of one modifier set never name two commands: the table keeps the first */
    {
        int seen = 0;
        for (int cmd = EC_CMD_NONE + 1; cmd < EC_CMD_COUNT; cmd++) {
            const char *k = ec_command_key(cmd);
            int mods, key;
            if (!*k) continue;
            seen++;
            ec_command_parse_key(k, &mods, &key);
            if (ec_command_lookup(mods, key) != cmd) { fprintf(stderr, "     \"%s\" of %s is taken by %s\n", k, ec_command_info(cmd)->label, ec_command_info(ec_command_lookup(mods, key))->label); CHECK(false); }
        }
        printf("shortcuts: %d commands have a default key\n", seen);
    }
}

static void test_start(void) {
    ec_app_init(&app, config);
    {                                   /* the syntax files: next to this program, as for the real one */
        char *exe = ec_host_exe_dir();
        ec_file_types_init(config, exe);
        free(exe);
    }
    app.pick_file = on_pick;
    app.set_title = on_title;
    app.quit = on_quit;
    quit_called = false;
    title[0] = 0;
    run(2);
    CHECK(app.count == 0 && app.active == -1);            /* nothing is open */
    shot("01-no-document");
    CHECK(ec_app_new(&app) == 0);
    run(4);
    CHECK(app.count == 1 && app.active == 0);
    CHECK(app.editor_focused);                            /* the editor has the keyboard */
    CHECK(strcmp(title, "Untitled 1 - EditCraft") == 0);
}

static void test_typing(void) {
    type("hello world");
    CHECK(text_is("hello world"));
    CHECK(shown()->doc.modified && strcmp(title, "Untitled 1 * - EditCraft") == 0);
    key(CUI_KEY_ENTER, 0);
    CHECK(app.docs[0].doc.len == strlen("hello world") + ec_eol_len(app.docs[0].doc.eol));
    type("second line");
    key(CUI_KEY_HOME, 0);
    CHECK(shown()->view.caret == strlen("hello world") + ec_eol_len(app.docs[0].doc.eol));   /* the start of the line */
    key(CUI_KEY_END, 0);
    type("!");
    key(CUI_KEY_UP, 0);                                    /* to the end of the first line */
    CHECK(shown()->view.caret == strlen("hello world"));
    key(CUI_KEY_END, CUI_MOD_CTRL);                        /* and back to the end of the text */
    type("?");
    shot("02-typed");

    /* Undo and redo. Four steps: "hello world" with its break (Enter ends a
     * step), "second line", and then "!" and "?", each typed after the caret moved. */
    {
        char full[80], one[80], none[80], first[80];
        const char *eol = ec_eol_bytes(app.docs[0].doc.eol);
        snprintf(full, sizeof full, "hello world%ssecond line!?", eol);
        snprintf(one, sizeof one, "hello world%ssecond line!", eol);
        snprintf(none, sizeof none, "hello world%ssecond line", eol);
        snprintf(first, sizeof first, "hello world%s", eol);
        CHECK(text_is(full));
        key(CUI_KEY_Z, CUI_MOD_CTRL);                      /* the "?" */
        CHECK(text_is(one));
        key(CUI_KEY_Y, CUI_MOD_CTRL);
        CHECK(text_is(full));
        key(CUI_KEY_Z, CUI_MOD_CTRL);                      /* the "?" again */
        CHECK(text_is(one));
        key(CUI_KEY_Z, CUI_MOD_CTRL);                      /* the "!" */
        CHECK(text_is(none));
        key(CUI_KEY_Z, CUI_MOD_CTRL);                      /* "second line" */
        CHECK(text_is(first));
        key(CUI_KEY_Z, CUI_MOD_CTRL);                      /* "hello world" and its break */
        CHECK(text_is(""));
        key(CUI_KEY_Z, CUI_MOD_CTRL);                      /* nothing left: the text stays */
        CHECK(text_is(""));
        key(CUI_KEY_Y, CUI_MOD_CTRL);
        CHECK(text_is(first));
        key(CUI_KEY_Y, CUI_MOD_CTRL);
        CHECK(text_is(none));
        key(CUI_KEY_Y, CUI_MOD_CTRL);
        CHECK(text_is(one));
        key(CUI_KEY_Y, CUI_MOD_CTRL);
        CHECK(text_is(full));
        key(CUI_KEY_Z, CUI_MOD_CTRL);
        CHECK(text_is(one));
    }

    /* a clean document for the Tab: everything selected, then deleted */
    key(CUI_KEY_A, CUI_MOD_CTRL);
    CHECK(ec_view_has_sel(&shown()->view));
    key(CUI_KEY_DELETE, 0);
    CHECK(text_is("") && shown()->view.caret == 0);
    key(CUI_KEY_TAB, 0);
    CHECK(text_is("    "));
    key(CUI_KEY_TAB, CUI_MOD_SHIFT);
    CHECK(text_is(""));
    shot("03-undo");

    /* the clipboard: cut, then paste twice */
    type("cut me");
    key(CUI_KEY_A, CUI_MOD_CTRL);                        /* Select All */
    CHECK(ec_view_has_sel(&shown()->view));
    key(CUI_KEY_X, CUI_MOD_CTRL);                        /* Cut */
    CHECK(text_is("") && strcmp(clipboard, "cut me") == 0);
    key(CUI_KEY_V, CUI_MOD_CTRL);
    key(CUI_KEY_V, CUI_MOD_CTRL);
    CHECK(text_is("cut mecut me"));
    shot("03-clipboard");
}

static void test_commands(void) {
    size_t lines;
    int count = app.count;
    ec_app_open_text(&app, NULL, sample, strlen(sample));
    run(3);
    CHECK(app.count == count + 1 && app.active == count);   /* a second document, shown */
    CHECK(app.docs[app.active].doc.modified == false);
    CHECK(app.docs[app.active].doc.name == NULL && strcmp(app.docs[0].doc.name, "Untitled 1") == 0);   /* the new one has no name yet; the first keeps its */
    lines = ec_doc_line_count(&shown()->doc);
    key(CUI_KEY_J, CUI_MOD_CTRL);                        /* Duplicate Line */
    CHECK(ec_doc_line_count(&shown()->doc) == lines + 1);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(ec_doc_line_count(&shown()->doc) == lines);
    shot("04-document");

    /* Edit > Format and Convert over the selection: here the whole document */
    key(CUI_KEY_A, CUI_MOD_CTRL);
    CHECK(ec_app_run(&app, EC_EDIT_UPPER));
    CHECK(strstr(text(), "INT MAIN(VOID)") != NULL);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    CHECK(ec_app_run(&app, EC_EDIT_LOWER));
    CHECK(strstr(text(), "int main(void)") != NULL);
    CHECK(ec_doc_can_undo(&shown()->doc));
    CHECK(!ec_app_run(&app, EC_EDIT_TRIM_TRAILING));  /* nothing to trim in this document: no step is made */

    /* Line breaks and encoding: Document > File Format, File Encoding */
    CHECK(app.docs[app.active].doc.eol == EC_EOL_LF);
    CHECK(ec_app_run(&app, EC_DOC_EOL_PC) && app.docs[app.active].doc.eol == EC_EOL_CRLF);
    CHECK(ec_app_run(&app, EC_DOC_EOL_UNIX) && app.docs[app.active].doc.eol == EC_EOL_LF);
    CHECK(ec_app_run(&app, EC_DOC_ENC_UTF8_BOM) && app.docs[app.active].doc.enc == EC_ENC_UTF8_BOM);

    /* Document > Set Read-Only: typing changes nothing */
    CHECK(ec_app_run(&app, EC_DOC_READ_ONLY) && shown()->doc.read_only);
    type("no");
    CHECK(strncmp(text(), "no", 2) != 0);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(ec_app_run(&app, EC_DOC_READ_ONLY) && !shown()->doc.read_only);

    /* View: the line numbers, the ruler, the tabs and the font */
    CHECK(app.show_line_numbers && app.show_ruler == false);
    CHECK(ec_app_run(&app, EC_VIEW_RULER) && app.show_ruler);
    shot("05-ruler");
    CHECK(ec_app_run(&app, EC_VIEW_RULER) && !app.show_ruler);
    CHECK(ec_app_run(&app, EC_VIEW_LINE_NUMBER) && !app.show_line_numbers);
    shot("06-no-line-numbers");
    CHECK(ec_app_run(&app, EC_VIEW_LINE_NUMBER) && app.show_line_numbers);
    {
        float size = app.font_size;
        key(CUI_KEY_KP_ADD, CUI_MOD_ALT | CUI_MOD_SHIFT);  /* Larger Font Size: Alt+Shift+Num + */
        CHECK(app.font_size > size);
        key(CUI_KEY_KP_SUBTRACT, CUI_MOD_ALT | CUI_MOD_SHIFT);
        CHECK(app.font_size == size);
        key(CUI_KEY_KP_SUBTRACT, CUI_MOD_ALT | CUI_MOD_SHIFT);
        CHECK(app.font_size < size);
        key(CUI_KEY_KP_ADD, CUI_MOD_ALT | CUI_MOD_SHIFT);
    }

    /* a command that is not in this build says so and does nothing */
    CHECK(!ec_app_run(&app, EC_SEARCH_WEB));
    CHECK(strstr(app.status, "not in this build") != NULL);
}

static void test_windows(void) {
    int second = app.active;
    int count = app.count;
    key(CUI_KEY_N, CUI_MOD_CTRL);                        /* File > New */
    CHECK(app.count == count + 1 && app.active == count);
    type("third");
    CHECK(text_is("third"));
    key(CUI_KEY_TAB, CUI_MOD_CTRL);                      /* Window > Next: the first document */
    CHECK(app.active == 0);
    key(CUI_KEY_TAB, CUI_MOD_CTRL | CUI_MOD_SHIFT);      /* Window > Previous: the last one */
    CHECK(app.active == count);
    key(CUI_KEY_F12, 0);                                 /* Window > Last Visited: the one shown before that */
    CHECK(app.active == 0);
    key(CUI_KEY_F12, 0);
    CHECK(app.active == count);
    CHECK(ec_app_run(&app, EC_WINDOW_1) && app.active == 0);
    CHECK(ec_app_run(&app, EC_WINDOW_2) && app.active == second);
    shot("07-three-documents");
}

static void test_files(void) {
    FILE *f;
    char *saved;
    size_t len;
    /* the first document is shown, given a name by the test, and saved with Ctrl+S */
    ec_app_activate(&app, 0);
    run(1);
    CHECK(app.active == 0);
    snprintf(file_path, sizeof file_path, "%s%csaved.txt", config, EC_SEP);
    remove(file_path);
    CHECK(ec_doc_set_path(&app.docs[0].doc, file_path));
    app.docs[0].doc.enc = EC_ENC_UTF8;
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_DELETE, 0);
    type("saved by the self test");
    CHECK(app.docs[0].doc.modified);
    key(CUI_KEY_S, CUI_MOD_CTRL);                        /* File > Save */
    CHECK(!app.docs[0].doc.modified);
    saved = slurp(file_path, &len);
    CHECK(saved && strcmp(saved, "saved by the self test") == 0);
    free(saved);
    CHECK(app.recent_count >= 1 && strcmp(app.recent[0], file_path) == 0);
    CHECK(strncmp(title, "saved.txt", 9) == 0);

    /* the file on disk changes, and File > Reload brings the change in */
    f = fopen(file_path, "wb");
    CHECK(f != NULL);
    if (f) { fputs("changed on disk", f); fclose(f); }
    CHECK(ec_app_run(&app, EC_DOC_RELOAD));
    CHECK(text_is("changed on disk") && !shown()->doc.modified);

    /* File > Copy Name */
    ec_app_run(&app, EC_FILE_COPY_NAME);
    CHECK(strcmp(clipboard, file_path) == 0);

    /* File > Close of a document with changes: the question comes; "don't save" closes it */
    type("!");
    {
        int count = app.count;
        key(CUI_KEY_F4, CUI_MOD_CTRL);                  /* Close */
        CHECK(app.ask == EC_ASK_CLOSE && app.dialog_open);
        shot("08-save-changes");
        ec_app_answer(&app, 2);
        run(2);                                         /* the dialog is gone: the keyboard is the editor's again */
        CHECK(app.count == count - 1 && app.ask == EC_ASK_NONE);
    }
}

static void test_session(void) {
    ec_app again;
    size_t len;
    char *saved;
    int count = app.count;
    /* a document with changes that has no name, and one with a name */
    CHECK(!shown()->doc.read_only);
    type("unsaved");
    CHECK(shown()->doc.modified && strstr(text(), "unsaved") != NULL);
    CHECK(ec_session_save(&app));
    saved = slurp(file_path, &len);
    (void)saved;
    free(saved);

    ec_app_init(&again, config);
    again.pick_file = on_pick;
    again.set_title = on_title;
    CHECK(ec_session_load(&again));
    CHECK(again.count == count);
    CHECK(again.active == app.active);
    {
        /* the document that had changes is back with its text, marked as changed */
        bool found = false;
        for (int i = 0; i < again.count; i++) {
            char *t = ec_doc_slice(&again.docs[i].doc, 0, again.docs[i].doc.len);
            if (t && strstr(t, "unsaved")) found = again.docs[i].doc.modified;
            free(t);
        }
        CHECK(found);
    }
    ec_app_free(&again);
}

/* The menus by the pointer. The places are in points of the 1100 by 720
 * window, read off the pictures (10, 11, 12). */
#define EC_MENU_FILE_X 26
#define EC_MENU_FILE_Y 18

/* The commands new in this milestone, end to end: markers with their keys,
 * Split Lines, Base64 over a selection, Char Code and the line comment of a
 * C file. */
static void at(size_t pos) { ec_view_select(&shown()->view, pos, pos); run(1); }

static void test_new_commands(void) {
    /* markers: F9 sets one at the caret's line, F4 walks between them */
    ec_app_activate(&app, 0);
    run(1);
    CHECK(app.active == 0);
    key(CUI_KEY_A, CUI_MOD_CTRL);                     /* everything out */
    key(CUI_KEY_DELETE, 0);
    type("alpha\nbeta\ngamma");
    at(0);
    key(CUI_KEY_F9, 0);                               /* Search > Toggle Marker */
    CHECK(ec_doc_marker_count(&shown()->doc) == 1 && ec_doc_marker_has(&shown()->doc, 0));
    at(6);                                            /* line 1 */
    key(CUI_KEY_F4, 0);                               /* Search > Next Marker: none after line 1 */
    CHECK(shown()->view.caret == 6);
    at(0);
    key(CUI_KEY_F9, 0);                               /* it was set: toggle takes it away */
    CHECK(ec_doc_marker_count(&shown()->doc) == 0);
    key(CUI_KEY_F9, 0);
    CHECK(ec_doc_marker_count(&shown()->doc) == 1);
    shot("13-marker");
    /* Split Lines: a line longer than the format column (80) breaks at the
     * last blank before it */
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_DELETE, 0);
    type("take this line and break it in two halves because the format column of the application is eighty columns wide");
    at(0);
    key(CUI_KEY_K, CUI_MOD_CTRL | CUI_MOD_SHIFT);     /* Edit > Format > Split Lines */
    CHECK(strchr(text(), '\n') != NULL && ec_doc_line_count(&shown()->doc) >= 2);
    CHECK(ec_view_undo(&shown()->view));
    /* Base64 over a selection */
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_DELETE, 0);
    type("hi!");
    ec_view_select(&shown()->view, 0, shown()->doc.len);
    CHECK(ec_app_run(&app, EC_EDIT_BASE64_ENCODE) && strstr(text(), "aGkh") != NULL);
    CHECK(ec_app_run(&app, EC_EDIT_BASE64_DECODE) && strstr(text(), "hi!") != NULL);
    /* Char Code: the status bar tells the code of the character at the caret */
    at(0);
    CHECK(ec_app_run(&app, EC_EDIT_CHAR_CODE));
    CHECK(strstr(app.status, "U+0068") != NULL);      /* 'h' */
    /* the line comment of a C file: the .c type says "//" */
    key(CUI_KEY_N, CUI_MOD_CTRL);
    type("int x;");
    CHECK(ec_app_comment_prefix(shown()) != NULL && strcmp(ec_app_comment_prefix(shown()), "//") == 0);
    CHECK(ec_app_run(&app, EC_EDIT_LINE_COMMENT) && strstr(text(), "//int x;") != NULL);
    CHECK(ec_app_run(&app, EC_EDIT_LINE_UNCOMMENT) && strstr(text(), "int x;") != NULL);
    shot("14-new-commands");
}

/* The syntax: a file is coloured by the syntax file of its type, read from
 * next to the program; Line Comment takes its prefix from the same file;
 * brackets and tags are matched as the commands say. */
static void test_syntax(void) {
    static const char c_code[] = "/* a comment */\nint main(void) {\n    if (x == '(') {\n        f(\"\");\n    }\n    return 0x1F; // the end\n}\n";
    static const char html[] = "<html>\n<body>\n<p id=a>hello</p>\n<br/>\n</body>\n</html>\n";
    ec_lexer lx;
    ec_lex_state state;
    ec_token tok[64];
    size_t n = 0, a, b, pos;
    int cpp = ec_file_type_of_stx("cpp"), py = ec_file_type_of_stx("python"), ht = ec_file_type_of_stx("html");
    ec_document *d;
    char buf[256];

    /* what a file name calls for */
    CHECK(cpp > 0 && py > cpp && ht > 0 && ec_file_type_of_name("a.xml") != ht);   /* XML is its own type, on the same syntax file */
    CHECK(ec_file_type_of_name("a.c") == cpp && ec_file_type_of_name("dir.HPP") == cpp && ec_file_type_of_name("x.py") == py);
    CHECK(ec_file_type_of_name("page.html") == ht && ec_file_type_of_name("readme.txt") == 0);
    CHECK(ec_file_type_of_name("noext") == -1 && ec_file_type_of_name("dir.d/file") == -1);

    /* a C file: its syntax is loaded, and it colours the lines */
    CHECK(ec_app_open_text(&app, "main.c", c_code, strlen(c_code)));
    d = shown();
    CHECK(d && d->file_type == cpp && app.show_syntax);
    CHECK(ec_app_lexer(&app, d, &lx) && lx.syn && strcmp(lx.syn->title, "C/C++") == 0 && lx.host == NULL);
    CHECK(d->lex.count == 0);
    pos = ec_doc_line_start(&d->doc, 1);
    CHECK(ec_lex_state_at(&lx, &d->doc, &d->lex, 1, &state) && state.comment == 0);      /* the comment of line 0 is closed */
    n = ec_doc_copy(&d->doc, pos, ec_doc_line_end(&d->doc, 1), buf, sizeof buf);
    CHECK(ec_syntax_line(&lx, buf, n, &state, tok, 64, &a) && a == 2);
    CHECK(tok[0].pos == 0 && tok[0].len == 3 && tok[0].kind == EC_TOKEN_KEYWORD + 1);   /* int: the syntax file keeps it among the types */
    CHECK(tok[1].pos == 9 && tok[1].len == 4 && tok[1].kind == EC_TOKEN_KEYWORD + 1);   /* void: the same group */
    pos = ec_doc_line_start(&d->doc, 5);
    CHECK(ec_lex_state_at(&lx, &d->doc, &d->lex, 5, &state) && state.comment == 0);
    n = ec_doc_copy(&d->doc, pos, ec_doc_line_end(&d->doc, 5), buf, sizeof buf);
    CHECK(ec_syntax_line(&lx, buf, n, &state, tok, 64, &a) && a == 3);
    CHECK(tok[0].kind == EC_TOKEN_KEYWORD && tok[1].pos == 11 && tok[1].len == 4 && tok[1].kind == EC_TOKEN_NUMBER);   /* return, 0x1F */
    CHECK(tok[2].kind == EC_TOKEN_COMMENT && tok[2].pos == 17);                           /* the rest of the line */
    CHECK(strcmp(ec_app_comment_prefix(d), "//") == 0);

    /* Match Brace and Select Brace: the bracket in the string is not one */
    pos = (size_t)(strstr(c_code, "if (x") - c_code);        /* the i of if; the line runs ( 3, the string's ( 10, ) 12, { 15 bytes on */
    at(pos + 11);                                             /* just after the ( inside the string */
    CHECK(!ec_app_run(&app, EC_SEARCH_MATCH_BRACE));
    at(pos + 4);                                              /* just after the ( of (x */
    CHECK(ec_app_run(&app, EC_SEARCH_MATCH_BRACE));
    CHECK(shown()->view.caret == pos + 13);
    CHECK(ec_app_run(&app, EC_SEARCH_SELECT_BRACE));
    ec_view_sel(&shown()->view, &a, &b);
    CHECK(a == pos + 3 && b == pos + 13);
    CHECK(ec_app_run(&app, EC_SEARCH_MATCH_BRACE) && shown()->view.caret == pos + 3);   /* back onto the opening one */
    at(pos + 15);                                             /* just after the { of the if: its } closes the block two lines down */
    CHECK(ec_app_run(&app, EC_SEARCH_MATCH_BRACE));
    CHECK(shown()->view.caret == (size_t)(strstr(c_code, "    }\n") - c_code) + 5);
    at(0);
    CHECK(!ec_app_run(&app, EC_SEARCH_MATCH_BRACE) && !ec_app_run(&app, EC_SEARCH_MATCH_TAG));   /* nothing to match at the start of the file */

    /* the switch, the file type, the refresh */
    CHECK(ec_app_run(&app, EC_VIEW_SYNTAX_HIGHLIGHTING) && !app.show_syntax && !ec_app_lexer(&app, d, &lx));
    CHECK(ec_app_run(&app, EC_VIEW_SYNTAX_HIGHLIGHTING) && app.show_syntax && ec_app_lexer(&app, d, &lx));
    ec_app_set_file_type(&app, d, py);
    CHECK(d->file_type == py && ec_app_lexer(&app, d, &lx) && strcmp(lx.syn->title, "Python") == 0);
    CHECK(strcmp(ec_app_comment_prefix(d), "#") == 0 && d->lex.count == 0);
    ec_app_set_file_type(&app, d, cpp);
    CHECK(ec_app_run(&app, EC_DOC_TYPE_REFRESH) && strstr(app.status, "read again") != NULL && d->lex.count == 0);
    CHECK(ec_app_lexer(&app, d, &lx) && strcmp(lx.syn->title, "C/C++") == 0);
    at((size_t)(strstr(c_code, "if (x") - c_code) + 15);
    run(2);
    shot("15-syntax-c");

    /* an HTML page: tags and attributes inside a tag, and the tag commands */
    CHECK(ec_app_open_text(&app, "page.html", html, strlen(html)));
    d = shown();
    CHECK(d && d->file_type == ht && ec_app_lexer(&app, d, &lx) && strcmp(lx.syn->title, "HTML") == 0);
    pos = ec_doc_line_start(&d->doc, 2);
    CHECK(ec_lex_state_at(&lx, &d->doc, &d->lex, 2, &state));
    n = ec_doc_copy(&d->doc, pos, ec_doc_line_end(&d->doc, 2), buf, sizeof buf);
    CHECK(ec_syntax_line(&lx, buf, n, &state, tok, 64, &a) && a == 4);
    CHECK(tok[0].pos == 1 && tok[0].len == 1 && tok[0].kind == EC_TOKEN_KEYWORD);          /* p: a tag name */
    CHECK(tok[1].pos == 3 && tok[1].len == 2 && tok[1].kind == EC_TOKEN_KEYWORD + 1);      /* id: an attribute */
    CHECK(tok[2].pos == 6 && tok[2].len == 1 && tok[2].kind == EC_TOKEN_KEYWORD);          /* a: a tag name, wherever it stands */
    CHECK(tok[3].pos == 15 && tok[3].len == 1 && tok[3].kind == EC_TOKEN_KEYWORD);         /* the p of </p> */
    at((size_t)(strstr(html, "hel") - html));
    CHECK(ec_app_run(&app, EC_SEARCH_MATCH_TAG) && shown()->view.caret == (size_t)(strstr(html, "\n<br/>") - html));
    CHECK(ec_app_run(&app, EC_SEARCH_SELECT_TAG));
    ec_view_sel(&shown()->view, &a, &b);
    CHECK(a == (size_t)(strstr(html, "<p id") - html) && b == (size_t)(strstr(html, "\n<br/>") - html));
    at((size_t)(strstr(html, "<body") - html) + 2);
    CHECK(ec_app_run(&app, EC_SEARCH_MATCH_TAG) && shown()->view.caret == (size_t)(strstr(html, "\n</html>") - html));
    at((size_t)(strstr(html, "hel") - html));
    run(2);
    shot("16-syntax-html");
}

/* Find and Replace: the panel over the editor, F3 and its friends, Replace
 * All as one undo step, and the Marker List. */
static void test_find(void) {
    static const char text[] = "cat dog\ncat bird\ncat\n";
    ec_document *d;
    size_t x, y;
    CHECK(ec_app_open_text(&app, "find.txt", text, strlen(text)));
    d = shown();
    CHECK(d != NULL);
    /* the panel opens from the command, and counts the matches */
    CHECK(ec_app_run(&app, EC_SEARCH_FIND) && app.find.open);
    run(2);
    snprintf(app.find.what, sizeof app.find.what, "cat");
    app.find.dirty = true;
    run(2);
    CHECK(app.find.matcher.ok && app.find.count == 3);
    /* Escape leaves the field, then shuts the panel */
    key(CUI_KEY_ESCAPE, 0); run(2);
    key(CUI_KEY_ESCAPE, 0); run(2);
    CHECK(!app.find.open);
    /* F3 finds the next one, and goes round the document at the end */
    key(CUI_KEY_F3, 0); run(2);
    ec_view_sel(&d->view, &x, &y);
    CHECK(x == 0 && y == 3);
    key(CUI_KEY_F3, 0); run(2);
    ec_view_sel(&d->view, &x, &y);
    CHECK(x == 8 && y == 11);
    key(CUI_KEY_F3, 0); run(2);
    ec_view_sel(&d->view, &x, &y);
    CHECK(x == 17 && y == 20);                         /* the third one */
    key(CUI_KEY_F3, 0); run(2);
    ec_view_sel(&d->view, &x, &y);
    CHECK(x == 0 && y == 3 && strstr(app.find.note, "Past the end") != NULL);
    /* Shift+F3 goes back, Ctrl+F3 looks for the word at the caret */
    key(CUI_KEY_F3, CUI_MOD_SHIFT); run(2);
    ec_view_sel(&d->view, &x, &y);
    CHECK(x == 17 && y == 20);
    at(strlen("cat dog\ncat "));
    key(CUI_KEY_F3, CUI_MOD_CTRL); run(2);
    CHECK(strcmp(app.find.what, "bird") == 0);
    /* Replace All: every one of them, as one undo step. The panel takes what
     * is selected as the thing to look for (as the EditPlus dialog does), so
     * what is set again once it is open. */
    CHECK(ec_app_run(&app, EC_SEARCH_REPLACE) && app.find.open && app.find.replace);
    run(2);
    snprintf(app.find.what, sizeof app.find.what, "cat");
    app.find.dirty = true;
    run(1);
    snprintf(app.find.with, sizeof app.find.with, "X");
    ec_find_replace_every(&app);
    run(1);
    CHECK(text_is("X dog\nX bird\nX\n"));
    CHECK(ec_view_undo(&d->view) && text_is(text));
    key(CUI_KEY_ESCAPE, 0); run(2);                    /* the field */
    key(CUI_KEY_ESCAPE, 0); run(2);                    /* the panel */
    CHECK(!app.find.open);
    /* markers from the editor, then their list */
    at(0);
    key(CUI_KEY_F9, 0); run(1);
    at(strlen("cat dog\ncat bird\n"));
    key(CUI_KEY_F9, 0); run(1);
    CHECK(ec_doc_marker_count(&d->doc) == 2);
    CHECK(ec_app_run(&app, EC_SEARCH_MARKER_LIST) && app.marker_list_open);
    run(2);
    CHECK(app.dialog_open);
    key(CUI_KEY_ESCAPE, 0); run(2);
    CHECK(!app.marker_list_open);
    /* the panel once more, for its picture */
    snprintf(app.find.what, sizeof app.find.what, "cat");
    app.find.dirty = true;
    CHECK(ec_app_run(&app, EC_SEARCH_FIND));
    run(2);
    shot("17-find");
    key(CUI_KEY_ESCAPE, 0); run(2);
    key(CUI_KEY_ESCAPE, 0); run(2);
    CHECK(!app.find.open);
}

static void test_menus(void) {
    CHECK(app.active >= 0);
    /* the File menu opens from its title */
    mouse(EC_MENU_FILE_X, EC_MENU_FILE_Y, 1);
    button(CUI_MOUSE_LEFT, true);
    button(CUI_MOUSE_LEFT, false);
    CHECK(app.menu_open);
    shot("10-file-menu");
    key(CUI_KEY_ESCAPE, 0);                          /* the keys were the menu's own while it was open */
    run(1);
    CHECK(!app.menu_open);

    /* while a menu is open a command key is the menu's: nothing runs */
    mouse(EC_MENU_FILE_X, EC_MENU_FILE_Y, 1);
    button(CUI_MOUSE_LEFT, true);
    button(CUI_MOUSE_LEFT, false);
    CHECK(app.menu_open);
    {
        int count = app.count;
        key(CUI_KEY_N, CUI_MOD_CTRL);
        CHECK(app.count == count && app.menu_open);
        key(CUI_KEY_ESCAPE, 0);
        run(1);
        CHECK(!app.menu_open);
    }
    /* closed, the same key is a command again */
    {
        int count = app.count;
        key(CUI_KEY_N, CUI_MOD_CTRL);
        CHECK(app.count == count + 1);
    }
}

static void test_context_menu(void) {
    /* the right click in the text opens the editor's menu */
    mouse(300, 200, 1);
    button(CUI_MOUSE_RIGHT, true);
    button(CUI_MOUSE_RIGHT, false);
    CHECK(app.menu_open);
    shot("11-editor-menu");
    key(CUI_KEY_ESCAPE, 0);
    run(1);
    CHECK(!app.menu_open);
}

static void test_exit(void) {
    /* File > Exit with documents that have changes: the question comes first,
     * once for each of them, and only then does the window close */
    ec_app_run(&app, EC_FILE_EXIT);
    CHECK(!quit_called && app.ask == EC_ASK_EXIT);
    {
        int guard;
        for (guard = 0; app.ask != EC_ASK_NONE && guard < 32; guard++) { ec_app_answer(&app, 2); run(1); }
        CHECK(guard < 32);
    }
    CHECK(app.count == 0 && quit_called);
    run(2);
    shot("09-closed");
}

int main(int argc, char **argv) {
    char parent[1024];
    const char *tmp;
    renderer = cui_sw_create();
    ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(renderer) });
    if (!ui) return 2;
    if (argc > 1) snprintf(pictures, sizeof pictures, "%s", argv[1]);
    tmp = getenv("TEMP");
    if (!tmp || !*tmp) tmp = ".";
    snprintf(parent, sizeof parent, "%s%cec-selftest", tmp, EC_SEP);
    snprintf(config, sizeof config, "%s%cconfig", parent, EC_SEP);
    EC_MKDIR(parent);                               /* they may be there from the last run */
    EC_MKDIR(config);
    cui_set_viewport(ui, EC_WIDTH, EC_HEIGHT, 1);
    cui_set_reduced_motion(ui, true);                 /* dialogs and menus are fully there at once: the pictures are stable */
    ec_host_font(ui);                                 /* as the program does: a font for the scripts the built-in ones lack */
    cui_set_platform(ui, &(cui_platform_iface){ .set_clipboard = clip_set, .get_clipboard = clip_get });
    cui_input_focus(ui, true);
    cui_input_mouse_move(ui, 1000, 700);
    memset(&app, 0, sizeof app);

    test_start();
    test_menu_tree();
    test_shortcuts();
    test_typing();
    test_commands();
    test_windows();
    test_files();
    test_session();
    test_new_commands();
    test_syntax();
    test_find();
    test_menus();
    test_context_menu();
    test_exit();
    ec_app_free(&app);

    printf("%d checks, %d failed\n", checks, failed);
    cui_destroy(ui);
    cui_sw_destroy(renderer);
    return failed ? 1 : 0;
}
