/* ec_commands: the table of every EditPlus command and the menu tree built
 * from it. See ec_commands.h. Labels and default keys are those of EditPlus
 * 6.1 (docs/附录 A); keys are written in cui_key_name words. Where the
 * manual and the changelog disagree about a key, docs/02 §7 has the decision. */
#include "app/commands.h"

#include <cui/cui.h>

#include <string.h>

/* ------------------------------------------------------------- commands ---- */
/* One row per command: id, label, kind, default key, ready. The order is that
 * of the enum in ec_commands.h, so a missing row shows as a zeroed one. */
#define G EC_CMD_GLOBAL
#define E EC_CMD_EDIT
#define V EC_CMD_VIEW

#define EC_COMMANDS(X) \
    /* File */ \
    X(EC_FILE_NEW_TEXT, "Normal Text", G, "Ctrl+N", 1) \
    X(EC_FILE_NEW_HTML, "HTML", G, "Ctrl+Shift+N", 1) \
    X(EC_FILE_NEW_BROWSER, "Browser Window", G, "Ctrl+Shift+B", 0) \
    X(EC_FILE_NEW_TEMPLATE, "Document Template", G, NULL, 1) \
    X(EC_FILE_NEW_CONFIGURE_TEMPLATES, "Configure Templates", G, NULL, 1) \
    X(EC_FILE_OPEN, "Open", G, "Ctrl+O", 1) \
    X(EC_FILE_CLOSE, "Close", G, "Ctrl+F4", 1) \
    X(EC_FILE_CLOSE_ALL, "Close All", G, NULL, 1) \
    X(EC_FILE_SAVE, "Save", G, "Ctrl+S", 1) \
    X(EC_FILE_SAVE_ALL, "Save All", G, NULL, 1) \
    X(EC_FILE_SAVE_AS, "Save As", G, NULL, 1) \
    X(EC_FILE_PRINT, "Print", G, "Ctrl+P", 1) \
    X(EC_FILE_PRINT_PREVIEW, "Print Preview", G, NULL, 1) \
    X(EC_FILE_PRINT_SETUP, "Print Setup", G, NULL, 1) \
    X(EC_FILE_PRINT_DIRECT, "Print Direct", G, NULL, 1) \
    X(EC_FILE_PRINT_ALL, "Print All", G, NULL, 1) \
    X(EC_FILE_FTP_UPLOAD, "FTP Upload", G, "Ctrl+Shift+S", 1) \
    X(EC_FILE_FTP_UPLOAD_ALL, "Upload All", G, NULL, 1) \
    X(EC_FILE_FTP_OPEN_REMOTE, "Open Remote", G, NULL, 1) \
    X(EC_FILE_FTP_SAVE_AS_REMOTE, "Save As Remote", G, NULL, 1) \
    X(EC_FILE_FTP_SETTINGS, "FTP Settings", G, NULL, 1) \
    X(EC_FILE_FTP_DISCONNECT, "Disconnect", G, NULL, 1) \
    X(EC_FILE_SVN_UPDATE, "Update", G, NULL, 1) \
    X(EC_FILE_SVN_COMMIT, "Commit", G, NULL, 1) \
    X(EC_FILE_SVN_SHOW_LOG, "Show Log", G, NULL, 1) \
    X(EC_FILE_SVN_DIFF, "Diff", G, NULL, 1) \
    X(EC_FILE_SVN_CHECKOUT, "Checkout", G, NULL, 1) \
    X(EC_FILE_SVN_COMPARE_FILES, "Compare Files", G, "Ctrl+Alt+D", 1) \
    X(EC_FILE_SVN_UPDATE_DIR, "Update Dir", G, NULL, 1) \
    X(EC_FILE_SVN_COMMIT_DIR, "Commit Dir", G, NULL, 1) \
    X(EC_FILE_SVN_SHOW_LOG_DIR, "Show Log Dir", G, NULL, 1) \
    X(EC_FILE_USE_GIT_CLI, "Use Git CLI", G, NULL, 1) \
    X(EC_FILE_SVN_USE_TORTOISEGIT, "Use TortoiseGit", G, NULL, 1) \
    X(EC_FILE_SVN_USE_TORTOISESVN, "Use TortoiseSVN", G, NULL, 1) \
    X(EC_FILE_OPEN_HEADER, "Open Header", G, "Ctrl+Shift+H", 1) \
    X(EC_FILE_GO_TO_FILE, "Go to File", G, "F7", 1) \
    X(EC_FILE_CLOSE_OTHERS, "Close Others", G, NULL, 1) \
    X(EC_FILE_RENAME, "Rename", G, NULL, 1) \
    X(EC_FILE_SAVE_COPY_AS, "Save Copy As", G, NULL, 1) \
    X(EC_FILE_COPY_NAME, "Copy Name", G, NULL, 1) \
    X(EC_FILE_SEND_MAIL, "Send Mail", G, NULL, 0) \
    X(EC_FILE_LOCK_FILES, "Lock Files", G, NULL, 1) \
    X(EC_FILE_RELOAD_ALL, "Reload All", G, NULL, 1) \
    X(EC_FILE_EXPORT_WORKSPACE, "Export Workspace", G, NULL, 1) \
    X(EC_FILE_IMPORT_WORKSPACE, "Import Workspace", G, NULL, 1) \
    X(EC_FILE_RELOAD_WORKSPACE, "Reload Workspace", G, NULL, 1) \
    X(EC_FILE_EXIT_WITHOUT_WORKSPACE, "Exit without Workspace", G, NULL, 1) \
    X(EC_FILE_DELETE_FILE, "Delete File", G, NULL, 1) \
    X(EC_FILE_PROPERTIES, "Properties", G, NULL, 1) \
    X(EC_FILE_RECENT, "Recent Files", G, NULL, 1) \
    X(EC_FILE_RECENT_MORE, "More Recent Files", G, NULL, 1) \
    X(EC_FILE_RECENT_CLEAR, "Clear Recent Files List", G, NULL, 1) \
    X(EC_FILE_SAVE_EXIT, "Save & Exit", G, NULL, 1) \
    X(EC_FILE_EXIT, "Exit", G, "Alt+F4", 1) \
    /* Edit */ \
    X(EC_EDIT_UNDO, "Undo", E, "Ctrl+Z", 1) \
    X(EC_EDIT_REDO, "Redo", E, "Ctrl+Y", 1) \
    X(EC_EDIT_CUT, "Cut", E, "Ctrl+X", 1) \
    X(EC_EDIT_COPY, "Copy", E, "Ctrl+C", 1) \
    X(EC_EDIT_PASTE, "Paste", E, "Ctrl+V", 1) \
    X(EC_EDIT_DELETE, "Delete", E, "Delete", 1) \
    X(EC_EDIT_DELETE_WORD, "Delete Word", E, "Alt+Delete", 1) \
    X(EC_EDIT_DELETE_LINE, "Delete Line", E, "Alt+Shift+Delete", 1) \
    X(EC_EDIT_DELETE_TO_END_WORD, "Delete to End of Word", E, "Ctrl+Delete", 1) \
    X(EC_EDIT_DELETE_TO_END_LINE, "Delete to End of Line", E, "Ctrl+Shift+Delete", 1) \
    X(EC_EDIT_DELETE_WORD_BACK, "Delete Word Back", E, "Ctrl+Backspace", 1) \
    X(EC_EDIT_DELETE_MARKED_LINES, "Delete Marked Lines", E, NULL, 1) \
    X(EC_EDIT_DELETE_UNMARKED_LINES, "Delete Unmarked Lines", E, NULL, 1) \
    X(EC_EDIT_DELETE_DUPLICATED_LINES, "Delete Duplicated Lines", E, NULL, 1) \
    X(EC_EDIT_DELETE_BLANK_LINES, "Delete Blank Lines", E, NULL, 1) \
    X(EC_EDIT_SELECT_WORD, "Select Word", E, "Ctrl+W", 1) \
    X(EC_EDIT_SELECT_LINE, "Select Line", E, "Ctrl+R", 1) \
    X(EC_EDIT_SELECT_ALL, "Select All", E, "Ctrl+A", 1) \
    X(EC_EDIT_COLUMN_SELECT, "Column Select", E, "Alt+C", 1) \
    X(EC_EDIT_BEGIN_END_SELECTION, "Begin/End Selection", E, "Alt+Shift+B", 1) \
    X(EC_EDIT_BEGIN_END_COLUMN, "Begin/End Column", E, "Alt+Shift+E", 1) \
    X(EC_EDIT_SELECT_WORD_ALL, "Select Word All", E, NULL, 1) \
    X(EC_EDIT_CUT_APPEND, "Cut Append", E, "Ctrl+Shift+C", 1) \
    X(EC_EDIT_COPY_APPEND, "Copy Append", E, "Ctrl+Shift+X", 1) \
    X(EC_EDIT_CUT_MARKED_LINES, "Cut Marked Lines", E, NULL, 1) \
    X(EC_EDIT_COPY_MARKED_LINES, "Copy Marked Lines", E, NULL, 1) \
    X(EC_EDIT_PASTE_AS_COLUMN, "Paste as Column", E, NULL, 1) \
    X(EC_EDIT_COPY_AS_HTML, "Copy as HTML", E, NULL, 1) \
    X(EC_EDIT_COPY_URL, "Copy URL", E, NULL, 1) \
    X(EC_EDIT_UNDO_ALL, "Undo All", E, NULL, 1) \
    X(EC_EDIT_REDO_ALL, "Redo All", E, NULL, 1) \
    X(EC_EDIT_UNDO_REDO_LAST_SAVE, "Undo/Redo to Last Save", E, NULL, 1) \
    X(EC_EDIT_COPY_ON_MOUSE_SELECT, "Copy on Mouse Select", E, NULL, 1) \
    X(EC_EDIT_PASTE_ON_RIGHT_CLICK, "Paste on Right Click", E, NULL, 1) \
    X(EC_EDIT_FIXED_COLUMN_PASTE, "Fixed Column Paste", E, NULL, 1) \
    X(EC_EDIT_COPY_ON_SELECTION_ONLY, "Copy on Selection Only", E, NULL, 1) \
    X(EC_EDIT_AUTO_INDENT_ON_PASTE, "Auto Indent on Paste", E, NULL, 1) \
    X(EC_EDIT_PASTE_WITH_FILTER, "Paste with Filter", E, NULL, 1) \
    X(EC_EDIT_TRIM_TRAILING, "Trim Trailing Spaces", E, NULL, 1) \
    X(EC_EDIT_TABS_TO_SPACES, "Tabs to Spaces", E, NULL, 1) \
    X(EC_EDIT_SPACES_TO_TABS, "Spaces to Tabs", E, NULL, 1) \
    X(EC_EDIT_LEADING_SPACES_TO_TABS, "Leading Spaces to Tabs", E, NULL, 1) \
    X(EC_EDIT_REMOVE_LEADING, "Remove Leading Spaces", E, NULL, 1) \
    X(EC_EDIT_JOIN_LINES, "Join Lines", E, "Ctrl+Shift+J", 1) \
    X(EC_EDIT_JOIN_LINES_SPACES, "Join Lines with Spaces", E, NULL, 1) \
    X(EC_EDIT_SPLIT_LINES, "Split Lines", E, "Ctrl+Shift+K", 1) \
    X(EC_EDIT_REFORMAT, "Reformat", E, "Ctrl+Shift+R", 1) \
    X(EC_EDIT_INCREASE_INDENT, "Increase Indent", E, "Ctrl+I", 1) \
    X(EC_EDIT_DECREASE_INDENT, "Decrease Indent", E, "Ctrl+Shift+I", 1) \
    X(EC_EDIT_LINE_COMMENT, "Line Comment", E, NULL, 1) \
    X(EC_EDIT_LINE_COMMENT_INDENT, "Line Comment Indent", E, NULL, 1) \
    X(EC_EDIT_LINE_UNCOMMENT, "Line Uncomment", E, NULL, 1) \
    X(EC_EDIT_FILL_SELECTION, "Fill Selection", E, NULL, 1) \
    X(EC_EDIT_ALIGN_LEFT, "Align Left", E, NULL, 1) \
    X(EC_EDIT_ALIGN_CENTER, "Align Center", E, NULL, 1) \
    X(EC_EDIT_ALIGN_RIGHT, "Align Right", E, NULL, 1) \
    X(EC_EDIT_ALIGN_EQUAL_SIGNS, "Align Equal Signs", E, NULL, 1) \
    X(EC_EDIT_TABS_TO_SPACES_IN_FILES, "Tabs to Spaces in Files", E, NULL, 1) \
    X(EC_EDIT_UPPER, "Upper Case", E, "Ctrl+U", 1) \
    X(EC_EDIT_LOWER, "Lower Case", E, "Ctrl+L", 1) \
    X(EC_EDIT_INVERT_CASE, "Invert Case", E, "Ctrl+K", 1) \
    X(EC_EDIT_CAPITALIZE, "Capitalize", E, "Ctrl+Shift+U", 1) \
    X(EC_EDIT_BASE64_ENCODE, "Base64 Encode", E, NULL, 1) \
    X(EC_EDIT_BASE64_DECODE, "Base64 Decode", E, NULL, 1) \
    X(EC_EDIT_URL_ENCODE, "URL Encode", E, NULL, 1) \
    X(EC_EDIT_URL_DECODE, "URL Decode", E, NULL, 1) \
    X(EC_EDIT_SUGGEST_DOCUMENT, "Suggest from Document", E, "F2", 1) \
    X(EC_EDIT_SUGGEST_OPEN_FILES, "Suggest from All Open Files", E, "Ctrl+F2", 1) \
    X(EC_EDIT_SUGGEST_CLIPTEXT, "Suggest from Cliptext", E, "Shift+F2", 1) \
    X(EC_EDIT_SUGGEST_TAGS, "Suggest From Tag File", E, "Alt+F2", 1) \
    X(EC_EDIT_SUGGEST_CTAGS, "Suggest from ctags", E, NULL, 1) \
    X(EC_EDIT_INSERT_FILE, "Insert File", E, NULL, 1) \
    X(EC_EDIT_INSERT_PAGE_BREAK, "Insert Page Break", E, NULL, 1) \
    X(EC_EDIT_DATE, "Date", E, "Ctrl+D", 1) \
    X(EC_EDIT_DATE_LONG, "Date Long", E, "Ctrl+Shift+D", 1) \
    X(EC_EDIT_TIME, "Time", E, "Ctrl+M", 1) \
    X(EC_EDIT_TIME_LONG, "Time Long", E, "Ctrl+Shift+M", 1) \
    X(EC_EDIT_CUSTOMIZE_DATE_TIME, "Customize Date/Time", E, NULL, 1) \
    X(EC_EDIT_STRIP_HTML, "Strip HTML Tags", E, "Ctrl+Shift+P", 1) \
    X(EC_EDIT_ANSI_TO_ENTITY, "Ansi to HTML Entity", E, NULL, 1) \
    X(EC_EDIT_ENTITY_TO_ANSI, "HTML Entity to Ansi", E, NULL, 1) \
    X(EC_EDIT_HTML_TIDY_HTML, "HTML Tidy (HTML)", E, NULL, 1) \
    X(EC_EDIT_HTML_TIDY_XML, "HTML Tidy (XML)", E, NULL, 1) \
    X(EC_EDIT_JSON_BEAUTIFY, "JSON Beautifier", E, NULL, 1) \
    X(EC_EDIT_JSON_UNESCAPE, "JSON Unescape", E, NULL, 1) \
    X(EC_EDIT_TRANSPOSE, "Transpose", E, "Ctrl+T", 1) \
    X(EC_EDIT_DUPLICATE_LINE, "Duplicate Line", E, "Ctrl+J", 1) \
    X(EC_EDIT_DUPLICATE_CHAR, "Duplicate Char", E, "Ctrl+-", 1) \
    X(EC_EDIT_DUPLICATE_SELECTION, "Duplicate Sel", E, "Ctrl+=", 1) \
    X(EC_EDIT_SET_MARKER_DUP_LINES, "Set Marker Dup Lines", E, NULL, 1) \
    X(EC_EDIT_MOVE_UP, "Move Up", E, "Alt+Shift+Up", 1) \
    X(EC_EDIT_MOVE_DOWN, "Move Down", E, "Alt+Shift+Down", 1) \
    X(EC_EDIT_REVERSE_LINES, "Reverse Lines", E, NULL, 1) \
    X(EC_EDIT_CHAR_CODE, "Char Code", E, NULL, 1) \
    X(EC_EDIT_LOCK_INSERT_MODE, "Lock Insert Mode", E, NULL, 1) \
    X(EC_EDIT_ALLOW_DRAG_DROP, "Allow Drag & Drop", E, NULL, 1) \
    X(EC_EDIT_QUICK_INSERT, "Enable Quick Insert", E, NULL, 1) \
    X(EC_EDIT_EXTEND_NUMBER_SELECTION, "Extend Number Selection", E, NULL, 1) \
    X(EC_EDIT_CHARACTER_COUNT, "Character Count", E, NULL, 1) \
    X(EC_EDIT_ALLOW_VIRTUAL_SPACE, "Allow Virtual Space", E, NULL, 1) \
    X(EC_EDIT_HEX_VIEWER, "Hex Viewer", E, NULL, 1) \
    /* View */ \
    X(EC_VIEW_TOOLBAR, "Toolbar", V, NULL, 1) \
    X(EC_VIEW_USER_TOOLBAR, "User Toolbar", V, NULL, 1) \
    X(EC_VIEW_HTML_TOOLBAR, "HTML Toolbar", V, NULL, 1) \
    X(EC_VIEW_BROWSER_TOOLBAR, "Browser Toolbar", V, NULL, 1) \
    X(EC_VIEW_STATUS_BAR, "Status Bar", V, NULL, 1) \
    X(EC_VIEW_CLIPTEXT_WINDOW, "Cliptext Window", V, "Alt+Shift+1", 1) \
    X(EC_VIEW_OUTPUT_WINDOW, "Output Window", V, "Alt+Shift+2", 1) \
    X(EC_VIEW_DIRECTORY_WINDOW, "Directory Window", V, "Alt+Shift+3", 1) \
    X(EC_VIEW_DOCUMENT_TABS, "Document Tabs", V, NULL, 1) \
    X(EC_VIEW_FUNCTION_LIST, "Function List", V, "Shift+F11", 1) \
    X(EC_VIEW_GO_SIDE_PANEL, "Go to Side Panel", V, "Alt+F5", 1) \
    X(EC_VIEW_GO_OUTPUT_WINDOW, "Go to Output Window", V, "Shift+F5", 1) \
    X(EC_VIEW_GO_CLIPTEXT_LIST, "Go to Cliptext List", V, NULL, 1) \
    X(EC_VIEW_GO_DRIVE_LIST, "Go to Drive List", V, "Alt+F6", 1) \
    X(EC_VIEW_GO_CUSTOM_FILTER, "Go to Custom Filter", V, "Alt+F7", 1) \
    X(EC_VIEW_FONT_LARGER, "Larger Font Size", V, "Alt+Shift+Num +", 1) \
    X(EC_VIEW_FONT_SMALLER, "Smaller Font Size", V, "Alt+Shift+Num -", 1) \
    X(EC_VIEW_ZOOM_CTRL_WHEEL, "Zoom with Ctrl+Wheel", V, NULL, 1) \
    X(EC_VIEW_SET_FONT, "Set Font", V, NULL, 1) \
    X(EC_VIEW_PRINTER_MIRROR, "Mirror Screen Font", V, NULL, 1) \
    X(EC_VIEW_PRINTER_FONT, "Set Printer Font", V, NULL, 1) \
    X(EC_VIEW_URL_HIGHLIGHTING, "URL Highlighting", V, "Alt+Shift+U", 1) \
    X(EC_VIEW_SYNTAX_HIGHLIGHTING, "Syntax Highlighting", V, "Alt+Shift+S", 1) \
    X(EC_VIEW_WORD_HIGHLIGHTING, "Word Highlighting", V, NULL, 1) \
    X(EC_VIEW_BRACE_HIGHLIGHTING, "Brace Highlighting", V, NULL, 1) \
    X(EC_VIEW_CURSOR_INDICATOR, "Cursor Indicator", V, "Alt+Shift+C", 1) \
    X(EC_VIEW_RULER, "Ruler", V, "Alt+Shift+R", 1) \
    X(EC_VIEW_LINE_NUMBER, "Line Number", V, "Ctrl+Shift+L", 1) \
    X(EC_VIEW_INDENT_GUIDE, "Indent Guide", V, NULL, 1) \
    X(EC_VIEW_WS_TABS, "Tabs", V, "Alt+Shift+I", 1) \
    X(EC_VIEW_WS_SPACES, "Spaces", V, "Alt+Shift+K", 1) \
    X(EC_VIEW_WS_LINE_BREAK, "Line Break", V, "Alt+Shift+L", 1) \
    X(EC_VIEW_WS_ALL, "All", V, "Alt+Shift+O", 1) \
    X(EC_VIEW_FOLDING_USE, "Use Code Folding", V, NULL, 1) \
    X(EC_VIEW_FOLDING_COLLAPSE, "Collapse", V, "Ctrl+Num -", 1) \
    X(EC_VIEW_FOLDING_EXPAND, "Expand", V, "Ctrl+Num +", 1) \
    X(EC_VIEW_FOLDING_TOGGLE, "Toggle Folding", V, "Ctrl+Num *", 1) \
    X(EC_VIEW_FOLDING_COLLAPSE_LEVEL, "Collapse One Level", V, "Ctrl+Shift+Num -", 1) \
    X(EC_VIEW_FOLDING_EXPAND_LEVEL, "Expand One Level", V, "Ctrl+Shift+Num +", 1) \
    X(EC_VIEW_FOLDING_COLLAPSE_ALL, "Collapse All", V, "Ctrl+Alt+Num -", 1) \
    X(EC_VIEW_FOLDING_EXPAND_ALL, "Expand All", V, "Ctrl+Alt+Num +", 1) \
    X(EC_VIEW_FULL_SCREEN, "Full Screen", V, "Alt+Shift+0", 1) \
    X(EC_VIEW_IN_BROWSER, "Browser 1", V, "Ctrl+B", 1) \
    X(EC_VIEW_IN_BROWSER_2, "Browser 2", V, NULL, 1) \
    X(EC_VIEW_IN_BROWSER_3, "Browser 3", V, NULL, 1) \
    X(EC_VIEW_IN_BROWSER_4, "Browser 4", V, NULL, 1) \
    /* Search */ \
    X(EC_SEARCH_FIND, "Find", E, "Ctrl+F", 1) \
    X(EC_SEARCH_REPLACE, "Replace", E, "Ctrl+H", 1) \
    X(EC_SEARCH_FIND_NEXT, "Find Next", E, "F3", 1) \
    X(EC_SEARCH_FIND_PREVIOUS, "Find Previous", E, "Shift+F3", 1) \
    X(EC_SEARCH_FIND_NEXT_WORD, "Find Next Word", E, "Ctrl+F3", 1) \
    X(EC_SEARCH_FIND_PREVIOUS_WORD, "Find Previous Word", E, "Ctrl+Shift+F3", 1) \
    X(EC_SEARCH_FIND_IN_FILES, "Find in Files", E, "Ctrl+Shift+F", 1) \
    X(EC_SEARCH_WEB, "Search Web", E, "Shift+F8", 1) \
    X(EC_SEARCH_GO_LINE, "Go to Line/Offset", E, "Ctrl+G", 1) \
    X(EC_SEARCH_GO_COLUMN, "Go to Column", E, "Ctrl+Shift+G", 1) \
    X(EC_SEARCH_GO_URL, "Go to URL", E, "F8", 1) \
    X(EC_SEARCH_GO_BACK_ENABLE, "Enable Go Back/Forward", E, NULL, 1) \
    X(EC_SEARCH_GO_BACK, "Go Back", E, "Alt+,", 1) \
    X(EC_SEARCH_GO_FORWARD, "Go Forward", E, "Alt+.", 1) \
    X(EC_SEARCH_MARKER_TOGGLE, "Toggle Marker", E, "F9", 1) \
    X(EC_SEARCH_MARKER_CLEAR_ALL, "Clear All Marker", E, "Ctrl+Shift+F9", 1) \
    X(EC_SEARCH_MARKER_INVERT, "Invert Markers", E, NULL, 1) \
    X(EC_SEARCH_MARKER_NEXT, "Next Marker", E, "F4", 1) \
    X(EC_SEARCH_MARKER_PREV, "Previous Marker", E, "Shift+F4", 1) \
    X(EC_SEARCH_MARKER_LIST, "Marker List", E, "Ctrl+Shift+F11", 1) \
    X(EC_SEARCH_MATCH_BRACE, "Match Brace", E, "Ctrl+]", 1) \
    X(EC_SEARCH_SELECT_BRACE, "Select Brace", E, "Ctrl+Shift+]", 1) \
    X(EC_SEARCH_MATCH_TAG, "Match Tag", E, "Ctrl+[", 1) \
    X(EC_SEARCH_SELECT_TAG, "Select Tag", E, "Ctrl+Shift+[", 1) \
    X(EC_SEARCH_CTAGS_DEFINITION, "Go to Definition", E, "Shift+F9", 1) \
    X(EC_SEARCH_CTAGS_RUN, "Run Ctags", E, NULL, 1) \
    X(EC_SEARCH_CTAGS_CONFIGURE, "Configure Tag Files", E, NULL, 1) \
    X(EC_SEARCH_CTAGS_CATEGORY, "Select Tag Category", E, NULL, 1) \
    X(EC_SEARCH_GO_FUNCTION_LIST, "Go to Function List", E, "Ctrl+F11", 1) \
    X(EC_SEARCH_NEXT_FUNCTION, "Next Function", E, "Alt+F11", 1) \
    X(EC_SEARCH_PREV_FUNCTION, "Prev Function", E, "Alt+Shift+F11", 1) \
    /* Document */ \
    X(EC_DOC_WORD_WRAP, "Word-wrap", V, "Ctrl+Shift+W", 1) \
    X(EC_DOC_AUTO_INDENT, "Auto Indent", V, NULL, 1) \
    X(EC_DOC_AUTO_COMPLETION, "Auto Completion", V, NULL, 1) \
    X(EC_DOC_WORD_WRAP_OPTIONS, "Word-warp Options", V, NULL, 1) \
    X(EC_DOC_TAB_INDENT, "Tab/Indent", V, NULL, 1) \
    X(EC_DOC_FUNCTION_PATTERN, "Function Pattern", V, NULL, 1) \
    X(EC_DOC_COLUMN_MARKER_SET, "Set Column Marker", V, NULL, 1) \
    X(EC_DOC_COLUMN_MARKER_SHOW, "Show Column Marker", V, "Alt+Shift+M", 1) \
    X(EC_DOC_COLUMN_MARKER_NEXT, "Next Column Marker", V, NULL, 1) \
    X(EC_DOC_COLUMN_MARKER_PREV, "Prev Column Marker", V, NULL, 1) \
    X(EC_DOC_FORMAT_CHANGE, "Change File Format", V, NULL, 1) \
    X(EC_DOC_FORMAT_MULTIPLE, "File Format Multiple", V, NULL, 1) \
    X(EC_DOC_TYPE_CHANGE, "Change File Type", V, NULL, 1) \
    X(EC_DOC_TYPE_REFRESH, "Refresh STX/ACP", V, NULL, 1) \
    X(EC_DOC_TYPE_MULTIPLE, "File Type Multiple", V, NULL, 1) \
    X(EC_DOC_ENCODING_CONVERT, "Convert Encoding", V, NULL, 1) \
    X(EC_DOC_ENCODING_CONVERT_MULTIPLE, "Convert Encoding Multiple", V, NULL, 1) \
    X(EC_DOC_MONITOR_CLIPBOARD, "Monitor Clipboard", V, NULL, 1) \
    X(EC_DOC_LOG_FILE_WATCH, "Log File Watch", V, NULL, 1) \
    X(EC_DOC_READ_ONLY, "Set Read-Only", V, NULL, 1) \
    X(EC_DOC_RELOAD, "Reload", V, NULL, 1) \
    X(EC_DOC_RELOAD_AS, "Reload As", V, NULL, 1) \
    X(EC_DOC_PERMANENT_SETTINGS, "Permanent Settings", V, NULL, 1) \
    X(EC_DOC_EOL_PC, "PC (Windows)", V, NULL, 1) \
    X(EC_DOC_EOL_UNIX, "UNIX", V, NULL, 1) \
    X(EC_DOC_EOL_MAC, "Mac", V, NULL, 1) \
    X(EC_DOC_ENC_UTF8, "UTF-8", V, NULL, 1) \
    X(EC_DOC_ENC_UTF8_BOM, "UTF-8 with BOM", V, NULL, 1) \
    X(EC_DOC_ENC_UTF16LE, "UTF-16 LE", V, NULL, 1) \
    X(EC_DOC_ENC_UTF16BE, "UTF-16 BE", V, NULL, 1) \
    X(EC_DOC_ENC_SYSTEM, "System code page", V, NULL, 1) \
    /* Tools */ \
    X(EC_TOOLS_PREFERENCES, "Preferences", G, NULL, 1) \
    X(EC_TOOLS_SET_DIRECTORIES, "Set Directories", G, NULL, 1) \
    X(EC_TOOLS_SPELL_CHECK, "Spell Check", G, NULL, 1) \
    X(EC_TOOLS_SORT, "Sort", G, NULL, 1) \
    X(EC_TOOLS_SUM, "Sum", G, NULL, 1) \
    X(EC_TOOLS_SPEECH_START, "Start/End Speech", G, NULL, 0) \
    X(EC_TOOLS_SPEECH_PAUSE, "Pause/Resume", G, NULL, 0) \
    X(EC_TOOLS_SPEECH_VOICE, "Select Voice", G, NULL, 0) \
    X(EC_TOOLS_RECORD, "Record Keystrokes", G, "Ctrl+Q", 1) \
    X(EC_TOOLS_RECORD_EXPORT, "Export Recording", G, NULL, 1) \
    X(EC_TOOLS_RECORD_IMPORT, "Import Recording", G, NULL, 1) \
    X(EC_TOOLS_RECORD_PLAYBACK, "Playback Recording", G, "Alt+1", 1) \
    X(EC_TOOLS_RECORD_PLAYBACK_MULTIPLE, "Playback Multiple", G, NULL, 1) \
    X(EC_TOOLS_RECORD_VIEW, "View Recording", G, NULL, 1) \
    X(EC_TOOLS_CONFIGURE_USER_TOOLS, "Configure User Tools", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_GROUPS, "User Tool Groups", G, NULL, 1) \
    X(EC_TOOLS_USER_GROUP_2, "User Tool Group 2", G, NULL, 1) \
    X(EC_TOOLS_USER_GROUP_3, "User Tool Group 3", G, NULL, 1) \
    X(EC_TOOLS_USER_GROUP_4, "User Tool Group 4", G, NULL, 1) \
    X(EC_TOOLS_USER_GROUP_5, "User Tool Group 5", G, NULL, 1) \
    X(EC_TOOLS_USER_GROUP_6, "User Tool Group 6", G, NULL, 1) \
    X(EC_TOOLS_USER_GROUP_7, "User Tool Group 7", G, NULL, 1) \
    X(EC_TOOLS_USER_GROUP_8, "User Tool Group 8", G, NULL, 1) \
    X(EC_TOOLS_USER_GROUP_9, "User Tool Group 9", G, NULL, 1) \
    X(EC_TOOLS_USER_GROUP_10, "User Tool Group 10", G, NULL, 1) \
    X(EC_TOOLS_AUTO_RUN_GROUPS, "Enable Auto Run Groups", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOLS, "User Tools", G, "Ctrl+1", 1) \
    X(EC_TOOLS_USER_TOOL_2, "User Tool 2", G, "Ctrl+2", 1) \
    X(EC_TOOLS_USER_TOOL_3, "User Tool 3", G, "Ctrl+3", 1) \
    X(EC_TOOLS_USER_TOOL_4, "User Tool 4", G, "Ctrl+4", 1) \
    X(EC_TOOLS_USER_TOOL_5, "User Tool 5", G, "Ctrl+5", 1) \
    X(EC_TOOLS_USER_TOOL_6, "User Tool 6", G, "Ctrl+6", 1) \
    X(EC_TOOLS_USER_TOOL_7, "User Tool 7", G, "Ctrl+7", 1) \
    X(EC_TOOLS_USER_TOOL_8, "User Tool 8", G, "Ctrl+8", 1) \
    X(EC_TOOLS_USER_TOOL_9, "User Tool 9", G, "Ctrl+9", 1) \
    X(EC_TOOLS_USER_TOOL_10, "User Tool 10", G, "Ctrl+0", 1) \
    X(EC_TOOLS_USER_TOOL_11, "User Tool 11", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_12, "User Tool 12", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_13, "User Tool 13", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_14, "User Tool 14", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_15, "User Tool 15", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_16, "User Tool 16", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_17, "User Tool 17", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_18, "User Tool 18", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_19, "User Tool 19", G, NULL, 1) \
    X(EC_TOOLS_USER_TOOL_20, "User Tool 20", G, NULL, 1) \
    /* Project */ \
    X(EC_PROJECT_SELECT, "Select Project", G, NULL, 1) \
    X(EC_PROJECT_ADD, "Add to Project", G, NULL, 1) \
    X(EC_PROJECT_REMOVE, "Remove from Project", G, NULL, 1) \
    X(EC_PROJECT_ADD_ALL, "Add All to Project", G, NULL, 1) \
    X(EC_PROJECT_LOAD, "Load Project", G, NULL, 1) \
    X(EC_PROJECT_CLOSE, "Close Project", G, NULL, 1) \
    X(EC_PROJECT_NEXT, "Next Project", G, NULL, 1) \
    X(EC_PROJECT_PREV, "Prev Project", G, NULL, 1) \
    X(EC_PROJECT_INI_FILE, "Project INI File", G, NULL, 1) \
    X(EC_PROJECT_INI_DESCRIPTION, "INI File Description", G, NULL, 1) \
    X(EC_PROJECT_EDIT, "Edit Projects", G, NULL, 1) \
    X(EC_PROJECT_FILE, "Project File", G, NULL, 1) \
    /* Window */ \
    X(EC_WINDOW_NEXT, "Next", G, "Ctrl+Tab", 1) \
    X(EC_WINDOW_PREV, "Previous", G, "Ctrl+Shift+Tab", 1) \
    X(EC_WINDOW_LAST_VISITED, "Last Visited", G, "F12", 1) \
    X(EC_WINDOW_CASCADE, "Cascade", G, NULL, 0) \
    X(EC_WINDOW_TILE_HORIZONTAL, "Tile Horizontally", G, NULL, 0) \
    X(EC_WINDOW_TILE_VERTICAL, "Tile Vertically", G, NULL, 0) \
    X(EC_WINDOW_ARRANGE_ICONS, "Arrange Icons", G, NULL, 0) \
    X(EC_WINDOW_MINIMIZE_ALL, "Minimize All", G, NULL, 0) \
    X(EC_WINDOW_RESTORE_ALL, "Restore All", G, NULL, 0) \
    X(EC_WINDOW_SPLIT, "Split", G, NULL, 1) \
    X(EC_WINDOW_NEXT_PANE, "Next Pane", G, "F6", 1) \
    X(EC_WINDOW_PREV_PANE, "Previous Pane", G, "Shift+F6", 1) \
    X(EC_WINDOW_ALWAYS_ON_TOP, "Always on Top", G, NULL, 1) \
    X(EC_WINDOW_TRAY_ICON, "Minimize as Tray Icon", G, NULL, 1) \
    X(EC_WINDOW_TRANSPARENT, "Transparent", G, NULL, 0) \
    X(EC_WINDOW_SAVE_WIDTH, "Save Window Width", G, NULL, 0) \
    X(EC_WINDOW_STRETCH, "Stretch", G, NULL, 0) \
    X(EC_WINDOW_SCROLL_SYNC, "Scroll Sync", G, NULL, 1) \
    X(EC_WINDOW_NEXT_ROW, "Next Document Row", G, NULL, 1) \
    X(EC_WINDOW_PREV_ROW, "Prev Document Row", G, NULL, 1) \
    X(EC_WINDOW_CLOSE_ALL, "Close All", G, NULL, 1) \
    X(EC_WINDOW_LIST, "Window List", G, "F11", 1) \
    X(EC_WINDOW_1, "Window 1, 2, ...", G, NULL, 1) \
    X(EC_WINDOW_2, "Window 2", G, NULL, 1) \
    X(EC_WINDOW_3, "Window 3", G, NULL, 1) \
    X(EC_WINDOW_4, "Window 4", G, NULL, 1) \
    X(EC_WINDOW_5, "Window 5", G, NULL, 1) \
    X(EC_WINDOW_6, "Window 6", G, NULL, 1) \
    X(EC_WINDOW_7, "Window 7", G, NULL, 1) \
    X(EC_WINDOW_8, "Window 8", G, NULL, 1) \
    X(EC_WINDOW_9, "Window 9", G, NULL, 1) \
    /* Help */ \
    X(EC_HELP_TOPICS, "Help Topics", G, "F1", 1) \
    X(EC_HELP_CONTEXT, "Context Help", G, "Shift+F1", 1) \
    X(EC_HELP_KEYBOARD_MAP, "Keyboard Map", G, NULL, 1) \
    X(EC_HELP_FEEDBACK, "Feedback and Support", G, NULL, 1) \
    X(EC_HELP_ABOUT, "About EditCraft", G, NULL, 1)

static const ec_command ec_commands[EC_CMD_COUNT] = {
#define EC_ROW(id, label, kind, key, ready) [id] = { label, kind, key, #id, ready },
    EC_COMMANDS(EC_ROW)
};

const ec_command *ec_command_info(int cmd) {
    static const ec_command none = { "", EC_CMD_GLOBAL, NULL, "", false };
    return cmd > EC_CMD_NONE && cmd < EC_CMD_COUNT ? &ec_commands[cmd] : &none;
}

const char *ec_command_key(int cmd) {
    const char *key = ec_command_info(cmd)->key;
    return key ? key : "";
}

/* ------------------------------------------------------------ bindings ---- */
/* each key has a few bindings, one per modifier set */
#define EC_BINDINGS_PER_KEY 8
typedef struct ec_binding { int mods; int cmd; } ec_binding;
static ec_binding ec_bindings[CUI_KEY_COUNT][EC_BINDINGS_PER_KEY];
static bool ec_bindings_ready;

/* More keys for a command: EditPlus gives Undo two, F1 opens the help as it
 * does in every Windows program, and Playback Recording answers to Alt+1
 * down to Alt+0. */
static const struct { const char *key; int cmd; } ec_extra_keys[] = {
    { "Alt+Backspace", EC_EDIT_UNDO },
    { "Alt+2", EC_TOOLS_RECORD_PLAYBACK }, { "Alt+3", EC_TOOLS_RECORD_PLAYBACK }, { "Alt+4", EC_TOOLS_RECORD_PLAYBACK },
    { "Alt+5", EC_TOOLS_RECORD_PLAYBACK }, { "Alt+6", EC_TOOLS_RECORD_PLAYBACK }, { "Alt+7", EC_TOOLS_RECORD_PLAYBACK },
    { "Alt+8", EC_TOOLS_RECORD_PLAYBACK }, { "Alt+9", EC_TOOLS_RECORD_PLAYBACK }, { "Alt+0", EC_TOOLS_RECORD_PLAYBACK },
};

static int ec_key_of_name(const char *name, size_t len) {
    for (int k = 1; k < CUI_KEY_COUNT; k++) {
        const char *n = cui_key_name((cui_key)k);
        if (strlen(n) == len && strncmp(n, name, len) == 0) return k;
    }
    return 0;
}

/* "Ctrl+Shift+F", "Alt+Shift+Num +", "Alt+," -> the modifier set and the key.
 * Modifier words come first, each followed by a plus; what is left is the key
 * as cui_key_name spells it (a key name may itself contain a plus). */
bool ec_command_parse_key(const char *text, int *mods, int *key) {
    static const struct { const char *word; int mod; } modifiers[] = {
        { "Ctrl+", CUI_MOD_CTRL }, { "Shift+", CUI_MOD_SHIFT }, { "Alt+", CUI_MOD_ALT }, { "Win+", CUI_MOD_SUPER },
    };
    int m = 0;
    const char *p = text;
    bool more;
    do {
        more = false;
        for (size_t i = 0; i < sizeof modifiers / sizeof *modifiers; i++) {
            size_t len = strlen(modifiers[i].word);
            if (strncmp(p, modifiers[i].word, len) == 0) { m |= modifiers[i].mod; p += len; more = true; break; }
        }
    } while (more);
    *mods = m;
    *key = ec_key_of_name(p, strlen(p));
    return *key != 0;
}

static void ec_add_binding(int mods, int key, int cmd) {
    ec_binding *b = ec_bindings[key];
    for (int i = 0; i < EC_BINDINGS_PER_KEY; i++) {
        if (!b[i].cmd) { b[i].mods = mods; b[i].cmd = cmd; return; }
        if (b[i].mods == mods) return;                 /* the binding already there stays */
    }
}

static void ec_bind(const char *text, int cmd) {
    int mods, key;
    if (!text || !ec_command_parse_key(text, &mods, &key)) return;
    ec_add_binding(mods, key, cmd);
#if CUI_MOD_PRIMARY != CUI_MOD_CTRL
    /* macOS: where EditPlus has Ctrl, the Command key does (AltGr and Alt+Ctrl stay as they are) */
    if ((mods & CUI_MOD_CTRL) && !(mods & CUI_MOD_ALT)) ec_add_binding((mods & ~CUI_MOD_CTRL) | CUI_MOD_PRIMARY, key, cmd);
#endif
}

void ec_commands_init(void) {
    if (ec_bindings_ready) return;
    ec_bindings_ready = true;
    for (int cmd = EC_CMD_NONE + 1; cmd < EC_CMD_COUNT; cmd++) ec_bind(ec_commands[cmd].key, cmd);
    for (size_t i = 0; i < sizeof ec_extra_keys / sizeof *ec_extra_keys; i++) ec_bind(ec_extra_keys[i].key, ec_extra_keys[i].cmd);
}

int ec_command_lookup(int mods, int key) {
    ec_commands_init();
    if (key <= 0 || key >= CUI_KEY_COUNT) return EC_CMD_NONE;
    ec_binding *b = ec_bindings[key];
    for (int i = 0; i < EC_BINDINGS_PER_KEY; i++) if (b[i].cmd && b[i].mods == mods) return b[i].cmd;
    return EC_CMD_NONE;
}

/* ----------------------------------------------------------- menu tree ---- */
#define SEP { NULL, EC_CMD_NONE, EC_MF_SEP }
#define END { NULL, EC_CMD_NONE, EC_MF_END }
#define ITEM(id) { NULL, id, EC_MF_NONE }           /* the label is the command's, from the table */
#define BEGIN(label) { label, EC_CMD_NONE, EC_MF_SUB }
#define BEGIN_DYNAMIC(label, id) { label, id, EC_MF_SUB | EC_MF_DYNAMIC }

static const ec_menu_row ec_file_rows[] = {
    BEGIN("New"),
        ITEM(EC_FILE_NEW_TEXT), ITEM(EC_FILE_NEW_HTML), ITEM(EC_FILE_NEW_BROWSER),
        BEGIN_DYNAMIC("Document Template", EC_FILE_NEW_TEMPLATE), END,
        ITEM(EC_FILE_NEW_CONFIGURE_TEMPLATES),
    END,
    ITEM(EC_FILE_OPEN), ITEM(EC_FILE_SVN_COMPARE_FILES), ITEM(EC_FILE_CLOSE), ITEM(EC_FILE_CLOSE_ALL),
    ITEM(EC_FILE_SAVE), ITEM(EC_FILE_SAVE_ALL), ITEM(EC_FILE_SAVE_AS),
    ITEM(EC_FILE_PRINT), ITEM(EC_FILE_PRINT_PREVIEW),
    BEGIN("Print Others"), ITEM(EC_FILE_PRINT_SETUP), ITEM(EC_FILE_PRINT_DIRECT), ITEM(EC_FILE_PRINT_ALL), END,
    BEGIN("FTP"),
        ITEM(EC_FILE_FTP_UPLOAD), ITEM(EC_FILE_FTP_UPLOAD_ALL), ITEM(EC_FILE_FTP_OPEN_REMOTE), ITEM(EC_FILE_FTP_SAVE_AS_REMOTE),
        ITEM(EC_FILE_FTP_SETTINGS), ITEM(EC_FILE_FTP_DISCONNECT),
    END,
    BEGIN("Git/SVN"),
        ITEM(EC_FILE_SVN_UPDATE), ITEM(EC_FILE_SVN_COMMIT), ITEM(EC_FILE_SVN_SHOW_LOG), ITEM(EC_FILE_SVN_DIFF), ITEM(EC_FILE_SVN_CHECKOUT),
        ITEM(EC_FILE_SVN_COMPARE_FILES), ITEM(EC_FILE_SVN_UPDATE_DIR), ITEM(EC_FILE_SVN_COMMIT_DIR), ITEM(EC_FILE_SVN_SHOW_LOG_DIR),
        ITEM(EC_FILE_USE_GIT_CLI), ITEM(EC_FILE_SVN_USE_TORTOISEGIT), ITEM(EC_FILE_SVN_USE_TORTOISESVN),
    END,
    BEGIN("Others"),
        ITEM(EC_FILE_OPEN_HEADER), ITEM(EC_FILE_GO_TO_FILE), ITEM(EC_FILE_CLOSE_OTHERS), ITEM(EC_FILE_RENAME), ITEM(EC_FILE_SAVE_COPY_AS),
        ITEM(EC_FILE_COPY_NAME), ITEM(EC_FILE_SEND_MAIL), ITEM(EC_FILE_LOCK_FILES), ITEM(EC_FILE_RELOAD_ALL), ITEM(EC_FILE_EXPORT_WORKSPACE),
        ITEM(EC_FILE_IMPORT_WORKSPACE), ITEM(EC_FILE_RELOAD_WORKSPACE), ITEM(EC_FILE_EXIT_WITHOUT_WORKSPACE), ITEM(EC_FILE_DELETE_FILE),
        ITEM(EC_FILE_PROPERTIES),
    END,
    BEGIN_DYNAMIC("Recent Files", EC_FILE_RECENT), END,   /* its items are the recent files: it has no rows of its own */
    ITEM(EC_FILE_RECENT_CLEAR), ITEM(EC_FILE_RECENT_MORE),
    ITEM(EC_FILE_SAVE_EXIT), ITEM(EC_FILE_EXIT),
};

static const ec_menu_row ec_edit_rows[] = {
    ITEM(EC_EDIT_UNDO), ITEM(EC_EDIT_REDO),
    ITEM(EC_EDIT_CUT), ITEM(EC_EDIT_COPY), ITEM(EC_EDIT_PASTE),
    BEGIN("Delete"),
        ITEM(EC_EDIT_DELETE), ITEM(EC_EDIT_DELETE_WORD), ITEM(EC_EDIT_DELETE_LINE), ITEM(EC_EDIT_DELETE_TO_END_WORD), ITEM(EC_EDIT_DELETE_TO_END_LINE),
        ITEM(EC_EDIT_DELETE_WORD_BACK), ITEM(EC_EDIT_DELETE_MARKED_LINES), ITEM(EC_EDIT_DELETE_UNMARKED_LINES), ITEM(EC_EDIT_DELETE_DUPLICATED_LINES),
        ITEM(EC_EDIT_DELETE_BLANK_LINES),
    END,
    BEGIN("Select"),
        ITEM(EC_EDIT_SELECT_WORD), ITEM(EC_EDIT_SELECT_LINE), ITEM(EC_EDIT_SELECT_ALL), ITEM(EC_EDIT_COLUMN_SELECT), ITEM(EC_EDIT_BEGIN_END_SELECTION),
        ITEM(EC_EDIT_BEGIN_END_COLUMN), ITEM(EC_EDIT_SELECT_WORD_ALL),
    END,
    BEGIN("Clipboard"),
        ITEM(EC_EDIT_CUT_APPEND), ITEM(EC_EDIT_COPY_APPEND), ITEM(EC_EDIT_CUT_MARKED_LINES), ITEM(EC_EDIT_COPY_MARKED_LINES), ITEM(EC_EDIT_PASTE_AS_COLUMN),
        ITEM(EC_EDIT_COPY_AS_HTML), ITEM(EC_EDIT_COPY_URL), ITEM(EC_EDIT_UNDO_ALL), ITEM(EC_EDIT_REDO_ALL), ITEM(EC_EDIT_UNDO_REDO_LAST_SAVE),
        ITEM(EC_EDIT_COPY_ON_MOUSE_SELECT), ITEM(EC_EDIT_PASTE_ON_RIGHT_CLICK), ITEM(EC_EDIT_FIXED_COLUMN_PASTE), ITEM(EC_EDIT_COPY_ON_SELECTION_ONLY),
        ITEM(EC_EDIT_AUTO_INDENT_ON_PASTE), ITEM(EC_EDIT_PASTE_WITH_FILTER),
    END,
    BEGIN("Format"),
        ITEM(EC_EDIT_TRIM_TRAILING), ITEM(EC_EDIT_TABS_TO_SPACES), ITEM(EC_EDIT_SPACES_TO_TABS), ITEM(EC_EDIT_LEADING_SPACES_TO_TABS), ITEM(EC_EDIT_REMOVE_LEADING),
        ITEM(EC_EDIT_JOIN_LINES), ITEM(EC_EDIT_JOIN_LINES_SPACES), ITEM(EC_EDIT_SPLIT_LINES), ITEM(EC_EDIT_REFORMAT),
        ITEM(EC_EDIT_INCREASE_INDENT), ITEM(EC_EDIT_DECREASE_INDENT), ITEM(EC_EDIT_LINE_COMMENT), ITEM(EC_EDIT_LINE_COMMENT_INDENT), ITEM(EC_EDIT_LINE_UNCOMMENT),
        ITEM(EC_EDIT_FILL_SELECTION), ITEM(EC_EDIT_ALIGN_LEFT), ITEM(EC_EDIT_ALIGN_CENTER), ITEM(EC_EDIT_ALIGN_RIGHT), ITEM(EC_EDIT_ALIGN_EQUAL_SIGNS),
        ITEM(EC_EDIT_TABS_TO_SPACES_IN_FILES),
    END,
    BEGIN("Convert"),
        ITEM(EC_EDIT_UPPER), ITEM(EC_EDIT_LOWER), ITEM(EC_EDIT_INVERT_CASE), ITEM(EC_EDIT_CAPITALIZE), ITEM(EC_EDIT_BASE64_ENCODE), ITEM(EC_EDIT_BASE64_DECODE),
        ITEM(EC_EDIT_URL_ENCODE), ITEM(EC_EDIT_URL_DECODE),
    END,
    BEGIN("Suggest"),
        ITEM(EC_EDIT_SUGGEST_DOCUMENT), ITEM(EC_EDIT_SUGGEST_OPEN_FILES), ITEM(EC_EDIT_SUGGEST_CLIPTEXT), ITEM(EC_EDIT_SUGGEST_TAGS), ITEM(EC_EDIT_SUGGEST_CTAGS),
    END,
    BEGIN("Insert"),
        ITEM(EC_EDIT_INSERT_FILE), ITEM(EC_EDIT_INSERT_PAGE_BREAK), ITEM(EC_EDIT_DATE), ITEM(EC_EDIT_DATE_LONG), ITEM(EC_EDIT_TIME), ITEM(EC_EDIT_TIME_LONG),
        ITEM(EC_EDIT_CUSTOMIZE_DATE_TIME),
    END,
    BEGIN("Utilities"),
        ITEM(EC_EDIT_STRIP_HTML), ITEM(EC_EDIT_ANSI_TO_ENTITY), ITEM(EC_EDIT_ENTITY_TO_ANSI), ITEM(EC_EDIT_HTML_TIDY_HTML), ITEM(EC_EDIT_HTML_TIDY_XML),
        ITEM(EC_EDIT_JSON_BEAUTIFY), ITEM(EC_EDIT_JSON_UNESCAPE),
    END,
    BEGIN("Others"),
        ITEM(EC_EDIT_TRANSPOSE), ITEM(EC_EDIT_DUPLICATE_LINE), ITEM(EC_EDIT_DUPLICATE_CHAR), ITEM(EC_EDIT_DUPLICATE_SELECTION), ITEM(EC_EDIT_SET_MARKER_DUP_LINES),
        ITEM(EC_EDIT_MOVE_UP), ITEM(EC_EDIT_MOVE_DOWN), ITEM(EC_EDIT_REVERSE_LINES), ITEM(EC_EDIT_CHAR_CODE), ITEM(EC_EDIT_LOCK_INSERT_MODE),
        ITEM(EC_EDIT_ALLOW_DRAG_DROP), ITEM(EC_EDIT_QUICK_INSERT), ITEM(EC_EDIT_EXTEND_NUMBER_SELECTION),
    END,
    ITEM(EC_EDIT_CHARACTER_COUNT), ITEM(EC_EDIT_ALLOW_VIRTUAL_SPACE), ITEM(EC_EDIT_HEX_VIEWER),
};

static const ec_menu_row ec_view_rows[] = {
    BEGIN("Toolbars/Views"),
        ITEM(EC_VIEW_TOOLBAR), ITEM(EC_VIEW_USER_TOOLBAR), ITEM(EC_VIEW_HTML_TOOLBAR), ITEM(EC_VIEW_BROWSER_TOOLBAR), ITEM(EC_VIEW_STATUS_BAR),
        ITEM(EC_VIEW_CLIPTEXT_WINDOW), ITEM(EC_VIEW_OUTPUT_WINDOW), ITEM(EC_VIEW_DIRECTORY_WINDOW), ITEM(EC_VIEW_DOCUMENT_TABS), ITEM(EC_VIEW_FUNCTION_LIST),
        ITEM(EC_VIEW_GO_SIDE_PANEL), ITEM(EC_VIEW_GO_OUTPUT_WINDOW), ITEM(EC_VIEW_GO_CLIPTEXT_LIST), ITEM(EC_VIEW_GO_DRIVE_LIST), ITEM(EC_VIEW_GO_CUSTOM_FILTER),
    END,
    BEGIN("Screen Font"),
        ITEM(EC_VIEW_FONT_LARGER), ITEM(EC_VIEW_FONT_SMALLER), ITEM(EC_VIEW_ZOOM_CTRL_WHEEL), ITEM(EC_VIEW_SET_FONT),
    END,
    BEGIN("Printer Font"), ITEM(EC_VIEW_PRINTER_MIRROR), ITEM(EC_VIEW_PRINTER_FONT), END,
    ITEM(EC_VIEW_URL_HIGHLIGHTING), ITEM(EC_VIEW_SYNTAX_HIGHLIGHTING), ITEM(EC_VIEW_WORD_HIGHLIGHTING), ITEM(EC_VIEW_BRACE_HIGHLIGHTING), ITEM(EC_VIEW_CURSOR_INDICATOR),
    ITEM(EC_VIEW_RULER), ITEM(EC_VIEW_LINE_NUMBER), ITEM(EC_VIEW_INDENT_GUIDE),
    BEGIN("White Spaces"), ITEM(EC_VIEW_WS_TABS), ITEM(EC_VIEW_WS_SPACES), ITEM(EC_VIEW_WS_LINE_BREAK), ITEM(EC_VIEW_WS_ALL), END,
    BEGIN("Code Folding"),
        ITEM(EC_VIEW_FOLDING_USE), ITEM(EC_VIEW_FOLDING_COLLAPSE), ITEM(EC_VIEW_FOLDING_EXPAND), ITEM(EC_VIEW_FOLDING_TOGGLE),
        ITEM(EC_VIEW_FOLDING_COLLAPSE_LEVEL), ITEM(EC_VIEW_FOLDING_EXPAND_LEVEL), ITEM(EC_VIEW_FOLDING_COLLAPSE_ALL), ITEM(EC_VIEW_FOLDING_EXPAND_ALL),
    END,
    ITEM(EC_VIEW_FULL_SCREEN),
    BEGIN("View in Browser"),
        ITEM(EC_VIEW_IN_BROWSER), ITEM(EC_VIEW_IN_BROWSER_2), ITEM(EC_VIEW_IN_BROWSER_3), ITEM(EC_VIEW_IN_BROWSER_4),
    END,
};

static const ec_menu_row ec_search_rows[] = {
    ITEM(EC_SEARCH_FIND), ITEM(EC_SEARCH_REPLACE), ITEM(EC_SEARCH_FIND_NEXT), ITEM(EC_SEARCH_FIND_PREVIOUS), ITEM(EC_SEARCH_FIND_NEXT_WORD),
    ITEM(EC_SEARCH_FIND_PREVIOUS_WORD), ITEM(EC_SEARCH_FIND_IN_FILES), ITEM(EC_SEARCH_WEB),
    BEGIN("Go To"),
        ITEM(EC_SEARCH_GO_LINE), ITEM(EC_SEARCH_GO_COLUMN), ITEM(EC_SEARCH_GO_URL), ITEM(EC_SEARCH_GO_BACK_ENABLE), ITEM(EC_SEARCH_GO_BACK), ITEM(EC_SEARCH_GO_FORWARD),
    END,
    BEGIN("Markers"),
        ITEM(EC_SEARCH_MARKER_TOGGLE), ITEM(EC_SEARCH_MARKER_CLEAR_ALL), ITEM(EC_SEARCH_MARKER_INVERT), ITEM(EC_SEARCH_MARKER_NEXT),
        ITEM(EC_SEARCH_MARKER_PREV), ITEM(EC_SEARCH_MARKER_LIST),
    END,
    ITEM(EC_SEARCH_MATCH_BRACE), ITEM(EC_SEARCH_SELECT_BRACE), ITEM(EC_SEARCH_MATCH_TAG), ITEM(EC_SEARCH_SELECT_TAG),
    BEGIN("Ctags"),
        ITEM(EC_SEARCH_CTAGS_DEFINITION), ITEM(EC_SEARCH_CTAGS_RUN), ITEM(EC_SEARCH_CTAGS_CONFIGURE), ITEM(EC_SEARCH_CTAGS_CATEGORY),
    END,
    BEGIN("Function List"), ITEM(EC_SEARCH_GO_FUNCTION_LIST), ITEM(EC_SEARCH_NEXT_FUNCTION), ITEM(EC_SEARCH_PREV_FUNCTION), END,
};

static const ec_menu_row ec_document_rows[] = {
    ITEM(EC_DOC_WORD_WRAP), ITEM(EC_DOC_AUTO_INDENT), ITEM(EC_DOC_AUTO_COMPLETION),
    ITEM(EC_DOC_WORD_WRAP_OPTIONS),                       /* the manual spells it "Word-warp Options" */
    ITEM(EC_DOC_TAB_INDENT), ITEM(EC_DOC_FUNCTION_PATTERN),
    BEGIN("Column Marker"),
        ITEM(EC_DOC_COLUMN_MARKER_SET), ITEM(EC_DOC_COLUMN_MARKER_SHOW), ITEM(EC_DOC_COLUMN_MARKER_NEXT), ITEM(EC_DOC_COLUMN_MARKER_PREV),
    END,
    BEGIN("File Format (CR/LF)"),
        ITEM(EC_DOC_FORMAT_CHANGE), ITEM(EC_DOC_FORMAT_MULTIPLE),
        SEP,
        ITEM(EC_DOC_EOL_PC), ITEM(EC_DOC_EOL_UNIX), ITEM(EC_DOC_EOL_MAC),
    END,
    BEGIN("File Type"), BEGIN_DYNAMIC("Change File Type", EC_DOC_TYPE_CHANGE), END, ITEM(EC_DOC_TYPE_REFRESH), ITEM(EC_DOC_TYPE_MULTIPLE), END,
    BEGIN("File Encoding"),
        ITEM(EC_DOC_ENCODING_CONVERT), ITEM(EC_DOC_ENCODING_CONVERT_MULTIPLE),
        SEP,
        ITEM(EC_DOC_ENC_UTF8), ITEM(EC_DOC_ENC_UTF8_BOM), ITEM(EC_DOC_ENC_UTF16LE), ITEM(EC_DOC_ENC_UTF16BE), ITEM(EC_DOC_ENC_SYSTEM),
    END,
    ITEM(EC_DOC_MONITOR_CLIPBOARD), ITEM(EC_DOC_LOG_FILE_WATCH), ITEM(EC_DOC_READ_ONLY), ITEM(EC_DOC_RELOAD), ITEM(EC_DOC_RELOAD_AS), ITEM(EC_DOC_PERMANENT_SETTINGS),
};

static const ec_menu_row ec_project_rows[] = {
    ITEM(EC_PROJECT_SELECT),
    BEGIN("Manage Project"),
        ITEM(EC_PROJECT_ADD), ITEM(EC_PROJECT_REMOVE), ITEM(EC_PROJECT_ADD_ALL), ITEM(EC_PROJECT_LOAD), ITEM(EC_PROJECT_CLOSE),
        ITEM(EC_PROJECT_NEXT), ITEM(EC_PROJECT_PREV), ITEM(EC_PROJECT_INI_FILE), ITEM(EC_PROJECT_INI_DESCRIPTION),
    END,
    ITEM(EC_PROJECT_EDIT), ITEM(EC_PROJECT_FILE),
};

static const ec_menu_row ec_tools_rows[] = {
    ITEM(EC_TOOLS_PREFERENCES), ITEM(EC_TOOLS_SET_DIRECTORIES), ITEM(EC_TOOLS_SPELL_CHECK), ITEM(EC_TOOLS_SORT), ITEM(EC_TOOLS_SUM),
    BEGIN("Text to Speech"), ITEM(EC_TOOLS_SPEECH_START), ITEM(EC_TOOLS_SPEECH_PAUSE), ITEM(EC_TOOLS_SPEECH_VOICE), END,
    BEGIN("Record"),
        ITEM(EC_TOOLS_RECORD), ITEM(EC_TOOLS_RECORD_EXPORT), ITEM(EC_TOOLS_RECORD_IMPORT), ITEM(EC_TOOLS_RECORD_PLAYBACK),
        ITEM(EC_TOOLS_RECORD_PLAYBACK_MULTIPLE), ITEM(EC_TOOLS_RECORD_VIEW),
    END,
    ITEM(EC_TOOLS_CONFIGURE_USER_TOOLS),
    BEGIN_DYNAMIC("User Tool Groups", EC_TOOLS_USER_TOOL_GROUPS), ITEM(EC_TOOLS_AUTO_RUN_GROUPS), END,
    BEGIN_DYNAMIC("User Tools", EC_TOOLS_USER_TOOLS), END,
};

static const ec_menu_row ec_window_rows[] = {
    ITEM(EC_WINDOW_NEXT), ITEM(EC_WINDOW_PREV), ITEM(EC_WINDOW_LAST_VISITED),
    BEGIN("Arrange"),
        ITEM(EC_WINDOW_CASCADE), ITEM(EC_WINDOW_TILE_HORIZONTAL), ITEM(EC_WINDOW_TILE_VERTICAL), ITEM(EC_WINDOW_ARRANGE_ICONS),
        ITEM(EC_WINDOW_MINIMIZE_ALL), ITEM(EC_WINDOW_RESTORE_ALL),
    END,
    BEGIN("Splitter"), ITEM(EC_WINDOW_SPLIT), ITEM(EC_WINDOW_NEXT_PANE), ITEM(EC_WINDOW_PREV_PANE), END,
    BEGIN("Others"),
        ITEM(EC_WINDOW_ALWAYS_ON_TOP), ITEM(EC_WINDOW_TRAY_ICON), ITEM(EC_WINDOW_TRANSPARENT), ITEM(EC_WINDOW_SAVE_WIDTH), ITEM(EC_WINDOW_STRETCH),
        ITEM(EC_WINDOW_SCROLL_SYNC), ITEM(EC_WINDOW_NEXT_ROW), ITEM(EC_WINDOW_PREV_ROW),
    END,
    ITEM(EC_WINDOW_CLOSE_ALL),
    BEGIN_DYNAMIC("Window 1, 2, ...", EC_WINDOW_1), END,   /* the open documents */
    ITEM(EC_WINDOW_LIST),
};

static const ec_menu_row ec_help_rows[] = {
    ITEM(EC_HELP_TOPICS), ITEM(EC_HELP_CONTEXT), ITEM(EC_HELP_KEYBOARD_MAP), ITEM(EC_HELP_FEEDBACK), ITEM(EC_HELP_ABOUT),
};

#define COUNT_OF(a) (int)(sizeof a / sizeof *a)

/* The order is that of the manual's chapters; whether the program itself
 * puts them in another order is an open question (docs/06). */
const ec_menu ec_menus[] = {
    { "File", ec_file_rows, COUNT_OF(ec_file_rows) },
    { "Edit", ec_edit_rows, COUNT_OF(ec_edit_rows) },
    { "View", ec_view_rows, COUNT_OF(ec_view_rows) },
    { "Search", ec_search_rows, COUNT_OF(ec_search_rows) },
    { "Document", ec_document_rows, COUNT_OF(ec_document_rows) },
    { "Project", ec_project_rows, COUNT_OF(ec_project_rows) },
    { "Tools", ec_tools_rows, COUNT_OF(ec_tools_rows) },
    { "Window", ec_window_rows, COUNT_OF(ec_window_rows) },
    { "Help", ec_help_rows, COUNT_OF(ec_help_rows) },
};
const int ec_menu_count = COUNT_OF(ec_menus);

int ec_menu_row_end(const ec_menu *menu, int at) {
    int depth = 0;
    if (!(menu->rows[at].flags & EC_MF_SUB)) return at + 1;
    for (int i = at + 1; i < menu->count; i++) {
        if (menu->rows[i].flags & EC_MF_SUB) depth++;
        else if (menu->rows[i].flags & EC_MF_END) {
            if (depth == 0) return i + 1;
            depth--;
        }
    }
    return menu->count;
}
