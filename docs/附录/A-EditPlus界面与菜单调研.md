# 附录 A · EditPlus 界面与菜单调研（事实表）

> 本附录是产品文档集的**事实底稿**：EditPlus 6.1 的菜单树、默认快捷键、对话框字段、首选项页面与编辑行为的逐字调研记录。
> 主文档（02 功能规格、03 界面设计）在其上做优先级、里程碑与设计决策；查证某个命令/选项的官方原文时以本附录为准。
>
> 标记约定：**VERIFIED** = 直接读自官方来源；**UNCERTAIN** = 来源相互矛盾或仅为推断；**NOT FOUND** = 官方来源中未找到。
> 来源：S1 = editplus.com 官网页面；S2 = 在线手册镜像 documentation.help/EditPlus/（官方帮助内容的第三方静态存档）；S3 = 同站完整手册 PDF（500 页）。
> 调研日期：2026-11-23。原始材料：手册全文文本、版本历史文本、安装包文件名清单等。
>
> 注意：手册的 What's New 止于 4.3，5.x–6.1 的新增命令以官网版本历史为准，冲突处在文中标注。

---

# EditPlus 6.x — Authoritative Interface & Feature Fact Sheet (for EditCraft)

Research date: 2026-11-23.
Purpose: verbatim, exhaustive fact base for the EditCraft functional spec. Research only — no product design.

## Sources (primary)

| ID | Source | Use |
|---|---|---|
| S1 | editplus.com official pages, cached in `raw/` (`home.html`, `download.html`, `new.html`, `feature.html`, `summary.html`, `faq.html`, `license.txt`, …) | version/product facts, feature list |
| S2 | EditPlus online manual mirror, https://documentation.help/EditPlus/&lt;page&gt; (per-page HTML, e.g. `menu_file.htm`, `HIDD_FILE_SETTING.htm`, `commandline_option.htm`, `output_popup.htm`) | menu tree, dialogs, panels, command behavior |
| S3 | Complete manual PDF, https://documentation.help/EditPlus/documentation.pdf (500 pages, same content as S2 in one document) | same as S2; used for cross-checking and shortcuts |

Notes on reliability:
- The manual (S2/S3) is the shipped user help. Its "What's New" topic stops at 4.3 and a few dialog descriptions lag behind (noted inline), but its menu pages and dialogs already include 5.x/6.x commands (Git/SVN submenu, Text to Speech, Record > Playback Recording, etc.). Conflicts between changelog and manual are flagged UNCERTAIN.
- This archive does NOT contain a `menu_browser`-style page for a "Tools > Preferences tree" beyond what is documented; every fact below names its source page.
- URL pattern used throughout: `https://documentation.help/EditPlus/<page>.htm` (page names are case-sensitive: `HID_*`, `HIDD_*`, `IDW_*` uppercase; `menu_*`, `*_popup.htm`, `commandline_option.htm` lowercase).

Verification vocabulary: **VERIFIED** = read directly from S1–S3 on this date. **UNCERTAIN** = source conflict or inference, explained. **NOT FOUND** = absent from all consulted official sources.

---

## 1. Product identity & current version

- Product: EditPlus — "Text editor, HTML editor, PHP editor and Java editor for Windows" (S3 `overview_intro.htm`, S1 `feature.html`). Vendor: ES-Computing. Shareware, 30-day evaluation (S1 `download.html`, S3 license page).
- **Latest release: Version 6.1, released 2025-11-24** (S1 `new.html`; also `home.html` "Download EditPlus 6.1 (2025-11-24)"). **VERIFIED**.
- Latest bug patch: "6.1 patch build 939 (2026-07-15)" (S1 `home.html`). **VERIFIED**.
- Downloads offered: EditPlus 6.1 (64-bit) and EditPlus 6.1 (64-bit ARM); "Download version 5", "Download version 4" also offered (S1 `download.html`). **VERIFIED**.
- Previous stable: 6.0 (2024-06-17) (S1 `new.html`). **VERIFIED**.
- Encoding support (official): ASCII, UTF-8, UTF-16 (little/big endian), any OS-supported encoding; Newlines: DOS (CR/LF), Unix (LF), Mac (CR) (S1 `summary.html`). **VERIFIED**.
- Protocols: FTP, sftp (SSH), FTPS (S1 `summary.html`). **VERIFIED**.

---

## 2. Complete menu tree

Sources: `menu_file.htm`, `menu_edit.htm`, `menu_view.htm`, `menu_search.htm`, `menu_document.htm`, `menu_tools.htm`, `menu_project.htm`, `menu_window.htm`, `menu_help.htm`, `menu_browser.htm` + S3. Each entry: verbatim label — manual behavior text. Submenus shown with `>`. Menu pages do not print shortcut columns; shortcuts come from each command's own page (S3) and are collected in §3.

Actual menu-bar order in the app is NOT documented page-by-page; the manual chapter order is File, Edit, View, Search, Document, Browser, Project, Tools, Window, Help. **UNCERTAIN** whether `Browser` sits between Document and Project in the real menu bar (it is contextual — "The Browser menu is only available with the seamless browser window", `menu_browser.htm`).

### 2.1 File menu (`menu_file.htm`) — "The File menu offers the following commands:"
- New — Creates a new document.
- New > Normal Text — Creates a new normal document.
- New > HTML — Creates a new HTML document.
- New > Browser Window — Creates a new Browser window.
- New > Configure Templates — Adds or removes document templates.
- New > Document Template — Creates a new document using document template.
- Open — Opens an existing document.
- Close — Closes an opened document.
- Close All — Closes all document windows.
- Save — Saves an opened document using the same filename.
- Save All — Saves all documents.
- Save As — Saves an opened document to a specified file name.
- Print — Prints a document.
- Print Preview — Displays the document on the screen as it would appear printed.
- Print Others > Print Setup — Selects a printer and printer connection.
- Print Others > Print Direct — Prints the active document directly.
- Print Others > Print All — Prints all open documents.
- FTP > FTP Upload — Uploads file to FTP server.
- FTP > Upload All — Uploads all open files to FTP server.
- FTP > Open Remote — Opens an existing document from FTP server.
- FTP > Save As Remote — Saves the active document as a remote FTP file.
- FTP > FTP Settings — Sets the FTP account information.
- FTP > Disconnect — Closes all FTP connections.
- Git/SVN > Update — Runs SVN Update on current file.
- Git/SVN > Commit — Runs SVN Commit on current file.
- Git/SVN > Show Log — Runs SVN Log on current file.
- Git/SVN > Diff — Runs SVN Diff on current file with previous version.
- Git/SVN > Checkout — Runs SVN Checkout on current directory.
- Git/SVN > Compare Files — Compares open files.
- Git/SVN > Update Dir — Runs SVN Update on current file directory.
- Git/SVN > Commit Dir — Runs SVN Commit on current file directory.
- Git/SVN > Show Log Dir — Runs SVN Log on current file directory.
- Git/SVN > Use TortoiseGit — Uses TortoiseGit for version control commands.
- Git/SVN > Use TortoiseSVN — Uses TortoiseSVN for version control commands.
- Others > Open Header — Opens the header file of the C/C++ file.
- Others > Go to File — Opens selection or jumps to a file using output window pattern.
- Others > Close Others — Closes all open documents except the current one.
- Others > Rename — Renames current file.
- Others > Save Copy As — Copies current file as a new name.
- Others > Copy Name — Copies current file path to the clipboard.
- Others > Send Mail — Sends the document through e-mail.
- Others > Lock Files — Protects open files from modified by other applications.
- Others > Reload All — Reloads all open documents from the disk.
- Others > Export Workspace — Saves current workspace as an INI file.
- Others > Import Workspace — Loads a workspace INI file and imports to current workspace.
- Others > Delete File — Deletes the active document file.
- Others > Properties — Displays the file's properties.
- Recent Files — Opens last documents you closed.
- Clear Recent Files List — Clears the Recent Files list items.
- More Recent Files — Shows list of more recent files.
- Save & Exit — Saves all documents and quits the application.
- Exit — Exits EditPlus.
- 6.1 addition (changelog, not yet in manual page): Others > **Reload Workspace** ("Adds 'Reload Workspace' menu command ('File'->'Others')", S1 `new.html`). **VERIFIED** (changelog).

### 2.2 Edit menu (`menu_edit.htm`)
- Undo — Reverse previous editing operation.
- Redo — Reverse previous undo operation.
- Cut — Deletes text from the document and moves it to the clipboard.
- Copy — Copies text from the document to the clipboard.
- Paste — Pastes text from the clipboard into the document.
- Delete > Delete — Deletes the selection.
- Delete > Delete Word — Deletes current word.
- Delete > Delete Line — Deletes current line.
- Delete > Delete to End of Word — Deletes to the end of current word.
- Delete > Delete to End of Line — Deletes to the end of current line.
- Delete > Delete Word Back — Deletes one word back.
- Delete > Delete Marked Lines — Deletes all the marked lines.
- Delete > Delete Unmarked Lines — Deletes all the unmarked lines.
- Delete > Delete Duplicated Lines — Deletes duplicated lines from current document.
- Delete > Delete Blank Lines — Deletes blank lines from current document.
- Select > Select Word — Selects current word.
- Select > Select Line — Selects current line.
- Select > Select All — Selects the entire document.
- Select > Column Select — Starts the column selection.
- Select > Begin/End Selection — Begins or ends selection.
- Select > Begin/End Column — Begins or ends column selection.
- Clipboard > Cut Append — Cuts the selection and appends to the clipboard.
- Clipboard > Copy Append — Copies the selection and appends to the clipboard.
- Clipboard > Cut Marked Lines — Cuts all marked lines and puts them on the clipboard. (manual typo: "Cut Marked Linese")
- Clipboard > Copy Marked Lines — Copies all the marked lines and puts them on the clipboard. (manual typo: "Copy Marked Linese")
- Clipboard > Paste as Column — Pastes text from the clipboard into the document columnarly.
- Clipboard > Copy as HTML — Copies the selection to the clipboard as HTML text.
- Clipboard > Copy URL — Copies current URL to the clipboard.
- Clipboard > Undo All — Undoes all the last actions.
- Clipboard > Redo All — Redoes all the previously undone actions.
- Clipboard > Copy on Mouse Select — Copies the selection made by mouse.
- Clipboard > Paste on Right Click — Pastes when clicking right mouse button.
- Clipboard > Fixed Column Paste — Retains cursor position on column paste.
- Clipboard > Copy on Selection Only — Enables copy only when there is selected text.
- Clipboard > Auto Indent on Paste — Auto indents text when pasting from clipboard.
- Format > Trim Trailing Spaces — Trims trailing white spaces.
- Format > Tabs to Spaces — Converts tabs to spaces.
- Format > Spaces to Tabs — Converts spaces to tabs.
- Format > Leading Spaces to Tabs — Converts leading spaces to tabs.
- Format > Remove Leading Spaces — Removes leading white spaces.
- Format > Join Lines — Joins selected lines.
- Format > Split Lines — Splits selected wrapped lines.
- Format > Reformat — Reformats paragraph to the format column number.
- Format > Increase Indent — Increases the indentation of current line or selected block.
- Format > Decrease Indent — Decreases the indentation of current line or selected block.
- Format > Line Comment — Inserts comment sign at the beginning of line.
- Format > Line Comment Indent — Inserts comment sign before the first non-space character.
- Format > Line Uncomment — Removes comment sign at the beginning of line.
- Format > Fill Selection — Fills the selection with specified string.
- Format > Align Left — Aligns the current line or selected text to the left border.
- Format > Align Center — Centers the current line or selected text.
- Format > Align Right — Aligns the current line or selected text to the format column number.
- Convert > Upper Case — Changes the selected text to upper case.
- Convert > Lower Case — Changes the selected text to lower case.
- Convert > Invert Case — Inverts the case of the selected text.
- Convert > Capitalize — Capitalizes the selected text.
- Convert > Base64 Encode — Encodes selected text in Base64.
- Convert > Base64 Decode — Decodes selected text in Base64.
- Convert > URL Encode — Encodes selected text in URL encoding.
- Convert > URL Decode — Decodes selected text in URL encoding.
- Suggest > Suggest from Document — Replaces current partial word with an expanded word found in current document.
- Suggest > Suggest from All Open Files — Replaces current partial word with an expanded word found in all open files.
- Suggest > Suggest from Cliptext — Replaces current word with the corresponding cliptext.
- Suggest > Suggest From Tag File — Replaces current word with an expanded word found in the tags file.
- Insert > Insert File — Inserts file into cursor position of current document.
- Insert > Page Break — Inserts a page break.
- Insert > Date — Inserts current date.
- Insert > Date Long — Inserts current date in long format.
- Insert > Time — Inserts current time.
- Insert > Time Long — Inserts current time with seconds.
- Insert > Customize Date/Time — Customizes date/time format.
- Utilities > Strip HTML Tags — Strips HTML tags in current document or selection.
- Utilities > Ansi to HTML Entity — Converts umlaut or accented characters to HTML entities.
- Utilities > HTML Entity to Ansi — Converts HTML entities to umlaut or accented characters.
- Utilities > HTML Tidy (HTML) — Runs HTML Tidy to fix HTML code.
- Utilities > HTML Tidy (XML) — Runs HTML Tidy to fix XML code.
- Utilities > JSON Beautifier — Indents JSON code to make it easier to read.
- Others > Transpose — Transposes characters either side of cursor.
- Others > Duplicate Line — Duplicates current line.
- Others > Duplicate Char — Copies a character from previous line.
- Others > Duplicate Sel — Duplicates current selection.
- Others > Set Marker Dup Lines — Searches duplicated lines and sets markers on them.
- Others > Move Up — Moves up the selected lines.
- Others > Move Down — Moves down the selected lines.
- Others > Char Code — Displays current character code value.
- Others > Lock Insert Mode — Locks the input mode as Insert.
- Others > Allow Drag & Drop — Allows drag & drop text in the document window.
- Others > Enable Quick Insert — Adjusts cursor location for quick insert.
- Others > Extend Number Selection — Allows commas and dots in number selection.
- Character Count — Counts the number of characters in the document or selection.
- Allow Virtual Space — This option allows the cursor position beyond the end of line.
- Hex Viewer — Display current file in Hex Viewer.
- 5.x/6.x additions per changelog, NOT present on the manual menu page (all **VERIFIED** changelog, S1 `new.html`):
  - Clipboard > **Paste with Filter** (5.4) — convert clipboard text with regular expression.
  - Clipboard > **Undo/Redo to Last Save** (5.1, listed under 'Edit'->'Clipboard').
  - Format > **Join Lines with Spaces** (5.2).
  - Format > **Align Equal Signs** (5.1).
  - Format > **Tabs to Spaces in Files** (5.1).
  - Others > **Reverse Lines** (5.3).
  - Utilities > **JSON Unescape** (5.4).
  - Select > **Select Word All** (6.1).
  - Suggest > **Suggest from ctags** (revived in 6.1; + "Include ctags" option for the suggestion list).

### 2.3 View menu (`menu_view.htm`)
- Toolbars/Views > Toolbar — Shows or hides the toolbar.
- Toolbars/Views > User Toolbar — Shows or hides the user toolbar.
- Toolbars/Views > HTML Toolbar — Shows or hides the HTML toolbar.
- Toolbars/Views > Browser Toolbar — Shows or hides the Browser toolbar.
- Toolbars/Views > Status Bar — Shows or hides the status bar.
- Toolbars/Views > Cliptext Window — Shows or hides the Cliptext window.
- Toolbars/Views > Output Window — Shows or hides the output window.
- Toolbars/Views > Directory Window — Shows or hides the Directory Window.
- Toolbars/Views > Document Tabs — Shows or hides the Document Tabs.
- Toolbars/Views > Function List — Shows or hides the Function List.
- Toolbars/Views > Go to Side Panel — Switches the focus between the Side Panel and the document.
- Toolbars/Views > Go to Output Window — Switches the focus between the output window and the document.
- Toolbars/Views > Go to Drive List — Shows the list of disk drives and FTP servers.
- Toolbars/Views > Go to Custom Filter — Specifies custom file filter for Directory Window.
- Screen Font — Selects the screen font.
- Screen Font > Larger Font Size — Selects larger font size.
- Screen Font > Smaller Font Size — Selects smaller font size.
- Screen Font > Zoom with Ctrl+Wheel — Allows changing font size with Ctrl+Mouse Wheel.
- Screen Font > Set Font — Configures font settings.
- Printer Font > Mirror Screen Font — Make printer font follow screen font regardless of the printer font settings.
- Printer Font > Set Printer Font — Sets the printer font.
- URL Highlighting — Highlights URLs and e-mail addresses.
- Syntax Highlighting — Enables the syntax highlighting.
- Word Highlighting — Highlights all occurrences of selected word.
- Brace Highlighting — Highlights matching braces.
- Cursor Indicator — Shows or hides cursor indicators.
- Ruler — Shows or hides the ruler.
- Line Number — Shows or hides the line number.
- Indent Guide — Shows or hides the indent guide.
- White Spaces > Tabs — Shows or hides tab marks.
- White Spaces > Spaces — Shows or hides space marks.
- White Spaces > Line Break — Shows or hides line break marks.
- White Spaces > All — Shows or hides all white spaces.
- Code Folding > Use Code Folding — Turns on or off the code folding feature.
- Code Folding > Collapse — Collapses the current part of the code.
- Code Folding > Expand — Expands current folded line.
- Code Folding > Toggle Folding — Toggles the folding state of current line.
- Code Folding > Collapse One Level — Collapses the entire code one level.
- Code Folding > Expand One Level — Expands the entire code one level.
- Code Folding > Collapse All — Collapses all indented text.
- Code Folding > Expand All — Expands all folded text.
- Full Screen — Toggles the full screen mode on and off.
- View in Browser > Browser 1 / Browser 2 / Browser 3 / Browser 4 — Loads the active document into the web browser 1..4.
- Changelog addition (5.1): Toolbars/Views > **Go to Cliptext List** ('View'->'Toolbars/Views'). **VERIFIED** changelog.
- Changelog mention (5.2 bug): 'View'->'Column Markers' retains value; the Document menu owns Column Marker commands (see 2.5). **UNCERTAIN** whether a View>Column Markers item exists in 6.x (changelog references it; manual does not).

### 2.4 Search menu (`menu_search.htm`)
- Find — Finds the specified text.
- Replace — Replaces specific text with different text.
- Find Next — Finds the next matching text.
- Find Previous — Finds the previous matching text.
- Find Next Word — Finds the next occurrence of the selected text.
- Find Previous Word — Finds the previous occurrence of the selected text.
- Find in Files — Searches for a string in multiple files.
- Search Web — Searches current text in the web browser.
- Go To > Go to Line/Offset — Goes to specified line/offset in the active document.
- Go To > Go to Column — Goes to specified column in current line.
- Go To > Go to URL — Goes to the highlighted URL.
- Go To > Enable Go Back/Forward — Turns on Go Back/Forward commands.
- Go To > Go Back — Goes back one step.
- Go To > Go Forward — Goes forward one step.
- Markers > Toggle Marker — Set and clear marker at current line.
- Markers > Clear All Marker — Clears all marker from the active document.
- Markers > Invert Markers — Inverts all markers in current document.
- Markers > Next Marker — Goes to next marker position.
- Markers > Previous Marker — Goes to previous marker position.
- Markers > Marker List — Shows the list of markers set in current document.
- Match Brace — Searched for a matching brace. (sic, manual text)
- Select Brace — Searches for a matching brace and select the text.
- Match Tag — Searches for a matching HTML tag.
- Select Tag — Searches for a matching tag and selects the included text.
- Ctags > Go to Definition — Goes to the definition of current function or variable name.
- Ctags > Run Ctags — Runs the ctags program.
- Ctags > Configure Tag Files — Sets the ctags tag files and categories.
- Ctags > Select Tag Category — Selects current ctags tag category.
- Function List > Go to Function List — Moves the focus to the Function List.
- Function List > Next Function — Goes to the next function.
- Function List > Prev Function — Goes to the previous function.

### 2.5 Document menu (`menu_document.htm`)
- Word-wrap — Toggles the word wrap feature of the active document. (manual typo "Word-warp Options" appears below)
- Auto Indent — Toggles the auto-indent feature of the active document.
- Auto Completion — Toggles the auto completion feature of the active document.
- Word-warp Options — Sets the word wrap options. (sic; i.e. Word Wrap Options)
- Tab/Indent — Sets the tab and indent options.
- Function Pattern — Sets the function pattern option.
- Column Marker > Set Column Marker — Sets column markers.
- Column Marker > Show Column Marker — Shows or hides the column markers.
- Column Marker > Next Column Marker — Goes to the next column marker position.
- Column Marker > Prev Column Marker — Goes to the previous column marker position.
- File Format (CR/LF) > Change File Format — Sets the file format of the active document.
- File Format (CR/LF) > File Format Multiple — Sets the file format of one or more documents. (added 6.1 per changelog; present on manual page **VERIFIED**)
- File Type > Change File Type — Changes file type of current document.
- File Type > Refresh STX/ACP — Refreshes syntax file and auto completion file.
- File Type > File Type Multiple — (6.1 changelog addition; NOT yet on manual page) **VERIFIED** changelog.
- File Encoding > Convert Encoding — Converts encoding of current document.
- File Encoding > Convert Encoding Multiple — Converts encoding of multiple documents.
- Monitor Clipboard — Monitors and insert the changed contents of clipboard.
- Log File Watch — Monitors and reloads file changes automatically.
- Set Read-Only — Sets current document read-only.
- Reload — Reloads current document from the disk file.
- Reload As — Reloads current document from the disk file using different encoding.
- Permanent Settings — Sets permanent settings.

### 2.6 Tools menu (`menu_tools.htm`)
- Preferences — Sets preferences.
- Set Directories — Sets the directory to store the configuration files).
- Spell Check — Checks spelling in current document.
- Sort — Sorts the document or the selected text.
- Sum — Calculates sum of selected numbers.
- Text to Speech > Start/End Speech — Starts or ends Text to Speech on selected text.
- Text to Speech > Pause/Resume — Pauses or resumes the Text to Speech.
- Record > Record Keystrokes — Starts and stops the keystroke recording.
- Record > Export Recording — Saves recorded keystrokes into external file.
- Record > Import Recording — Loads saved keystroke recording file.
- Record > Playback Multiple — Plays back the recorded keystrokes multiple times.
- Record > Playback Recording — Plays back the recorded keystrokes.
- Configure User Tools — Adds or removes user tools.
- User Tool Groups — Selects User Tool Group.
- User Tool Groups > Enable Auto Run Groups — Turns on the Auto Run user tool groups.
- User Tools — Runs user tools.
- 6.1 changelog additions: Record > **View Recording** ("Adds 'View Recording' menu command ('Tools'->'Record')"), Text to Speech > **Select Voice**. **VERIFIED** changelog.

### 2.7 Project menu (`menu_project.htm`)
- Select Project — Select current project.
- Manage Project > Add to Project — Add current document to project.
- Manage Project > Remove from Project — Remove current document from project.
- Manage Project > Add All to Project — Add all open documents to current project.
- Manage Project > Load Project — Load all files of current project.
- Manage Project > Close Project — Closes all files of current project.
- Manage Project > Next Project — Selects the next project.
- Manage Project > Prev Project — Selects the previous project.
- Manage Project > Project INI File — Selects an ini file to store the projects.
- Manage Project > INI File Description — Changes the description text for current project INI file.
- Edit Projects — Configures project settings.
- Project File — Loads a file from current project.
- Note: the folder icon on the Document Tabs opens this Project menu (`IDW_SELECTOR.htm`). Project popup on tabs: right-clicking the project icon shows the project list (changelog 5.5). **VERIFIED**.

### 2.8 Window menu (`menu_window.htm`) — "…allows you to arrange multiple views of multiple documents"
- Next — Switches to the next document window.
- Previous — Switches to the previous document window.
- Last Visited — Switches to the last visited document window.
- Arrange > Cascade — Arranges windows in an overlapped fashion.
- Arrange > Tile Horizontally — Arranges windows as non-overlapping tiles horizontally.
- Arrange > Tile Vertically — Arranges windows as non-overlapping tiles vertically.
- Arrange > Arrange Icons — Arranges icons at the bottom of the window.
- Arrange > Minimize All — Minimizes all document windows.
- Arrange > Restore All — Restores all minimized document windows.
- Splitter > Split — Splits the active window into panes.
- Splitter > Next Pane — Switches to the next window pane.
- Splitter > Previous Pane — Switches to the previous window pane.
- Others > Always on Top — Makes the EditPlus window stay on top.
- Others > Minimize as Tray Icon — Minimizes as tray icon instead of taskbar button.
- Others > Transparent — Makes the EditPlus window transparent. (PDF: "about 25% transparent")
- Others > Save Window Width — Saves current window width.
- Others > Stretch — Stretches current window vertically.
- Others > Scroll Sync — Enables synchronized scroll.
- Others > Next Document Row — Goes to next row in the Document Tabs.
- Others > Prev Document Row — Goes to previous row in the Document Tabs.
- Close All — Closes all document windows.
- Window 1, 2, ... — Goes to specified window.
- Window List — Shows list of all document windows.
- Changelog 5.1: "Allows Ctrl+Shift+Up/Down instead of Ctrl+Alt+Up/Down to avoid hotkey conflict" (column selection keys). **VERIFIED** changelog.

### 2.9 Help menu (`menu_help.htm`)
- Help Topics — Offers you an index to topics on which you can get help.
- Context Help — Displays help on clicked on buttons, menus and windows.
- Keyboard Map — Shows the keyboard map.
- Feedback and Support — Display information about feedback and support.

### 2.10 Browser menu (`menu_browser.htm`) — only with seamless browser window
Header text: "The Browser menu is only available with the seamless browser window. You need IE 3 or higher installed on the system to use seamless browser window feature."
- Favorites — Displays the contents of your favorites folder.
- Edit Source — Edits the source of current HTML page.
- Go Back — Goes back one step.
- Go Forward — Goes forward one step.
- Refresh — Refreshes content of current page.
- Stop — Stops loading current page.
- Zoom — Sets the zoom level.
- Home — Opens the start page.
- Search — Searches the internet.
- Option — Sets the browser options.
(Also documented under Browser menu: EditPlus Home Page command — S3.)

---

## 3. Default keyboard shortcut master table

Source: "Shortcuts / Keys:" blocks on each command page of S3 (extracted programmatically from the 500-page PDF; cross-checked against S2 pages). Notation verbatim from manual.

### File / general
| Command | Default key(s) |
|---|---|
| New > Normal Text | Ctrl+N |
| New > HTML | Ctrl+Shift+N |
| New > Browser Window | Ctrl+Shift+B |
| Open | Ctrl+O |
| Save | Ctrl+S |
| Print | Ctrl+P |
| FTP Upload | Ctrl+Shift+S |
| Open Header | Ctrl+Shift+H |
| Go to File | F7 |
| Exit | Alt+F4 |

### Edit
| Command | Default key(s) |
|---|---|
| Undo | Ctrl+Z or Alt+BACKSPACE |
| Redo | Ctrl+Y |
| Cut | Ctrl+X |
| Copy | Ctrl+C |
| Paste | Ctrl+V |
| Delete | Del |
| Delete Word | Alt+Del |
| Delete Line | Alt+Shift+Del |
| Delete to End of Word | Ctrl+Del |
| Delete to End of Line | Ctrl+Shift+Del |
| Delete Word Back | Ctrl+Backspace |
| Select Word | Ctrl+W |
| Select Line | Ctrl+R |
| Select All | Ctrl+A |
| Column Select | Alt+C; Mouse: Alt+drag |
| Begin/End Selection | Alt+Shift+B |
| Begin/End Column | Alt+Shift+E |
| Cut Append | Ctrl+Shift+C |
| Copy Append | Ctrl+Shift+X |
| Join Lines | Ctrl+Shift+J |
| Split Lines | Ctrl+Shift+K |
| Reformat | Ctrl+Shift+R |
| Increase Indent | Ctrl+I |
| Decrease Indent | Ctrl+Shift+I |
| Upper Case | Ctrl+U |
| Lower Case | Ctrl+L |
| Invert Case | Ctrl+K |
| Capitalize | Ctrl+Shift+U |
| Suggest from Document | F2 |
| Suggest from All Open Files | Ctrl+F2 |
| Suggest from Cliptext | Shift+F2 |
| Suggest From Tag File | Alt+F2 |
| Date | Ctrl+D |
| Date Long | Ctrl+Shift+D |
| Time | Ctrl+M |
| Time Long | Ctrl+Shift+M |
| Strip HTML Tags | Ctrl+Shift+P |
| Transpose | Ctrl+T |
| Duplicate Line | Ctrl+J |
| Duplicate Char | Ctrl+- |
| Duplicate Sel | Ctrl+= |
| Move Up | Alt+Shift+Up |
| Move Down | Alt+Shift+Down |
| View in Browser 1 (HTML toolbar "Browse") | Ctrl+B |

### View / panels
| Command | Default key(s) |
|---|---|
| Cliptext Window | Alt+Shift+1 |
| Output Window | Alt+Shift+2 |
| Document Tabs | Alt+Shift+3 |
| Directory Window | Alt+Shift+3 (same key documented on both pages — **UNCERTAIN** which owns it in 6.x) |
| Function List | Shift+F11 |
| Go to Side Panel | Alt+F5 |
| Go to Output Window | Shift+F5 |
| Go to Drive List | Alt+F6 |
| Go to Custom Filter | Alt+F7 |
| Line Number | Ctrl+Shift+L |
| Ruler | Alt+Shift+R |
| URL Highlighting | Alt+Shift+U |
| Syntax Highlighting | Alt+Shift+S |
| Cursor Indicator | Alt+Shift+C |
| White Spaces > Tabs | Alt+Shift+I |
| White Spaces > Spaces | Alt+Shift+K |
| White Spaces > Line Break | Alt+Shift+L |
| White Spaces > All | Alt+Shift+O |
| Use Code Folding | Ctrl+Shift+F (**UNCERTAIN** — changelog 5.0 says "Ctrl+Shift+F shortcut key for Find in Files"; manual's Use Code Folding page says Ctrl+Shift+F; Find in Files page shows no Keys block) |
| Collapse | Ctrl+Num - |
| Expand | Ctrl+Num + |
| Toggle Folding | Ctrl+Num * |
| Collapse One Level | Ctrl+Shift+Num - |
| Expand One Level | Ctrl+Shift+Num + |
| Collapse All | Ctrl+Alt+Num - |
| Expand All | Ctrl+Alt+Num + |
| Full Screen | Alt+Shift+0 |
| Show Column Marker | Alt+Shift+M |
| Larger Font Size | Alt+Shift+Num + |
| Smaller Font Size | Alt+Shift+Num - |
| Word Wrap | Ctrl+Shift+W |

### Search
| Command | Default key(s) |
|---|---|
| Find | Ctrl+F |
| Replace | Ctrl+H |
| Find Next | F3 |
| Find Previous | Shift+F3 |
| Find Next Word | Ctrl+F3 |
| Find Previous Word | Ctrl+Shift+F3 |
| Search Web | Shift+F8 |
| Go to Line/Offset | Ctrl+G |
| Go to Column | Ctrl+Shift+G |
| Go to URL | F8; Mouse: Ctrl+Double-click |
| Go Back | Alt+, |
| Go Forward | Alt+. |
| Toggle Marker | F9 |
| Clear All Marker | Ctrl+Shift+F9 |
| Next Marker | F4 |
| Previous Marker | Shift+F4 |
| Marker List | Ctrl+Shift+F11 |
| Match Brace | Ctrl+] |
| Select Brace | Ctrl+Shift+] |
| Match Tag | Ctrl+[ |
| Select Tag | Ctrl+Shift+[ |
| Go to Definition | Shift+F9 |
| Go to Function List | Ctrl+F11 |
| Next Function | Alt+F11; Mouse: Alt+Ctrl+Wheel Down |
| Prev Function | Alt+Shift+F11 (manual prints "Alt++Shift+F11", typo); Mouse: Alt+Ctrl+Wheel Up |

### Tools / Window / Help / Output
| Command | Default key(s) |
|---|---|
| Record Keystrokes | Ctrl+Q |
| Playback Recording | Alt+1 - Alt+0 |
| Run User Tools | Ctrl+0 - Ctrl+9 |
| Window Next | Ctrl+Tab |
| Window Previous | Ctrl+Shift+Tab |
| Last Visited | F12 |
| Splitter Next Pane | F6 |
| Splitter Previous Pane | Shift+F6 |
| Window List | F11 |
| Context Help | Shift+F1 |
| Output Open Next | Ctrl+F5 |
| Output Open Prev | Ctrl+Shift+F5 |
| Stop Tool Operation | Ctrl+Break |
| Document window Close | Ctrl+F4 |

Other keys documented in prose (S3): Space completes auto completion (hold Shift or Windows key to suppress); Ctrl+Tab inside multi-line Find/Replace input inserts a tab character; Ctrl+Alt+Up/Down or Ctrl+Shift+Up/Down multi-input-point column selection (5.0/5.1); Ctrl+Alt+Left/Right extends column selection (5.0); Ctrl+Mouse Wheel zoom (opt-in); Alt+Ctrl+Wheel cycles functions.

---

## 4. Windows / panels

### 4.1 Document Tabs (a.k.a. Document Selector; page `IDW_SELECTOR.htm`, title "Document Tabs")
- "The Document Tabs is displayed across the bottom of the document window… offers quick mouse access to all document windows currently loaded. Much faster than selecting on Window menu or pressing Ctrl+Tab key multiple times."
- Toggle: View > Document Tabs. Location change: right-click tabs > 'Location' popup command (command page text says right click and choose 'Options' — **UNCERTAIN** label: popup page text uses 'Location'; `HID_VIEW_SELECTOR` command page says 'Options').
- "The Folder icon is for Project menu" (project icon at tab left; right-click shows project list — changelog 5.5).
- Layout Options dialog (Layout page of Preferences, `HIDD_TOOL_LAYOUT.htm`) controls: Side Panel location, Document Tabs location, number of rows, button size (5–50 chars), "Different color for active button text", min. line number digits, "Show full path in the title bar", "Show file size on the Status Bar".

### 4.2 Side Panel
- Cliptext window, Directory window and Function List live as tabs of a dockable Side Panel (left side by default; "Cliptext window is located at the left side of the screen" `IDW_CLIPTEXT.htm`; Output Window can be docked left/right — changelog 5.1). Each panel can be floated/hidden via its popup menu; 'Location' submenu sets "the Document Tabs, Side Panel options" (`cliptext_listpopup.htm`).
- Side Panel popup commands (documented as shared pages `hid_directory_float/hide`, "Layout Options command (Side Panel popup menu)"): Float — makes the panel a floating window; Hide — hides it; Layout Options — presents Layout page of Preferences. **VERIFIED** (S3).

### 4.3 Cliptext Window (`IDW_CLIPTEXT.htm`)
- "The cliptext window is collection of text clips for quick and easy access." Sample libraries ship (HTML 3.2, HTML 4.0, …). Libraries are `.CTL` files in the Syntax directory.
- Insert: double-click item or drag-and-drop into document; Hot Spot `^!` positions cursor; if selection exists, clip wraps it (example: `<TITLE>^!<TITLE>` around "Document Title").
- Add: right-click > Add, or drag selected text into the list (presents Add Cliptext Item dialog). Remove/Edit: right-click > Remove / Edit (Edit/Add Cliptext Item dialog: fields Title, Text body). Move: drag item (disabled while library is sorted).
- Direct file editing: combo box right-click > Edit loads the .CTL file.
- Library file format: `#TITLE` (first line), `#INFO` (multi-line info), `#SORT=y|n`; clips `#T=title` + body; escapes `^^`, `^#`; optional trailing `#`; title-only clips insert the title; `^@` inserts current date; `^%41` inserts hex code (letter 'A'). **VERIFIED** (S3 "Edit Cliptext Library").

### 4.4 Output Window (`IDW_OUTPUT` command page; overview in S3)
- "The output window is located at the bottom of the screen and displays the captured output of user tools." Also receives Find in Files results; double-click an error/result line loads the file and positions the cursor (Output Pattern defines the line format).
- 6.0 changelog: "Output Window now shows a close button." Can be floating; can be docked left or right (5.1). Keyboard Input command allows typing into a running console tool.
- Popup menu (`output_popup.htm`): Open All — "Opens all the files which are displayed in the Output Window."; Open Next — "Opens next matching file."; Open Prev — "Opens previous matching file."; Clear — "Clears the content of the output window."; Stop — "Breaks the operation of current tool."; Tab Size — "Sets the tab size of the Output Window."; Keyboard Input — "Accepts keyboard input."; Copy Line — "Copies current line to clipboard."; Copy All — "Copies all output content to clipboard."; Paste — "Inserts Clipboard contents into Output Window."; Remove Line — "Removes current line from the Output Window."; Float — "Makes the Output Window a floating window."; Hide — "Hides the output window."

### 4.5 Directory Window (`idw_directory.htm` → title "Directory Window"; S3)
- File/folder browser panel (with drive list and FTP servers; "Go to Drive List — Shows the list of disk drives and FTP servers"; 5.1 added 'Libraries' to drive list). Supports FTP groups, upload, Create/Rename/Delete, Command Prompt menu (5.4), 'Add to Favorites' (5.2).
- Popup menu (`directory_popup.htm`) verbatim commands: Open; Open As — "Opens the selected files with encoding option."; Shell Open — "Runs the selected files or opens them with the system default program."; Shell Menu — "Shows shell context menu of the selected item."; View in Browser — "Loads the file in the Directory Window into the web browser."; Insert As Tag — "Inserts the file location as HTML tag."; Add to Project — "Adds current file or directory to current project."; Upload — "Uploads the selected files."; Refresh — "Refreshes the content of the directory window."; Properties — "Displays the file's properties in the Directory Window."; Show Mapped Drive Names; Show Current Folder Only — "Show current folder path only (old style)."; Locate File — "Shows the active document in the Directory Window."; Sync Directory — "Syncs directory window to current document."; Change Directory — "Changes current directory of the Directory Window."; Find in Directory — "Searches for a string in selected directory."; File Name Search — "Searches a file name in current directory structure."; Create — "Creates a new file or directory on the Directory Window."; Rename; Copy to Local — "Copies the selected item to the local folder you choose."; Delete; Float; Hide — "Hides the Side Panel."; Location — "Sets the Document Tabs, Side Panel options."; Recent Directories — "Goes to last directory you worked in."
- 5.4 additions: Git submenu in directory window popup; Upload a directory; 'Command Prompt' menu command. **VERIFIED** changelog.

### 4.6 Function List
- Toggle: View > Function List (Shift+F11); focus: Search > Go to Function List (Ctrl+F11); Next/Prev Function: Alt+F11 / Alt+Shift+F11, or Alt+Ctrl+Wheel.
- Function detection uses per-file-type "Function Pattern" regular expression (Function Pattern dialog / Settings & Syntax page). Changelog notes: 'Retain Filter Text' menu option (5.0), Sort command (present), find box in list (5.3 fixes).

### 4.7 HTML Toolbar (`IDW_HTMLBAR.htm`)
- "The HTML Toolbar allows you to insert common HTML tags quickly… supports useful tools such as HTML Color Picker, Character Picker, Table Generator and Object Picker." Appears automatically for HTML documents, top of document window, fixed (cannot move; can wrap when short of space — Tools page option). Customizable in Toolbar page of Preferences.
- Buttons (page lists operations; icon images not text): Browse (load into web browser); Bold; Italic; Underline; Font; Color (HTML Color Picker); Non Breaking Space; Break; Paragraph; Heading; Image; Anchor; Horizontal Ruler; Comment; Special Character (Character Picker); Table (Table Generator); Center (toggle); Block Quotation (toggle); Preformatted (toggle); List; Script; Applet; Object (Object Picker); Form; Form Control; Image Map; Frame; Style; Div; Span. Heading 1–6, Ordered/Unordered/Definition List, Text Box, Form Button, Radio Button, Hidden Field, List Box, Form Image buttons documented as separate pages (S3).
- Bold button key: Ctrl+B (documented under "View in Browser command 1" Shortcuts block: "HTML Toolbar: Keys: Ctrl+B" — the key belongs to Bold per S3 HTML Toolbar shortcut lines; **UNCERTAIN** mapping: S3 prints Ctrl+B under both "View in Browser 1" and Bold pages).

### 4.8 Status Bar (S3 "Status Bar")
Indicators (right side): `ln 1` current line; `col 1` current column; total lines; `00` Unicode hex value of current character; `PC|UNIX` file format; encoding indicator ('ANSI', 'Unicode', 'U BE', 'UTF-8', or codepage id — see codepage.txt in EditPlus directory); `INS` insert/overwrite mode; `READ` read-only. Left area shows menu/toolbar hint text. Optional file size display (Layout page option). "Allow double-click on the Status Bar" (Tools page) runs the related command from an indicator.

### 4.9 Window List dialog (`HIDD_WINDOW.htm`)
- Lists all open documents; multi-select with Shift/Ctrl. Buttons: Activate; OK; Save; Close Window(s); Tile Horizontally ("…and minimizes the rest"); Tile Vertically; Up/Down (reorder Document Tabs order); Upload (presents Upload Multiple dialog); Sort ("Sorts the file list and re-order the document windows alphabetically").

---

## 5. Dialogs — field-level specs

Type column: (chk)=check box, (btn)=button, (edit)=text field, (list)=list box, (combo)=combo/drop-down, (radio)=radio. Defaults as stated by manual; "default value 80"-style facts are quoted.

### 5.1 Find dialog (`HIDD_FIND.htm`)
- Find What (edit; regex supported; down-arrow templates) | Find (btn) | Previous (btn) | Set Marker (btn — "find all occurrences… and set markers to them") | Case sensitive (chk) | Whole word only (chk) | Regular expression (chk) | Wrap at the end of file ("When end of file is reached, resume search from the start") | Close if found (chk) | Continue to next file (chk) | Find as you type (chk) | More/Less (btn — multi-line input; Ctrl+Tab inserts tab).
- 'Notify end of file' option exists (5.3 addition, named in changelog; the manual dialog page uses "Wrap at the end of file" — **UNCERTAIN** exact 6.x label).
- Buttons added per changelog: opens Replace dialog (5.6), opens Find in Files (5.6), 'Occurrences' count button (5.4). **VERIFIED** changelog.

### 5.2 Replace dialog (`HIDD_REPLACE` — S3 "Replace dialog box")
- Find What (edit, regex) | Replace With (edit, regex; templates) | Find (btn) | Replace (btn) | Replace All (btn; NOTE: "Holding down Shift key with the Replace All button disables Undo feature.") | List (btn — saved find & replace items; add/load) | Case sensitive (chk) | Upward search (chk) | Whole word only (chk) | Wrap at the end of file (chk) | Regular expression (chk) | Continue to next file (chk) | Support \U \L \E (chk — case-change escapes in replacement) | Replace all range (range selection; 5.4 added 'To end of file' option) | More/Less (btn).

### 5.3 Find in Files dialog (`HIDD_FIND_FILE.htm` / S3)
- Find What (edit, regex, templates) | File type (edit, wildcards, `;`-separated) | Exclude (edit, substring(s) of file/dir name, `;`-separated) | Folder (edit; environment variables allowed since 5.4) | All open files (chk) | Current file (chk) | Current file directory (chk) | Current project (chk) | Case sensitive (chk) | Whole word only (chk) | Regular expression (chk) | Include sub-folders (chk) | Show duplicated lines (chk) | Save open files (chk) | Show result in a new document (chk) | Find (btn) | More/Less (btn).
- Changelog: preserves case/whole-word options between sessions (5.0); 'Show search contents only' option (5.1); Ctrl+Shift+F shortcut (5.0). **VERIFIED** changelog.

### 5.4 Go to Line/Offset & Go to Column (`hid_search_goto.htm`, `hid_search_goto_col.htm`)
- Go to Line/Offset: presents Go To Line dialog; accepts line number, or offset when in Hex Viewer (S3). Ctrl+G.
- Go to Column: "Goes to specified column in current line." Ctrl+Shift+G. (Field-level layout NOT FOUND in manual — dialog fields not itemized.)

### 5.5 Sort dialog (`hid_tool_sort.htm` / S3 "Sort dialog box")
- Order (radio: ascending / descending) | Starting column # (edit, integer 1–2000; "text before this column number will be ignored in comparison") | Case sensitive (chk) | Remove duplicates (chk) | Locale sensitive (chk) | Numeric sort (chk).
- 5.2 addition: 'Sort all open files' option. **VERIFIED** changelog.

### 5.6 Spell Checker dialog (`hid_tool_spell.htm` / S3)
- Not found (read-only field) | Change to (edit) | Suggestions (list) | Replace (btn) | Replace All (btn) | Ignore (btn) | Ignore All (btn) | Add (btn — user dictionary) | Add uncap (btn — adds ignoring capitalization) | Options (btn — opens Spell Checker page of Preferences).

### 5.7 Word Wrap Options (`HIDD_WORDWRAP.htm`)
- Enable word wrap (chk) | Save wrapped lines with CR/LF (chk) | Word wrap method (combo: 'Wrap at window edge' / 'Wrap after format column number') | Format column number (edit; default value is 80).

### 5.8 Tab and Indent (`HIDD_TAB.htm`)
- Tab size (edit) | Insert spaces instead of tab (chk; "insert specified number of spaces instead of real tab character"; 4.0+ allows different number of spaces) | Enable auto indent (chk) | Auto indent open (edit, one char) | Auto indent close (edit, one char) | End of statement (edit, one char).

### 5.9 Set Column Marker (`hid_document_setmarker.htm` / S3)
- Marker 1 - 10 (edit positions) — manual text says 1–10; changelog 4.2: "Increases number of column markers to 20" → **UNCERTAIN** count in 6.x (likely 20).
- Show markers (chk).

### 5.10 Function Pattern (`HIDD_FUNCTION_PATTERN.htm`)
- Function pattern regular expression (edit) | Default (btn — reset) | Partial display (option to show only part of the line in the Function List).

### 5.11 Output Pattern (`HIDD_OUTPUT_PATTERN.htm`)
- Use default output pattern (chk; default supports Microsoft compilers, Java/GCC, Perl, Borland (old)) | Regular expression (edit + templates) | Regular expression tags (select tagged expressions for file name, line number, column number).

### 5.12 Fill Selection (`hid_edit_fillcolumn.htm` / S3)
- Enter character or string (edit) | Insert (radio — insert at beginning of each line) | Replace (radio — column selection only) | Repeat (radio — fill area repeatedly, column selection only).

### 5.13 Customize Date/Time (`hid_edit_custom_date.htm` / S3)
- Commands (combo — which date/time command the format applies to) | Format (edit + macro drop-down; macros in §10.4) | Use default system format (chk) | Preview (field).

### 5.14 Configure Tag Files (`hid_search_tagfile.htm` / S3)
- Categories (list) | Add Category (btn) | Remove (btn; default category not removable) | Rename (btn) | Tag files (list) | Add File (btn) | Remove File (btn) | Command (combo of ctags command lines) | Configure (btn — opens User Tools dialog to add a ctags command).

### 5.15 Configure Encodings (`hid_document_encoding.htm` region / S3)
- Encodings (list) | Add (left-arrow btn — from system codepages) | Remove (right-arrow btn) | System codepages (list). Used by File Open and Open/Save As Remote dialogs.

### 5.16 Encoding dialog (single file; `HIDD_OPENAS.htm` — page title "Encoding dialog box")
- Encoding list (combo) + '…' button opening Configure Encodings. ("In this dialog box, you can select one of the encodings from the list. An encoding is a system codepage by which a file is converted when opening and saving.")

### 5.17 Backup Options (`HIDD_BACKUP.htm`)
- Backup directory (edit; blank = same directory as original) | Backup file extension (edit; default "bak") | Create backup file of remote file in backup directory (chk) | Include directory name (chk — subdirectory named after original directory) | Keep directory structure (chk) | Include date and time (chk) | Include user account name (chk).

### 5.18 File Extensions ("Advanced", `HIDD_EXTENSION.htm`)
- File extensions (edit, `;`-separated) | An additional file name (edit; wildcards * ? allowed) | First line of file (edit; 5.1: allows regular expressions).

### 5.19 Project dialog (`hid_project_edit.htm` / S3 "Project dialog box")
- Projects (list) | Add Project / Remove (default project not removable) / Rename / Up / Down (btns) | Add File (btn) | Add Dir (btn — selecting directory in project menu opens all files in it) | Remove (File) / Up (File) / Down (File) | Open (btn) | Sort (btn) | User tools (combo — associate user tool group) | Ctags (combo — associate tag category) | FTP account (combo — associate FTP account) | Base directory (edit; usable as `$(ProjectDir)` macro) | Files per column (edit — multi-column project menu) | Directory name (edit — hierarchy level shown in Project menu; 'From level 1' shows full path) | Show project name on the title bar (chk) | Load files when project is selected (chk).
- 5.1 addition: 'Copy Project' button. **VERIFIED** changelog.

### 5.20 FTP Settings (`hid_ftp_setup.htm` / S3)
- FTP Groups (combo; "You can select one from the 10 FTP groups" — changelog 4.1: "Increases max number of FTP group to 20" → **UNCERTAIN** current count, likely 20) | FTP accounts (list) | Add / Remove / Up/Down / Sort / Copy / Move (btns) | Description | FTP server | Username | Password | Subdirectory | Advanced Options (btn) | Check file modification when saving (chk) | Disconnect automatically (chk) | Force displaying hidden files (chk; uses LIST -la) | Allow duplicated accounts (chk; old `ftp(account):/directory` path format) | Cache directory content (chk) | Upload to a temp file then rename (chk).

### 5.21 Advanced FTP Settings (`HIDD_ADVANCED_FTP` — S3)
- Encryption (combo; sftp 3des/aes128-cbc and FTPS listed in manual; later changelogs add aes128-ctr (4.1/5.1), aes256-ctr (5.1), curve25519-sha256 KEX (5.7), ecdsa-sha2-nistp256 hostkey (6.0), rsa-sha2-256 (5.6), diffie-hellman-group14-sha256 (5.4)) | Port (edit) | Default FTP port (chk) | Use Pageant (chk) | Try 'keyboard-interactive' authentication (chk) | Passive FTP mode (chk) | Use UTF-8 file names (chk) | Use STAT instead of LIST (chk) | Do not follow symbolic links (chk) | Keep local copy (option + directory) | Send PWD after each interval (edit; 0 disables) | Server type (combo; 'Automatic') | Transfer type (ASCII/Binary) | Firewall settings (btn).

### 5.22 Open/Save As Remote File (`HIDD_OPENAS.htm` / S3)
- File list | Groups (combo) | FTP Account (combo) | Connect (btn) | Setting (btn) | File name (edit) | File of type (combo) | Encoding (combo + '…') | Open/Save (btn) | Close dialog box after transfer (chk). Modeless since 5.2.

### 5.23 Upload Multiple (`HIDD_UPLOAD_MULTI.htm` / S3)
- Files to upload (list) | FTP account (combo) + Groups (combo) | Subdirectory (edit) | Restore last directory (chk) | Base local directory (edit) | Use base local directory option (chk) | Transfer type (ASCII/Binary) | Close dialog box after transfer (chk) | Upload (btn) | Add (btn) | Remove (btn) | Settings (btn). 5.4: Remove button on Upload dialog (bug-fixed), Transfer type fix.

### 5.24 Edit/Add Cliptext Item (`cliptext_listpopup.htm` region / S3)
- Title (edit) | Text body (edit; `^` escape, `^!` Hot Spot).

### 5.25 New Cliptext Library (`hidd_template_new` sibling; S3 "New Cliptext Library dialog box")
- Presented by Cliptext combo popup > New. (Field list NOT FOUND in manual — only the dialog's existence is documented.)

### 5.26 Window List dialog — see §4.9.

### 5.27 Print dialogs
- Print Setup (standard printer selection, `hid_file_print_setup.htm`). Print Progress dialog ("page number indicates the progress", Cancel aborts). Print Preview toolbar buttons: Print, Next Page, Prev Page, One Page / Two Page, Zoom In, Zoom Out, Close.

---

## 6. Preferences dialog (Tools > Preferences)

Structure (S3 "Preferences command (Tools menu)"): "EditPlus does not use confusing multi-row tabbed property sheet, but offers preferences dialog box which consists of several pages. Categories are shown in the tree control." Tree nodes (13, verbatim): **General, Fonts, Colors, Print, File, Settings & Syntax, Templates, Tools, User tools, Keyboard, Spell checker, Toolbar, Layout**. **VERIFIED** — this is the manual-era tree; 6.x may add items (see deltas below).

### 6.1 General page (S3 PDF only — the HTML page `HIDD_GENERAL.htm` is not published on documentation.help; verified 404)
- Combo Box history (edit; 0 disables combo auto completion)
- Word delimiters (edit; space/tab always delimiters; overridden by `#DELIMITER` in syntax file)
- Reload working files on startup (chk)
- Reload unsaved buffers (chk)
- Restore window state of recent files (chk; "window size, cursor/marker positions and the encoding… for 50 recent files")
- Allow multiple instances (chk)
- Use XHTML tags (chk)
- Close HTML tag automatically (chk)
- Turn off sounds (chk)
- File Open dialog restores previous directory (chk)
- HOME key goes to first non-space character (chk)
- Create new document on startup (chk)
- Use EditPlus in Internet Explorer (chk)
- Add EditPlus to right mouse button (chk — shell extension)
- 5.x additions per changelog (page placement 'Preferences'->'General', all **VERIFIED** changelog): 'Insert matching tag automatically when typing >' (5.2); 'Modifying a tag automatically updates the matching tag' (5.3); 'Enable Text Service Framework' (5.4); 'Run new instance when opening from command line' (5.5).

### 6.2 Fonts page (`hid_view_font.htm` / S3 "Fonts page")
- Area (combo — per-area font: edit window, cliptext window, output window; "Editor Font 6" mentioned in changelog implies 6 editor slots **UNCERTAIN**) | Fonts (list) | Font style (list) | Size (combo) | Line space (edit; percentage of line height) | Language (combo) | Use font language for Unicode conversion (chk) | Printer font mirrors screen font (chk) | Use system font in dialog box (chk).

### 6.3 Colors page (`hid_view_option` region / S3 "Colors page")
- Area (combo — per-area colors: edit window, line number, output window, …) | Foreground (color picker) | Background (color picker) | Default (chk — system color) | Export (btn) | Import (btn) | Reset Default (btn).
- 5.6 addition: 'Follow system dark mode' ('Preferences'->'Colors'). **VERIFIED** changelog. 6.1 fix implies custom dark-mode colors exist. Full 6.x Colors option list: NOT FOUND (beyond above).

### 6.4 Print page (`hid_file_print` region / S3)
- Margins | Draw margin in preview (chk) | Header and footer (edit; macros §10.5) | Beginning page number (edit) | Draw separating line (chk) | Ignore header/footer (chk) | Default (btn — reset header/footer) | Ignore text color (chk — print black & white) | Always apply word wrap (chk) | Hide line numbers (chk) | Printer Setup (btn).

### 6.5 File page (`hid_file_properties` region / S3 "File page")
- Auto-save interval (edit; 0 disables)
- Auto save as *.tmp file (chk; appends .tmp to original name for crash recovery)
- Create new file as (combo — PC or UNIX/Mac line breaks)
- Default encoding (combo)
- Invalid CR/LF, NULL (combo — action on invalid CR/LF or null when opening)
- Create backup file when saving (chk; same name + ".bak")
- Backup options (btn — Backup Options dialog)
- Check file modification when saving (chk)
- Check file modification when activated (chk)
- Lock file when checking modification (chk)
- Reload modified files automatically (chk)
- Check file deletion (chk)
- Use JScript as default ASP language (chk)
- Protect read-only files from editing (chk)
- No Recent files list (chk)
- Disable Save button with unmodified documents (chk)
- 4.1 changelog: "Improved 'Invalid CR/LF, NULL' option"; "Auto save option now saves list of working files too". **VERIFIED** changelog.

### 6.6 Settings & Syntax page (`HIDD_FILE_SETTING.htm`)
- File types (list; Add/Remove/Up/Down; "You can register up to 30 file types"; default file types not removable)
- Description (edit) | File extensions (edit, `;`-separated)
- Word wrap (btn — Word Wrap Options dialog) | Tab/Indent (btn — Tab and Indent dialog) | Col Markers (btn — Set Column Marker dialog) | Func Pattern (btn — Function Pattern dialog)
- Syntax file (edit path; Syntax Colors tab sets per-type highlight colors)
- Auto completion file (edit path)
- Add to 'Common Files' (option — adds type to Common Files filter)
- Associate in Explorer (chk)
- Show HTML toolbar (chk)
- Trim trailing spaces on save (chk)
- Syntax Colors tab (per-file-type highlight colors)
- "Advanced" button presents File Extensions dialog (§5.18).
- 4.3: "Allows different default encoding for each file type" (encoding combo per type). **VERIFIED** changelog.

### 6.7 Templates page (`hid_file_configure_template.htm` / S3)
- Templates (list) | Add / Remove / Reset Default / Up / Down (btns) | Menu text (edit) | File path (edit) | Open (btn — load template into editor). Up to 20 user templates (S3 "Document Template").

### 6.8 Tools page (`HIDD_TOOL.htm`)
- Web server root directory (edit) | Web server IP or host name (edit) | Select browser (combo — for New Browser Window & View in Browser) | Browser location (edit — external browser path) | Select browser 2 (combo — for View in Browser 2) | Enable visual style for toolbars (chk) | Alternate toolbar button border (chk) | Enlarge toolbar buttons (chk) | Allow double-click on the Status Bar (chk) | Allow double-column toolbar (chk) | Use temporary file in browser preview (chk) | Use system default browser with Go to URL (chk) | Run php.exe on browser preview (chk).
- 5.6 changelog: 'Show full path in the title bar' option ('Preferences'->'Tools') — the current manual documents it on the **Layout** page (§6.13). **UNCERTAIN** which page in 6.1.
- 5.4: experimental Edge integrated browser (WebView2) — external browser type option. **VERIFIED** changelog.

### 6.9 User tools page (`HIDD_TOOL_USER.htm`)
- Groups and tool items: "There are 10 user tool groups and you can add up to 20 user tools in each group." Group combo + tool list; Auto Run Tool Groups run automatically when documents open/save and are not shown on the menu.
- Group Name (btn — rename) | Add (btn — program, help file *.hlp, HTML help *.chm, keystroke recording file) | Remove / Up / Down (btns) | Icon (custom toolbar icon)
- Menu text (edit) | Command (edit) | Argument (edit; macros §10.3) | Initial directory (edit)
- Action: Capture output (chk) | Action: Run as text filter (chk; output use: Replace / Insert / Output Window / Copy Result) | Action: Run Hidden (chk) | Action: Close window when exit (chk) | Output Pattern (btn) | Save (save-all or current file before run).
- 5.4 additions: 'Pre-run' option; 'Capture output (new document)' action. 5.1: 'Run as Text Filter (Browser)' action. **VERIFIED** changelog.

### 6.10 Keyboard page (`HIDD_TOOL_KEY.htm`)
- Types (list — command categories) | Commands (list) | Reset All (btn) | Save As (btn — export shortcuts file) | Load (btn — import) | Press new shortcut (key capture) | Current keys (list; "Multiple shortcuts can be assigned to one command") | Assign / Remove / Default (btns).

### 6.11 Spell checker page (`HIDD_TOOL_SPELL.htm` / S3)
- Ignore URLs and E-mail addresses (chk) | Ignore all-caps words (chk) | Ignore mixed case (chk) | Skip HTML tags (chk) | Check the Latin alphabet only (chk) | Use system Spell Checker API (chk; Windows 8+) | Language 1, 2 (dictionaries). User dictionary location referenced by Spell dialog (field NOT FOUND on page).

### 6.12 Toolbar page (`HIDD_TOOL_TOOLBAR.htm`)
- Commands (list of insertable buttons) | Toolbar (list of current buttons) | Add (right-arrow) / Remove (left-arrow) | Move Up / Move Down | Reset Default. Separate page per toolbar (standard, user, HTML toolbar customizable — HTML toolbar customization referenced from `IDW_HTMLBAR.htm`).

### 6.13 Layout page (`HIDD_TOOL_LAYOUT.htm`)
- Side Panel: Location (combo) | Document Tabs: Location (combo) | Number of rows (min/max) | Button size (min/max width in characters, 5–50) | Default Size (btn) | Different color for active button text (chk) | Min. line number digits (edit) | Show full path in the title bar (chk) | Show file size on the Status Bar (chk).

---

## 7. Editing behaviors (verbatim facts)

- **Column (block) selection**: Edit > Column Select (Alt+C) starts it; "Move mouse or use arrow key to select and then click mouse button or press Enter"; Alt+mouse drag also starts it. "NOTE: You cannot use this command if word wrap option is turned on." Begin/End Column (Alt+Shift+E) for far-apart regions. 5.0: column selection allowed in word wrap mode (changelog) — **UNCERTAIN** vs. manual NOTE. Keyboard column selection with multiple input points: Ctrl+Alt+Up/Down (or Ctrl+Shift+Up/Down since 5.1); Alt+mouse click adds input points; Ctrl+Alt+Left/Right extends selection; pasting over multiple input points retains them (5.0). Keyboard input inside column selection supported (4.0). Quick Insert adjusts cursor location across lines; Fixed Column Paste retains cursor position; Extend Number Selection allows commas/dots in double-click number selection.
- **Auto indent**: Document > Auto Indent toggle; "a new line will be automatically indented same as previous line"; per-file-type Tab and Indent dialog adds Auto indent open/close characters and End of statement character. Auto Indent on Paste option (Edit > Clipboard). Not saved to INI unless set on Settings & Syntax.
- **Word wrap**: Document > Word-wrap toggle (Ctrl+Shift+W; not saved to INI). Options: Enable word wrap; Save wrapped lines with CR/LF; method 'Wrap at window edge' or 'Wrap after format column number'; Format column number default 80 (also used by Align Center/Right). Split Lines splits wrapped lines; Reformat reflows to format column.
- **Markers (bookmarks)**: Toggle Marker F9 per line; Clear All Marker; Invert Markers; Next/Previous Marker F4/Shift+F4; Marker List (Ctrl+Shift+F11); markers settable from Find dialog 'Set Marker' button; Set Marker Dup Lines marks duplicated lines; Delete/Cut/Copy Marked Lines operate on marked lines.
- **Brace/tag matching**: Brace Highlighting option; Match Brace Ctrl+] ; Select Brace Ctrl+Shift+] ; Match Tag Ctrl+[ ; Select Tag Ctrl+Shift+[ ; HTML tag auto-close and matching-tag auto-update options (General page, 5.2/5.3).
- **Clipboard monitoring**: Document > Monitor Clipboard — "monitor changes of clipboard and insert the changed content into the end of current document."
- **Log file watching**: Document > Log File Watch — "Monitors and reloads file changes automatically. Due to the OS cache mechanism, notifications can be delayed…". Related file-change options live on File page (check modification on save/activate, reload automatically, check deletion).
- **Spell check**: Tools > Spell Check; dialog flow in §5.6; options page §6.11; "Currently, only English dictionary is supported" (S3 Other Features — may be stale given Language 1/2 and system API).
- **Hex Viewer**: Edit > Hex Viewer — "Display current file in Hex Viewer." One command switches back and forth (S1 feature.html). Go to Line/Offset accepts offset in Hex Viewer. Larger/Smaller Font Size allowed in hex viewer mode (5.6).
- **Templates**: File > New > Document Template uses registered template files (up to 20); Hot Spot `^!` supported; managed on Templates page.
- **Document switching**: Document Tabs (bottom), Ctrl+Tab/Ctrl+Shift+Tab, Window menu 1..9, Window List F11 (with reorder), Last Visited F12, Next/Prev Document Row.
- **Full screen**: View > Full Screen (Alt+Shift+0) — document window covers entire screen.
- **Code folding**: "fast and convenient code folding feature based on line indentation… The more leading spaces a line has, the further down it is in the hierarchy." Collapse/Expand/Toggle/One Level/All commands (keys in §3).
- **Auto completion**: per-file-type .ACP files; Space triggers; Shift/Windows key suppresses; also Suggest family (F2/Ctrl+F2/Shift+F2/Alt+F2) with pop-up candidate list.
- **Undo/redo**: multiple undo/redo; Undo All/Redo All; Shift+Replace All disables undo (Replace dialog NOTE).
- **Drag & drop**: OLE drag-drop editing of text; drag between Cliptext window and document; Allow Drag & Drop toggle.
- **Virtual space**: Allow Virtual Space — cursor beyond EOL; typing inserts needed tabs/spaces; Spaces marks useful with it.
- **Character code**: Char Code shows Unicode + original encoded value in hex.
- **URL activation**: URL/e-mail highlighting; activate with F8 or Ctrl+double-click (S1 feature.html).
- **Encoding/newline**: per-document Convert Encoding / Change File Format; multiple-document variants; Reload As for encoding re-read; encodings configurable (Configure Encodings).
- **Read-only**: Set Read-Only per document; READ status indicator; Protect read-only files from editing option.
- **Workspace**: open files + cursor positions saved/restored (Reload working files on startup; Export/Import Workspace INI; Exit without Workspace; Reload Workspace 6.1).
- **Right-to-left**: 6.x improves RTL support (6.1 changelog items). **VERIFIED** changelog only.

---

## 8. Command line options & DDE (`commandline_option.htm`) — verbatim table

| Option | Meaning |
|---|---|
| `-c` | Create new instance. |
| `-cursor line:column` | Locate cursor at "line" and "column". |
| `-d directory` | Startup directory. |
| `-e` | Load a file into an existing instance of EditPlus. |
| `-i directory` | INI file directory. |
| `-m` | Run minimized. |
| `-n` | Creates a new document. |
| `-p` | Prints a file. |
| `-pi project_ini` | Specifies different project configuration file instead of project_u.ini. |
| `-pr project` | Selects a project. |
| `-r` | Opens a file as read-only. |
| `-s directory` | Syntax directory. |
| `-sel begin:end` | Selects text from "begin" position to "end" position. |
| `-t FileType` | Set the file type. "FileType" must be one of the descriptions of file types on Settings & Syntax page of the Preferences dialog box. |
| `-u` | Do not add the file name to the Recent Files list. |
| `-w` | Do not load saved workspace. |
| `-wd directory` | Directory to save the workspace. |

DDE commands: `[activate]`, `[cursor("line:column")]`, `[open("file")]`, `[open_nomru("file")]`, `[open_read("file")]`, `[print("file")]`, `[type("FileType")]`, `[sel("begin:end")]`. DDE Service: `editplus.exe`; DDE Topic: `system`; "No spaces allowed in DDE commands."
5.1 addition: `"-pl" command-line argument for selecting a project and loading all files in it`. **VERIFIED** changelog.

---

## 9. User tool / macro machinery

- Argument macros (S3 "Argument Macros", verbatim): `$(FilePath)`, `$(FileDir)`, `$(DirWin)`, `$(FileName)`, `$(FileNameNoExt)`, `$(FileExt)`, `$(FilePathNoDrv)`, `$(FileDirNoDrv)`, `$(ProjectName)`, `$(AppDir)`, `$(CurLine)`, `$(CurCol)`, `$(CurSel)`, `$(CurWord)`, `$(CurLineText)`, `$(Copy)` (copies selection), `$(Prompt)` (input dialog), `$(WindowList)` (file picker), `$(Unicode)`, `$(UTF8)`, `$(Ansi)`.
- Keystroke recording: Record Keystrokes Ctrl+Q; Playback Alt+1..Alt+0; Playback Multiple; Export/Import Recording. Records file open (5.0), Window Next/Previous/Last Visited (4.3), Fill Selection (5.1/5.4 era fixes); 6.0 "Playback Recording now delays screen update until playback stops"; 6.1 'View Recording'. **VERIFIED** changelog.
- Text To Speech: Start/End Speech, Pause/Resume (6.x; Select Voice 6.1).

## 10. File formats shipped/edited by EditPlus (syntax basics)

- **.STX syntax files** (§ source S3 "Syntax Highlighting"): header statements `#TITLE` (must be first line), `#DELIMITER`, `#QUOTATION1/2`, `#CONTINUE_QUOTE`, `#CHECK_CLOSINGQUOTE`, `#LINECOMMENT`(`#LINECOMMENT2`), `#COMMENTON/OFF`, `#COMMENTON2/OFF2`, `#NESTED_COMMENT`, `#ESCAPE`, `#CASE`, `#PREFIX1–5`, `#SUFFIX1–5`, `#HTML_EMBEDDED`, `#SCRIPT_BEGIN/END`, `#HEREDOC`, `#AUTOCASE`, `#AUTOCOMPLETE_QUOTE`, `#NUMBER_PATTERN` (cpp|pas|asm|css), `#SPECIAL_STX` (html|cpp|perl|blank); up to 10 `#KEYWORD` groups; comments start with `;`; escape char `^`.
- **.ACP auto-completion files**: `#TITLE`, `#CASE=y|n` (default n), `#T=title` clips, `^!` Hot Spot, `^^`/`^#` escapes, optional terminating `#`.
- **.CTL cliptext libraries**: `#TITLE`, `#INFO`, `#SORT=y|n`, `#T=` clips, `^!`, `^@` (date), `^%XX` (hex char).
- **Template files**: plain text with `^!` Hot Spot.
- Default syntax highlighting: HTML, CSS, PHP, ASP, Perl, C/C++, Java, JavaScript, VBScript (S1 feature.html); SQL default highlighting added 5.1; Markdown md.stx updated 5.7; php.acp default added 5.7.

### 10.4 Date/Time macros (Customize Date/Time)
`$(d) $(dd) $(ddd) $(dddd) $(M) $(MM) $(MMM) $(MMMM) $(y) $(yy) $(yyyy) $(gg) $(h) $(hh) $(H) $(HH) $(m) $(mm) $(s) $(ss) $(t) $(tt)` — case-sensitive.

### 10.5 Header/Footer macros (Print page)
`&f` file name; `&F` full path; `&p` page number; `&P` total pages; `&d` date; `&t` time; `&s` file time stamp; `&C`/`&L`/`&R` align following text (&C default).

## 11. Regular expressions (`regular_expression.htm`) — verbatim

Supported in Find, Replace, Find in Files. `\t` tab; `\n` new line; `.` any char; `|` alternation; `[]` char class; `[^]` negated class; `*` 0+; `+` 1+; `?` 0/1; `^` line start; `$` line end; `()` grouping/tagged expression; `\` escape (`\\` for itself). Tagged expressions referenced by `\0 \1 \2 …` (also `$1 $2 …`); `\0` = entire match. Multi-line regex supported (S1 summary). Replace adds `\U \L \E` case operators (Replace dialog chk).

---

## 12. Version history 5.0 → 6.1 (S1 `new.html`, verbatim headings & dates; features summarized)

- **6.1 (2025-11-24)** — Changes since 6.0 build 632: RTL compatibility improvements; sftp 'Use Pageant' & 'keyboard-interactive' fixes; adds 'View Recording' (Tools>Record); 'Select Voice' for Text To Speech; 'Select Word All' (Edit>Select); 'File Type Multiple' (Document>File Type); 'Include ctags' suggestion option + revived 'Suggest from ctags' (Edit>Suggest); 'Reload Workspace' (File>Others); many fixes (crash on exit, Trim trailing spaces on save crash, Delete Duplicated Lines on selection, Replace All in split window, tab hover full paths, working files with 10+ instances, dark-mode custom color, Hangul white space display, URL line breaks, etc.).
- **6.0 (2024-06-17)** — sftp ecdsa-sha2-nistp256 host key; large sftp download fixes; EditPlus item in Windows 11 right mouse button; faster long-line loading; Output Window close button; playback screen-update delay; emmet snippet fixes; Firefox external browser fix; non-admin start crash fix; read-only Save As fix; large column selection speed; RTL fixes; ctags 'Go to Definition' fix; HTML Tidy WSL fix; Colors dialog button fix; etc.
- **5.7 (2023-01-30)** — sftp curve25519-sha256; emmet snippets.json update; Find dialog 'Notify end of file'; md.stx update; default php.acp; css.stx flexbox keywords; fixes (Unicode path in Edit Source, Pageant/Ubuntu 22.04, Ctrl+Shift+F with Find dialog, Korean 3 Boelsik IME digits, Win11 check marks, emmet script tags, TSF keystroke recording of Hangul).
- **5.6 (2022-06-27)** — Windows 10/11 dark mode ('Preferences'->'Colors'->'Follow system dark mode'); sftp rsa-sha2-256; Find dialog buttons to open Replace / Find in Files; Larger/Smaller font in hex viewer; 'Show full path in the title bar' (Preferences->Tools); 'Always on Top' toolbar button; sftp/FTPS fixes; Store version Capture Output fix.
- **5.5 (2021-08-11)** — sftp signature fixes; side panel show fix; regex `\s` newline fix; Window List Up/Down fixes; project icon right-click on tabs shows project list; 'Run new instance when opening from command line' (Preferences->General); mapped-drive fixes; Directory Window file list fix.
- **5.4 (2021-03-17)** — Git command-line tools instead of TortoiseGit; Git submenu in Directory Window popup; sftp diffie-hellman-group14-sha256; experimental Edge integrated browser (WebView2); document windows resize with main window; 'Pre-run' user tool option; Find/Replace 'Occurrences' button; 'JSON Unescape'; URL Encode selective/entire; FTP Upload of remote files; directory upload from Directory Window; 'To end of file' Replace-all range; 'Capture output (new document)' action; 'Command Prompt' in Directory Window; 'Paste with Filter'; env vars in Find in Files folders; separate toolbar state for maximized window; 'Copy Full Path' toolbar button; 'Enable Text Service Framework' (Preferences->General); clipboard error on StatusBar; php.stx update; many FTP/sftp fixes.
- **5.3 (2020-01-08)** — 'Modifying a tag automatically updates the matching tag' (Preferences->General); large column selection speed; 'Notify end of file' in Find; 'Reverse Lines' (Edit>Others); FTPS fixes; hex viewer remote fix; Capture Output with 64-bit console apps; split-window function list fix; regex 'Advanced' file extension option fix.
- **5.2 (2019-05-07)** — Windows 10 on ARM native; modeless Open/Save Remote; 'Insert matching tag automatically when typing >' (Preferences->General); Directory Window 'Add to Favorites'; 'Join Lines with Spaces'; 'Sort all open files' in Sort dialog; Tile no longer minimizes others; Join Lines with Spaces toolbar button; code folding crash fix; various FTP/function list/cliptext fixes.
- **5.1 (2018-11-05)** — non-blocking Open/Save Remote and FTP Upload; individual side panel tabs movable to right side panel; Output Window left/right docking; sftp aes256-ctr; 'Undo/Redo to Last Save' (Edit>Clipboard); 'Align Equal Signs'; 'Tabs to Spaces in Files'; 'Toggle Column Marker' popup command; 'Go to Cliptext List'; Find in Files 'show search contents only'; 'Run as Text Filter (Browser)' tool action; 'First line of file' regex; Project base-directory path update; `-pl` command line; 'Copy Project' button; 'Libraries' in drive list; default SQL syntax highlighting; JS template literals; cpp.stx C++11 keywords; CSS rem/vh/vw; Recent Directories toolbar button; Ctrl+Shift+Up/Down alternative.
- **5.0 (2018-03-26)** — Ctrl+Alt+Up/Down multi-input-point column selection; Alt+click multiple input points; consecutive Select Word adds occurrences; column selection in word wrap; RTL improvements; faster brace highlighting; multiple cliptext hotspots; Find in Files preserves options; 'Delete Blank Lines' includes whitespace-only lines; HTML5 HTML toolbar; Function List 'Retain Filter Text'; Ctrl+Shift+F for Find in Files; Record Keystrokes records file open; FTP retry message box; paste over multiple input points; Ctrl+Alt+Left/Right extends column selection; Window List Tile buttons auto-close dialog.
(4.3 and earlier in the same file; 4.3 = 2017-05-12.)

---

## 13. Official feature claims (S1 `feature.html` / `summary.html`) — verbatim list

Syntax highlighting (HTML, CSS, PHP, ASP, Perl, C/C++, Java, JavaScript, VBScript default; custom .stx); Seamless web browser; FTP/sftp/FTPS; URL/e-mail highlighting (F8 / Ctrl+double-click); Hex Viewer; Code folding (indentation-based); HTML toolbar (Color Picker, Character Picker, Table Generator, Object Picker); Document Selector (tabs); User tools (output capture, error-line jump); Auto completion (.acp); Cliptext window (.ctl); Document template; Other: line number, ruler, column selection, powerful search & replace, multiple undo/redo, spell checker, customizable keyboard shortcuts; Feature summary lists: MDI, overlappable windows, tabbed interface, window splitting, spell checking, regex find & replace, encoding conversion, newline conversion, bracket matching, auto indentation, compiler integration, shell integration, macro (keystroke recording), multi-line regex, integrated web browser, dynamically customizable key bindings.

FAQ facts (S1 `faq.html`): backup toggle is 'Files' page 'Create backup file when saving'; settings INI directory via Tools > Set Directories; Java/C compiler setup via 'User tools' page (examples with `$(FilePath)`, `$(FileDir)`, Capture output ON, Ctrl+0-9 run keys, User toolbar icons); custom stx/acp registration steps; ctl files go to Syntax directory and require restart; spell checker 'Ignore All'; #AUTOCASE etc.

---

## 14. Gaps — NOT FOUND / UNCERTAIN summary

NOT FOUND in official sources consulted:
1. Field-level layout of Go to Line and Go to Column dialogs (only behavior + shortcut documented).
2. Field list of the New Cliptext Library dialog (existence only).
3. EditPlus 6.x Preferences tree beyond the 13 documented pages (no official 6.x preferences documentation found; 6.x-only options known only from changelog mentions: dark mode follow, TSF, pre-run, capture-to-new-document, matching-tag options, run-new-instance, full-path title bar).
4. Exact 6.x status bar / tab context menu command list beyond documented popup pages (Location/Options label conflict).
5. Full 6.x Colors page option names (dark mode entries) beyond the changelog phrase 'Follow system dark mode'.
6. Menu-bar absolute ordering incl. contextual Browser menu placement.
7. User dictionary path field on Spell Checker page (referenced by spell dialog but not itemized).

UNCERTAIN (conflicts, flagged above in place):
- Ctrl+Shift+F: manual binds it to Use Code Folding; changelog 5.0 binds it to Find in Files.
- Alt+Shift+3 documented for both Document Tabs and Directory Window.
- Number of column markers (10 manual vs 20 changelog) and FTP groups (10 manual vs 20 changelog); Set Column Marker dialog field count likewise.
- 'Notify end of file' (changelog) vs 'Wrap at the end of file' (manual) Find dialog label.
- 'Show full path in the title bar' page placement: Tools (5.6 changelog) vs Layout (current manual).
- Word-wrap vs column-selection compatibility (manual NOTE forbids; 5.0 changelog allows).
- Whether 5.x-changelog Edit-menu additions (Paste with Filter, Reverse Lines, Align Equal Signs, Join Lines with Spaces, Tabs to Spaces in Files, JSON Unescape, Undo/Redo to Last Save) still exist in 6.1 with same labels (changelog only evidence).
