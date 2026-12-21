/* ec_app: the application. Its state (the open documents, what is shown,
 * the recent files), the commands, and the one function that builds a frame.
 *
 * A frame (ec_app_frame) does three things, in this order:
 *   1. it runs what the input hook queued since the last frame, in order:
 *      commands, keys for the editor, text typed;
 *   2. it gives the keyboard back to the editor when nothing else has it;
 *   3. it builds the interface: menu bar, toolbar, editor, tabs, status bar,
 *      and the dialogs that are open.
 * Commands never run inside the input hook: one may open a file dialog,
 * which waits for the user, and nothing of the interface may be touched there. */
#ifndef EC_APP_H
#define EC_APP_H

#include "app/commands.h"
#include "app/filetype.h"
#include "app/workspace.h"
#include "app/projects.h"
#include "app/tags.h"
#include "app/spell.h"
#include "app/compare.h"
#include "app/search_web.h"
#include "app/vcs.h"
#include "app/git_cli.h"
#include "app/side.h"
#include "app/cliptext.h"
#include "app/functions_list.h"
#include "app/preferences.h"
#include "app/inspect.h"
#include "app/fonts.h"
#include "app/winlist.h"
#include "app/datetime.h"
#include "app/watch.h"
#include "app/help.h"
#include "app/uploads.h"
#include "app/directories.h"
#include "app/workspace_session.h"
#include "app/usertools.h"
#include "app/browser.h"
#include "app/html_toolbar.h"
#include "app/tidy.h"
#include "app/suggest.h"
#include "app/multi.h"
#include "app/hex.h"
#include "app/print.h"
#include "app/folding.h"
#include "app/record.h"
#include "app/host.h"
#include "app/window.h"
#include "core/ec_doc.h"
#include "core/ec_view.h"
#include "core/ec_search.h"

#include <cui/cui.h>
#include <cui/cui_app.h>        /* cui_window_placement: where the window was */

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EC_RECENT_MAX 32
#define EC_ENCODING_MULTI_MAX 256     /* the documents Convert Encoding Multiple can list */

typedef struct ec_document {
    ec_doc doc;
    ec_view view;
    int file_type;              /* one of ec_file_types(): the syntax that colours it */
    uint64_t serial;           /* identity across array moves and reloads */
    char function_pattern[EC_FUNCTION_PATTERN_MAX];
    bool function_pattern_override, function_partial;
    bool wrap_override, auto_indent_override;
    bool auto_completion;       /* Document > Auto Completion, local to this tab */
    ec_lex_cache lex;           /* what the lexer remembers of each line; follows the document when the tab moves */
    bool log_watch;             /* Document > Log File Watch: the file is looked at every second and read again when it has changed (watch.c) */
    ec_filechange_document file_changes;
    bool hex;                   /* Edit > Hex Viewer: the document is shown as the bytes of its file, not as its text (hex.c) */
    bool split;                 /* Window > Splitter > Split: the document is shown in two panes, each with a view of its own (editor.c) */
    bool split_active;          /* which pane `view` is in: the upper one, or (true) the lower one; `other` is in the other */
    float split_at;             /* where the bar between them is, from the top: 0 to 1 */
    ec_view other;              /* the other pane's view; nothing in it unless the window is split */
    ec_host_stamp stamp;        /* the document's file as it was last looked at */
    bool has_stamp;
    ec_remote *remote;          /* a file on an FTP server, edited as its local copy (uploads.c); NULL for a file of the disk */
    bool synced_scroll;        /* a tab switch alone must not reveal the caret over a synchronized scroll */
    size_t synced_caret, synced_anchor;
    ec_host_lock *lock;         /* File > Others > Lock Files: the file is held while this is set (window.c) */
} ec_document;

/* The encodings the Encoding dialog offers (Reload As, Convert Encoding), and
 * Open Remote with "Automatic" before them. */
extern const ec_enc ec_encoding_choices[];
enum { EC_ENCODING_CHOICES = 5 };

/* A question the interface is asking: may the changes of a document be
 * thrown away? The scope says what is being closed. */
typedef enum ec_ask { EC_ASK_NONE = 0, EC_ASK_CLOSE, EC_ASK_CLOSE_ALL, EC_ASK_CLOSE_OTHERS, EC_ASK_EXIT, EC_ASK_CLOSE_PICKED, EC_ASK_CLOSE_PROJECT, EC_ASK_RELOAD_WORKSPACE } ec_ask;

/* What Find looks for, and the panel it is asked in (find.c). */
typedef struct ec_find {
    bool open;                  /* the panel shows, over the top right corner of the editor */
    bool replace;               /* with the row that replaces */
    bool focus;                 /* its field takes the keyboard on the frame to come */
    char what[512], with[512];  /* Find what, Replace with */
    bool case_sensitive, whole_word, regex, wrap;
    bool dirty;                 /* the field or an option changed since the matcher was made */
    ec_matcher matcher;         /* what was last asked for */
    size_t count;               /* its matches in the document they were counted in; (size_t)-1 until counted */
    const ec_doc *count_doc;
    uint64_t count_seq;
    char note[120];             /* what the last search has to say */
    size_t marker_sel;          /* the row chosen in the Marker List */
} ec_find;

/* What the small dialogs of the Document, Search, File and Tools menus show
 * until OK (docopts.c). */
typedef struct ec_doc_options {
    bool wrap_open, tab_open, go_line_open, go_column_open;
    bool go_offset;                  /* Go to Line/Offset was asked for in the Hex Viewer: the number is an offset in the bytes */
    bool wrap_on, wrap_save;          /* Word Wrap Options */
    int wrap_method;                  /* 0: at the window edge; 1: after the format column */
    char wrap_col[12];
    bool insert_spaces, auto_indent;  /* Tab/Indent */
    char tab_size[12], indent_open[4], indent_close[4], end_statement[4];
    int tab_type;                     /* the file type Tab/Indent is about (a document without one is Text) */
    bool markers_open;                /* Document > Column Marker > Set Column Marker */
    char marker_col[EC_TYPE_MARKER_MAX][8];   /* what its Marker 1..20 fields hold: a column, or nothing */
    bool marker_show;                 /* Show markers */
    int marker_type;                  /* the file type the markers are for (as tab_type) */
    char go_line[24], go_column[24];  /* what the Go To dialogs are asked for */
    bool sort_open;                   /* Tools > Sort */
    int sort_order;                   /* Order: 0 ascending, 1 descending */
    char sort_column[8];              /* Starting column # */
    bool sort_case, sort_unique, sort_numeric, sort_all;   /* Case sensitive, Remove duplicates, Numeric sort, Sort all open files; left as they were */
    bool format_open;                 /* Document > Change File Format */
    int format_eol;                   /* PC, UNIX or Mac: an ec_eol */
    bool encoding_open;               /* Document > Reload As and Convert Encoding: the Encoding dialog */
    bool encoding_reload;             /* Reload As: the file is read again; else the document is saved in the encoding from now on */
    int encoding_index;
    bool multi_open;                  /* Document > File Encoding > Convert Encoding Multiple: which documents, and the encoding */
    int multi_count;                  /* the documents listed: the first `multi_count` that are open */
    bool multi_checked[EC_ENCODING_MULTI_MAX];
    bool rename_open;                 /* File > Rename */
    char rename_name[256];
    bool delete_open;                 /* File > Delete File: its question */
    bool recent_open;                 /* File > More Recent Files */
    int recent_sel;                   /* the row chosen in that list */
    bool recent_pending;              /* a row was taken: its file opens when the next frame begins */
    int recent_goto;
    unsigned generation;              /* counts the openings: the controls of a dialog are new each time */
    char error[80];
} ec_doc_options;

typedef struct ec_paste_filter {
    bool open, pending, case_sensitive;
    unsigned generation;
    uint64_t serial, seq;
    size_t anchor, caret;
    char pattern[512], replacement[512], error[128];
    char *clipboard;             /* snapshot taken before the dialog receives input */
} ec_paste_filter;

enum { EC_NAV_MAX = 128 };
typedef struct ec_nav_place {
    uint64_t serial, seq;
    size_t caret, anchor;
} ec_nav_place;

typedef struct ec_navigation {
    bool enabled;
    int count, current;
    ec_nav_place places[EC_NAV_MAX];
} ec_navigation;

typedef struct ec_app {
    ec_document *docs;
    int count, cap;
    int active;                /* the document shown; -1 when there is none */
    int last_active;           /* the one shown before, for Window > Last Visited */
    int untitled_no;
    uint64_t next_document_serial;
    ec_navigation navigation;
    bool extend_number, quick_insert;

    /* what is shown, and how */
    bool show_user_toolbar;
    bool show_browser_toolbar;  /* View > Toolbars/Views > Browser Toolbar (browser.c) */
    bool show_toolbar, show_status_bar, show_tabs, show_line_numbers, show_ruler, zoom_ctrl_wheel;
    bool full_screen_on;       /* View > Full Screen: the window covers its monitor */
    bool allow_virtual_space, fixed_column_paste, indent_on_paste;
    bool lock_insert;          /* Edit > Others > Lock Insert Mode: the Insert key does not switch to overtype */
    bool allow_drag_drop;      /* Edit > Others > Allow Drag & Drop: the selection can be dragged to another place in the document */
    bool copy_on_mouse_select, paste_on_right_click, copy_on_selection_only;   /* Edit > Clipboard (editor.c, app.c) */
    bool show_syntax, show_brace;   /* syntax colours; the bracket that goes with the one at the caret */
    bool show_url, show_word, show_indent_guide;   /* View: URLs and addresses in their own colour; the other occurrences of the word at the caret; the lines at the tab stops */
    bool folding;               /* View > Code Folding > Use Code Folding: the folds of the documents hide the lines of their blocks (folding.c) */
    bool show_ws_tabs, show_ws_spaces, show_ws_break;   /* View > White Spaces: the marks for tabs, spaces and line breaks */
    bool show_cursor_indicator; /* View > Cursor Indicator: the caret's column in the ruler and its row beside the line numbers */
    bool always_on_top, tray_icon, tray_hidden;   /* Window > Others: Always on Top; Minimize as Tray Icon, and the window being in the tray now */
    bool scroll_sync;           /* Window > Others > Scroll Sync: the other documents scroll with the one shown */
    bool lock_files;            /* File > Others > Lock Files: the open files are held against other programs */
    ec_tab_rows tab_rows;       /* the document tabs as they were laid out: their rows (layout.c) */
    ec_scroll_seen scroll_seen; /* where the document shown was scrolled to when it was last looked at */
    float font_size;           /* of the editor, in points */
    char font_file[EC_PATH_MAX];   /* the file the editor's font was loaded from (View > Screen Font > Set Font); empty for the built-in one */
    float printer_font_size;    /* the printer's own font (View > Printer Font > Set Printer Font), for printing while the screen font is not mirrored */
    char printer_font_file[EC_PATH_MAX];
    int editor_font;           /* the interface library's font the editor's text is drawn with: CUI_FONT_MONO, or one loaded from font_file */
    int font_fallback;         /* what was added to the built-in fonts for CJK, and is added to a font of the editor's own; -1 when there is none */
    int format_col;            /* the Format column: split, reformat and align to it (EditPlus: 80) */
    /* Edit > Insert: what Date, Date Long, Time and Time Long insert. While a command's flag in date_default is set it uses the system's own format;
       else its format here, in the macros of ec_dt_expand (datetime.c) */
    char date_format[EC_DT_COMMANDS][EC_DT_FORMAT_MAX];
    bool date_default[EC_DT_COMMANDS];

    /* the state of the interface as of the frame being built (or the last one) */
    bool menu_open;            /* a menu is showing: the keys are its own */
    bool editor_focused;       /* the editor has the keyboard */
    bool field_focused;        /* a text field of the interface has it */
    bool dialog_open;
    bool about_open;
    cui_texture wordmark;      /* created on first About, released before the renderer */
    bool marker_list_open;      /* the Marker List dialog */
    ec_paste_filter paste_filter;
    bool fill_open, fill_pending;
    unsigned fill_generation;
    char fill_text[512];
    int fill_mode;
    bool fill_column;
    ec_find find;
    ec_doc_options doc_options;
    ec_multi multi;
    ec_projects projects;
    ec_tags tags;
    ec_vcs vcs;
    ec_git_cli git_cli;
    ec_compare compare;
    ec_search_web web_search;
    ec_spell spell;
    ec_find_files find_files;
    ec_output output;
    ec_side side;
    bool side_floating;
    ec_cliptext cliptext;
    ec_functions functions;
    ec_preferences prefs;
    ec_preferences_dialog preferences;
    ec_inspector inspect;
    ec_fonts fonts;            /* the font list and the Set Font dialog (fonts.c) */
    ec_winlist winlist;        /* Window > Window List (winlist.c) */
    ec_datetime datetime;      /* Edit > Insert > Customize Date/Time (datetime.c) */
    ec_filechange_app file_changes;
    ec_watch watch;            /* Document > Log File Watch and Monitor Clipboard (watch.c) */
    ec_help help;
    ec_uploads uploads;
    ec_directories directories;
    ec_workspace_session workspace_session;
    ec_user_tools user_tools;
    ec_html_toolbar html_toolbar;
    ec_tidy tidy;
    ec_browser browser;        /* View in Browser: where its temporary copies are (browser.c) */
    ec_suggest suggest;        /* Edit > Suggest: the list under the caret (suggest.c) */
    ec_hex hex;                /* Edit > Hex Viewer: the bytes that are shown (hex.c) */
    ec_print print;            /* File > Print and its relations, and the Print page (print.c) */
    const ec_host_printing *printing;   /* the host's printers: the self-test puts a stand-in here */
    ec_record record;           /* Tools > Record: what was recorded, and the playback going on (record.c) */
    struct { bool on, dragging; float at; } split_placing;   /* Window > Splitter > Split: the bar is being placed, with the pointer or the keys (editor.c) */
    int output_jump;
    bool editor_focus_request;
    cui_id editor_id;
    char status[200];          /* the message at the left of the status bar; it goes when the document shown with it closes */
    bool status_sticky;        /* a message stays until the next one */

    /* a question waiting for its answer */
    int ask, ask_doc, ask_target, keep, discard;

    /* the recent files, most recent first, each with where the caret was
     * when it was closed: opening it again puts the caret back */
    char *recent[EC_RECENT_MAX];
    int recent_count;
    size_t recent_anchor[EC_RECENT_MAX], recent_caret[EC_RECENT_MAX], recent_top[EC_RECENT_MAX];

    char *config_dir;          /* where the session and the settings go */
    cui_window_placement placement;
    bool skip_session;         /* File > Exit without Workspace: the session is not written when the program ends */
    bool exit_discard_dirty;   /* every remaining modified buffer was explicitly discarded on Exit */
    int exit_active;           /* active tab before the save questions */
    bool hook_set;             /* the input hook is installed */

    /* the host: the window and the dialogs that are not drawn by the interface library */
    bool (*pick_file)(struct ec_app *a, bool saving, char *path, size_t cap);
    bool (*pick_project)(struct ec_app *a, char *path, size_t cap);
    bool (*pick_workspace)(struct ec_app *a, bool saving, char *path, size_t cap);
    bool (*pick_folder)(struct ec_app *a, char *path, size_t cap);
    bool (*pick_recording)(struct ec_app *a, bool saving, char *path, size_t cap);   /* Record > Export / Import Recording; pick_file where there is none */
    void (*set_title)(struct ec_app *a, const char *title);
    void (*quit)(struct ec_app *a);
    void (*full_screen)(struct ec_app *a, bool on);   /* View > Full Screen; NULL where the window cannot do it */
    /* Window > Others > Always on Top; NULL where the window cannot be told so */
    bool (*stay_on_top)(struct ec_app *a, bool on);
    /* Window > Others > Minimize as Tray Icon: whether the window is minimized now; and `on`: the
     * window is hidden and an icon stands for it in the notification area (a click on the icon
     * shows it again), `off`: the icon goes and the window is shown. NULL where there is none. */
    bool (*window_minimized)(struct ec_app *a);
    bool (*window_tray)(struct ec_app *a, bool on);
    /* File > Others > Properties: the system's property sheet of a file; NULL where there is none */
    bool (*file_properties)(struct ec_app *a, const char *path);
    void (*open_url)(struct ec_app *a, const char *url);   /* Search > Go to URL and Ctrl+double-click: the system's browser or mail program; NULL where it cannot be done */
    /* View in Browser: the browser `program` (NULL: the system's own) is given the address. NULL where it cannot be done. */
    void (*open_in_browser)(struct ec_app *a, const char *program, const char *url);
    /* Printer Setup (the Print page, the Print dialog): the system's own dialog. NULL where there is none. */
    bool (*print_setup)(struct ec_app *a);
} ec_app;

void ec_app_init(ec_app *a, const char *config_dir);
void ec_app_free(ec_app *a);

/* Registers the input hook (once) and builds one frame. */
void ec_app_frame(cui_ctx *ui, ec_app *a);

/* Documents */
int ec_app_new(ec_app *a);                        /* a new untitled document, shown; its index */
bool ec_app_has_header_source(const ec_document *d);
bool ec_app_open(ec_app *a, const char *path);    /* opens a file, or shows it when it is open already */
/* As ec_app_open, read as `enc` ((ec_enc)-1: as its BOM and its file type say) and not put among the recent
 * files: for the local copy of a remote file. false, with the reason in `error`, when it cannot be read. */
bool ec_app_open_at_tag(ec_app *a, const char *path, const ec_tag *tag, size_t *pos);
bool ec_app_open_as(ec_app *a, const char *path, ec_enc enc, char *error, size_t cap);
/* Read an editable file with the type's encoding default for files without
 * a BOM. An explicit encoding is used exactly as Reload As specifies. */
bool ec_app_load_file(ec_doc *doc, const char *path, ec_enc enc, char *error, size_t cap);
bool ec_app_load_limited(ec_doc *doc, const char *path, ec_enc enc, const ec_load_limits *limits, char *error, size_t cap);
bool ec_app_open_text(ec_app *a, const char *path, const char *text, size_t len);   /* a document from text in memory */
/* Install preloaded, distinct named documents. On success their ownership
 * passes to the app. On allocation failure the old workspace stays open. */
bool ec_app_replace_workspace(ec_app *a, ec_doc *docs, int count);
bool ec_navigation_available(const ec_app *a, bool forward);
void ec_app_activate(ec_app *a, int index);
void ec_app_move_tab(ec_app *a, int from, int to);   /* a tab changes place in the row */
void ec_app_close_tab(ec_app *a, int index);      /* closes a tab, asking about its changes when it has any */
/* Window > Window List > Close Window(s): the documents picked there, each asked about when it has changes */
void ec_app_close_picked(ec_app *a);
void ec_app_answer(ec_app *a, int answer);        /* the answer to that question: 1 save the changes, 2 throw them away, 3 close nothing */
bool ec_app_save(ec_app *a, int index);           /* saves; asks for a name when the document has none */
/* The text Save writes, to `path`, which the document takes as its file from now on: what Save As does
 * once a file was chosen, and what Save As Remote does for the local copy (uploads.c). */
bool ec_app_save_to(ec_app *a, int index, const char *path);
/* Save Copy As: asks for a file and writes the document to it; the document keeps its name and its changes. */
bool ec_app_save_copy(ec_app *a, int index);
/* Build the text that would be written by Save, before encoding. */
char *ec_saved_text(const ec_document *d, size_t *len);
/* File > Rename: the document's file gets `name` in its folder, and the document goes with it. */
bool ec_app_rename(ec_app *a, int index, const char *name, char *err, size_t cap);
/* File > Delete File: the document's file is deleted and the document closed, whatever changes it has. */
bool ec_app_delete_file(ec_app *a, int index);
/* Reads the file of a document again; `enc` is the encoding to read it as, or
 * (ec_enc)-1 for whatever the file says it is (Reload As, Reload). The caret
 * stays where it was, as far as the new text goes; the changes are gone. */
bool ec_reload_file(ec_app *a, int index, ec_enc enc);
void ec_app_set_eol(ec_app *a, ec_document *d, ec_eol eol);          /* Change File Format, and the three items of the menu */
void ec_app_set_encoding(ec_app *a, ec_document *d, ec_enc enc);     /* Convert Encoding, and the items of the menu */
const char *ec_enc_name(ec_enc enc);                                 /* as the status bar and the Encoding dialog show it */
void ec_app_set_recent(ec_app *a, const char *path);
void ec_app_trim_recent(ec_app *a);

/* Runs a command on the active document. false when it cannot (yet) run. */
bool ec_app_run(ec_app *a, int cmd);
bool ec_app_column_blocks(const ec_view *v, int cmd);
void ec_app_post_command(int cmd);
void ec_app_post_template(int index);
/* Gives a document its file type: the one its name calls for when `type` is
 * below 0. What it remembered of its lines is dropped: they are coloured
 * again from the new syntax. */
void ec_app_set_file_type(ec_app *a, ec_document *d, int type);
/* The Tab/Indent settings of a file type changed: the documents of the type take them. */
void ec_app_tab_indent_changed(ec_app *a, int type);
/* The lexer that colours a document: false when it has no syntax, or when
 * syntax highlighting is off. What comes back is good until the next frame. */
bool ec_app_lexer(const ec_app *a, const ec_document *d, ec_lexer *lx);
/* What Format > Line Comment inserts for the document: the line comment of
 * its syntax, else the one of its file type; NULL when there is none. */
const char *ec_app_comment_prefix(const ec_document *d);
void ec_app_statusf(ec_app *a, const char *format, ...);
void ec_app_quit(ec_app *a);                      /* closes the window, through the host */
/* The window was asked to close (its button, a quit shortcut): the documents are
 * asked about as File > Exit does. Returns false, and the window stays open:
 * the program closes it itself once every document has been answered for. */
bool ec_app_close_requested(ec_app *a);
/* Opens a URL or an e-mail address with the program the system keeps for it
 * (Go to URL, Ctrl+double-click). A www. address is given its http://. false
 * when it is too long or there is no way to open one. */
bool ec_app_open_url(ec_app *a, const char *text, size_t len);

/* The parts of the frame. */
void ec_menu_bar(cui_ctx *ui, ec_app *a);
void ec_toolbar(cui_ctx *ui, ec_app *a);
void ec_user_toolbar(cui_ctx *ui, ec_app *a);
void ec_doc_tabs(cui_ctx *ui, ec_app *a);
void ec_status_bar(cui_ctx *ui, ec_app *a);
void ec_editor(cui_ctx *ui, ec_app *a);
/* The colour a kind of token is drawn in, as the editor draws the document, as
 * 0x00BBGGRR (-1: plain text). Printing paints its pages with it. */
bool ec_copy_as_html(cui_ctx *ui, ec_app *a, ec_document *d);
uint32_t ec_editor_kind_rgb(cui_ctx *ui, const ec_app *a, const ec_document *doc, int kind);
/* A key pressed while the editor has the keyboard: true when the editor takes it. */
bool ec_editor_handles(int mods, int key);
bool ec_editor_key(ec_view *v, int mods, int key);
/* Window > Splitter (editor.c): Split places the bar between two panes of the
 * document shown; Next Pane and Previous Pane go from one to the other. */
void ec_split_command(ec_app *a);
void ec_split_key(ec_app *a, int key, int mods);      /* while the bar is placed: Up, Down, Enter and Esc */
bool ec_split_next(ec_app *a);
/* The other pane's view is let go: the window is one pane again (as a document
 * closes, or its text is replaced). */
void ec_split_end(ec_document *doc);
/* A view made ready for the editor: the document's, or its other pane's. */
void ec_view_start(ec_app *a, ec_view *v, ec_doc *d);

/* Find and Replace (find.c). */
void ec_find_init(void);                           /* once at start-up: tells the core its regular expression engine */
void ec_find_panel(cui_ctx *ui, ec_app *a);        /* over the editor, when open */
void ec_find_marker_list(cui_ctx *ui, ec_app *a);  /* the Marker List dialog, when open */
/* The Search menu's commands that look for something (Find, Replace, Find
 * Next/Previous, Find Next/Previous Word): true when `cmd` was one of them. */
bool ec_find_command(ec_app *a, int cmd);
/* What the panel's Replace and Replace All buttons do; the self-test calls
 * them the way the buttons would. */
void ec_find_replace_current(ec_app *a);
void ec_find_replace_every(ec_app *a);
/* The matcher for the document as the panel stands: false when the panel is
 * shut or there is nothing to look for. What comes back is good until the
 * next command. */
bool ec_find_matcher(ec_app *a, const ec_document *d, ec_matcher *m);

/* The small dialogs of the Document, Search, File and Tools menus (docopts.c). */
void ec_wrap_options_open(ec_app *a, ec_document *d);   /* Word Wrap Options, showing the document's settings */
void ec_tab_options_open(ec_app *a, ec_document *d);    /* Tab/Indent, showing the document's settings */
void ec_markers_open(ec_app *a, ec_document *d);        /* Document > Column Marker > Set Column Marker, showing the file type's */
void ec_go_line_open(ec_app *a);                        /* Search > Go To > Go to Line/Offset */
void ec_go_column_open(ec_app *a);                      /* Search > Go To > Go to Column */
void ec_sort_open(ec_app *a);                           /* Tools > Sort, with the options it was left with */
void ec_format_open(ec_app *a, ec_document *d);         /* Document > Change File Format */
void ec_encoding_open(ec_app *a, ec_document *d, bool reload);   /* the Encoding dialog: Reload As, or Convert Encoding */
void ec_encoding_multi_open(ec_app *a);                /* Convert Encoding Multiple: the open documents, ticked, and the encoding */
void ec_rename_open(ec_app *a, ec_document *d);         /* File > Rename */
void ec_delete_open(ec_app *a, ec_document *d);         /* File > Delete File */
void ec_recent_open(ec_app *a);                         /* File > More Recent Files */
void ec_doc_options_pending(ec_app *a);                 /* at the start of a frame: what a dialog decided while it was drawn */
void ec_doc_options_dialogs(cui_ctx *ui, ec_app *a);    /* those that are open */

/* The session: the open files, where the caret was, the window, the recent
 * files (ec_session.c). */
bool ec_session_load(ec_app *a);
bool ec_session_save(ec_app *a);

#ifdef __cplusplus
}
#endif
#endif
