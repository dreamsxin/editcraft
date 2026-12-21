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
#include <time.h>

#ifdef _WIN32
#define EC_SEP '\\'
#include <direct.h>
#include <windows.h>
#define EC_MKDIR(path) _mkdir(path)
#define EC_TEST_PAUSE_MS(ms) Sleep(ms)
#define EC_TEST_PROCESS_ID() GetCurrentProcessId()
#else
#define EC_SEP '/'
#include <sys/stat.h>
#include <unistd.h>
#define EC_MKDIR(path) mkdir(path, 0700)
#define EC_TEST_PAUSE_MS(ms) usleep((ms) * 1000)
#define EC_TEST_PROCESS_ID() getpid()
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

#ifdef _WIN32
/* There is no window in the self-test: View > Full Screen is answered by a count of what it asked for */
static int full_calls;
static bool last_full;
static void on_full_screen(ec_app *a, bool on) { (void)a; full_calls++; last_full = on; }
#endif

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
        if (app.inspect.pending) ec_inspect_flush(&app);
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
        { "Ctrl+Shift+W", EC_DOC_WORD_WRAP }, { "Ctrl+Q", EC_TOOLS_RECORD }, { "Alt+1", EC_TOOLS_RECORD_PLAYBACK }, { "Alt+5", EC_TOOLS_RECORD_PLAYBACK }, { "Alt+0", EC_TOOLS_RECORD_PLAYBACK }, { "Ctrl+1", EC_TOOLS_USER_TOOLS },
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

static void test_compare_entry(void);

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
    test_compare_entry();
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
    CHECK(!ec_app_run(&app, EC_FILE_SEND_MAIL));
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

static void test_fixture(const char *path, const char *contents) {
    ec_doc d;
    ec_doc_init(&d);
    CHECK(ec_doc_set_text(&d, contents, strlen(contents)));
    CHECK(ec_doc_save(&d, path, NULL, 0));
    ec_doc_free(&d);
}

static void test_field(float x, float y, const char *value) {
    click(x, y);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_BACKSPACE, 0);
    type(value);
}

static void test_find_files(void) {
    static const char search_sample[] = "other\r\n\t中文 hit42 hit43\r\nHIT99\r\n";
    char root[1200], sub[1250], match[1300], excluded[1300], wrong_type[1300], child[1300];
    ec_location loc;
    snprintf(root, sizeof root, "%s%cfind-files", config, EC_SEP);
    snprintf(sub, sizeof sub, "%s%csub", root, EC_SEP);
    EC_MKDIR(root);
    EC_MKDIR(sub);
    snprintf(match, sizeof match, "%s%c命中.txt", root, EC_SEP);
    snprintf(excluded, sizeof excluded, "%s%cskip_me.txt", root, EC_SEP);
    snprintf(wrong_type, sizeof wrong_type, "%s%cwrong.c", root, EC_SEP);
    snprintf(child, sizeof child, "%s%cchild.txt", sub, EC_SEP);
    test_fixture(match, search_sample);
    test_fixture(excluded, "hit54\n");
    test_fixture(wrong_type, "hit56\n");
    test_fixture(child, "hit58\n");
    CHECK(ec_output_parse("C:\\Dev Files\\main.c(12, 3): error C1000", &loc));
    CHECK(strcmp(loc.path, "C:\\Dev Files\\main.c") == 0 && loc.line == 12 && loc.column == 3);
    CHECK(ec_output_parse("C:\\Dev Files\\main.c:12:3: error", &loc));
    CHECK(strcmp(loc.path, "C:\\Dev Files\\main.c") == 0 && loc.line == 12 && loc.column == 3);
    CHECK(ec_output_parse("./file.c:7: warning", &loc) && loc.line == 7 && loc.column == 1);
    CHECK(ec_output_parse("\"folder/file with spaces.c\"(19)", &loc));
    CHECK(strcmp(loc.path, "folder/file with spaces.c") == 0 && loc.line == 19 && loc.column == 1);
    CHECK(!ec_output_parse("ordinary tool output", &loc));
    CHECK(ec_name_matches("中.C", " ?.c ; *.h ") && !ec_name_matches("note.txt", "*.c;*.h"));

    key(CUI_KEY_F, CUI_MOD_CTRL | CUI_MOD_SHIFT); run(2);
    CHECK(app.find_files.show);
    test_field(710, 98, "hit[0-9]+");
    test_field(710, 164, root);
    test_field(700, 231, "*.txt");
    test_field(965, 231, "skip_");
    click(952, 267);           /* Regular expression */
    click(685, 267);           /* Case sensitive */
    CHECK(strcmp(app.find_files.what, "hit[0-9]+") == 0);
    CHECK(strcmp(app.find_files.folders, root) == 0);
    CHECK(strcmp(app.find_files.masks, "*.txt") == 0 && strcmp(app.find_files.exclude, "skip_") == 0);
    CHECK(app.find_files.regex && app.find_files.case_sensitive);
    shot("18-find-in-files");
    click(1051, 302); run(2);
    CHECK(!app.find_files.show && app.output.show && app.output.count == 2);
    if (app.output.count == 2) {
        int target = strcmp(app.output.rows[0].path, match) == 0 ? 0 : 1;
        CHECK(strcmp(app.output.rows[target].path, match) == 0);
        CHECK(app.output.rows[target].line == 2 && app.output.rows[target].byte_column ==
            (size_t)(strstr(search_sample, "hit42") - strstr(search_sample, "\t中文")));
        shot("19-output-window");
        key(CUI_KEY_F5, CUI_MOD_SHIFT); run(2);
        key(CUI_KEY_DOWN, 0); run(2);
        CHECK(app.output.list.selected == 1);
        key(CUI_KEY_UP, 0); run(2);
        CHECK(app.output.list.selected == 0);
        if (target > 0) { key(CUI_KEY_DOWN, 0); run(2); }
        key(CUI_KEY_ENTER, 0); run(2);
        CHECK(shown() && shown()->doc.path && strcmp(shown()->doc.path, match) == 0);
        CHECK(shown() && shown()->view.caret == (size_t)(strstr(search_sample, "hit42") - search_sample));
        click(200, 554 + (1-target)*EC_LIST_ROW);
        click(200, 554 + (1-target)*EC_LIST_ROW);
        run(2);
        CHECK(shown() && shown()->doc.path && strcmp(shown()->doc.path, child) == 0);
    }
    key(CUI_KEY_F, CUI_MOD_CTRL | CUI_MOD_SHIFT); run(2);
    click(685, 301);        /* Include sub-folders off */
    click(856, 301);        /* Show duplicated lines on */
    click(1051, 302); run(2);
    CHECK(app.output.count == 2 && app.output.rows[0].line == app.output.rows[1].line &&
          app.output.rows[0].column < app.output.rows[1].column);
    key(CUI_KEY_F, CUI_MOD_CTRL | CUI_MOD_SHIFT); run(2);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_BACKSPACE, 0);
    type("missing[0-9]+");
    CHECK(strcmp(app.find_files.what, "missing[0-9]+") == 0);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(!app.find_files.show && app.output.count == 0 && strstr(app.output.summary, "0 results"));
    if (app.output.show) key(CUI_KEY_2, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(!app.output.show);
}

static void test_directory(void) {
    char root[1200], child[1300];
    snprintf(root, sizeof root, "%s%cfind-files", config, EC_SEP);
    snprintf(child, sizeof child, "%s%csub%cchild.txt", root, EC_SEP, EC_SEP);
    key(CUI_KEY_3, CUI_MOD_ALT | CUI_MOD_SHIFT); run(2);
    CHECK(app.side.show && app.side.page == EC_SIDE_DIRECTORY);
    test_field(102, 184, root);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(strcmp(app.side.folder, root) == 0 && app.side.count == 4);
    test_field(104, 254, "*.txt");
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(app.side.count == 3 && app.side.entries[0].directory);
    shot("20-directory-window");
    key(CUI_KEY_F5, CUI_MOD_ALT); run(2);
    CHECK(app.editor_focused);
    key(CUI_KEY_F5, CUI_MOD_ALT); run(2);
    CHECK(ec_side_has_input(ui, &app));
    key(CUI_KEY_F5, CUI_MOD_ALT); run(2);
    CHECK(app.editor_focused);
    key(CUI_KEY_F5, CUI_MOD_ALT); run(2);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(app.side.count == 1 && strstr(app.side.folder, "sub"));
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(shown() && shown()->doc.path && strcmp(shown()->doc.path, child) == 0);
    click(232, 128); run(2);
    CHECK(app.find_files.show && strcmp(app.find_files.folders, app.side.folder) == 0);
    key(CUI_KEY_ESCAPE, 0); run(2);
    key(CUI_KEY_ESCAPE, 0); run(2);
    key(CUI_KEY_1, CUI_MOD_ALT | CUI_MOD_SHIFT); run(2);
    CHECK(app.side.show && app.side.page == EC_SIDE_CLIPTEXT);
    CHECK(app.cliptext.library.count == 4);
    shot("21-cliptext-window");
    key(CUI_KEY_1, CUI_MOD_ALT | CUI_MOD_SHIFT); run(2);
    CHECK(!app.side.show);
}

static void test_cliptext(void) {
    static const char ctl[] = "#TITLE=Test library\n#T=Wrap\n<^!>\n#\n#T=Plain\n#T=Link\n[^!](^!)\n#T=Macros\n^@ ^%41 ^%1F642\n";
    static const char extra[] = "#TITLE=Other library\n#T=Second\n";
    char path[1200], second[1200], temporary[1240];
    snprintf(path, sizeof path, "%s%ctest clips.ctl", config, EC_SEP);
    snprintf(temporary, sizeof temporary, "%s.tmp", path);
    CHECK(ec_host_publish(path, temporary, ctl, sizeof ctl - 1, true));
    snprintf(second, sizeof second, "%s%cother clips.ctl", config, EC_SEP);
    snprintf(temporary, sizeof temporary, "%s.tmp", second);
    CHECK(ec_host_publish(second, temporary, extra, sizeof extra - 1, true));
    CHECK(ec_app_open_text(&app, "clip-destination.txt", "item", strlen("item")));
    run(2);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_1, CUI_MOD_ALT | CUI_MOD_SHIFT); run(2);
    test_field(105, 152, path);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(app.cliptext.library.count == 4 && strcmp(app.cliptext.library.title, "Test library") == 0);
    key(CUI_KEY_F5, CUI_MOD_ALT); run(2);
    CHECK(app.editor_focused);
    key(CUI_KEY_F5, CUI_MOD_ALT); run(2);
    CHECK(ec_row_list_has_input(ui, &app.cliptext.list));
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(text_is("<item>") && ec_view_has_sel(&shown()->view));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is("item"));
    click(66, 296);
    click(66, 296); run(2);
    CHECK(text_is("<item>"));
    click(66, 320);
    click(120, 629); run(2);
    CHECK(text_is("Plain") && !shown()->doc.path);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    click(66, 344);
    click(66, 344); run(2);
    CHECK(text_is("[Plain]()") && ec_view_has_sel(&shown()->view));
    type("链接");
    key(CUI_KEY_TAB, 0);
    type("https://example.com");
    key(CUI_KEY_TAB, CUI_MOD_SHIFT);
    CHECK(ec_view_has_sel(&shown()->view) && shown()->view.caret == strlen("[链接"));
    shot("41-cliptext-hotspots");
    key(CUI_KEY_TAB, 0);
    key(CUI_KEY_TAB, 0);
    CHECK(text_is("[链接](https://example.com)") && shown()->view.caret == shown()->doc.len);
    key(CUI_KEY_TAB, 0);
    CHECK(shown()->doc.len > strlen("[链接](https://example.com)"));
    key(CUI_KEY_A, CUI_MOD_CTRL);
    type("Plain");
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_F5, CUI_MOD_ALT); run(2);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(text_is("[Plain]()") && ec_view_has_sel(&shown()->view));
    key(CUI_KEY_ESCAPE, 0);
    CHECK(!shown()->view.clip_ranges && text_is("[Plain]()"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is("Plain"));
    key(CUI_KEY_A, CUI_MOD_CTRL);
    click(82, 368);
    click(82, 368); run(2);
    char expected_macros[96];
    snprintf(expected_macros, sizeof expected_macros, "%s A 🙂", ec_app_datetime(&app, EC_DT_DATE));
    CHECK(text_is(expected_macros));
    shot("42-cliptext-escapes");
    key(CUI_KEY_A, CUI_MOD_CTRL);
    type("Plain");
    test_field(105, 152, "missing-cliptext.ctl");
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(app.cliptext.error[0] && app.cliptext.library.count == 4 && app.cliptext.count == 1);
    test_field(105, 152, second);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(app.cliptext.count == 2 && app.cliptext.active == 1 && strcmp(app.cliptext.library.title, "Other library") == 0);
    click(106, 235); run(2);
    shot("40-cliptext-libraries");
    key(CUI_KEY_UP, 0);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(app.cliptext.active == 0 && app.cliptext.library.count == 4 && text_is("Plain"));
    click(105, 196); run(2);
    CHECK(app.cliptext.count == 2 && app.cliptext.active == 0);
    CHECK(ec_session_save(&app));
    {
        ec_app restored;
        ec_app_init(&restored, config);
        ec_session_load(&restored);
        CHECK(restored.cliptext.count == 2 && strcmp(restored.cliptext.restore_path, path) == 0);
        /* Loading stays lazy until the side panel is opened. */
        CHECK(!restored.cliptext.initialized);
        restored.side.show = true;
        restored.side.page = EC_SIDE_CLIPTEXT;
        ec_cliptext_pending(&restored);
        CHECK(restored.cliptext.active == 0 && restored.cliptext.library.count == 4);
        ec_app_free(&restored);
    }
    CHECK(remove(second) == 0);
    click(106, 235); run(2);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(app.cliptext.active == 0 && app.cliptext.switch_to == 1 && app.cliptext.error[0]);
    click(235, 235); run(2);
    CHECK(app.cliptext.count == 1 && app.cliptext.active == 0 && !app.cliptext.error[0]);
    click(235, 235); run(2);
    CHECK(app.cliptext.count == 0 && strcmp(app.cliptext.library.title, "Examples") == 0);
    FILE *source = ec_host_open_read(path);
    CHECK(source != NULL);
    if (source) fclose(source);
    key(CUI_KEY_1, CUI_MOD_ALT | CUI_MOD_SHIFT); run(2);
    CHECK(!app.side.show);
    remove(path);
}

static bool preferences_control(const char *id, const char *scope, int generation, cui_id mark, const char *value);

static void pref_button(const char *label) { preferences_control(label, NULL, 0, 0, NULL); }
static void pref_tick(const char *label) { preferences_control(label, NULL, 0, 0xC0EC0001u, NULL); }
static void pref_field(const char *id, const char *text) { preferences_control(id, NULL, 0, 0, text); }
static void pref_page(const char *label) { preferences_control(label, "categories", 0, 0, NULL); }

static void open_preferences(void) {
    click(388, 18);
    click(419, 61);
    run(2);
    CHECK(app.preferences.open);
}

static void test_preferences(void) {
    ec_app restored;
    float original_size = app.font_size;
    int original_line_height = shown()->view.m.line_h;
    int original_eol = app.prefs.eol;
    open_preferences();
    shot("22-preferences-general");
    pref_tick("Reload working files on startup");
    pref_tick("Reload unsaved buffers");
    CHECK(!app.preferences.draft.reload_files && !app.preferences.draft.reload_buffers);
    pref_page("Fonts");
    CHECK(app.preferences.page == 1);
    pref_button("editor font size"); key(CUI_KEY_UP, 0);
    pref_button("editor line spacing"); key(CUI_KEY_UP, 0);
    CHECK(app.preferences.font_size == original_size + 1 && app.preferences.draft.line_spacing == 105);
    shot("23-preferences-fonts");
    pref_page("File");
    CHECK(app.preferences.page == 2);
    pref_button("default eol");
    key(original_eol == EC_EOL_LF ? CUI_KEY_UP : CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0); run(2);
    pref_button("default encoding");
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(app.preferences.draft.eol != original_eol && app.preferences.draft.encoding == EC_ENC_UTF8_BOM);
    shot("24-preferences-file");
    pref_page("Keyboard");
    CHECK(app.preferences.page == 3);
    pref_field("filter commands", "Output Window");
    preferences_control("Output Window", NULL, EC_VIEW_OUTPUT_WINDOW, 0x115E0008u, NULL);
    CHECK(app.preferences.command == EC_VIEW_OUTPUT_WINDOW);
    pref_field("shortcut", "Ctrl+N");
    pref_button("Assign");
    CHECK(strstr(app.preferences.error, "assigned") && !app.preferences.draft.shortcuts[EC_VIEW_OUTPUT_WINDOW][0]);
    pref_field("shortcut", "Ctrl+Shift+F10");
    pref_button("Assign");
    CHECK(!app.preferences.error[0] && strcmp(app.preferences.draft.shortcuts[EC_VIEW_OUTPUT_WINDOW], "Ctrl+Shift+F10") == 0);
    shot("25-preferences-keyboard");
    pref_button("OK");
    CHECK(!app.preferences.open && app.font_size == original_size + 1 && shown()->view.m.line_h > original_line_height);
    CHECK(!app.prefs.reload_files && !app.prefs.reload_buffers);
    CHECK(app.prefs.eol != original_eol && app.prefs.encoding == EC_ENC_UTF8_BOM);
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_SHIFT); run(2);
    CHECK(app.output.show);
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_SHIFT); run(2);
    CHECK(!app.output.show);
    key(CUI_KEY_N, CUI_MOD_CTRL); run(2);
    CHECK(shown()->doc.eol == (ec_eol)app.prefs.eol && shown()->doc.enc == EC_ENC_UTF8_BOM);
    CHECK(ec_session_save(&app));
    ec_app_init(&restored, config);
    ec_session_load(&restored);
    CHECK(restored.count == 0 && !restored.prefs.reload_files && !restored.prefs.reload_buffers);
    CHECK(restored.font_size == app.font_size && restored.prefs.line_spacing == 105 && restored.prefs.encoding == EC_ENC_UTF8_BOM);
    CHECK(ec_shortcut_lookup(&restored.prefs, CUI_MOD_CTRL | CUI_MOD_SHIFT, CUI_KEY_F10) == EC_VIEW_OUTPUT_WINDOW);
    ec_app_free(&restored);
    open_preferences();
    pref_page("General");
    pref_tick("Reload working files on startup");
    CHECK(app.preferences.draft.reload_files);
    pref_button("Cancel");
    run(2);
    CHECK(!app.preferences.open && !app.prefs.reload_files && strcmp(ec_shortcut_display(&app, EC_VIEW_OUTPUT_WINDOW), "Ctrl+Shift+F10") == 0);
    CHECK(ec_app_open_text(&app, "sample.ecx", "if True:\n    pass\n", strlen("if True:\n    pass\n")));
    CHECK(shown()->file_type < 0);
    open_preferences();
    pref_page("Settings & Syntax");
    CHECK(app.preferences.page == 4);
    shot("26-settings-syntax");
    pref_field("custom type name", "EC Test");
    pref_field("custom type extensions", "ecx");
    pref_field("custom type syntax", "python");
    pref_field("custom type comment", "#");
    pref_button("Add");
    CHECK(app.preferences.custom_count == 1 && app.preferences.custom_dirty);
    CHECK(strcmp(app.preferences.custom_types[0].name, "EC Test") == 0);
    pref_field("custom type name", "EC Test Renamed");
    pref_button("Update");
    CHECK(strcmp(app.preferences.custom_types[0].name, "EC Test Renamed") == 0);
    pref_field("custom type name", "EC Test");
    pref_button("Update");
    CHECK(strcmp(app.preferences.custom_types[0].name, "EC Test") == 0);
    shot("27-settings-syntax-custom");
    pref_button("OK");
    CHECK(!app.preferences.open && ec_file_type_of_name("sample.ecx") == 13);
    CHECK(shown()->file_type == 13);
    {
        ec_lexer lx;
        CHECK(ec_app_lexer(&app, shown(), &lx) && lx.syn && strcmp(lx.syn->title, "Python") == 0);
    }
    {
        ec_custom_file_type custom[EC_FILE_TYPE_CUSTOM_MAX];
        size_t count = ec_file_types_custom_copy(custom, EC_FILE_TYPE_CUSTOM_MAX);
        char error[128];
        CHECK(count == 1 && ec_file_types_validate_custom(custom, count, error, sizeof error));
        snprintf(custom[0].name, sizeof custom[0].name, "EC Test Renamed");
        CHECK(ec_file_types_validate_custom(custom, count, error, sizeof error));
        snprintf(custom[0].name, sizeof custom[0].name, "EC Test");
        snprintf(custom[0].exts, sizeof custom[0].exts, "c;ecx2");
        CHECK(!ec_file_types_validate_custom(custom, count, error, sizeof error));
        snprintf(custom[0].exts, sizeof custom[0].exts, "ecx");
        {
            char *exe = ec_host_exe_dir();
            ec_file_types_init(config, exe);
            free(exe);
        }
        CHECK(ec_file_type_of_name("again.ecx") == 13);
        CHECK(ec_file_type_syntax(13) && strcmp(ec_file_type_syntax(13)->title, "Python") == 0);
    }
    CHECK(ec_file_types_set_custom(NULL, 0, NULL, 0));
    {
        char path[1200];
        snprintf(path, sizeof path, "%s%cfiletypes.tsv", config, EC_SEP);
        remove(path);
        char *exe = ec_host_exe_dir();
        ec_file_types_init(config, exe);
        free(exe);
        ec_app_set_file_type(&app, shown(), ec_file_type_of_name(shown()->doc.name));
    }
    type("usable new file");  /* the next File > New test must make a new tab */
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
    cui_rect panel = cui_get_rect(ui, cui_make_id(ui, "editor-menu") ^ 0xC7Cu);
    CHECK(panel.x == 300 && panel.y == 200 && panel.w >= 180 && panel.w < EC_WIDTH / 3);
    shot("11-editor-menu");
    click(160, 120);  /* above the panel, still on the same editor */
    run(2);
    CHECK(!app.menu_open);
    mouse(EC_WIDTH - 45, EC_HEIGHT - 96, 1);
    button(CUI_MOUSE_RIGHT, true);
    button(CUI_MOUSE_RIGHT, false);
    cui_rect edge = cui_get_rect(ui, cui_make_id(ui, "editor-menu") ^ 0xC7Cu);
    CHECK(app.menu_open && edge.w == panel.w && edge.x + edge.w <= EC_WIDTH && edge.y + edge.h <= EC_HEIGHT);
    key(CUI_KEY_ESCAPE, 0);
    run(1);
    CHECK(!app.menu_open);
}

static size_t read_probe(const char *path, char *text, size_t cap) {
    FILE *f = ec_host_open_read(path);
    size_t n = f ? fread(text, 1, cap - 1, f) : 0;
    if (f) fclose(f);
    text[n] = 0;
    return n;
}

static void test_fill_selection(void) {
    static const char original[] = "alpha\r\n\r\nbravo\r\n";
    static const char filled[] = "前 alpha\r\n前 \r\n前 bravo\r\n";
    int command = EC_EDIT_FILL_SELECTION;

    CHECK(ec_app_open_text(&app, "fill.txt", original, sizeof original - 1));
    run(2);
    CHECK(ec_shortcut_set(&app.prefs, command, "Ctrl+Alt+F10", NULL, 0));
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT); run(2);
    CHECK(!app.fill_open);                               /* an empty selection does not open the dialog */
    key(CUI_KEY_A, CUI_MOD_CTRL); run(2);
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT); run(2);
    CHECK(app.fill_open && app.dialog_open);
    key(CUI_KEY_ENTER, 0); run(2);                       /* no prefix to apply yet */
    CHECK(app.fill_open && text_is(original));
    type("discarded");
    key(CUI_KEY_ESCAPE, 0); run(2);
    key(CUI_KEY_ESCAPE, 0); run(2);
    CHECK(!app.fill_open && text_is(original) && !ec_doc_can_undo(&shown()->doc));
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT); run(2);
    CHECK(app.fill_open && !app.fill_text[0]);
    type("前 ");
    shot("28-fill-selection");
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(!app.fill_open && text_is(filled));
    CHECK(shown()->view.anchor == 0 && shown()->view.caret == sizeof filled - 1);
    key(CUI_KEY_Z, CUI_MOD_CTRL); run(2);
    CHECK(text_is(original) && !ec_doc_can_undo(&shown()->doc));
    CHECK(shown()->view.anchor == 0 && shown()->view.caret == sizeof original - 1);
    key(CUI_KEY_Y, CUI_MOD_CTRL); run(2);
    CHECK(text_is(filled));
    CHECK(ec_shortcut_set(&app.prefs, command, "", NULL, 0));
}

static void test_wheel(void) {
    static const char lines[] = "first\nsecond\nthird\nfourth\nfifth\n";
    CHECK(ec_app_open_text(&app, "wheel.txt", lines, sizeof lines - 1));
    mouse(420, 200, 2);
    cui_input_scroll(ui, 0, -0.5f);
    run(1);
    CHECK(shown()->view.top_line == 0);
    cui_input_scroll(ui, 0, -0.5f);
    run(1);
    CHECK(shown()->view.top_line == 1);
    CHECK(shown()->view.caret == 0);
    cui_input_scroll(ui, 0, 1);
    run(1);
    CHECK(shown()->view.top_line == 0);
}

static void test_virtual_space(void) {
    static const char original[] = "alpha\r\nbeta";
    const int command = EC_EDIT_ALLOW_VIRTUAL_SPACE;
    char path[1200], text[2048], column_json[40], expected[256];
    ec_app restored;
    size_t physical_end = strlen("alpha");
    int cells, column;

    CHECK(ec_app_open_text(&app, "virtual-space.txt", original, sizeof original - 1));
    run(2);
    CHECK(!app.allow_virtual_space && !shown()->view.allow_virtual_space);
    CHECK(ec_shortcut_set(&app.prefs, command, "Ctrl+Alt+F10", NULL, 0));
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT);
    CHECK(app.allow_virtual_space && shown()->view.allow_virtual_space);
    key(CUI_KEY_END, 0);
    key(CUI_KEY_RIGHT, 0);
    CHECK(shown()->view.caret == physical_end && ec_view_virtual_cells(&shown()->view) == 1);
    click(270, 84);
    cells = ec_view_virtual_cells(&shown()->view);
    column = ec_view_caret_col(&shown()->view);
    CHECK(shown()->view.caret == physical_end && cells > 1 && cells < 100 && !shown()->doc.modified);
    shot("29-virtual-space");
    snprintf(path, sizeof path, "%s%cvirtual-space-fixture.json", config, EC_SEP);
    remove(path);
    CHECK(ec_inspect_start(&app.inspect, path, false));
    run(2);
    snprintf(column_json, sizeof column_json, "\"column\":%d", column + 1);
    CHECK(read_probe(path, text, sizeof text) && strstr(text, column_json));
    ec_inspect_free(&app.inspect);
    remove(path);
    snprintf(expected, sizeof expected, "alpha%*s字\r\nbeta", cells, "");
    type("字");
    CHECK(text_is(expected) && ec_view_virtual_cells(&shown()->view) == 0);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(original) && shown()->view.caret == physical_end);
    for (int i = 0; i < 150; i++) {
        cui_input_key(ui, CUI_KEY_RIGHT, true, 0);
        cui_input_key(ui, CUI_KEY_RIGHT, false, 0);
    }
    run(2);
    CHECK(shown()->view.caret == physical_end && ec_view_virtual_cells(&shown()->view) == 150);
    CHECK(shown()->view.scroll_x > 0 && text_is(original));
    key(CUI_KEY_END, 0);
    CHECK(shown()->view.scroll_x == 0 && ec_view_virtual_cells(&shown()->view) == 0);

    CHECK(ec_session_save(&app));
    ec_app_init(&restored, config);
    ec_session_load(&restored);
    CHECK(restored.allow_virtual_space);
    CHECK(ec_app_new(&restored) >= 0 && restored.docs[restored.active].view.allow_virtual_space);
    ec_app_free(&restored);

    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT);
    CHECK(!app.allow_virtual_space && !ec_view_virtual_cells(&shown()->view) && shown()->view.caret == physical_end);
    key(CUI_KEY_RIGHT, 0);
    CHECK(shown()->view.caret == (size_t)(strstr(original, "beta") - original));
    CHECK(ec_shortcut_set(&app.prefs, command, "", NULL, 0));
}

static void test_column_selection(void) {
    static const char original[] = "abcde\nc\nxyz12";
    static const char copied[] = "bc\n  \nyz";
    size_t first, last;
    int left, right;
    char path[1200], snapshot[2048];
    CHECK(ec_app_open_text(&app, "column-selection.txt", original, sizeof original - 1));
    mouse(850, 600, 2);
    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_C, CUI_MOD_ALT);
    CHECK(ec_view_column_mode(&shown()->view) == EC_COLUMN_TRACK);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_ENTER, 0);
    CHECK(ec_view_column_mode(&shown()->view) == EC_COLUMN_SELECTED && text_is(original));
    CHECK(ec_view_column_range(&shown()->view, &first, &left, &last, &right));
    CHECK(first == 0 && last == 2 && left == 1 && right == 3);
    snprintf(path, sizeof path, "%s%ccolumn-fixture.json", config, EC_SEP);
    remove(path);
    CHECK(ec_inspect_start(&app.inspect, path, false));
    run(2);
    CHECK(read_probe(path, snapshot, sizeof snapshot) && strstr(snapshot,
          "\"column_selection\":{\"first_line\":1,\"last_line\":3,\"left_column\":2,\"right_column\":4,\"tracking\":false}"));
    ec_inspect_free(&app.inspect);
    remove(path);
    key(CUI_KEY_DELETE, CUI_MOD_CTRL);  /* stream-only Delete to End of Word */
    CHECK(text_is(original) && ec_view_column_mode(&shown()->view) == EC_COLUMN_SELECTED);
    key(CUI_KEY_C, CUI_MOD_CTRL);
    const char *clip = cui_get_clipboard_text(ui);
    CHECK(clip && strcmp(clip, copied) == 0);
    type("!");
    CHECK(text_is("a!de\nc!\nx!12"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(original) && !ec_doc_can_undo(&shown()->doc));

    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_E, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(ec_view_column_mode(&shown()->view) == EC_COLUMN_MARK);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    key(CUI_KEY_LEFT, 0);
    key(CUI_KEY_E, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(ec_view_column_range(&shown()->view, &first, &left, &last, &right));
    CHECK(first == 0 && last == 2 && left == 0 && right == 4);
    CHECK(ec_shortcut_set(&app.prefs, EC_EDIT_FILL_SELECTION, "Ctrl+Alt+F10", NULL, 0));
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT); run(2);
    CHECK(app.fill_open && app.fill_column && app.fill_mode == EC_FILL_INSERT);
    type("uv");
    shot("31-column-fill");
    key(CUI_KEY_TAB, 0);
    key(CUI_KEY_TAB, 0);
    key(CUI_KEY_TAB, 0);
    key(CUI_KEY_SPACE, 0);
    CHECK(app.fill_mode == EC_FILL_REPEAT);
    key(CUI_KEY_TAB, CUI_MOD_SHIFT);
    key(CUI_KEY_TAB, CUI_MOD_SHIFT);
    key(CUI_KEY_TAB, CUI_MOD_SHIFT);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(!app.fill_open && text_is("uvuve\nuvuv\nuvuv2"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(original));
    CHECK(ec_shortcut_set(&app.prefs, EC_EDIT_FILL_SELECTION, "", NULL, 0));

    key(CUI_KEY_HOME, CUI_MOD_CTRL); run(2);
    CHECK(app.inspect.has_ime_anchor);
    cui_rect origin = app.inspect.ime_anchor;
    float cell = cui_measure_text(ui, CUI_FONT_MONO, app.font_size, "M", 1).width;
    mouse(origin.x + cell * 1.25f, origin.y + origin.h * .5f, 1);
    cui_input_key(ui, CUI_KEY_NONE, false, CUI_MOD_ALT);
    button(CUI_MOUSE_LEFT, true);
    mouse(origin.x + cell * 3.25f, origin.y + origin.h * 2.5f, 1);
    button(CUI_MOUSE_LEFT, false);
    cui_input_key(ui, CUI_KEY_NONE, false, 0);
    CHECK(ec_view_column_range(&shown()->view, &first, &left, &last, &right));
    CHECK(ec_view_column_mode(&shown()->view) == EC_COLUMN_SELECTED);
    CHECK(first == 0 && last == 2 && left == 1 && right == 3);
    shot("30-column-drag");
    cui_set_clipboard_text(ui, "before drag copy");
    key(CUI_KEY_C, CUI_MOD_CTRL);
    clip = cui_get_clipboard_text(ui);
    CHECK(clip && strcmp(clip, copied) == 0);
    key(CUI_KEY_ESCAPE, 0);
    CHECK(ec_view_column_mode(&shown()->view) == EC_COLUMN_NONE && text_is(original));

    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_C, CUI_MOD_ALT);
    mouse(origin.x + cell * 2.25f, origin.y + origin.h * 1.5f, 1);
    CHECK(ec_view_column_mode(&shown()->view) == EC_COLUMN_TRACK && shown()->view.column.col == 2);
    button(CUI_MOUSE_LEFT, true);
    run(1);                                             /* holding the button cannot start a stream drag */
    button(CUI_MOUSE_LEFT, false);
    CHECK(ec_view_column_range(&shown()->view, &first, &left, &last, &right));
    CHECK(ec_view_column_mode(&shown()->view) == EC_COLUMN_SELECTED && first == 0 && last == 1 && left == 0 && right == 2);
}

static void select_paste_fixture(void) {
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_C, CUI_MOD_ALT);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_ENTER, 0);
}

static void test_fixed_column_paste(void) {
    static const char original[] = "abcde\ncdefg\nxyz12";
    static const char pasted[] = "aXde\ncYfg\nxZ12";
    int command = EC_EDIT_FIXED_COLUMN_PASTE;
    ec_app restored;
    char path[1200], contents[16384];

    CHECK(!app.fixed_column_paste);
    CHECK(ec_app_open_text(&app, "fixed-column-paste.txt", original, sizeof original - 1));
    mouse(850, 600, 2);
    cui_set_clipboard_text(ui, "X\r\nY\r\nZ");
    select_paste_fixture();
    key(CUI_KEY_V, CUI_MOD_CTRL);
    CHECK(text_is(pasted) && ec_view_caret_line(&shown()->view) == 0 && ec_view_caret_col(&shown()->view) == 2);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(original));

    CHECK(ec_shortcut_set(&app.prefs, command, "Ctrl+Alt+F10", NULL, 0));
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT);
    CHECK(app.fixed_column_paste && shown()->view.fixed_column_paste);
    CHECK(app.count > 1 && app.docs[0].view.fixed_column_paste);
    select_paste_fixture();
    key(CUI_KEY_V, CUI_MOD_CTRL);
    CHECK(text_is(pasted) && ec_view_caret_line(&shown()->view) == 2 && ec_view_caret_col(&shown()->view) == 3);
    CHECK(ec_view_column_mode(&shown()->view) == EC_COLUMN_NONE && !ec_view_has_sel(&shown()->view));
    shot("32-fixed-column-paste");
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(original) && !ec_doc_can_undo(&shown()->doc));
    key(CUI_KEY_Y, CUI_MOD_CTRL);
    CHECK(text_is(pasted) && ec_view_caret_line(&shown()->view) == 2 && ec_view_caret_col(&shown()->view) == 3);

    CHECK(ec_session_save(&app));
    snprintf(path, sizeof path, "%s%csession.ini", config, EC_SEP);
    CHECK(read_probe(path, contents, sizeof contents) && strstr(contents, "fixed_column_paste=1"));
    ec_app_init(&restored, config);
    ec_session_load(&restored); /* the return value reports whether tabs were restored */
    CHECK(restored.fixed_column_paste);
    CHECK(ec_app_new(&restored) >= 0 && restored.docs[restored.active].view.fixed_column_paste);
    ec_app_free(&restored);

    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT);
    CHECK(!app.fixed_column_paste && !shown()->view.fixed_column_paste);
    CHECK(ec_shortcut_set(&app.prefs, command, "", NULL, 0));
}

static void test_function_list(void) {
    static const char code[] = "# def ignored():\r\nclass Example:\r\n    def alpha(self):\r\n        pass\r\n\r\nasync def bravo(arg):\r\n    return arg\r\n";
    static const char other[] = "# header\ndef alpha_next():\n    pass\n";
    static const char cpp[] = "// int hidden() {\nvoid declared();\nstatic int sample(int x) {\n    return x;\n}\n";
    ec_functions *f = &app.functions;
    int command = EC_DOC_FUNCTION_PATTERN;
    int dialog_keys = CUI_MOD_CTRL | CUI_MOD_ALT;

    CHECK(ec_app_open_text(&app, "outline.py", code, sizeof code - 1));
    run(2);
    key(CUI_KEY_F11, CUI_MOD_SHIFT); run(2);
    CHECK(app.side.show && app.side.page == EC_SIDE_FUNCTIONS);
    CHECK(f->count == 2 && f->visible_count == 2);
    CHECK(f->count == 2 && strcmp(f->rows[0].text, "def alpha(self):") == 0 && strcmp(f->rows[1].text, "async def bravo(arg):") == 0);
    shot("33-function-list");
    key(CUI_KEY_F11, CUI_MOD_ALT);
    CHECK(shown()->view.caret == (size_t)(strstr(code, "def alpha") - code));
    key(CUI_KEY_F11, CUI_MOD_ALT);
    CHECK(shown()->view.caret == (size_t)(strstr(code, "async def") - code));
    key(CUI_KEY_F11, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(shown()->view.caret == (size_t)(strstr(code, "def alpha") - code));
    key(CUI_KEY_F11, CUI_MOD_CTRL); run(2);
    CHECK(ec_row_list_has_input(ui, &f->list));
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(shown()->view.caret == (size_t)(strstr(code, "async def") - code));
    click(82, 216);
    click(82, 216); run(2);
    CHECK(shown()->view.caret == (size_t)(strstr(code, "def alpha") - code));

    click(99, 151); run(2);
    type("ALPHA");
    CHECK(strcmp(f->filter, "ALPHA") == 0 && f->visible_count == 1);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(ec_row_list_has_input(ui, &f->list));
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(shown()->view.caret == (size_t)(strstr(code, "def alpha") - code));
    click(18, 185); run(2);
    CHECK(f->retain_filter);
    CHECK(ec_session_save(&app));
    {
        ec_app restored;
        ec_app_init(&restored, config);
        ec_session_load(&restored);
        CHECK(restored.functions.retain_filter);
        ec_app_free(&restored);
    }
    CHECK(ec_app_open_text(&app, "outline-switch.py", other, sizeof other - 1));
    run(2);
    CHECK(strcmp(f->filter, "ALPHA") == 0 && f->visible_count == 1);
    click(18, 185); run(2);
    CHECK(!f->retain_filter);
    CHECK(ec_app_open_text(&app, "outline.py", code, sizeof code - 1));
    run(2);
    CHECK(!f->filter[0] && f->visible_count == 2);

    click(570, 252); run(2);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    type("def added():\n");
    CHECK(f->count == 3);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(f->count == 2 && text_is(code));

    CHECK(ec_shortcut_set(&app.prefs, command, "Ctrl+Alt+F10", NULL, 0));
    key(CUI_KEY_F10, dialog_keys); run(2);
    CHECK(f->dialog_open && app.dialog_open && strstr(f->draft_pattern, "def"));
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_BACKSPACE, 0);
    type("[");
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(f->dialog_open && f->error[0] && f->count == 2);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_BACKSPACE, 0);
    type("bravo");
    key(CUI_KEY_TAB, 0);
    key(CUI_KEY_SPACE, 0);
    CHECK(f->draft_partial);
    shot("34-function-pattern");
    key(CUI_KEY_TAB, CUI_MOD_SHIFT);
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(!f->dialog_open && shown()->function_pattern_override);
    CHECK(f->count == 1 && strcmp(f->rows[0].text, "bravo") == 0 &&
          f->rows[0].line == ec_doc_line_of(&shown()->doc, (size_t)(strstr(code, "async def") - code)));
    CHECK(ec_shortcut_set(&app.prefs, command, "", NULL, 0));

    CHECK(ec_app_open_text(&app, "outline-test.c", cpp, sizeof cpp - 1));
    run(2);
    CHECK(f->count == 1 && f->rows[0].line == 2);
    {
        static const char first[] = "def first():\n    pass\n";
        static const char middle[] = "# ordinary comment\n";
        static const char last[] = "def last():\n    pass\n";
        enum { REPEATS = 1800 };
        char large[sizeof(first) - 1 + (sizeof(middle) - 1) * REPEATS + sizeof(last)];
        memcpy(large, first, sizeof(first) - 1);
        size_t at = sizeof(first) - 1;
        for (int i = 0; i < REPEATS; i++, at += sizeof(middle) - 1) memcpy(large + at, middle, sizeof(middle) - 1);
        memcpy(large + at, last, sizeof(last));
        CHECK(ec_app_open_text(&app, "outline-large.py", large, sizeof large - 1));
        run(1);
        CHECK(f->scan_line > 0 && f->scan_line < f->scan_end);
        run(40);
        CHECK(f->scan_line == f->scan_end);
        CHECK(f->count == 2 && strcmp(f->rows[1].text, "def last():") == 0);
    }
    key(CUI_KEY_F11, CUI_MOD_SHIFT); run(2);
    CHECK(!app.side.show);
}

static void open_permanent_function_pattern(void) {
    open_preferences();
    if (app.preferences.page != 4) pref_page("Settings & Syntax");
    run(2);
    CHECK(app.preferences.page == 4);
    pref_button("Func Pattern");
    CHECK(app.preferences.function_mode);
}

static void test_permanent_function_pattern(void) {
    static const char source[] = "# SECTION setup\ndef builtin():\n    pass\n# SECTION finish\n";
    static const char pattern[] = "SECTION [a-z]+";
    const int command = EC_DOC_FUNCTION_PATTERN;
    const int modifiers = CUI_MOD_CTRL | CUI_MOD_ALT;
    ec_preferences_dialog *dlg = &app.preferences;
    ec_functions *list = &app.functions;

    CHECK(ec_app_open_text(&app, "outline-profile.py", source, sizeof source - 1));
    run(2);
    key(CUI_KEY_F11, CUI_MOD_SHIFT); run(2);
    CHECK(app.side.show && list->count == 1 && strcmp(list->rows[0].text, "def builtin():") == 0);
    open_permanent_function_pattern();
    CHECK(dlg->function_default && dlg->function_type == ec_file_type_of_stx("python"));
    pref_tick("Use default");
    CHECK(!dlg->function_default);
    preferences_control("permanent function pattern", NULL, (int)dlg->function_edit_generation, 0, "[");
    pref_button("OK");
    CHECK(dlg->open && dlg->function_error[0] && list->count == 1);
    preferences_control("permanent function pattern", NULL, (int)dlg->function_edit_generation, 0, pattern);
    pref_tick("Partial display");
    CHECK(dlg->function_partial);
    shot("37-permanent-function-pattern");
    pref_button("OK");
    CHECK(!dlg->open);
    const ec_function_profile *profile = ec_function_profile_get(&app.prefs, "Python");
    CHECK(profile && profile->partial && strcmp(profile->pattern, pattern) == 0);
    CHECK(list->count == 2 && strcmp(list->rows[0].text, "SECTION setup") == 0);
    CHECK(ec_session_save(&app));
    {
        ec_app restored;
        ec_app_init(&restored, config);
        ec_session_load(&restored);
        profile = ec_function_profile_get(&restored.prefs, "Python");
        CHECK(profile && profile->partial && strcmp(profile->pattern, pattern) == 0);
        ec_app_free(&restored);
    }

    key(CUI_KEY_F11, CUI_MOD_ALT); run(2);
    CHECK(shown()->view.caret == (size_t)(strstr(source, "# SECTION finish") - source));
    CHECK(ec_shortcut_set(&app.prefs, command, "Ctrl+Alt+F10", NULL, 0));
    key(CUI_KEY_F10, modifiers); run(2);
    CHECK(list->dialog_open && list->draft_partial && strcmp(list->draft_pattern, pattern) == 0);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    key(CUI_KEY_BACKSPACE, 0);
    type("builtin");
    key(CUI_KEY_ENTER, 0); run(2);
    CHECK(shown()->function_pattern_override && list->count == 1 && strcmp(list->rows[0].text, "builtin") == 0);
    CHECK(ec_app_open_text(&app, "outline-profile-other.py", source, sizeof source - 1));
    run(2);
    CHECK(!shown()->function_pattern_override && list->count == 2 && strcmp(list->rows[0].text, "SECTION setup") == 0);
    CHECK(ec_app_open_text(&app, "outline-profile.py", source, sizeof source - 1));
    run(2);
    key(CUI_KEY_F10, modifiers); run(2);
    CHECK(list->dialog_open && strcmp(list->draft_pattern, "builtin") == 0);
    click(604, 441); run(2);
    CHECK(strcmp(list->draft_pattern, pattern) == 0 && list->draft_partial);
    click(752, 441); run(2);
    CHECK(!list->dialog_open && !shown()->function_pattern_override && list->count == 2);

    open_permanent_function_pattern();
    CHECK(!dlg->function_default && strcmp(dlg->function_pattern, pattern) == 0);
    pref_tick("Use default");
    CHECK(dlg->function_default);
    pref_button("Cancel");
    CHECK(!dlg->open && ec_function_profile_get(&app.prefs, "Python") && list->count == 2);
    open_permanent_function_pattern();
    pref_tick("Use default");
    pref_button("OK");
    CHECK(!dlg->open && !ec_function_profile_get(&app.prefs, "Python"));
    CHECK(list->count == 1 && strcmp(list->rows[0].text, "def builtin():") == 0);
    CHECK(ec_shortcut_set(&app.prefs, command, "", NULL, 0));
    key(CUI_KEY_F11, CUI_MOD_SHIFT); run(2);
    CHECK(!app.side.show);
}

static bool syntax_has_token(ec_document *d, const ec_lexer *lexer, size_t line, const char *word, ec_token_kind kind) {
    ec_lex_state state;
    ec_token tokens[64];
    char text[256];
    size_t count, start = ec_doc_line_start(&d->doc, line);
    size_t len = ec_view_line_len(&d->view, line);
    if (len >= sizeof text || !ec_lex_state_at(lexer, &d->doc, &d->lex, line, &state)) return false;
    ec_doc_copy(&d->doc, start, start + len, text, sizeof text);
    const char *found = strstr(text, word);
    if (!found || !ec_syntax_line(lexer, text, len, &state, tokens, 64, &count)) return false;
    for (size_t i = 0; i < count; i++) {
        if (tokens[i].pos == (size_t)(found - text) && tokens[i].len == strlen(word) && tokens[i].kind == kind) return true;
    }
    return false;
}

static void test_go_and_rust_syntax(void) {
    static const char go_code[] = "package main\n\n// A Go program.\nfunc main() {\n"
                                  "    var n int = len(`go\nraw`)\n    println(\"hello\", n, 42, nil)\n}\n";
    static const char rust_code[] = "/* outer\n   /* inner */\n   still a comment */\n"
                                    "fn show<'a>(name: &'a str) -> Option<u32> {\n"
                                    "    println!(\"Hello, {name}\");\n    Some(42)\n}\n";
    ec_lexer lexer;
    size_t count;

    ec_file_types(&count);
    CHECK(count == 15);
    CHECK(ec_file_type_of_name("dir/main.GO") >= 0 && ec_file_type_of_name("dir/main.GO") == ec_file_type_of_stx("go"));
    CHECK(ec_file_type_of_name("dir/lib.RS") >= 0 && ec_file_type_of_name("dir/lib.RS") == ec_file_type_of_stx("rust"));

    CHECK(ec_app_open_text(&app, "highlight.go", go_code, sizeof go_code - 1));
    ec_document *d = shown();
    bool loaded = ec_app_lexer(&app, d, &lexer);
    CHECK(loaded && strcmp(lexer.syn->title, "Go") == 0 && lexer.host == NULL);
    CHECK(loaded && strcmp(ec_app_comment_prefix(d), "//") == 0);
    CHECK(loaded && syntax_has_token(d, &lexer, 0, "package", EC_TOKEN_KEYWORD));
    CHECK(loaded && syntax_has_token(d, &lexer, 0, "main", EC_TOKEN_NAMESPACE));
    CHECK(loaded && syntax_has_token(d, &lexer, 3, "func", EC_TOKEN_KEYWORD));
    CHECK(loaded && !syntax_has_token(d, &lexer, 3, "main", EC_TOKEN_NAMESPACE));
    CHECK(loaded && syntax_has_token(d, &lexer, 4, "int", EC_TOKEN_KEYWORD + 1));
    CHECK(loaded && syntax_has_token(d, &lexer, 4, "len", EC_TOKEN_KEYWORD + 3));
    CHECK(loaded && syntax_has_token(d, &lexer, 5, "raw`", EC_TOKEN_STRING));
    CHECK(loaded && syntax_has_token(d, &lexer, 6, "\"hello\"", EC_TOKEN_STRING));
    CHECK(loaded && syntax_has_token(d, &lexer, 6, "42", EC_TOKEN_NUMBER));
    CHECK(loaded && syntax_has_token(d, &lexer, 6, "nil", EC_TOKEN_KEYWORD + 2));
    CHECK(loaded && syntax_has_token(d, &lexer, 2, "// A Go program.", EC_TOKEN_COMMENT));
    shot("35-syntax-go");

    CHECK(ec_app_open_text(&app, "highlight.rs", rust_code, sizeof rust_code - 1));
    d = shown();
    loaded = ec_app_lexer(&app, d, &lexer);
    CHECK(loaded && strcmp(lexer.syn->title, "Rust") == 0 && lexer.host == NULL);
    CHECK(loaded && strcmp(ec_app_comment_prefix(d), "//") == 0);
    CHECK(loaded && syntax_has_token(d, &lexer, 2, "   still a comment */", EC_TOKEN_COMMENT));
    CHECK(loaded && syntax_has_token(d, &lexer, 3, "fn", EC_TOKEN_KEYWORD));
    CHECK(loaded && syntax_has_token(d, &lexer, 3, "str", EC_TOKEN_KEYWORD + 1));
    CHECK(loaded && syntax_has_token(d, &lexer, 3, "Option", EC_TOKEN_KEYWORD + 3));
    CHECK(loaded && syntax_has_token(d, &lexer, 4, "println", EC_TOKEN_KEYWORD + 5));
    CHECK(loaded && syntax_has_token(d, &lexer, 4, "\"Hello, {name}\"", EC_TOKEN_STRING));
    CHECK(loaded && syntax_has_token(d, &lexer, 5, "Some", EC_TOKEN_KEYWORD + 2));
    shot("36-syntax-rust");

    /* Old custom associations can use these names or extensions. A reload
     * must accept the saved table and custom entries take precedence. */
    const ec_custom_file_type custom[] = {
        { "Go", "go", "cpp", "", "//" }, { "My Rust", "rs", "cpp", "", "//" },
    };
    char *exe = ec_host_exe_dir();
    CHECK(ec_file_types_set_custom(custom, 2, NULL, 0));
    ec_file_types_init(config, exe);
    int user_go = ec_file_type_of_name_exact("Go"), user_rust = ec_file_type_of_name_exact("My Rust");
    CHECK(ec_file_types_custom_copy(NULL, 0) == 2);
    CHECK(user_go >= 0 && ec_file_type_of_name("main.go") == user_go && ec_file_type_of_stx("go") == -1);
    CHECK(user_rust >= 0 && ec_file_type_of_name("lib.rs") == user_rust && ec_file_type_of_stx("rust") != user_rust);
    CHECK(ec_file_types_set_custom(NULL, 0, NULL, 0));
    ec_file_types_init(config, exe);
    free(exe);
    CHECK(ec_file_type_of_name("main.go") == ec_file_type_of_stx("go") && ec_file_type_of_name("lib.rs") == ec_file_type_of_stx("rust"));
}

static void template_menu(void) {
    click(EC_MENU_FILE_X, EC_MENU_FILE_Y);
    mouse(52, 61, 20);
}

static void choose_template(int index) {
    template_menu();
    mouse(248, 163, 20);
    mouse(444, 169, 2);
    click(444, 169 + 32 * (float)index);
    run(2);
}

static void test_templates(void) {
    static const char source[] = "# 模板\r\nint ^!value = 0;\r\n// ^^! ^!\r\n";
    static const char expanded[] = "# 模板\r\nint value = 0;\r\n// ^! \r\n";
    char path[1200], temporary[1240], restored_source[256];
    snprintf(path, sizeof path, "%s%ccustom starter.cpp", config, EC_SEP);
    snprintf(temporary, sizeof temporary, "%s.tmp", path);
    CHECK(ec_host_publish(path, temporary, source, sizeof source - 1, true));
    CHECK(app.prefs.templates.count == 4);
    template_menu();
    mouse(248, 163, 20);
    shot("39-template-new-menu");
    click(250, 196); run(2);
    CHECK(app.preferences.open && app.preferences.draft.templates.count == 4);
    pref_button("Add");
    CHECK(app.preferences.draft.templates.count == 5);
    pref_button("OK");
    CHECK(app.preferences.open && app.preferences.template_error[0]);
    preferences_control("template name", NULL, (int)app.preferences.template_generation, 0, "Custom starter");
    preferences_control("template path", NULL, (int)app.preferences.template_generation, 0, path);
    for (int i = 0; i < 4; i++) pref_button("Up");
    CHECK(app.preferences.template_index == 0);
    shot("38-templates-preferences");
    pref_button("OK");
    CHECK(!app.preferences.open && app.prefs.templates.count == 5);
    CHECK(strcmp(app.prefs.templates.entries[0].name, "Custom starter") == 0);
    CHECK(strcmp(app.prefs.templates.entries[0].path, path) == 0);
    CHECK(ec_session_save(&app));
    {
        ec_app restored;
        ec_app_init(&restored, config);
        ec_session_load(&restored);
        CHECK(restored.prefs.templates.count == 5);
        CHECK(strcmp(restored.prefs.templates.entries[0].name, "Custom starter") == 0);
        CHECK(strcmp(restored.prefs.templates.entries[0].path, path) == 0);
        ec_app_free(&restored);
    }

    int recent = app.recent_count;
    choose_template(0);
    CHECK(text_is(expanded));
    CHECK(shown() && !shown()->doc.path && shown()->doc.modified && shown()->file_type == ec_file_type_of_stx("cpp"));
    CHECK(shown() && shown()->view.caret == (size_t)(strstr(expanded, "value") - expanded));
    CHECK(app.recent_count == recent);
    CHECK(read_probe(path, restored_source, sizeof restored_source) == sizeof source - 1 && strcmp(restored_source, source) == 0);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(""));
    key(CUI_KEY_Y, CUI_MOD_CTRL);
    CHECK(text_is(expanded));
    CHECK(remove(path) == 0);
    int documents = app.count;
    choose_template(0);
    CHECK(app.count == documents && text_is(expanded) && strstr(app.status, "Cannot read template"));

    template_menu();
    click(250, 196); run(2);
    CHECK(app.preferences.open);
    pref_button("Reset Default");
    CHECK(app.preferences.draft.templates.count == 4);
    pref_button("Cancel");
    CHECK(app.prefs.templates.count == 5);
    template_menu();
    click(250, 196); run(2);
    pref_button("Reset Default");
    pref_button("OK");
    CHECK(app.prefs.templates.count == 4);
    choose_template(1);
    CHECK(shown() && !shown()->doc.path && shown()->file_type == ec_file_type_of_stx("cpp"));
    char *result = text();
    CHECK(result && strstr(result, "int main()") && !strstr(result, "^!"));
    free(result);
}

static void test_inspect(void) {
    char path[1200], text[2048];
    ec_inspector second = { 0 };
    const char *clean = "{\"version\":1,\"status\":\"closed\"}\n";
    const char *sample_line = "\"中文\\\t";
    char selection[128];
    snprintf(path, sizeof path, "%s%cinspect-fixture.json", config, EC_SEP);
    remove(path);
    CHECK(ec_inspect_start(&app.inspect, path, false));
    CHECK(!ec_inspect_start(&second, path, true));
    CHECK(read_probe(path, text, sizeof text) && strstr(text, "\"status\":\"starting\""));
    run(2);
    CHECK(read_probe(path, text, sizeof text) && strstr(text, "\"caret\"") && strstr(text, "\"ime_anchor\":{") && !strstr(text, "line_text"));
    ec_inspect_free(&app.inspect);
    CHECK(read_probe(path, text, sizeof text) && strcmp(text, clean) == 0);
    remove(path);
    CHECK(ec_inspect_start(&app.inspect, path, true));
    key(CUI_KEY_N, CUI_MOD_CTRL);
    type(sample_line);
    key(CUI_KEY_LEFT, CUI_MOD_SHIFT);
    run(2);
    CHECK(read_probe(path, text, sizeof text) && strstr(text, "\"line_text\":\"\\\"中文\\\\\\u0009\""));
    snprintf(selection, sizeof selection, "\"selection\":{\"start_byte\":%zu,\"end_byte\":%zu}",
             (size_t)(strchr(sample_line, '\t') - sample_line), strlen(sample_line));
    CHECK(strstr(text, selection));
    ec_inspect_free(&app.inspect);
    CHECK(read_probe(path, text, sizeof text) && strcmp(text, clean) == 0);
    remove(path);
}

/* The middle of a control of a dialog, by the dialog's title and the name the
 * control was made with. A dialog keeps its controls in a scope of its own,
 * made again here as cui_dialog_begin makes it; a checkbox's id carries a
 * mark of its own (cui_checkbox_ex). The scope holds the count of the dialog's
 * openings too: most of them count with doc_options.generation, Set Font with
 * its own. */
static bool control_in(const char *dialog, unsigned generation, const char *id, cui_id mark, float *x, float *y) {
    cui_id scope = cui_make_id(ui, dialog) ^ 0xD1A106u;
    cui_rect r;
    cui_push_id_int(ui, (int)scope);
    cui_push_id_int(ui, (int)generation);                    /* the controls are new each time a dialog opens */
    r = cui_get_rect(ui, cui_make_id(ui, id) ^ mark);
    cui_pop_id(ui);
    cui_pop_id(ui);
    if (r.w <= 0 || r.h <= 0) return false;
    *x = r.x + r.w * 0.5f;
    *y = r.y + r.h * 0.5f;
    return true;
}

static bool control(const char *dialog, const char *id, cui_id mark, float *x, float *y) {
    return control_in(dialog, app.doc_options.generation, id, mark, x, y);
}

static void dialog_click(const char *dialog, const char *id) {
    float x = 0, y = 0;
    bool found = control(dialog, id, 0, &x, &y);
    CHECK(found);
    if (found) click(x, y);
}

/* A button of a dialog whose controls are made the same way each time it
 * shows (the question about saving): no count of openings in their ids. */
static void plain_click(const char *dialog, const char *id) {
    cui_id scope = cui_make_id(ui, dialog) ^ 0xD1A106u;
    cui_rect r;
    cui_push_id_int(ui, (int)scope);
    r = cui_get_rect(ui, cui_make_id(ui, id));
    cui_pop_id(ui);
    CHECK(r.w > 0 && r.h > 0);
    if (r.w > 0 && r.h > 0) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

static void dialog_tick(const char *dialog, const char *label) {
    float x = 0, y = 0;
    bool found = control(dialog, label, 0xC0EC0001u, &x, &y);
    CHECK(found);
    if (found) click(x, y);
}

static void dialog_field(const char *dialog, const char *id, const char *value) {
    float x = 0, y = 0;
    bool found = control(dialog, id, 0, &x, &y);
    CHECK(found);
    if (found) test_field(x, y, value);
}

/* The hash cui__hash of the interface library (cui_core.c), with which a
 * radio button's id is mixed with its option: the public headers do not give it. */
static uint32_t ec_hash(const void *data, size_t len, uint32_t seed) {
    const unsigned char *p = (const unsigned char *)data;
    uint32_t h = 2166136261u ^ seed;
    for (size_t i = 0; i < len; i++) { h ^= p[i]; h *= 16777619u; }
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return h ? h : 1;
}

/* A radio button of a dialog, by its label and its option, as cui_radio_ex names them */
static void dialog_radio(const char *dialog, const char *label, int option) {
    cui_id scope = cui_make_id(ui, dialog) ^ 0xD1A106u;
    cui_rect r;
    cui_push_id_int(ui, (int)scope);
    cui_push_id_int(ui, (int)app.doc_options.generation);
    r = cui_get_rect(ui, ec_hash(&option, sizeof option, cui_make_id(ui, label) ^ 0x4AD10003u));
    cui_pop_id(ui);
    cui_pop_id(ui);
    CHECK(r.w > 0 && r.h > 0);
    if (r.w > 0 && r.h > 0) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

/* A row of a list, by its title (cui_list_item) */
static void dialog_row(const char *dialog, const char *name) {
    float x = 0, y = 0;
    bool found = control(dialog, name, 0x115E0008u, &x, &y);
    CHECK(found);
    if (found) click(x, y);
}

/* A command that has no key of its own runs from a key bound to it for the
 * time: through the queue, the way its menu item runs it. */
static int bound_command;        /* the command the key was bound to last */

static void run_keyed(int command) {
    if (bound_command) CHECK(ec_shortcut_set(&app.prefs, bound_command, "", NULL, 0));
    bound_command = 0;
    CHECK(ec_shortcut_set(&app.prefs, command, "Ctrl+Alt+F10", NULL, 0));
    bound_command = command;
    run(2);
    key(CUI_KEY_F10, CUI_MOD_CTRL | CUI_MOD_ALT);
}

static void unbind_key(void) {
    if (bound_command) CHECK(ec_shortcut_set(&app.prefs, bound_command, "", NULL, 0));
    bound_command = 0;
    run(2);
}

static char picked[1200];         /* the file the test's Save As dialog "gives" */

static bool on_pick_path(ec_app *a, bool saving, char *path, size_t cap) {
    (void)a;
    (void)saving;
    snprintf(path, cap, "%s", picked);
    return true;
}

static void test_bytes(const char *path, const void *bytes, size_t n) {
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f) { CHECK(fwrite(bytes, 1, n, f) == n); fclose(f); }
}

static bool status_has(const char *part) { return strstr(app.status, part) != NULL; }

#define EC_WRAP_DIALOG "Word Wrap Options"

/* Word wrap as the editor shows it (the rows a line takes on the screen, the
 * keys and the pointer by rows), Word Wrap Options, Tab/Indent, Go to
 * Line/Offset, Go to Column, and the marks of View > White Spaces. */
static void test_word_wrap(void) {
    /* at the format column 20 the first line is four rows; the places below are taken from the text, not counted */
    static const char wrapped[] = "alpha bravo charlie delta echo foxtrot golf hotel india juliet kilo lima\nsecond line here\nthird\n";
    /* what Save wrapped lines with CR/LF writes for it: a break where every row but the last of a line ends */
    static const char saved[] = "alpha bravo charlie \ndelta echo foxtrot \ngolf hotel india \njuliet kilo lima\nsecond line here\nthird\n";
    static const char indent_text[] = "if (x) {\n";
    static const char goto_text[] = "one\ntwo\nthree\n";
    static const char spaces_text[] = "a\tb c  \nd\r\n";
    char long_line[360], path[1200], *got;
    size_t len, limit, rows, start, end = 0, at, prev, second, golf, line, row_end;
    row_end = strlen("alpha bravo charlie ");                /* the cells the first row of the first line shows: the blank that ends it fits */
    float cell;
    cui_rect anchor;
    ec_app again;
    ec_view *v;

    /* at the window edge: no row is wider than the text area, and each begins after the one before */
    for (int i = 0; i < 70; i++) memcpy(long_line + i * 5, "word ", 5);
    memcpy(long_line + 350, "\nlast\n", 6);
    CHECK(ec_app_open_text(&app, "wrap-long.txt", long_line, 356));
    run(2);
    v = &shown()->view;
    CHECK(v->wrap == EC_WRAP_OFF && ec_view_row_count(v, 0) == 1);   /* a new document does not wrap: EditPlus keeps the setting for the document only */
    key(CUI_KEY_W, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    run(2);
    CHECK(v->wrap == EC_WRAP_WINDOW);
    limit = (size_t)ec_view_wrap_limit(v);
    CHECK(limit >= 8);
    rows = ec_view_row_count(v, 0);
    CHECK(rows >= 3 && ec_view_row_count(v, 1) == 1);
    prev = 0;
    for (size_t k = 0; k < rows; k++) {
        CHECK(ec_view_row_width(v, 0, k) <= (int)limit);
        ec_view_row_range(v, 0, k, &at, &end);
        CHECK((k == 0 || at > prev) && end > at);
        prev = at;
    }
    CHECK(end == 356 - strlen("\nlast\n"));             /* the last row runs on to the end of the line */
    shot("43-word-wrap-window");
    key(CUI_KEY_W, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    run(2);
    CHECK(v->wrap == EC_WRAP_OFF);

    /* Word Wrap Options: the dialog shows the settings of the document; OK gives them to it */
    CHECK(ec_app_open_text(&app, "wrap.txt", wrapped, sizeof wrapped - 1));
    run(2);
    v = &shown()->view;
    second = (size_t)(strstr(wrapped, "second") - wrapped);
    golf = (size_t)(strstr(wrapped, "golf") - wrapped);
    CHECK(v->wrap == EC_WRAP_OFF);
    ec_app_run(&app, EC_DOC_WORD_WRAP_OPTIONS);
    run(3);
    CHECK(app.doc_options.wrap_open && app.dialog_open);
    CHECK(!app.doc_options.wrap_on && app.doc_options.wrap_method == 0 && strcmp(app.doc_options.wrap_col, "80") == 0);
    shot("44-word-wrap-options");
    dialog_field(EC_WRAP_DIALOG, "format column number", "20");
    {
        float x = 0, y = 0;
        CHECK(control(EC_WRAP_DIALOG, "word wrap method", 0, &x, &y));
        click(x, y);                                     /* the list of the methods */
        key(CUI_KEY_DOWN, 0);
        key(CUI_KEY_ENTER, 0);
    }
    CHECK(app.doc_options.wrap_method == 1);
    dialog_tick(EC_WRAP_DIALOG, "Enable word wrap");
    dialog_tick(EC_WRAP_DIALOG, "Save wrapped lines with CR/LF");
    CHECK(app.doc_options.wrap_on && app.doc_options.wrap_save);
    dialog_click(EC_WRAP_DIALOG, "OK");
    run(2);
    CHECK(!app.doc_options.wrap_open);
    CHECK(v->wrap == EC_WRAP_COLUMN && v->wrap_col == 20 && v->wrap_save);

    /* the rows of the first line */
    CHECK(ec_view_row_count(v, 0) == 4 && ec_view_row_count(v, 1) == 1 && ec_view_row_count(v, 2) == 1);
    ec_view_row_range(v, 0, 0, &start, &end);
    CHECK(start == 0 && end == row_end);
    ec_view_row_range(v, 0, 1, &start, &end);
    CHECK(start == row_end && end == golf);
    ec_view_row_range(v, 0, 2, &start, &end);
    CHECK(start == golf && end == (size_t)(strstr(wrapped, "juliet") - wrapped));
    ec_view_row_range(v, 0, 3, &start, &end);
    CHECK(start == (size_t)(strstr(wrapped, "juliet") - wrapped) && end == second - 1);

    /* End is the end of the row, which is where the next row begins: the
     * caret stays at the end of the row it is on; Down goes to the row below
     * and keeps the column */
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    run(1);
    key(CUI_KEY_END, 0);
    run(2);
    CHECK(v->caret == row_end && ec_view_caret_row(v) == 0 && ec_view_caret_x(v) == (int)row_end);
    key(CUI_KEY_END, 0);
    run(2);
    CHECK(v->caret == row_end && ec_view_caret_row(v) == 0);
    key(CUI_KEY_DOWN, 0);
    run(2);
    CHECK(ec_view_caret_row(v) == 1 && v->caret == golf && ec_view_caret_x(v) == ec_view_row_width(v, 0, 1));   /* the column is more than the row shows: its end, where the next row begins */
    key(CUI_KEY_DOWN, 0);
    run(2);
    CHECK(ec_view_caret_row(v) == 2 && ec_view_caret_x(v) == ec_view_row_width(v, 0, 2));
    shot("45-word-wrap-column");

    /* the pointer on a row that is not the first of its line: three cells into the third row */
    key(CUI_KEY_HOME, 0);
    run(2);
    CHECK(v->caret == golf && ec_view_caret_row(v) == 2);
    CHECK(app.inspect.has_ime_anchor);
    anchor = app.inspect.ime_anchor;
    cell = cui_measure_text(ui, CUI_FONT_MONO, app.font_size, "M", 1).width;
    click(anchor.x + cell * 3.5f, anchor.y + anchor.h * 0.5f);
    run(2);
    CHECK(v->caret == golf + 3);
    click(anchor.x + cell * 3.5f, anchor.y + anchor.h * 0.5f - (float)(anchor.h * 2));   /* two rows higher: the same cells of the first row */
    run(2);
    CHECK(v->caret == 3);

    /* Save wrapped lines with CR/LF: the file has a break where each row ends; the document is as it was */
    snprintf(path, sizeof path, "%s%cec-wrap.txt", config, EC_SEP);
    CHECK(ec_doc_set_path(&shown()->doc, path));
    type(" ");
    key(CUI_KEY_BACKSPACE, 0);
    run(2);
    CHECK(shown()->doc.modified && text_is(wrapped));
    ec_app_run(&app, EC_FILE_SAVE);
    run(2);
    CHECK(!shown()->doc.modified && text_is(wrapped));
    got = slurp(path, &len);
    CHECK(got && strcmp(got, saved) == 0);
    if (!got || strcmp(got, saved)) fprintf(stderr, "     the file holds \"%s\", not \"%s\"\n", got ? got : "(none)", saved);
    free(got);

    /* Tab/Indent: the settings are the file type's. Text is told to put two
     * blanks to a stop: a document of Text opened afterwards has them, and a
     * document of another type has its own. */
    {
        ec_tab_indent text = *ec_file_type_tab_indent(0), c = *ec_file_type_tab_indent(ec_file_type_of_name_exact("C/C++"));
        const int c_type = ec_file_type_of_name_exact("C/C++");
        ec_app_run(&app, EC_DOC_TAB_INDENT);
        run(3);
        CHECK(app.doc_options.tab_open && app.doc_options.tab_type == 0);   /* a document without a type is Text */
        CHECK(strcmp(app.doc_options.tab_size, "4") == 0 && strcmp(app.doc_options.indent_open, "{") == 0 && strcmp(app.doc_options.end_statement, ";") == 0);
        CHECK(app.doc_options.insert_spaces && cui_wants_keyboard(ui));   /* the field takes the keyboard as the dialog opens */
        shot("46-tab-indent");
        dialog_field("Tab/Indent", "tab size", "2");
        dialog_click("Tab/Indent", "OK");
        run(2);
        CHECK(!app.doc_options.tab_open && v->tab_size == 2 && !v->use_tabs);
        /* Enter after the open character gives a level more; the close character typed first takes it away */
        CHECK(ec_app_open_text(&app, "indent.txt", indent_text, sizeof indent_text - 1));
        run(2);
        v = &shown()->view;
        CHECK(v->tab_size == 2 && v->indent_open == '{');
        key(CUI_KEY_UP, 0);
        run(1);
        key(CUI_KEY_END, 0);
        run(1);
        key(CUI_KEY_ENTER, 0);
        run(2);
        CHECK(text_is("if (x) {\n  \n"));
        type("}");
        CHECK(text_is("if (x) {\n}\n"));
        /* C/C++ keeps its own, and is told to insert tab characters */
        CHECK(ec_app_open_text(&app, "indent.c", indent_text, sizeof indent_text - 1));
        run(2);
        v = &shown()->view;
        CHECK(v->tab_size == 4 && !v->use_tabs && v->indent_open == '{');
        ec_app_run(&app, EC_DOC_TAB_INDENT);
        run(3);
        CHECK(app.doc_options.tab_type == c_type && strcmp(app.doc_options.tab_size, "4") == 0 && app.doc_options.insert_spaces);
        dialog_tick("Tab/Indent", "Insert spaces instead of tab");
        dialog_click("Tab/Indent", "OK");
        run(2);
        CHECK(!app.doc_options.tab_open && v->use_tabs && v->tab_size == 4);
        key(CUI_KEY_UP, 0);
        run(1);
        key(CUI_KEY_END, 0);
        run(1);
        key(CUI_KEY_ENTER, 0);
        run(2);
        CHECK(text_is("if (x) {\n\t\n"));                   /* a level is a tab character now */
        type("}");
        CHECK(text_is("if (x) {\n}\n"));
        CHECK(ec_app_open_text(&app, "other.c", "int x;\n", 7));
        run(2);
        CHECK(shown()->view.use_tabs && shown()->view.tab_size == 4);   /* opened after the change: it takes the type's settings */
        CHECK(ec_file_type_set_tab_indent(0, &text) && ec_file_type_set_tab_indent(c_type, &c));   /* as they were */
        ec_app_tab_indent_changed(&app, 0);
        ec_app_tab_indent_changed(&app, c_type);
    }

    /* Go to Line/Offset, and Go to Column */
    CHECK(ec_app_open_text(&app, "goto.txt", goto_text, sizeof goto_text - 1));
    run(2);
    v = &shown()->view;
    line = (size_t)(strstr(goto_text, "three") - goto_text);
    key(CUI_KEY_G, CUI_MOD_CTRL);
    run(3);
    CHECK(app.doc_options.go_line_open && app.dialog_open);
    shot("47-go-to-line");
    type("3");
    key(CUI_KEY_ENTER, 0);
    run(2);
    CHECK(!app.doc_options.go_line_open && v->caret == line);
    CHECK(strstr(app.status, "Line 3") != NULL);
    key(CUI_KEY_G, CUI_MOD_CTRL);
    run(3);
    CHECK(app.doc_options.go_line_open && cui_wants_keyboard(ui));   /* opened again: the field takes the keyboard again */
    type("9");
    key(CUI_KEY_ENTER, 0);
    run(2);
    CHECK(app.doc_options.go_line_open && app.doc_options.error[0] && v->caret == line);
    CHECK(text_is(goto_text));                          /* what was typed went to the field, not to the document */
    key(CUI_KEY_ESCAPE, 0);                              /* the first leaves the field, the second closes the dialog */
    run(2);
    key(CUI_KEY_ESCAPE, 0);
    run(2);
    CHECK(!app.doc_options.go_line_open);
    key(CUI_KEY_G, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    run(3);
    CHECK(app.doc_options.go_column_open && app.dialog_open);
    type("2");
    key(CUI_KEY_ENTER, 0);
    run(2);
    CHECK(!app.doc_options.go_column_open && v->caret == line + 1);
    CHECK(strstr(app.status, "Column 2") != NULL);

    /* View > White Spaces with their keys; the session keeps what is shown */
    CHECK(ec_app_open_text(&app, "spaces.txt", spaces_text, sizeof spaces_text - 1));
    run(2);
    CHECK(!app.show_ws_tabs && !app.show_ws_spaces && !app.show_ws_break);
    key(CUI_KEY_I, CUI_MOD_ALT | CUI_MOD_SHIFT);
    run(2);
    CHECK(app.show_ws_tabs && !app.show_ws_spaces && !app.show_ws_break);
    key(CUI_KEY_O, CUI_MOD_ALT | CUI_MOD_SHIFT);
    run(2);
    CHECK(app.show_ws_tabs && app.show_ws_spaces && app.show_ws_break);
    shot("48-white-spaces");
    key(CUI_KEY_K, CUI_MOD_ALT | CUI_MOD_SHIFT);
    run(2);
    CHECK(app.show_ws_tabs && !app.show_ws_spaces && app.show_ws_break);
    key(CUI_KEY_O, CUI_MOD_ALT | CUI_MOD_SHIFT);
    run(2);
    CHECK(app.show_ws_tabs && app.show_ws_spaces && app.show_ws_break);   /* All turns on whichever is off */
    key(CUI_KEY_O, CUI_MOD_ALT | CUI_MOD_SHIFT);
    run(2);
    CHECK(!app.show_ws_tabs && !app.show_ws_spaces && !app.show_ws_break);
    key(CUI_KEY_L, CUI_MOD_ALT | CUI_MOD_SHIFT);
    run(2);
    CHECK(app.show_ws_break);
    app.prefs.reload_files = app.prefs.reload_buffers = true;   /* the tests before may have turned them off: here the session is asked for its documents */
    CHECK(ec_session_save(&app));
    ec_app_init(&again, config);
    again.pick_file = on_pick;
    again.set_title = on_title;
    CHECK(ec_session_load(&again));
    CHECK(again.count > 0);
    CHECK(again.show_ws_break && !again.show_ws_tabs && !again.show_ws_spaces);
    ec_app_free(&again);
    key(CUI_KEY_L, CUI_MOD_ALT | CUI_MOD_SHIFT);
    run(2);
    CHECK(!app.show_ws_break);
}

/* the row of a document in the Convert Encoding Multiple dialog: its name, the
 * mark of changes not saved, and the encoding */
static const char *doc_row(const char *path, const char *encoding) {
    static char row[300];
    for (int i = 0; i < app.count; i++) {
        const ec_document *d = &app.docs[i];
        if (!d->doc.path || strcmp(d->doc.path, path) != 0) continue;
        snprintf(row, sizeof row, "%s%s (%s)", d->doc.name ? d->doc.name : d->doc.path, d->doc.modified ? " *" : "", encoding);
        return row;
    }
    snprintf(row, sizeof row, "no document is named %s", path);
    return row;
}

/* Edit > Clipboard: Cut/Copy Append and Cut/Copy Marked Lines; Edit > Insert >
 * Insert File; Document > File Encoding > Convert Encoding Multiple. A command
 * that has no key of its own runs from a key bound to it for the time. */
static void test_clipboard_commands(void) {
    static const char lines[] = "alpha\nbeta\ngamma\n";
    static const char marked[] = "alpha\ngamma\n";
    static const char target[] = "line one\nline two after";    /* the file goes in front of "after" */
    static const char inserted[] = "line one\nline two from the file\nafter";   /* the file's CRLF became the document's LF */
    ec_enc before[EC_ENCODING_MULTI_MAX];
    char path[1200];
    int n;

    /* Copy Append (Ctrl+Shift+X) and Cut Append (Ctrl+Shift+C): what is copied follows the clipboard's text */
    cui_set_clipboard_text(ui, "was");
    CHECK(ec_app_open_text(&app, "append.txt", "one two", strlen("one two")));
    run(2);
    ec_view_select(&shown()->view, 0, 3);
    run(1);
    key(CUI_KEY_X, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    CHECK(text_is("one two") && strcmp(clipboard, "wasone") == 0);
    ec_view_select(&shown()->view, 4, 7);
    run(1);
    key(CUI_KEY_C, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    CHECK(text_is("one ") && strcmp(clipboard, "wasonetwo") == 0);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is("one two") && strcmp(clipboard, "wasonetwo") == 0);    /* one step; the clipboard stays as it is */

    /* Cut/Copy Marked Lines: the marked lines with their line breaks; cut removes them in one step */
    CHECK(ec_app_open_text(&app, "marked.txt", lines, sizeof lines - 1));
    run(2);
    run_keyed(EC_EDIT_COPY_MARKED_LINES);
    CHECK(text_is(lines) && strcmp(clipboard, "wasonetwo") == 0);        /* no line is marked: nothing */
    key(CUI_KEY_F9, 0);                                                  /* a marker on line 1 */
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_F9, 0);                                                  /* and on line 3 */
    run_keyed(EC_EDIT_COPY_MARKED_LINES);
    CHECK(text_is(lines) && strcmp(clipboard, marked) == 0);
    run_keyed(EC_EDIT_CUT_MARKED_LINES);
    CHECK(text_is("beta\n") && strcmp(clipboard, marked) == 0 && ec_doc_marker_count(&shown()->doc) == 0);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(lines) && !ec_doc_can_undo(&shown()->doc));

    /* Insert File: the file's text goes where the caret is, with the document's line breaks */
    snprintf(path, sizeof path, "%s%cinsert-me.txt", config, EC_SEP);
    test_fixture(path, "from the file\r\n");
    CHECK(ec_app_open_text(&app, "target.txt", target, sizeof target - 1));
    run(2);
    ec_view_move(&shown()->view, (size_t)(strstr(target, "after") - target), false);   /* in front of "after" */
    run(1);
    snprintf(picked, sizeof picked, "%s", path);
    app.pick_file = on_pick_path;
    run_keyed(EC_EDIT_INSERT_FILE);
    app.pick_file = on_pick;
    CHECK(text_is(inserted) && status_has("Inserted insert-me.txt"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(target) && !ec_doc_can_undo(&shown()->doc));
    snprintf(picked, sizeof picked, "%s%cnot-there.txt", config, EC_SEP);
    app.pick_file = on_pick_path;
    app.status[0] = 0;
    run_keyed(EC_EDIT_INSERT_FILE);
    app.pick_file = on_pick;
    CHECK(text_is(target) && app.status[0] != 0);                        /* said why, and changed nothing */

    /* Convert Encoding Multiple: every open document is ticked; the ticked ones take the encoding */
    n = app.count;
    CHECK(n > 2 && n <= EC_ENCODING_MULTI_MAX);
    for (int i = 0; i < n; i++) before[i] = app.docs[i].doc.enc;
    run_keyed(EC_DOC_ENCODING_CONVERT_MULTIPLE);
    CHECK(app.doc_options.multi_open && app.dialog_open && app.doc_options.multi_count == n);
    shot("56-convert-encoding-multiple");
    dialog_click("Convert Encoding Multiple", "None");
    {   /* the documents opened here are at the end of the list: the wheel brings them into view */
        float x = 0, y = 0;
        CHECK(control("Convert Encoding Multiple", "encoding", 0, &x, &y));
        mouse(x, y - 60, 1);
        for (int i = 0; i < 12; i++) cui_input_scroll(ui, 0, -5);
        run(2);
    }
    dialog_tick("Convert Encoding Multiple", doc_row("append.txt", "UTF-8"));
    dialog_tick("Convert Encoding Multiple", doc_row("target.txt", "UTF-8"));
    shot("57-convert-encoding-multiple-ticked");
    dialog_click("Convert Encoding Multiple", "encoding");              /* the list of encodings */
    key(CUI_KEY_DOWN, 0);                                                /* UTF-8 BOM */
    key(CUI_KEY_ENTER, 0);
    CHECK(app.doc_options.encoding_index == 1);
    dialog_click("Convert Encoding Multiple", "OK");
    CHECK(!app.doc_options.multi_open && status_has("2 documents will be saved as UTF-8 BOM"));
    for (int i = 0; i < n; i++) {
        bool ticked = app.docs[i].doc.path && (strcmp(app.docs[i].doc.path, "append.txt") == 0 || strcmp(app.docs[i].doc.path, "target.txt") == 0);
        CHECK(app.docs[i].doc.enc == (ticked ? EC_ENC_UTF8_BOM : before[i]));
    }
    run(2);

    /* what was opened here is closed, its changes thrown away */
    for (int guard = 0; guard < 12; guard++) {
        int i = app.count - 1;
        while (i >= 0 && (!app.docs[i].doc.path || (strcmp(app.docs[i].doc.path, "append.txt") != 0 && strcmp(app.docs[i].doc.path, "marked.txt") != 0
                                                     && strcmp(app.docs[i].doc.path, "target.txt") != 0))) i--;
        if (i < 0) break;
        ec_app_close_tab(&app, i);
        if (app.ask != EC_ASK_NONE) ec_app_answer(&app, 2);
        run(1);
    }
    unbind_key();
}

/* Tools > Sort; Edit > Begin/End Selection; Document > Change File Format,
 * Convert Encoding and Reload As; File > Rename, Save Copy As, Delete File and
 * More Recent Files. The files are in a folder of this run. A command that has
 * no key of its own runs from a key bound to it for the time (run_keyed). */
static void test_file_tools(void) {
    static const char fruit[] = "pear\ncherry\napple\nbanana\n";
    static const char fruit_descending[] = "pear\ncherry\nbanana\napple\n";
    static const char fruit_sorted[] = "apple\nbanana\ncherry\npear\n";
    static const char numbers[] = "10\n9\nb2\nb10\n2\n";
    static const char numbers_natural[] = "2\n9\n10\nb2\nb10\n";
    static const char twins[] = "b\na\nb\nc\na\n";
    static const unsigned char wide_be[] = { 0, 'A', 0, 0xE9, 0x65, 0xE5, 0, '\n' };   /* UTF-16, big endian, without a mark: A é 日 */
    static const char wide_text[] = "A\xc3\xa9\xe6\x97\xa5\n";
    char dir[1200], first[1250], second[1250], copy[1250], victim[1250], ghost[1250], recent_a[1250], recent_b[1250], wide[1250];
    char *got;
    size_t len;
    int count, start;

    /* The question about saving, answered with its own button, on a changed
     * document whose caret is away from the start: the frame that took the
     * click had made the editor for that document already. It closes, and the
     * program goes on. */
    CHECK(ec_app_open_text(&app, "question.txt", "abc", 3));
    run(2);
    type("x");
    CHECK(shown()->doc.modified && shown()->view.caret > 0);
    ec_app_statusf(&app, "Sorted.");                /* what was said about a document goes with it when it closes */
    count = app.count;
    ec_app_close_tab(&app, app.active);
    run(3);
    CHECK(app.ask == EC_ASK_CLOSE && app.count == count && app.status[0] != 0);
    plain_click("EditCraft", "Don't save");
    run(2);
    CHECK(app.ask == EC_ASK_NONE && app.count == count - 1 && app.status[0] == 0);

    /* Begin/End Selection (Alt+Shift+B): while it is on, moving the caret extends the selection */
    CHECK(ec_app_open_text(&app, "sticky.txt", "hello world", strlen("hello world")));
    run(2);
    key(CUI_KEY_B, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(shown()->view.sticky_select);
    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_RIGHT, 0);
    key(CUI_KEY_RIGHT, 0);
    CHECK(shown()->view.anchor == 0 && shown()->view.caret == 3);
    key(CUI_KEY_END, 0);
    CHECK(shown()->view.anchor == 0 && shown()->view.caret == strlen("hello world"));
    key(CUI_KEY_B, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(!shown()->view.sticky_select);
    key(CUI_KEY_HOME, 0);
    CHECK(shown()->view.anchor == shown()->view.caret);

    /* View > Full Screen (Alt+Shift+0): on and off through the host. There is no window here, so the host is a
     * stand-in. Only Windows has the full screen so far: elsewhere the command says it cannot. */
#ifdef _WIN32
    app.full_screen = on_full_screen;
    full_calls = 0;
    key(CUI_KEY_0, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(app.full_screen_on && full_calls == 1 && last_full);
    key(CUI_KEY_0, CUI_MOD_ALT | CUI_MOD_SHIFT);
    CHECK(!app.full_screen_on && full_calls == 2 && !last_full);
    app.full_screen = NULL;
#endif

    /* Tools > Sort: the dialog, and what its options do */
    CHECK(ec_app_open_text(&app, "sort.txt", fruit, sizeof fruit - 1));
    run(2);
    run_keyed(EC_TOOLS_SORT);
    CHECK(app.doc_options.sort_open && app.dialog_open);
    shot("49-sort");
    type("2");                                                  /* the "1" of the starting column was selected: typing replaces it */
    CHECK(strcmp(app.doc_options.sort_column, "2") == 0);
    snprintf(app.doc_options.sort_column, sizeof app.doc_options.sort_column, "1");   /* what the cases below expect */
    dialog_radio("Sort", "Descending", 1);
    dialog_click("Sort", "OK");
    CHECK(!app.doc_options.sort_open && text_is(fruit_descending));
    run(2);                                                     /* the keyboard is the editor's again */
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(fruit) && !ec_doc_can_undo(&shown()->doc));   /* one step */
    run_keyed(EC_TOOLS_SORT);
    CHECK(app.doc_options.sort_order == 1);                     /* the options stay as they were left */
    dialog_radio("Sort", "Ascending", 0);
    dialog_click("Sort", "OK");
    CHECK(!app.doc_options.sort_open && text_is(fruit_sorted));
    run(2);
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(fruit));

    CHECK(ec_app_open_text(&app, "numbers.txt", numbers, sizeof numbers - 1));
    run(2);
    run_keyed(EC_TOOLS_SORT);
    dialog_tick("Sort", "Numeric sort");
    dialog_field("Sort", "starting column", "0");               /* out of range: the dialog stays, and says why */
    dialog_click("Sort", "OK");
    CHECK(app.doc_options.sort_open && app.doc_options.error[0] && text_is(numbers));
    run(4);                                                     /* the dialog has grown for the message: let its layout settle */
    dialog_field("Sort", "starting column", "");                /* nothing: the whole line */
    dialog_click("Sort", "OK");
    CHECK(!app.doc_options.sort_open && text_is(numbers_natural));

    CHECK(ec_app_open_text(&app, "twins.txt", twins, sizeof twins - 1));
    run(2);
    run_keyed(EC_TOOLS_SORT);
    dialog_tick("Sort", "Numeric sort");                        /* off again */
    dialog_tick("Sort", "Remove duplicates");
    dialog_click("Sort", "OK");
    CHECK(!app.doc_options.sort_open && text_is("a\nb\nc\n") && status_has("duplicates removed"));

    /* Sort all open files: every document that can be written to, the ones the other tests left open included */
    CHECK(ec_app_open_text(&app, "all-1.txt", "b\na\n", 4));
    CHECK(ec_app_open_text(&app, "all-2.txt", "d\nc\n", 4));
    run(2);
    run_keyed(EC_TOOLS_SORT);
    dialog_tick("Sort", "Remove duplicates");                   /* off again */
    dialog_tick("Sort", "Sort all open files");
    dialog_click("Sort", "OK");
    CHECK(!app.doc_options.sort_open && text_is("c\nd\n") && status_has("Sorted ") && status_has(" documents."));
    {
        int found = 0;
        for (int i = 0; i < app.count; i++) {                   /* documents that were not the one shown */
            if (!app.docs[i].doc.path) continue;
            if (strcmp(app.docs[i].doc.path, "all-1.txt") == 0) {
                found++;
                got = ec_doc_slice(&app.docs[i].doc, 0, app.docs[i].doc.len);
                CHECK(got && strcmp(got, "a\nb\n") == 0);
                free(got);
            } else if (strcmp(app.docs[i].doc.path, "sort.txt") == 0) {
                found++;
                got = ec_doc_slice(&app.docs[i].doc, 0, app.docs[i].doc.len);
                CHECK(got && strcmp(got, fruit_sorted) == 0);
                free(got);
            }
        }
        CHECK(found == 2);
    }
    run_keyed(EC_TOOLS_SORT);
    CHECK(!app.doc_options.sort_all);                           /* not carried over to the next opening */
    dialog_click("Sort", "Cancel");
    CHECK(!app.doc_options.sort_open);

    /* Document > Change File Format: the line breaks of the text change with it */
    CHECK(ec_app_open_text(&app, "eol.txt", "a\nb\n", 4));
    run(2);
    run_keyed(EC_DOC_FORMAT_CHANGE);
    CHECK(app.doc_options.format_open && app.doc_options.format_eol == 1);   /* what the document has now */
    shot("50-change-file-format");
    dialog_radio("Change File Format", "PC (Windows)", 0);
    dialog_click("Change File Format", "OK");
    CHECK(!app.doc_options.format_open && text_is("a\r\nb\r\n") && shown()->doc.eol == EC_EOL_CRLF);
    run_keyed(EC_DOC_FORMAT_CHANGE);
    CHECK(app.doc_options.format_open && app.doc_options.format_eol == 0);
    dialog_click("Change File Format", "Cancel");
    CHECK(!app.doc_options.format_open && text_is("a\r\nb\r\n"));

    /* Document > Convert Encoding: the Encoding dialog; the text does not change, what it is saved as does */
    CHECK(ec_app_open_text(&app, "encoding.txt", "caf\xc3\xa9\n", 6));
    run(2);
    CHECK(!shown()->doc.modified);
    run_keyed(EC_DOC_ENCODING_CONVERT);
    CHECK(app.doc_options.encoding_open && app.doc_options.encoding_index == 0 && app.dialog_open);
    shot("51-encoding");
    dialog_click("Convert Encoding", "encoding");               /* the list opens under the keyboard */
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);                                      /* the next one: UTF-8 BOM */
    CHECK(app.doc_options.encoding_index == 1);
    dialog_click("Convert Encoding", "OK");
    CHECK(!app.doc_options.encoding_open && shown()->doc.enc == EC_ENC_UTF8_BOM && shown()->doc.modified && text_is("caf\xc3\xa9\n"));

    snprintf(dir, sizeof dir, "%s%cfile-tools", config, EC_SEP);
    EC_MKDIR(dir);

    /* Document > Reload As: a UTF-16 file without a mark, read as big endian; the changes are gone */
    snprintf(wide, sizeof wide, "%s%cwide-be.txt", dir, EC_SEP);
    test_bytes(wide, wide_be, sizeof wide_be);
    CHECK(ec_app_open(&app, wide));
    run(2);
    got = text();
    CHECK(!(got && strcmp(got, wide_text) == 0));                /* nothing told which endian it is */
    free(got);
    type("junk");
    CHECK(shown()->doc.modified);
    run_keyed(EC_DOC_RELOAD_AS);
    CHECK(app.doc_options.encoding_open && app.dialog_open);
    shot("52-reload-as");
    start = app.doc_options.encoding_index;                     /* what it was read as */
    dialog_click("Reload As", "encoding");
    if (start > 3) key(CUI_KEY_UP, 0);                          /* to the fourth: UTF-16 BE */
    for (int i = start; i < 3; i++) key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    CHECK(app.doc_options.encoding_index == 3);
    dialog_click("Reload As", "OK");
    CHECK(!app.doc_options.encoding_open && text_is(wide_text) && shown()->doc.enc == EC_ENC_UTF16BE && !shown()->doc.modified);
    CHECK(!ec_doc_can_undo(&shown()->doc));

    /* File > Rename: the file gets the new name in its folder; the document and its changes follow */
    snprintf(first, sizeof first, "%s%crename-me.txt", dir, EC_SEP);
    snprintf(second, sizeof second, "%s%crenamed.txt", dir, EC_SEP);
    remove(second);
    test_fixture(first, "one\r\ntwo\r\n");
    CHECK(ec_app_open(&app, first));
    run(2);
    type("!");
    CHECK(shown()->doc.modified);
    run_keyed(EC_FILE_RENAME);
    CHECK(app.doc_options.rename_open && strcmp(app.doc_options.rename_name, "rename-me.txt") == 0);
    shot("53-rename");
    type("x");                                                  /* the name was selected: typing replaces it */
    CHECK(strcmp(app.doc_options.rename_name, "x") == 0);
    dialog_field("Rename", "new name", "in/another/place.txt");
    dialog_click("Rename", "OK");
    CHECK(app.doc_options.rename_open && strstr(app.doc_options.error, "name alone"));
    run(4);                                                     /* the dialog has grown for the message */
    test_fixture(second, "taken");                              /* a file of the wanted name is there already */
    dialog_field("Rename", "new name", "renamed.txt");
    dialog_click("Rename", "OK");
    CHECK(app.doc_options.rename_open && strstr(app.doc_options.error, "already"));
    run(4);
    remove(second);
    dialog_click("Rename", "OK");                               /* asked again, now that the name is free */
    CHECK(!app.doc_options.rename_open);
    CHECK(shown()->doc.name && strcmp(shown()->doc.name, "renamed.txt") == 0);
    CHECK(shown()->doc.path && strcmp(shown()->doc.path, second) == 0 && text_is("!one\r\ntwo\r\n") && shown()->doc.modified);
    CHECK(!ec_host_exists(first) && ec_host_exists(second));
    CHECK(app.recent_count > 0 && app.recent[0] && strcmp(app.recent[0], second) == 0);   /* the list of recent files knows it by its new name */

    /* File > Save Copy As: the copy is written; the document keeps its file and its changes */
    snprintf(copy, sizeof copy, "%s%ccopy.txt", dir, EC_SEP);
    remove(copy);
    snprintf(picked, sizeof picked, "%s", copy);
    app.pick_file = on_pick_path;
    run_keyed(EC_FILE_SAVE_COPY_AS);
    app.pick_file = on_pick;
    got = slurp(copy, &len);
    CHECK(got && strcmp(got, "!one\r\ntwo\r\n") == 0);
    free(got);
    CHECK(shown()->doc.modified && shown()->doc.path && strcmp(shown()->doc.path, second) == 0);

    /* File > Delete File: asked first; then the file goes and the document closes, changes or not */
    snprintf(victim, sizeof victim, "%s%cvictim.txt", dir, EC_SEP);
    test_fixture(victim, "bye\n");
    CHECK(ec_app_open(&app, victim));
    run(2);
    type("x");
    count = app.count;
    run_keyed(EC_FILE_DELETE_FILE);
    CHECK(app.doc_options.delete_open && app.dialog_open);
    shot("54-delete-file");
    dialog_click("Delete File", "Cancel");
    CHECK(!app.doc_options.delete_open && ec_host_exists(victim) && app.count == count);
    run_keyed(EC_FILE_DELETE_FILE);
    CHECK(app.doc_options.delete_open);
    dialog_click("Delete File", "Delete");
    run(2);
    CHECK(!app.doc_options.delete_open && !ec_host_exists(victim) && app.count == count - 1);
    CHECK(status_has("Deleted"));                   /* said after the close, so that it is still there */
    for (int i = 0; i < app.recent_count; i++) CHECK(strcmp(app.recent[i], victim) != 0);
    snprintf(ghost, sizeof ghost, "%s%cghost.txt", dir, EC_SEP);
    test_fixture(ghost, "g\n");
    CHECK(ec_app_open(&app, ghost));
    run(2);
    remove(ghost);                                              /* gone behind the program's back */
    count = app.count;
    run_keyed(EC_FILE_DELETE_FILE);
    dialog_click("Delete File", "Delete");
    run(2);
    CHECK(!app.doc_options.delete_open && app.count == count);
    CHECK(shown()->doc.path && strcmp(shown()->doc.path, ghost) == 0 && status_has("could not be deleted"));

    /* File > More Recent Files: the list, the latest first; a row opens its file when the next frame begins */
    snprintf(recent_a, sizeof recent_a, "%s%crecent-a.txt", dir, EC_SEP);
    snprintf(recent_b, sizeof recent_b, "%s%crecent-b.txt", dir, EC_SEP);
    test_fixture(recent_a, "aaa\n");
    test_fixture(recent_b, "bbb\n");
    ec_app_set_recent(&app, recent_a);
    ec_app_set_recent(&app, recent_b);
    CHECK(app.recent_count >= 2 && app.recent[0] && strcmp(app.recent[0], recent_b) == 0);
    count = app.count;
    run_keyed(EC_FILE_RECENT_MORE);
    CHECK(app.doc_options.recent_open && app.dialog_open);
    shot("55-more-recent-files");
    dialog_row("More Recent Files", recent_a);
    CHECK(!app.doc_options.recent_open && app.count == count);  /* not while the frame is drawn */
    run(2);
    CHECK(app.count == count + 1 && shown()->doc.path && strcmp(shown()->doc.path, recent_a) == 0 && text_is("aaa\n"));

    /* what is left open is thrown away, but one changed document for the exit that comes last */
    for (int guard = 0; app.count > 0 && guard < 400; guard++) {
        ec_app_close_tab(&app, app.count - 1);
        if (app.ask != EC_ASK_NONE) ec_app_answer(&app, 2);
        run(1);
    }
    CHECK(app.count == 0);
    CHECK(ec_app_open_text(&app, "for-exit.txt", "bye\n", 4));
    run(2);
    type("!");
    unbind_key();
}

/* File > Exit without Workspace: the documents are asked about as on any exit;
 * the session is left as it was. Last of all: it ends the program. */
/* ---- View > Screen Font > Set Font ---- */

static int cjk_font = -1;        /* the font the program adds for CJK: main gets it from the host, as the program does */

static bool font_control(const char *id, cui_id mark, float *x, float *y) {
    return control_in("Set Font", app.fonts.generation, id, mark, x, y);
}

static void font_click(const char *id) {
    float x = 0, y = 0;
    bool found = font_control(id, 0, &x, &y);
    CHECK(found);
    if (found) click(x, y);
}

static void font_row(const char *family) {
    float x = 0, y = 0;
    bool found = font_control(family, 0x115E0008u, &x, &y);
    CHECK(found);
    if (found) click(x, y);
}

static void font_field(const char *id, const char *value) {
    float x = 0, y = 0;
    bool found = font_control(id, 0, &x, &y);
    CHECK(found);
    if (found) test_field(x, y, value);
}

/* View > Screen Font > Set Font. The fonts are those of EC_FONT_DIR, the font
 * folder of the source tree, so that what is listed is the same on every
 * machine: the ones whose characters take one width, and no other. */
static void test_set_font(void) {
    static const char typed[] = "The editor's font can be chosen.";
    static const char more[] = "The editor's font can be chosen. And typed in it.";
    ec_app second;
    char session[1200], *saved;
    size_t len;
    int row = -1, loaded, line_h = 0, mine;
    float char_w = 0;

    mine = ec_app_new(&app);
    CHECK(mine >= 0);
    type(typed);
    app.font_fallback = cjk_font;                 /* as the program has it once its window is there */
    CHECK(app.editor_font == CUI_FONT_MONO && app.font_file[0] == 0);
    line_h = shown()->view.m.line_h;
    char_w = shown()->view.m.char_w;

    /* the list */
    run_keyed(EC_VIEW_SET_FONT);
    CHECK(app.fonts.open && app.dialog_open && app.fonts.listed);
    CHECK(app.fonts.count >= 1 && app.fonts.count <= 8);
    for (int i = 0; i < app.fonts.count; i++) {
        printf("font: %s %s (%s)\n", app.fonts.items[i].family, app.fonts.items[i].style, app.fonts.items[i].path);
        CHECK(strcmp(app.fonts.items[i].family, "Inter") != 0 && strcmp(app.fonts.items[i].family, "Geist") != 0);   /* proportional: not listed */
        if (strcmp(app.fonts.items[i].family, "Geist Mono") == 0) row = i;
    }
    CHECK(row >= 0);
    CHECK(app.fonts.sel == 0 && app.fonts.shown_count == app.fonts.count + 1 && app.fonts.shown[0] == 0);   /* the built-in font is chosen, and is the first row */
    shot("58-set-font");

    /* the keys, once no field has them: Up and Down move the choice through the rows */
    font_row("lucide");
    CHECK(app.fonts.sel >= 1 && app.fonts.sel <= app.fonts.count);
    key(CUI_KEY_UP, 0);
    CHECK(app.fonts.sel == 1);                                   /* Geist Mono, the first font of the list */
    run(1);

    /* a row: its font is loaded for the sample once the choice has rested on it */
    font_row("Geist Mono");
    CHECK(app.fonts.sel == row + 1);
    run(2);
    CHECK(app.fonts.items[row].loaded == -1);
    run(14);
    loaded = app.fonts.items[row].loaded;
    CHECK(loaded != CUI_FONT_MONO && loaded >= 0);
    shot("59-set-font-chosen");

    /* OK: the editor draws with it, at the size asked for; the text is as it was */
    font_field("size", "16");
    font_click("OK");
    CHECK(!app.fonts.open && app.editor_font == loaded && app.font_size == 16);
    CHECK(strstr(app.font_file, "GeistMono-Regular.ttf") != NULL && status_has("Font Geist Mono Regular, 16 pt"));
    run(2);
    CHECK(shown()->view.m.line_h > line_h && shown()->view.m.char_w > char_w);   /* the grid was made again for the font and the size */
    type(" And typed in it.");
    CHECK(text_is(more));

    /* the session has the file and the size, and a start comes up with them; a file that is gone gives way to the built-in font */
    snprintf(session, sizeof session, "%s%csession.ini", app.config_dir, EC_SEP);
    CHECK(ec_session_save(&app));
    saved = slurp(session, &len);
    CHECK(saved && strstr(saved, "\nfont_file=") && strstr(saved, "font_size=16\n"));
    free(saved);
    ec_app_init(&second, config);
    second.font_fallback = cjk_font;
    CHECK(ec_session_load(&second));
    CHECK(second.font_size == 16 && strcmp(second.font_file, app.font_file) == 0 && second.editor_font == CUI_FONT_MONO);   /* not loaded until the library has its context */
    ec_app_font_restore(&second, ui);
    CHECK(second.editor_font != CUI_FONT_MONO && second.editor_font != app.editor_font);
    ec_set_font_open(&second, false);                                   /* the list is made here, as at the first Set Font of a start */
    CHECK(second.fonts.open && second.fonts.count == app.fonts.count && second.fonts.sel == row + 1);   /* the font the start came up with is the one chosen */
    second.fonts.open = false;
    snprintf(second.font_file, sizeof second.font_file, "%s%cgone.ttf", config, EC_SEP);
    ec_app_font_restore(&second, ui);
    CHECK(second.font_file[0] == 0 && second.editor_font == CUI_FONT_MONO);
    ec_app_free(&second);

    /* The dialog opens on the font in use, also when the menu item is chosen with the pointer: the dialog comes
     * up under it, and the button is let go over the filter field. The size is checked; Enter under Font takes
     * the first of what is left. */
    cui_input_mouse_move(ui, 394, 195);
    run(1);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
    run(1);
    run_keyed(EC_VIEW_SET_FONT);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);            /* the release lands on the field */
    run(3);
    CHECK(app.fonts.open && app.fonts.sel == row + 1);           /* the font in use is the one chosen */
    run(2);
    font_field("size", "99");
    font_click("OK");
    CHECK(app.fonts.open && app.font_size == 16);
    run(4);                                                       /* the error text makes the dialog taller: the controls are where they will stay */
    font_field("size", "14");
    font_field("filter", " regular GEIST ");                         /* each word, whatever its case, in the family or the style; the spaces around do not count */
    CHECK(app.fonts.shown_count == 1 && app.fonts.shown[0] == row + 1 && app.fonts.sel == row + 1);
    font_field("filter", "mono geist regular");
    CHECK(app.fonts.shown_count == 1 && app.fonts.shown[0] == row + 1);
    font_field("filter", "regular");
    CHECK(app.fonts.shown_count == 2 && app.fonts.shown[0] == row + 1 && app.fonts.shown[1] == 2);   /* Geist Mono and lucide are both Regular */
    font_field("filter", " GEIST m ");
    CHECK(app.fonts.shown_count == 1 && app.fonts.shown[0] == row + 1 && app.fonts.sel == row + 1);
    key(CUI_KEY_ENTER, 0);
    CHECK(!app.fonts.open && app.editor_font == loaded && app.font_size == 14);

    /* what is typed under Font leaves the fonts whose name has it */
    run_keyed(EC_VIEW_SET_FONT);
    font_field("filter", "inter");
    CHECK(app.fonts.shown_count == 0);
    shot("60-set-font-nothing");
    font_click("OK");
    CHECK(app.fonts.open);                                        /* nothing listed: said so under the filter, and still open */
    run(4);
    font_click("Cancel");
    CHECK(!app.fonts.open && app.editor_font == loaded);

    /* a file that cannot be read is said under the list: the dialog stays; the built-in font is a row of its own */
    run_keyed(EC_VIEW_SET_FONT);
    snprintf(app.fonts.items[row].path, sizeof app.fonts.items[row].path, "%s%cgone.ttf", config, EC_SEP);
    app.fonts.items[row].loaded = -1;
    font_row("Geist Mono");
    run(14);
    font_click("OK");
    CHECK(app.fonts.open && app.font_size == 14 && app.editor_font == loaded && app.fonts.note[0] != 0);
    run(4);
    shot("61-set-font-unreadable");

    /* the keys, once a row has them: Home is the built-in font, and Enter takes the choice */
    font_row("lucide");
    key(CUI_KEY_HOME, 0);
    CHECK(app.fonts.open && app.fonts.sel == 0);
    key(CUI_KEY_ENTER, 0);
    CHECK(!app.fonts.open && app.editor_font == CUI_FONT_MONO && app.font_file[0] == 0 && app.font_size == 14);
    CHECK(status_has("Default font, 14 pt"));
    run(2);
    CHECK(text_is(more));

    /* what was opened here is closed, its changes thrown away */
    if (app.active == mine) {
        ec_app_close_tab(&app, mine);
        if (app.ask != EC_ASK_NONE) ec_app_answer(&app, 2);
        run(1);
    }
    app.font_fallback = -1;
    unbind_key();
}

/* ---- Window > Window List ---- */

/* The modifier keys, held and let go: an event for no key of the library says only which of them are down */
static void mods_hold(int mods) { cui_input_key(ui, CUI_KEY_NONE, true, mods); }
static void mods_release(void) { cui_input_key(ui, CUI_KEY_NONE, false, 0); }

static bool window_control(const char *id, cui_id mark, float *x, float *y) {
    return control_in("Window List", app.winlist.generation, id, mark, x, y);
}

static void window_click(const char *id) {
    float x = 0, y = 0;
    bool found = window_control(id, 0, &x, &y);
    CHECK(found);
    if (found) click(x, y);
}

static void window_row_with(int mods, const char *name) {
    float x = 0, y = 0;
    bool found = window_control(name, 0x115E0008u, &x, &y);
    CHECK(found);
    if (!found) return;
    if (mods) mods_hold(mods);
    click(x, y);
    if (mods) mods_release();
    run(1);
}

static void window_row(const char *name) { window_row_with(0, name); }

/* the document whose file has this name: its index, or -1 */
static int doc_at(const char *name) {
    for (int i = 0; i < app.count; i++)
        if (app.docs[i].doc.name && strcmp(app.docs[i].doc.name, name) == 0) return i;
    return -1;
}

/* Window > Window List (F11): the documents that are open, one or many of them picked with the pointer and its
 * modifier keys or with the keys; Activate, Save, Close Window(s) with its question about changes, Up, Down and
 * Sort. Three files of this run are opened for it, out of the order of their names. */
static void test_window_list(void) {
    static const char *const names[] = { "wl-b.txt", "wl-c.txt", "wl-a.txt" };
    char path[1200], *saved;
    size_t len;
    int a, b, c, n, other;

    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s%c%s", config, EC_SEP, names[i]);
        test_fixture(path, "text");
        CHECK(ec_app_open(&app, path));
        run(2);
    }
    n = app.count;
    a = doc_at("wl-a.txt");
    b = doc_at("wl-b.txt");
    c = doc_at("wl-c.txt");
    CHECK(a >= 0 && b >= 0 && c >= 0 && b < c && c < a && app.active == a);

    /* the list: the document shown is the one under the keyboard, and the one picked */
    key(CUI_KEY_F11, 0);
    CHECK(app.winlist.open && app.dialog_open && app.winlist.picked_count == 1 && ec_winlist_picked(&app, a));
    shot("62-window-list");

    /* the keys: Up moves to the document before it and picks that one; Shift+Up takes the range from the anchor */
    key(CUI_KEY_UP, 0);
    CHECK(app.winlist.picked_count == 1 && ec_winlist_picked(&app, c));
    key(CUI_KEY_UP, CUI_MOD_SHIFT);
    mods_release();
    CHECK(app.winlist.picked_count == 2 && ec_winlist_picked(&app, b) && ec_winlist_picked(&app, c) && !ec_winlist_picked(&app, a));
    shot("63-window-list-range");

    /* the pointer: a click picks one document, Ctrl+click adds one, Shift+click takes the range from the anchor */
    window_row("wl-a.txt");
    CHECK(app.winlist.picked_count == 1 && ec_winlist_picked(&app, a));
    window_row_with(CUI_MOD_CTRL, "wl-b.txt");
    CHECK(app.winlist.picked_count == 2 && ec_winlist_picked(&app, a) && ec_winlist_picked(&app, b));
    window_row_with(CUI_MOD_SHIFT, "wl-c.txt");
    CHECK(app.winlist.picked_count == 2 && ec_winlist_picked(&app, c) && ec_winlist_picked(&app, a) && !ec_winlist_picked(&app, b));   /* from a to c: those two, b lying before c */
    window_row_with(CUI_MOD_CTRL, "wl-c.txt");
    CHECK(app.winlist.picked_count == 1 && ec_winlist_picked(&app, a) && !ec_winlist_picked(&app, c));

    /* Sort: the tabs take the order of the names, and the pick stays with the documents */
    window_click("Sort");
    run(3);
    a = doc_at("wl-a.txt");
    b = doc_at("wl-b.txt");
    c = doc_at("wl-c.txt");
    CHECK(a >= 0 && a < b && b < c && app.winlist.open);
    CHECK(app.winlist.picked_count == 1 && ec_winlist_picked(&app, a));

    /* Up and Down move the selected tabs as a group, keeping their order. */
    window_row("wl-b.txt");
    window_row_with(CUI_MOD_CTRL, "wl-c.txt");
    window_click("Up");
    run(3);
    b = doc_at("wl-b.txt");
    c = doc_at("wl-c.txt");
    a = doc_at("wl-a.txt");
    CHECK(b >= 0 && b + 1 == c && c + 1 == a && ec_winlist_picked(&app, b) && ec_winlist_picked(&app, c));
    window_click("Down");
    run(3);
    a = doc_at("wl-a.txt");
    b = doc_at("wl-b.txt");
    c = doc_at("wl-c.txt");
    CHECK(a >= 0 && a + 1 == b && b + 1 == c && app.winlist.open);

    window_row("wl-c.txt");
    window_click("Activate");
    run(2);
    CHECK(app.winlist.open && app.active == doc_at("wl-c.txt"));
    window_row("wl-b.txt");
    window_click("OK");
    run(2);
    CHECK(!app.winlist.open && app.active == doc_at("wl-b.txt"));
    key(CUI_KEY_F11, 0);
    window_row("wl-c.txt");
    window_row("wl-c.txt");
    run(2);
    CHECK(!app.winlist.open && app.active == doc_at("wl-c.txt"));

    /* Save: the documents picked are written to their files */
    ec_app_activate(&app, doc_at("wl-a.txt"));
    run(1);
    ec_view_move(&shown()->view, shown()->doc.len, false);   /* the end of the text: the caret is at its start when a file opens */
    run(1);
    type(" more");
    CHECK(app.docs[doc_at("wl-a.txt")].doc.modified);
    key(CUI_KEY_F11, 0);
    CHECK(app.winlist.open && app.winlist.picked_count == 1 && ec_winlist_picked(&app, doc_at("wl-a.txt")));
    window_click("Save");
    run(3);
    CHECK(app.winlist.open && !app.docs[doc_at("wl-a.txt")].doc.modified);
    window_click("Cancel");
    run(2);
    snprintf(path, sizeof path, "%s%cwl-a.txt", config, EC_SEP);
    saved = slurp(path, &len);
    if (!saved || strcmp(saved, "text more") != 0) fprintf(stderr, "     the file holds \"%s\" (%lu bytes)\n", saved ? saved : "(none)", (unsigned long)len);
    CHECK(saved && strcmp(saved, "text more") == 0);
    free(saved);

    /* Close Window(s): those picked are closed, each with changes asked about first. Cancel leaves them open */
    ec_app_activate(&app, doc_at("wl-b.txt"));
    run(1);
    type(" changed");
    key(CUI_KEY_F11, 0);
    CHECK(app.winlist.open && ec_winlist_picked(&app, doc_at("wl-b.txt")));
    window_row_with(CUI_MOD_CTRL, "wl-c.txt");
    CHECK(app.winlist.picked_count == 2 && ec_winlist_picked(&app, doc_at("wl-c.txt")));
    window_click("Close Window(s)");
    CHECK(!app.winlist.open);
    run(2);
    CHECK(app.ask == EC_ASK_CLOSE_PICKED && app.ask_doc == doc_at("wl-b.txt"));     /* the one with changes */
    ec_app_answer(&app, 3);
    run(2);
    CHECK(app.ask == EC_ASK_NONE && app.count == n && doc_at("wl-b.txt") >= 0 && doc_at("wl-c.txt") >= 0);

    /* again, the changes thrown away: both close, and nothing else does */
    key(CUI_KEY_F11, 0);
    CHECK(app.winlist.open && app.winlist.picked_count == 1 && ec_winlist_picked(&app, doc_at("wl-b.txt")));
    window_row_with(CUI_MOD_CTRL, "wl-c.txt");
    window_click("Close Window(s)");
    run(2);
    CHECK(app.ask == EC_ASK_CLOSE_PICKED && app.ask_doc == doc_at("wl-b.txt"));
    ec_app_answer(&app, 2);
    run(3);
    CHECK(app.ask == EC_ASK_NONE && app.count == n - 2 && doc_at("wl-b.txt") < 0 && doc_at("wl-c.txt") < 0 && doc_at("wl-a.txt") >= 0);

    /* Cancel changes nothing; the keys: Down moves, Enter shows the document under the keyboard */
    key(CUI_KEY_F11, 0);
    CHECK(app.winlist.open);
    window_click("Cancel");
    CHECK(!app.winlist.open && app.winlist.action == EC_WINLIST_NONE);
    run(2);
    CHECK(app.count == n - 2);
    other = app.active;
    key(CUI_KEY_F11, 0);
    key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    CHECK(!app.winlist.open);
    run(2);
    {
        int next = other + 1 < app.count ? other + 1 : other;   /* on the last document, Down stays on it */
        CHECK(app.active == next);
    }

    /* what was opened here is closed, it having been saved */
    a = doc_at("wl-a.txt");
    if (a >= 0) { ec_app_close_tab(&app, a); run(1); }
}

/* Edit > Insert > Customize Date/Time: the formats of Date, Date Long, Time and Time Long. Until the user gives a
 * format a command uses the system's own, so what the fields hold on a machine depends on its locale: the checks are
 * against what the program works out for itself, and against formats typed here. */
#define EC_DT_DIALOG "Customize Date/Time"

/* a control of the dialog by its name. `command` is the command whose format is shown, -1 for the controls that are
 * the dialog's own. The controls are new each time the dialog opens, as with the other dialogs. */
static bool dt_rect(const char *id, int command, cui_id mark, cui_rect *r) {
    cui_id scope = cui_make_id(ui, EC_DT_DIALOG) ^ 0xD1A106u;
    cui_push_id_int(ui, (int)scope);
    cui_push_id_int(ui, (int)app.datetime.generation);
    if (command >= 0) cui_push_id_int(ui, command);
    *r = cui_get_rect(ui, cui_make_id(ui, id) ^ mark);
    if (command >= 0) cui_pop_id(ui);
    cui_pop_id(ui);
    cui_pop_id(ui);
    return r->w > 0 && r->h > 0;
}

static void dt_click_rect(cui_rect r) { click(r.x + r.w * 0.5f, r.y + r.h * 0.5f); }

static void dt_click(const char *id) {
    cui_rect r;
    bool found = dt_rect(id, -1, 0, &r);
    CHECK(found);
    if (found) dt_click_rect(r);
}

static void dt_tick(void) {                           /* Use default system format */
    cui_rect r;
    bool found = dt_rect("Use default system format", -1, 0xC0EC0001u, &r);
    CHECK(found);
    if (found) dt_click_rect(r);
}

static void dt_field(const char *id, const char *value) {
    cui_rect r;
    bool found = dt_rect(id, app.datetime.which, 0, &r);
    CHECK(found);
    if (found) test_field(r.x + r.w * 0.5f, r.y + r.h * 0.5f, value);
}

/* an item of the macro drop-down by its text. The menu is taller than the window, so where the interface library
 * puts it is its own business: the item is found by its identifier, as the menu makes it inside its trigger's scope */
static bool dt_menu_item(const char *label, cui_rect *r) {
    cui_id scope = cui_make_id(ui, EC_DT_DIALOG) ^ 0xD1A106u, popup;
    cui_push_id_int(ui, (int)scope);
    cui_push_id_int(ui, (int)app.datetime.generation);
    cui_push_id_int(ui, app.datetime.which);
    popup = cui_make_id(ui, "Insert macro") ^ 0x3E40u;
    cui_push_id_int(ui, (int)popup);
    *r = cui_get_rect(ui, cui_make_id(ui, label));
    cui_pop_id(ui);
    cui_pop_id(ui);
    cui_pop_id(ui);
    cui_pop_id(ui);
    return r->w > 0 && r->h > 0;
}

/* the Commands list: the pointer opens it on the command shown, the keys go down to the one asked for and take it */
static void dt_command(int which) {
    cui_rect r;
    int from = app.datetime.which;
    bool found = dt_rect("command", -1, 0, &r);
    CHECK(found && which > from);
    if (!found) return;
    dt_click_rect(r);
    run(3);
    for (int i = from; i < which; i++) key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    run(2);
    CHECK(app.datetime.which == which);
}

static void test_customize_date_time(void) {
    static const char typed[] = "$(yyyy).$(MM).$(dd)$(d)$(dddd)";   /* typed, then two macros from the drop-down */
    ec_app second;
    char session[1200], format[EC_DT_FORMAT_MAX * 4], want[256], preview[EC_DT_TEXT_MAX], *saved;
    size_t len;
    cui_rect trigger;
    int n;

    /* a command uses the system's own format until the user gives it one */
    n = ec_app_new(&app);
    CHECK(n >= 0);
    run(2);
    CHECK(app.date_default[0] && app.date_default[1] && app.date_default[2] && app.date_default[3]);
    key(CUI_KEY_D, CUI_MOD_CTRL);
    snprintf(want, sizeof want, "%s", ec_app_datetime(&app, EC_DT_DATE));
    CHECK(want[0] && text_is(want));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(""));

    /* the dialog: all four use the system's format; the field and the Preview hold what Date gives */
    run_keyed(EC_EDIT_CUSTOMIZE_DATE_TIME);
    CHECK(app.datetime.open && app.dialog_open && app.datetime.which == EC_DT_DATE);
    for (int i = 0; i < EC_DT_COMMANDS; i++) CHECK(app.datetime.use_default[i] && app.datetime.format[i][0]);
    ec_app_datetime_format(&app, EC_DT_DATE, format, sizeof format);
    CHECK(strcmp(app.datetime.format[EC_DT_DATE], format) == 0);
    snprintf(preview, sizeof preview, "%s", ec_datetime_preview(&app));
    CHECK(preview[0] && strcmp(preview, want) == 0);
    shot("64-customize-date-time");

    /* Use default system format off: the format is typed, and the Preview follows it */
    dt_tick();
    CHECK(!app.datetime.use_default[EC_DT_DATE]);
    run(2);
    dt_field("format", "$(yyyy).$(MM).$(dd)");
    CHECK(strcmp(app.datetime.format[EC_DT_DATE], "$(yyyy).$(MM).$(dd)") == 0);
    {
        time_t now = time(NULL);
        CHECK(ec_dt_expand(want, sizeof want, "$(yyyy).$(MM).$(dd)", localtime(&now), ec_dt_names_english()) >= 0);
        snprintf(preview, sizeof preview, "%s", ec_datetime_preview(&app));
        CHECK(strcmp(preview, want) == 0);
    }

    /* the drop-down: a macro taken with the pointer goes at the end of the format */
    CHECK(dt_rect("Insert macro", EC_DT_DATE, 0, &trigger) && trigger.h > 0);
    dt_click_rect(trigger);
    run(3);
    shot("65-customize-date-time-macros");
    {
        cui_rect item;
        char label[96];
        ec_datetime_macro_label(0, label, sizeof label);                /* $(d) */
        CHECK(dt_menu_item(label, &item));
        if (item.w > 0 && item.h > 0) dt_click_rect(item);
    }
    run(2);
    CHECK(strcmp(app.datetime.format[EC_DT_DATE], "$(yyyy).$(MM).$(dd)$(d)") == 0);

    /* with the keys. The menu is taller than the window, so the interface library puts it from the window's top
     * down, over its own button: opened with the pointer, the item that comes to be under the pointer is the one
     * highlighted. With the pointer off it, Esc closes the menu, the button keeps the keyboard, and Down opens it
     * again with nothing highlighted; that Down is the first item, three more are the fourth, $(dddd) */
    dt_click_rect(trigger);
    run(3);
    mouse(60, 400, 2);
    key(CUI_KEY_ESCAPE, 0);
    run(2);
    CHECK(app.datetime.open);
    key(CUI_KEY_DOWN, 0);
    run(2);
    for (int i = 0; i < 3; i++) key(CUI_KEY_DOWN, 0);
    key(CUI_KEY_ENTER, 0);
    run(2);
    if (strcmp(app.datetime.format[EC_DT_DATE], typed) != 0) fprintf(stderr, "     the format is \"%s\"\n", app.datetime.format[EC_DT_DATE]);
    CHECK(strcmp(app.datetime.format[EC_DT_DATE], typed) == 0);
    dt_click_rect(trigger);
    run(3);
    key(CUI_KEY_ESCAPE, 0);
    run(2);
    CHECK(app.datetime.open && strcmp(app.datetime.format[EC_DT_DATE], typed) == 0);   /* Esc closed the menu, and nothing else */

    /* the day of the week comes by its name, as the system says it */
    {
        ec_dt_names names;
        time_t now = time(NULL);
        struct tm *tm = localtime(&now);
        snprintf(preview, sizeof preview, "%s", ec_datetime_preview(&app));
        if (ec_host_dt_names(&names)) CHECK(strstr(preview, names.weekday[tm->tm_wday]) != NULL);
    }

    /* OK: the command inserts what was previewed */
    dt_click("OK");
    CHECK(!app.datetime.open && !app.date_default[0]);
    CHECK(strcmp(app.date_format[0], typed) == 0);
    run(2);
    key(CUI_KEY_D, CUI_MOD_CTRL);
    snprintf(want, sizeof want, "%s", ec_app_datetime(&app, EC_DT_DATE));
    CHECK(strstr(want, ".") != NULL && text_is(want));
    key(CUI_KEY_Z, CUI_MOD_CTRL);

    /* the dialog opens on Date again, with its format; the others still use the system's. Commands goes to Time
     * Long, whose field holds the system's format for it */
    run_keyed(EC_EDIT_CUSTOMIZE_DATE_TIME);
    CHECK(app.datetime.open && app.datetime.which == EC_DT_DATE && !app.datetime.use_default[0]);
    CHECK(app.datetime.use_default[1] && app.datetime.use_default[2] && app.datetime.use_default[3]);
    CHECK(strcmp(app.datetime.format[0], typed) == 0);
    dt_command(EC_DT_TIME_LONG);
    ec_app_datetime_format(&app, EC_DT_TIME_LONG, format, sizeof format);
    CHECK(strstr(format, "$(") != NULL && strcmp(app.datetime.format[EC_DT_TIME_LONG], format) == 0);
    snprintf(preview, sizeof preview, "%s", ec_datetime_preview(&app));
    CHECK(preview[0] && strchr(preview, '$') == NULL);
    shot("66-customize-date-time-commands");
    dt_tick();
    run(2);
    dt_field("format", "$(HH)$(mm)");
    CHECK(app.datetime.which == EC_DT_TIME_LONG && strcmp(app.datetime.format[EC_DT_TIME_LONG], "$(HH)$(mm)") == 0);
    dt_click("OK");
    CHECK(!app.datetime.open && !app.date_default[3] && strcmp(app.date_format[3], "$(HH)$(mm)") == 0);
    CHECK(app.date_default[1] && app.date_default[2] && strcmp(app.date_format[0], typed) == 0);
    run(2);

    /* Use default system format on again: the field goes back to the system's format, the one typed is kept for
     * when it is turned off, and the command gives the system's */
    run_keyed(EC_EDIT_CUSTOMIZE_DATE_TIME);
    dt_tick();
    run(2);
    CHECK(app.datetime.use_default[0]);
    CHECK(ec_host_dt_format(EC_DT_DATE, format, sizeof format) && strcmp(app.datetime.format[0], format) == 0);
    dt_click("OK");
    CHECK(!app.datetime.open && app.date_default[0] && strcmp(app.date_format[0], typed) == 0);
    run(2);
    key(CUI_KEY_D, CUI_MOD_CTRL);
    {
        char system_date[256];
        snprintf(system_date, sizeof system_date, "%s", ec_app_datetime(&app, EC_DT_DATE));
        CHECK(system_date[0] && text_is(system_date));
    }
    key(CUI_KEY_Z, CUI_MOD_CTRL);

    /* a format left empty is refused: the dialog stays, turns to that command and says why. Cancel keeps what was */
    run_keyed(EC_EDIT_CUSTOMIZE_DATE_TIME);
    dt_command(EC_DT_TIME_LONG);
    dt_field("format", "");
    dt_click("OK");
    CHECK(app.datetime.open && app.datetime.error[0] && app.datetime.which == EC_DT_TIME_LONG);
    shot("67-customize-date-time-empty");
    run(4);                                           /* the dialog is taller with the error: its buttons take frames to move */
    dt_click("Cancel");
    CHECK(!app.datetime.open && !app.date_default[3] && strcmp(app.date_format[3], "$(HH)$(mm)") == 0);
    run(2);

    /* the session has the flags and the formats; a start comes up with them */
    snprintf(session, sizeof session, "%s%csession.ini", app.config_dir, EC_SEP);
    CHECK(ec_session_save(&app));
    saved = slurp(session, &len);
    CHECK(saved && strstr(saved, "\ndate3_default=0\n") && strstr(saved, "\ndate3_format=$(HH)$(mm)\n") && strstr(saved, "\ndate1_default=1\n"));
    free(saved);
    ec_app_init(&second, config);
    CHECK(ec_session_load(&second));
    CHECK(second.date_default[0] && second.date_default[1] && second.date_default[2] && !second.date_default[3]);
    CHECK(strcmp(second.date_format[3], "$(HH)$(mm)") == 0 && strcmp(second.date_format[0], typed) == 0);
    CHECK(second.date_format[1][0] == 0 && second.date_format[2][0] == 0);
    ec_app_free(&second);

    /* back to the system's formats; the document of this test is closed, its text as it was */
    run_keyed(EC_EDIT_CUSTOMIZE_DATE_TIME);
    dt_command(EC_DT_TIME_LONG);
    dt_tick();
    dt_click("OK");
    CHECK(!app.datetime.open && app.date_default[0] && app.date_default[1] && app.date_default[2] && app.date_default[3]);
    run(2);
    {
        int before = app.count;
        ec_app_close_tab(&app, n);                  /* what was typed was undone, but the document still counts as changed: it is let go without saving */
        run(1);
        if (app.ask != EC_ASK_NONE) ec_app_answer(&app, 2);
        run(2);
        CHECK(app.count == before - 1 && app.ask == EC_ASK_NONE);
    }
}

static void test_log_file_watch(void) {
    char path[1200];
    int tab;
    uint64_t serial;
    snprintf(path, sizeof path, "%s%cwatched.log", config, EC_SEP);
    test_fixture(path, "first\n");
    if (!ec_app_open(&app, path)) { CHECK(false); return; }
    tab = app.active;
    run(2);
    key(CUI_KEY_END, CUI_MOD_CTRL);
    run_keyed(EC_DOC_LOG_FILE_WATCH);
    CHECK(shown()->log_watch && status_has("Log File Watch on"));
    CHECK(cui_next_wakeup(ui) >= 0 && cui_next_wakeup(ui) <= 1.0f);

    test_fixture(path, "first\nsecond\n");
    run(63);
    CHECK(text_is("first\nsecond\n") && shown()->view.caret == shown()->doc.len);
    CHECK(status_has("changed on disk"));
    shot("68-log-file-watch");

    /* A reader who is selecting old text stays there, even on a background tab. */
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_RIGHT, CUI_MOD_SHIFT);
    int other = ec_app_new(&app);
    if (other < 0) { CHECK(false); return; }
    test_fixture(path, "first\nsecond\nthird\n");
    run(63);
    CHECK(app.active == other && !shown()->log_watch);
    ec_app_activate(&app, tab);
    run(2);
    CHECK(text_is("first\nsecond\nthird\n"));
    CHECK(shown()->view.caret == strlen("f") && shown()->view.anchor == 0);
    ec_app_close_tab(&app, other);
    run(2);

    /* A local edit survives a disk change. Saving records a fresh baseline. */
    type("F");
    CHECK(text_is("First\nsecond\nthird\n") && shown()->doc.modified);
    test_fixture(path, "external\n");
    run(63);
    CHECK(text_is("First\nsecond\nthird\n") && shown()->doc.modified);
    CHECK(status_has("Local changes kept"));
    key(CUI_KEY_S, CUI_MOD_CTRL);
    serial = shown()->serial;
    run(63);
    CHECK(!shown()->doc.modified && shown()->serial == serial);

    run_keyed(EC_DOC_LOG_FILE_WATCH);
    CHECK(!shown()->log_watch && status_has("Log File Watch off"));
    test_fixture(path, "after switching off\n");
    run(63);
    CHECK(text_is("First\nsecond\nthird\n"));
    unbind_key();
    ec_app_close_tab(&app, tab);
    run(2);
}

static void test_monitor_clipboard(void) {
    const char *base = "original";
    int tab = ec_app_new(&app);
    if (tab < 0) { CHECK(false); return; }
    run(2);
    type(base);
    key(CUI_KEY_HOME, CUI_MOD_CTRL);
    key(CUI_KEY_RIGHT, CUI_MOD_SHIFT);
    clip_set(NULL, "already copied");
    run_keyed(EC_DOC_MONITOR_CLIPBOARD);
    run(33);
    CHECK(app.watch.monitor_clipboard && text_is(base));
    CHECK(cui_next_wakeup(ui) >= 0 && cui_next_wakeup(ui) <= 0.5f);

    clip_set(NULL, "}\r\n中文");
    run(33);
    CHECK(text_is("original}\r\n中文"));
    CHECK(shown()->view.caret == strlen("o") && shown()->view.anchor == 0);
    CHECK(status_has("clipboard at the end"));
    shot("69-monitor-clipboard");
    run(33);
    CHECK(text_is("original}\r\n中文"));
    key(CUI_KEY_Z, CUI_MOD_CTRL);
    CHECK(text_is(base) && shown()->view.caret == strlen("o") && shown()->view.anchor == 0);
    run(33);
    CHECK(text_is(base));

    run_keyed(EC_DOC_READ_ONLY);
    clip_set(NULL, "ignored in a read-only document");
    run(33);
    CHECK(shown()->doc.read_only && text_is(base));
    run_keyed(EC_DOC_READ_ONLY);
    run(33);
    CHECK(!shown()->doc.read_only && text_is(base));
    key(CUI_KEY_END, CUI_MOD_CTRL);
    clip_set(NULL, "+tail");
    run(33);
    CHECK(text_is("original+tail") && shown()->view.caret == shown()->doc.len);

    run_keyed(EC_DOC_MONITOR_CLIPBOARD);
    clip_set(NULL, "after switching off");
    run(33);
    CHECK(!app.watch.monitor_clipboard && text_is("original+tail"));
    unbind_key();
    key(CUI_KEY_F4, CUI_MOD_CTRL);
    CHECK(app.ask == EC_ASK_CLOSE);
    plain_click("EditCraft", "Don't save");
    run(2);
}

static void test_about(void) {
    run_keyed(EC_HELP_ABOUT);
    run(4);
    CHECK(app.about_open && app.dialog_open);
#ifdef EC_TEST_WORDMARK
    CHECK(app.wordmark != 0);
#endif
    shot("128-about-editcraft");
    plain_click("About EditCraft", "OK");
    unbind_key();
    CHECK(!app.about_open && !app.dialog_open);
}

static void test_help(void) {
    float x, y;
    unsigned generation;
    key(CUI_KEY_F1, 0);
    run(3);
    CHECK(app.help.open && app.help.command == EC_HELP_TOPICS && app.help.topic == 0);
    generation = app.help.generation;
    if (control_in("Help Topics", generation, "topic", 0, &x, &y)) {
        click(x, y);
        run(3);
        key(CUI_KEY_DOWN, 0);
        key(CUI_KEY_ENTER, 0);
        run(2);
        CHECK(app.help.topic == 1);
    } else CHECK(false);
    shot("70-help-topics");
    key(CUI_KEY_ESCAPE, 0);
    run(3);
    CHECK(!app.help.open);

    run_keyed(EC_HELP_KEYBOARD_MAP);
    run(3);
    CHECK(app.help.open && app.help.command == EC_HELP_KEYBOARD_MAP && app.help.generation != generation);
    CHECK(control_in("Keyboard Map", app.help.generation, "keyboard", 0, &x, &y));
    shot("71-keyboard-map");
    key(CUI_KEY_ESCAPE, 0);
    run(3);
    CHECK(!app.help.open);

    run_keyed(EC_HELP_FEEDBACK);
    run(3);
    CHECK(app.help.open && app.help.command == EC_HELP_FEEDBACK);
    CHECK(control_in("Feedback and Support", app.help.generation, "issues", 0, &x, &y));
    shot("72-feedback-and-support");
    if (control_in("Feedback and Support", app.help.generation, "Close", 0, &x, &y)) click(x, y);
    else CHECK(false);
    run(3);
    CHECK(!app.help.open);
    unbind_key();
}

static void discard_test_tabs(void) {
    while (app.count) {
        ec_app_close_tab(&app, app.count - 1);
        if (app.ask != EC_ASK_NONE) ec_app_answer(&app, 2);
    }
    app.exit_discard_dirty = false;
    run(1);
}

static void test_exit_without_workspace(void) {
    char session[1200];
    char *before, *after;
    size_t len;
    snprintf(session, sizeof session, "%s%csession.ini", app.config_dir, EC_SEP);
    quit_called = false;
    CHECK(ec_app_new(&app) >= 0);
    type("not saved");
    CHECK(ec_session_save(&app));                               /* the session as an earlier start left it */
    before = slurp(session, &len);
    CHECK(before != NULL);
    run_keyed(EC_FILE_EXIT_WITHOUT_WORKSPACE);
    CHECK(!quit_called && app.ask == EC_ASK_EXIT && app.skip_session);
    ec_app_answer(&app, 3);                                     /* the exit does not take place */
    run(1);
    CHECK(app.ask == EC_ASK_NONE && !app.skip_session && app.count == 1 && !quit_called);
    run_keyed(EC_FILE_EXIT_WITHOUT_WORKSPACE);
    CHECK(app.ask == EC_ASK_EXIT && app.skip_session);
    {
        int guard;
        for (guard = 0; app.ask != EC_ASK_NONE && guard < 8; guard++) { ec_app_answer(&app, 2); run(1); }
        CHECK(guard < 8);
    }
    CHECK(app.count == 1 && quit_called && app.skip_session && text_is("not saved"));
    CHECK(ec_session_save(&app));                               /* what the program does as it ends: nothing is written */
    after = slurp(session, &len);
    CHECK(after && strcmp(after, before) == 0);
    free(after);
    free(before);
    unbind_key();
    app.skip_session = false;
    discard_test_tabs();
}

/* The window's close button: the documents are asked about as File > Exit does,
 * and the window stays open until they are answered for */
static void test_close_request(void) {
    quit_called = false;
    CHECK(ec_app_new(&app) >= 0);
    run(2);
    CHECK(!ec_app_close_requested(&app));           /* the button does not close the window by itself */
    run(2);
    CHECK(quit_called && app.ask == EC_ASK_NONE);   /* nothing unsaved: the program ends as Exit does */
    quit_called = false;
    char path[1200];
    snprintf(path, sizeof path, "%s%cexit-workspace.txt", config, EC_SEP);
    test_fixture(path, "disk");
    CHECK(ec_app_open(&app, path));
    run(2);
    key(CUI_KEY_A, CUI_MOD_CTRL);
    type("changed");
    CHECK(!ec_app_close_requested(&app));
    run(3);
    CHECK(!quit_called && app.ask == EC_ASK_EXIT);
    ec_app_answer(&app, 3);                         /* Cancel: the window stays, and the program goes on */
    run(2);
    CHECK(!quit_called && app.ask == EC_ASK_NONE && app.count == 1 && text_is("changed"));
    CHECK(!ec_app_close_requested(&app));
    run(3);
    CHECK(app.ask == EC_ASK_EXIT);
    ec_app_answer(&app, 2);                         /* thrown away: the program ends */
    run(2);
    CHECK(quit_called && app.count == 1 && app.exit_discard_dirty);
    CHECK(ec_session_save(&app));
    ec_app *restored = calloc(1, sizeof *restored);
    CHECK(restored != NULL);
    if (restored) {
        ec_app_init(restored, config);
        CHECK(ec_session_load(restored) && restored->count == 1 && restored->active == 0);
        if (restored->count == 1) {
            char *contents = ec_doc_slice(&restored->docs[0].doc, 0, restored->docs[0].doc.len);
            CHECK(contents && strcmp(contents, "disk") == 0 && !restored->docs[0].doc.modified);
            free(contents);
        }
        ec_app_free(restored);
        free(restored);
    }
    discard_test_tabs();
}

static void test_exit(void) {
    /* File > Exit with documents that have changes: the question comes first,
     * once for each of them, and only then does the window close */
    quit_called = false;
    CHECK(ec_app_new(&app) >= 0);
    run(2);
    type("Exit fixture");
    run_keyed(EC_FILE_EXIT);
    CHECK(!quit_called && app.ask == EC_ASK_EXIT);
    {
        int guard;
        for (guard = 0; app.ask != EC_ASK_NONE && guard < 32; guard++) { ec_app_answer(&app, 2); run(1); }
        CHECK(guard < 32);
    }
    CHECK(quit_called && app.exit_discard_dirty);
    discard_test_tabs();
    unbind_key();
    shot("09-closed");
}

#include "selftest_workspace.h"
#include "selftest_cliptext_advanced.h"
#include "selftest_type_options.h"
#include "selftest_p0m2.h"
#include "selftest_tool_options.h"
#include "selftest_uploads.h"
#include "selftest_p1m2.h"
#include "selftest_p1m2_print.h"
#include "selftest_p1m2_fold.h"
#include "selftest_p1m2_record.h"
#include "selftest_p1m2_remote.h"
#include "selftest_p1m3.h"
#include "selftest_p1m3_acp.h"
#include "selftest_p1m3_multi.h"
#include "selftest_project_store.h"
#include "selftest_project_edit.h"
#include "selftest_projects.h"
#include "selftest_tag_dialog.h"
#include "selftest_tags.h"
#include "selftest_window.h"
#include "selftest_html_toolbar.h"
#include "selftest_tidy.h"
#include "selftest_autorun.h"
#include "selftest_compare.h"
#include "selftest_spell.h"
#include "selftest_vcs.h"
#include "selftest_spell_options.h"
#include "selftest_git_cli.h"
#include "selftest_compare_merge.h"
#include "selftest_compare_align.h"
#include "selftest_compare_entry.h"
#include "selftest_compare_tabs.h"
#include "selftest_compare_sources.h"
#include "selftest_compare_large.h"
#include "selftest_search_web.h"
#include "selftest_context_help.h"
#include "selftest_toolbar.h"
#include "selftest_preferences_tree.h"
#include "selftest_file_drop.h"

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--fixture-generate-tags")) {
        FILE *f = fopen("generated.tags", "wbx");
        if (!f) return 1;
        bool ok = fputs("generatedSymbol\tgenerated.c\t1;\"\tf\n", f) >= 0;
        return fclose(f) == 0 && ok ? 0 : 1;
    }
    int tidy_child = tidy_fixture(argc, argv);
    if (tidy_child >= 0) return tidy_child;
    int fixture = tool_options_fixture(argc, argv);
    if (fixture >= 0) return fixture;
    int upload_child = uploads_fixture(argc, argv);
    if (upload_child >= 0) return upload_child;
    if (argc == 3 && strcmp(argv[1], "--fixture-user-tool") == 0) {
        puts(argv[2]);
        return 0;
    }
    char parent[1024];
    const char *tmp;
    renderer = cui_sw_create();
    ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(renderer) });
    if (!ui) return 2;
    if (argc > 1) snprintf(pictures, sizeof pictures, "%s", argv[1]);
    tmp = getenv("TEMP");
#ifdef _WIN32
    if (!tmp || !*tmp) tmp = ".";
#else
    if (!tmp || !*tmp) tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) tmp = "/tmp";
#endif
    ec_host_init();
    snprintf(parent, sizeof parent, "%s%cec-selftest-%lu-%llu", tmp, EC_SEP,
             (unsigned long)EC_TEST_PROCESS_ID(), (unsigned long long)time(NULL));
    snprintf(config, sizeof config, "%s%cconfig", parent, EC_SEP);
    if (!ec_host_make_dir(parent) || !ec_host_make_dir(config)) {
        fprintf(stderr, "Could not create self-test directory: %s\n", config);
        cui_destroy(ui);
        cui_sw_destroy(renderer);
        return 2;
    }
    cui_set_viewport(ui, EC_WIDTH, EC_HEIGHT, 1);
    cui_set_reduced_motion(ui, true);                 /* dialogs and menus are fully there at once: the pictures are stable */
    cjk_font = ec_host_font(ui);                       /* as the program does: a font for the scripts the built-in ones lack */
#ifdef _WIN32
    _putenv_s("EC_FONT_DIR", EC_SOURCE_DIR "/third_party/cui/assets/fonts");   /* the fonts Set Font lists: the same on every machine */
#else
    setenv("EC_FONT_DIR", EC_SOURCE_DIR "/third_party/cui/assets/fonts", 1);
#endif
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
    test_find_files();
    test_directory();
    test_preferences();
    test_menus();
    test_context_menu();
    test_fill_selection();
    test_wheel();
    test_virtual_space();
    test_column_selection();
    test_fixed_column_paste();
    test_function_list();
    test_permanent_function_pattern();
    test_go_and_rust_syntax();
    test_type_options();
    test_templates();
    test_cliptext();
    test_cliptext_advanced();
    test_inspect();
    test_word_wrap();
    test_clipboard_commands();
    test_file_tools();
    test_set_font();
    test_window_list();
    test_customize_date_time();
    test_log_file_watch();
    test_monitor_clipboard();
    test_help();
    test_set_directories();
    test_file_change_preferences();
    test_user_tools();
    test_user_tool_options();
    test_autorun();
    test_colors_and_layout();
    test_advanced_file_types();
    test_new_html_encoding();
    test_marker_commands();
    test_char_code_encoding();
    test_edit_switches();
    test_drag_drop();
    test_page_break_and_highlights();
    test_go_to_url();
    test_column_markers();
    test_view_in_browser();
    test_drive_list_and_filter();
    test_suggest();
    test_hex_viewer();
    test_splitter();
    test_printing();
    test_folding();
    test_recording();
    test_uploads();
    test_remote_files();
    test_open_header();
    test_copy_url();
    test_go_to_file();
    test_word_all_and_html();
    test_text_utilities();
    test_filtered_paste();
    test_replace_captures();
    test_line_number_commands();
    test_navigation_history();
    test_auto_completion();
    test_clip_suggestions();
    test_multi_documents();
    test_project_store();
    test_project_edit();
    test_projects();
    test_tag_dialog();
    test_tag_navigation();
    test_window_commands();
    test_html_toolbar();
    test_tidy();
    test_compare();
    test_spell();
    test_spell_options();
    test_vcs();
    test_git_cli();
    test_compare_merge();
    test_search_web();
    test_context_help();
    test_about();
    test_toolbar_settings();
    test_preferences_tree();
    test_file_drop();
    test_compare_align();
    test_compare_entry();
    test_compare_tabs();
    test_compare_sources();
    test_compare_large();
    test_exit();
    test_exit_without_workspace();
    test_close_request();
    test_workspace_session();
    cui_image_destroy(ui, app.wordmark);
    ec_app_free(&app);

    printf("%d checks, %d failed\n", checks, failed);
    cui_destroy(ui);
    cui_sw_destroy(renderer);
    return failed ? 1 : 0;
}
