# 附录 B · EditPlus 扩展生态与用户文件格式调研（事实表）

> 本附录是 05 兼容性与迁移的**事实底稿**：`.stx` / `.acp` / `.ctl` 文件格式指令、用户工具与参数宏、键击录制、项目、FTP、模板、设置存储、打印、拼写检查、许可与版本。
>
> 标记约定：**VERIFIED** = 官方手册/官网原文直接支撑；**UNCERTAIN** = 有真实样本或二级来源但官方未明文；**NOT FOUND** = 官方与可查来源均未找到。
> 来源分级：`[OFF]` 官网；`[MAN]` 手册镜像；`[SMP]` 官网真实样本文件；`[BIN]` 安装包内嵌文件名（仅读取文件名，未执行）；`[3RD]` 二级来源。
> 调研日期：2026-11-23。附录 A 为 973 个官网可下载用户文件包的清单（后续做兼容性回归样本的来源）。

---

# EditPlus 扩展生态与用户文件格式 — 权威事实调研（EditCraft 兼容性规格输入）

调研日期：2026-11-23。
标记约定：
- **VERIFIED** = 官方手册/官网原文直接支撑。
- **UNCERTAIN** = 有真实样本/二级来源，但官方文档未明文。
- **NOT FOUND** = 官方与可查来源均未找到；不做编造。

来源分级：
- `[OFF]` 官网 https://www.editplus.com/（files.html、faq.html、download.html、register.html、new.html、license.txt、features 页）
- `[MAN]` 官方手册镜像 https://documentation.help/EditPlus/（单页 .htm + 全量 500 页 PDF https://documentation.help/EditPlus/documentation.pdf；镜像站为第三方静态存档，内容为 EditPlus 官方帮助文档，标注为"官方内容/二级托管"）
- `[SMP]` 官网真实样本文件（https://www.editplus.com/files/*.zip，已下载解包于 `dl/samples/`）
- `[BIN]` 官方安装包数据层证据（epp610_0780_64bit.exe / payload.rar 内嵌文件名，仅读取文件名，未执行）
- `[3RD]` 二级来源（社区/搜索结果）

本地素材索引：
- 手册单页：`C:\Users\admin\AppData\Local\Temp\editcraft-research\crawl\manual\`
- 全量手册文本：`C:\Users\admin\AppData\Local\Temp\editcraft-research\dl\documentation.txt`（由 documentation.pdf 提取）
- 官网页面：`...\editcraft-research\raw\`、`...\dl\`（files.html、faq.html、download.html、register.html、new.txt 等）
- 用户文件包清单（本调研从官网三页提取的完整列表）：`...\dl\list_html.tsv`、`list_javacpp.tsv`、`list_others.tsv`、`list_colors.tsv`、`list_filter.tsv`
- 样本：`...\dl\samples\{php_stx_acp, html5_stx, css3_stx, css3_ctl, Markdown, dracula_for_editplus, jdk17_stx}\`

---

## 1. 语法文件 .STX 格式

来源：`[MAN] feature_syntax.htm`（https://documentation.help/EditPlus/feature_syntax.htm ，PDF 同文）；样本 `[SMP]`。

**VERIFIED**（手册原文逐条）：
- 语法文件是纯文本、扩展名 `.STX`；在 Preferences → Settings & Syntax 页为某文件类型指定路径。
- "The fastest way is to look into the sample .STX file such as JS.STX"。
- 所有语句以 `#` 开头；`;` 开头为注释行；若关键字本身以 `;` 开头需加转义前缀 `^`；关键字中含 `#` 写作 `^#`（此时 `#` 不得列入 #DELIMITER）。关键字组最多 **10 组**，每组以 `#KEYWORD=描述` 开始，下一行起为关键字列表（每行一个）。

手册给出的 C/C++ 头部示例（原文）：

```
#TITLE=C/C++
#DELIMITER=,()}[]-+*%/="'~!&|\<>?:;.
#QUOTATION1='
#QUOTATION2="
#CONTINUE_QUOTE=n
#CHECK_CLOSINGQUOTE=
#LINECOMMENT=//
#LINECOMMENT2=
#COMMENTON=/*
#COMMENTOFF=*/
#COMMENTON2=
#COMMENTOFF2=
#NESTED_COMMENT=
#ESCAPE=\
#CASE=y
#PREFIX1=
#PREFIX2=
#PREFIX3=
#PREFIX4=
#PREFIX5=
#SUFFIX1=
#SUFFIX2=
#SUFFIX3=
#SUFFIX4=
#SUFFIX5=
#HTML_EMBEDDED=
#SCRIPT_BEGIN=
#SCRIPT_END=
#HEREDOC=
#AUTOCASE=
#AUTOCOMPLETE_QUOTE=
#NUMBER_PATTERN=cpp
#SPECIAL_STX=cpp
```

指令含义（手册逐条，全部 **VERIFIED**）：

| 指令 | 含义（手册原文要点） |
|---|---|
| `#TITLE` | 语法文件标题；**必须位于第一行**，否则无法加载 |
| `#DELIMITER` | 关键字解析分隔符；空格与 Tab 默认即分隔符，无需列出 |
| `#QUOTATION1` | 引号 1，仅一个字符 |
| `#QUOTATION2` | 备用引号 2，仅一个字符 |
| `#CONTINUE_QUOTE` | 未闭合引号是否续到下一行；`y`/`n`，默认 `n` |
| `#CHECK_CLOSINGQUOTE` | `y` = 仅当存在闭合引号时才高亮字符串 |
| `#LINECOMMENT` | 行注释 1；前缀 `^!` 表示仅在行首生效 |
| `#LINECOMMENT2` | 行注释 2；同上 `^!` 规则 |
| `#COMMENTON` / `#COMMENTOFF` | 块注释开/关 |
| `#COMMENTON2` / `#COMMENTOFF2` | 块注释 2 开/关 |
| `#NESTED_COMMENT` | `y` = 允许嵌套块注释 |
| `#ESCAPE` | 转义字符，仅一个字符 |
| `#CASE` | 大小写敏感；`y`/`n`，默认 `n` |
| `#PREFIX1`–`#PREFIX5` | 关键字前缀字符（其后整词视为关键字） |
| `#SUFFIX1`–`#SUFFIX5` | 关键字后缀字符（其前整词视为关键字） |
| `#HTML_EMBEDDED` | `y` = HTML 内嵌脚本语言（如 PHP），参见 PHP.STX |
| `#SCRIPT_BEGIN` / `#SCRIPT_END` | 内嵌脚本开/关字符串；仅当 `#HTML_EMBEDDED=y` 有效 |
| `#HEREDOC` | Perl/PHP 的 heredoc 字符串，例 `#HEREDOC=<<EOF` |
| `#AUTOCASE` | `y` = 自动关键字大小写纠正 |
| `#AUTOCOMPLETE_QUOTE` | `y` = 允许引号内自动完成 |
| `#NUMBER_PATTERN` | 数字高亮模式：`cpp`(C/C++) / `pas`(Pascal) / `asm`(Assembly) / `css`(CSS) |
| `#SPECIAL_STX` | 特殊语法：`html`(HTML)、`cpp`(C/C++)、`perl`(Perl)；其它留空 |
| `#KEYWORD=描述` | 关键字组开始；最多 10 组 |

**UNCERTAIN**：
- `#SKIP_QUOTE=y`：官网下载的 `php_stx_acp/php.stx`（用户 Zubkov Andrey 修改版）头部使用了此指令，但手册/官网均未记载。见 `dl\samples\php_stx_acp\php.stx`。兼容实现需注意野样本中存在未文档化指令。

**NOT FOUND（任务清单中提到但官方格式中没有的）**：
- `#TAG`、`#TYPE`、`#DOCUMENT`、`#SPECIAL_STYLES`、`#COMMENT`、`#STRING` — 不是 EditPlus .STX 指令（500 页手册全文与 feature_syntax.htm 均无）。请勿纳入 EditCraft STX 兼容规格。

真实样本摘录（`[SMP]`）：
- `html5_stx\html5.stx`（ES-Computing 原版 + Zubkov 修改）：
  ```
  #TITLE=HTML
  ; HTML syntax file written by ES-Computing.
  ; This file is required for EditPlus to run correctly.
  #DELIMITER=<>/="'%,.(){}[]+*~&|;
  #SPECIAL_STX=html
  #KEYWORD=HTML Tags
  FONT
  B
  U
  ...
  ```
- `jdk17_stx\java.stx`：
  ```
  #TITLE=Java
  #DELIMITER=,(){}[]-+*%/\="'~!&|<>?:;.
  #QUOTATION1='
  #QUOTATION2="
  #CONTINUE_QUOTE=n
  #LINECOMMENT=//
  #COMMENTON=/*
  #COMMENTOFF=*/
  #ESCAPE=\
  #CASE=y
  #PREFIX1=@
  #NUMBER_PATTERN=cpp
  #KEYWORD=Reserved words
  ;Literals
  true
  ...
  ```
- `php_stx_acp\php.stx` 含 `#CONTINUE_QUOTE=y`、`#LINECOMMENT2=#`、`#PREFIX3=$`、`#HTML_EMBEDDED=y`、`#SCRIPT_BEGIN=<?`、`#SCRIPT_END=?>`、`#HEREDOC=<<<EOF`、`#NUMBER_PATTERN=cpp`。

官方安装包内置 .STX（`[BIN]` epp610_0780_64bit.exe / payload.rar 文件名）：`CPP.STX`、`HTML.STX`、`JAVA.STX`、`JS.STX`、`PERL.STX`、`PHP.STX`、`VB.STX`、`XML.STX`、`css.stx`、`jsp.stx`、`md.stx`、`python.stx`、`ruby.stx`、`sql.stx`、`cs.stx`。

### files.html 可下载语法包（官网 User Files 页，`[OFF]`）

files.html 分类与数量（2026-11-23 现状）：
- HTML, ASP, PHP, Perl, VBScript, JavaScript, CSS, XML, XSLT, XSLT2, XML Schema, WML：**192** 项
- C/C++, Java, JSP, C#, .NET, SQL, Pascal, Python, Assembly, Basic：**198** 项
- Other syntax files：**577** 项
- Color settings：**6** 项
- Text filters：**0** 项（列表为空）

全部 973 个包的名称/作者/日期见文末附录 A（提取自官网 html.html / javacpp.html / others.html / colors.html，原始 TSV 在 `dl/list_*.tsv`）。提交渠道：`submit@editplus.com`（VERIFIED，files.html 与手册同文）。

---

## 2. 自动完成 .ACP 格式

来源：`[MAN] feature_complete.htm`（https://documentation.help/EditPlus/feature_complete.htm）；样本 `[SMP]`。

**VERIFIED**：
- 纯文本，扩展名 `.ACP`；在 Settings & Syntax 页指定。默认支持 Perl 与 C/C++。
- 头部指令（均以 `#` 开头）：
  - `#TITLE` — 自动完成文件标题。
  - `#CASE` — 大小写敏感 `y`/`n`，默认 `n`。
- 注释行以 `;` 开头；以 `;` 开头的片段需转义前缀 `^`。
- 条目语法（与 Cliptext 库同格式）：每个片段以 `#T=title` 开始（title 是要展开的缩写；**title 中不允许出现分隔符**），随后是文本体（可多行）。可选 Hot Spot 用 `^!` 标记（展开后光标位置）；`^` 是转义字符（字面 `^` 写 `^^`；字面 `#` 写 `^#`）。最后一行可放单独 `#` 表示片段结束。
- 手册示例：
  ```
  #T=if
  if (^!)
  }
  #
  ```
- 触发：输入缩写后按 Space 展开；按住 **Shift 或 Windows 键** 按 Space 可临时抑制。
- **光标位置标记**：官方只文档化了 `^!`（Hot Spot）。任务清单中的 `^#` 作为"光标标记" **NOT FOUND**（`^#` 仅是转义的 `#`）。

真实样本（`[SMP] php_stx_acp\php.acp`）：
```
#TITLE=PHP/PHPDoc
#CASE=y

#T=if
if(^!){
	
}
#T=else
else{
	^!
}
#T=for
for(^!; ; ){
	
}
```

官方安装包内置 .ACP（`[BIN]`）：`CPP.ACP`、`JAVA.ACP`、`PERL.ACP`、`HTMLBAR.ACP`（HTML 工具栏用）、`XHTMLBAR.ACP`、`cs.acp`、`html.acp`、`php.acp`、`ruby.acp`。版本史：5.7 "Adds a default php.acp file"；3.80 "Auto completion now allows delimiter in word"；1.x 起默认 C/C++、Perl。

相关行为（`[MAN]`）：与 Cliptext 同格式，故 Cliptext 的 `^@`（当前日期）、`^%`（十六进制，如 `^%41`→`A`）在 ACP 中同样适用（见 §3）。

---

## 3. 剪辑文本 .CTL 格式与 Clips 窗口

来源：`[MAN]` "Edit command (Cliptext Combo Box popup menu)"（documentation.pdf；本地镜像 cliptext_combopopup.htm）、IDW_CLIPTEXT.htm、cliptext_listpopup.htm；样本 `[SMP] css3_ctl\css3.ctl`。

**VERIFIED**（头部指令）：
```
#TITLE=HTML 3.2
#INFO
EditPlus Cliptext Library v1.0
Written by ES-Computing.
#SORT=y
```
- `#TITLE` — 库标题，**必须在第一行**（否则无法加载）；显示在 Clips 窗口组合框。
- `#INFO` — 库信息（作者/日期等），可多行。
- `#SORT` — 列表是否排序显示，`y`/`n`。
- 注释行以 `;` 开头（与 stx/acp 一致，由 feature_* 系列同文推断——**见 §3 末 UNCERTAIN 注**）。

**VERIFIED**（条目）：
- 每条以 `#T=title` 开始，随后多行文本体；可选 `^!` Hot Spot；`^^` 为字面 `^`；`^#` 为字面 `#`；末行可放单独 `#` 结束片段。
- **仅标题条目**：只有 `#T=title` 行无文本体时，插入标题本身，如 `#T=font-family:`。
- 特殊宏：`^@` 插入当前日期；`^%` 插入十六进制码（`^%41` → `A`）。
- 手册条目示例：
  ```
  #T=BODY
  <BODY>
  ^!
  </BODY>
  #
  ```

真实样本（`[SMP] css3.ctl`）：
```
#TITLE=Style Sheet (CSS3)
#INFO
Cliptext Library for CSS3 written by Anurak Changram
This file is provided as a sample Cliptext library of EditPlus.
#SORT=y

#T=animation:
#T=-moz-animation:
...
```

官方安装包内置 .CTL（`[BIN]`）：`ANSI.CTL`、`CONTROL.CTL`、`CSS2.CTL`、`HTML4.CTL`、`HTML5.CTL`、`XHTML.CTL`。

**UNCERTAIN**：`.ctl` 注释行规则（手册 §cliptext 未明写 `;` 注释，仅 stx/acp 明写；样本未见注释行）。建议按 stx/acp 同规则对待并标注低置信。

Clips 窗口行为（`[MAN] IDW_CLIPTEXT.htm` 等，**VERIFIED**）：
- 位于屏幕左侧；View → Cliptext Window 切换（快捷键 Alt+Shift+1）。
- 双击条目插入当前文档；或拖放进文档；插入时若文档有选区，含 `^!` 的片段会包住选区（手册示例：`<TITLE>^!<TITLE>` + 选区 "Document Title" → `<TITLE>Document Title<TITLE>`）。
- 列表框右键菜单：Insert / Insert as New（4.2 新增）/ Edit / Add / Remove / Sort / Reload / Float / Hide / Location（Document Tabs、Side Panel 选项）。
- 组合框右键菜单：New（新建库，自动追加 `.CTL` 扩展名）、Edit（把当前 .CTL 装入编辑器直接编辑）、Save。
- 排序模式下不能拖动移动条目；Add/Edit 通过对话框编辑 Title 与 Text body。
- 添加自定义 .ctl：复制到 Syntax Directory 后重启（`[OFF] faq.html`）。
- 5.0 起允许一条片段含**多个 Hot Spot**（"Allows multiple hotspots in cliptext"）。

---

## 4. 函数列表（Function List）

来源：`[MAN]` HIDD_FILE_SETTING.htm、Function Pattern dialog box（documentation.pdf）、menu_view.htm；版本史 `[OFF] new.txt`。

**VERIFIED**：
- 配置入口：Preferences → Settings & Syntax → **Func Pattern** 按钮（按文件类型），打开 **Function Pattern dialog box**：
  - *Function pattern regular expression*：函数模式正则；
  - *Default*：恢复默认值；
  - *Partial display*：列表只显示行的一部分而非整行。
- 输出/显示窗口：View → Function List（快捷键 Shift+F11）；3.60 起可作为 Side Panel 的一个标签页。
- 编辑正则可用的正则语法与 Find/Replace 相同（见 §5 输出解析前的正则表：`\t \n . | [] [^] * + ? ^ $ () \`，标记表达式 `()` 用 `\0 \1 \2…` 或 `$1 $2…` 引用）。
- 4.0（2015-07-08）"Supports different fonts for each file types ('Preferences'->'Settings & syntax')"（同页另有字体设置；与本节相关的是每类型设置模型）。

版本要点（`[OFF] new.txt`，**VERIFIED** 原文）：
- 3.51：Function List 支持 Pattern 1 和 Pattern 2 复选框；列表增加 Find 输入框。
- 3.60：Function List 可停靠为 Side Panel 标签；"Default PHP function pattern now includes 'final' keyword"（证明各语言有内置默认模式）。
- 3.80：Function Pattern 对话框增加 **'Display pattern' option**。
- 5.0：'Retain Filter Text' 菜单选项。
- 3.80/4.1 修复：列表 Find 框剪贴板快捷键、重载文件后列表未更新。

**UNCERTAIN**：各文件类型的默认正则表达式文本（官方从未公开逐类型的默认模式字符串；仅可从程序 UI 读出）。
**NOT FOUND**：函数模式正则在 INI 中的键名。

---

## 5. 用户工具（User Tools）

来源：`[MAN]` User Tools page（documentation.pdf 1560-1658 行）、Argument Macros（4177-4200 行）、Output Pattern dialog box（4202-4216 行）、FAQ `[OFF]`、feature_tools.htm。

**VERIFIED**（结构）：
- Preferences → User Tools 页；**10 个工具组 × 每组最多 20 个工具**；Auto Run Tool Group 在文档打开/保存时自动运行，不出现在菜单。
- 控件：Group Name（组名）、Add（可加 Program / Help file `*.hlp` / HTML help `*.chm` / keystroke recording file）、Remove、Up/Down、Icon（自定义工具栏图标）。
- 字段：
  - **Menu text** — 菜单显示文本
  - **Command** — 可执行文件全名、帮助文件或按键录制文件
  - **Argument** — 传参；帮助文件/录制文件类型时不可用；可插入参数宏
  - **Initial directory** — 初始目录；同上不可用情形
  - **Action**：
    - *Capture output* — 仅控制台程序；输出进 Output 窗口（错误行双击定位）；开启后 Output 窗口不接受键盘输入
    - *Run as text filter* — 选区/整文档经 Standard Input 传入，输出经 Standard Output 返回；输出用途可选 **Replace / Insert / Output Window / Copy Result**
    - *Run Hidden* — 隐藏窗口运行
    - *Close window when exit* — 完成后关闭窗口（控制台；与 Capture output 互斥）
  - **Output Pattern** 按钮 — Output Pattern 对话框
  - **Save** — 运行前保存全部打开文件或仅当前文件
- 运行入口：Tools 菜单底部、User Toolbar、快捷键 **Ctrl+0–9**；工具组切换 Tools → User Tool Groups；Enable Auto Run Groups（3.10+）。

**VERIFIED**（Argument Macros 完整清单，手册 "Argument Macros" 表逐行）：

| 宏 | 说明 |
|---|---|
| `$(FilePath)` | 当前文档完整路径文件名 |
| `$(FileDir)` | 当前文档目录（不含文件名） |
| `$(DirWin)` | Directory 窗口当前显示的目录名 |
| `$(FileName)` | 不含路径的文件名 |
| `$(FileNameNoExt)` | 不含路径与扩展名的文件名 |
| `$(FileExt)` | 当前文档扩展名 |
| `$(FilePathNoDrv)` | 含路径文件名，去掉盘符 |
| `$(FileDirNoDrv)` | 目录全路径，去掉盘符 |
| `$(ProjectName)` | 当前项目名 |
| `$(AppDir)` | EditPlus 程序目录 |
| `$(CurLine)` | 光标行号 |
| `$(CurCol)` | 光标列号 |
| `$(CurSel)` | 选中文本 |
| `$(CurWord)` | 当前词 |
| `$(CurLineText)` | 当前行文本 |
| `$(Copy)` | 把选中文本复制到剪贴板 |
| `$(Prompt)` | 弹对话框输入自定义参数 |
| `$(WindowList)` | 弹 Window List 对话框选择文件名 |
| `$(Unicode)` | 标准 I/O 用 Unicode 编码 |
| `$(UTF8)` | 标准 I/O 用 UTF-8 |
| `$(Ansi)` | 标准 I/O 用系统默认 Windows 代码页 |

历史宏：`$(UTF8Stdin)`（3.50，"argument macro to support UTF-8 standard input for text filters"）。

**VERIFIED**（Output Pattern 对话框）：
- *Use default output pattern* — 默认模式支持 Microsoft 编译器、Java/GCC、Perl、Borland(旧) 及兼容输出；
- *Regular expression* — 自定义输出解析正则（下拉有现成模板）；
- *Regular expression tags* — 用标记表达式指定文件名、行号、列号。
- Output 窗口双击错误行 → 加载文件并定位光标；弹菜单：Open All / Open Next / Open Prev / Clear / Stop / Tab Size / Keyboard Input / Copy Line / Copy All / Paste / Remove Line / Float / Hide（output_popup.htm）。

FAQ 官方示例（`[OFF] faq.html`）：Java Compiler：Command `c:\java\bin\javac.exe`、Argument `"$(FilePath)"`、Initial directory `$(FileDir)`、Capture output ON；运行类：Argument `$(FileNameNoExt)`；WinDiff 比较用 `$(WindowList)`。

版本要点：3.60 Open/Save Filter 工具组；3.60 'Apply to' for Auto Run groups；5.1 'Run as Text Filter (Browser)'；5.4 'Pre-run' 选项、'Capture output (new document)' 动作。

---

## 6. 宏（.mac）与"脚本"

来源：`[MAN]` Tools menu / Record 命令组（documentation.pdf 3495-3541 行）、menu_tools.htm；`[OFF] new.txt`、download.html。

**VERIFIED**：
- 命令（Tools → Record）：Record Keystrokes（开始/停止）、Export Recording（存为外部文件）、Import Recording（载入）、Playback Recording（播放）、Playback Multiple（多次播放；3.10 起 'Stop at the end of file' 选项）、Playback Recording 快捷键 **Alt+1–Alt+0**；6.1 新增 'View Recording' 菜单命令。
- 格式：**"Keystroke recording files have *.mac extension."**（手册原文）。录制文件可直接作为 User Tool 的 Command（见 §5），从而挂到菜单/工具栏/快捷键。
- 5.1 起可录制 'Fill Selection'；5.0 起可录制文件打开命令；3.80 起 Record 支持 Window→Next/Previous/Last Visited；6.1 修复带窗口切换的录制问题。

**NOT FOUND**：.mac 文件内部格式（官方与社区均无格式文档）。EditCraft 若要兼容只能做"录制-回放"语义对齐，或按字节级黑盒复刻（不建议承诺）。

**脚本（.jsee/.vbee / Windows Script Host）— 任务前提需要纠正**：
- **NOT FOUND**：EditPlus 官方手册（500 页 PDF 全文检索）**没有任何内置脚本引擎/scripting 页面**；官网与版本史亦无。`.jsee` / `.vbee` 实为 **EmEditor** 宏文件扩展名（JavaScript EmEditor / VBScript EmEditor），与 EditPlus 无关（`[3RD]`，多个来源交叉）。
- EditPlus 的自动化 = 按键宏（.mac）+ 用户工具（可在 Command 里跑 `wscript.exe //... script.vbs` 等 WSH 解释器，输出经 Capture output 回收）。这是"外部运行"，不是对象模型。官方不提供编辑器 COM/脚本对象模型文档（**NOT FOUND**）。

---

## 7. 项目（Project）

来源：`[MAN]` menu_project.htm、Project dialog box、Project INI File command（documentation.pdf）、commandline_option.htm；`[OFF] new.txt`。

**VERIFIED**（Project 菜单全表，menu_project.htm）：

| 命令 | 说明 |
|---|---|
| Select Project | 选择当前项目 |
| Manage Project > Add to Project | 把当前文档加入项目 |
| Manage Project > Remove from Project | 移出当前文档 |
| Manage Project > Add All to Project | 全部打开文档加入 |
| Manage Project > Load Project | 加载当前项目全部文件 |
| Manage Project > Close Project | 关闭项目全部文件 |
| Manage Project > Next Project / Prev Project | 下一个/上一个项目 |
| Manage Project > Project INI File | 选择存储项目的 INI 文件 |
| Manage Project > INI File Description | 修改当前项目 INI 的描述文本 |
| Edit Projects | 配置项目设置（Project 对话框） |
| Project File | 从当前项目加载文件 |

**VERIFIED**（存储方式）：
- **无 .prj 格式**：项目默认存于 **INI 文件目录下的 `project_u.ini`**；"Project INI File" 命令可改用其它 INI；最多支持 **20 个 Project INI 文件**（3.60）。命令行 `-pi project_ini` 指定替代配置；`-pr project` 选项目；`-pl`（5.1）选项目并加载全部文件。
- 项目内文件路径允许环境变量（3.60）。

**VERIFIED**（Project 对话框字段）：Projects 列表；Add Project / Remove / Rename / Up / Down（默认项目不可删/移）；Add File / Add Dir（选目录=打开时开全目录文件）；Remove(File)/Up(File)/Down(File)/Open/Sort；**User tools**（项目关联用户工具组，选中项目自动切组）、**Ctags**（关联 ctags 类别）、**FTP account**（关联 FTP 账户）、**Base directory**（配合参数宏 `$(ProjectDir)`；5.1 起修改会同步更新既有文件路径）、**Files per column**（项目菜单分列）、**Directory name**（菜单中显示目录层级）、**Show project name on the title bar**、**Load files when project is selected**；5.1 增 **Copy Project** 按钮。
- 5.5：文档标签上的项目图标右键显示项目列表。

**NOT FOUND**：`project_u.ini` 内部键名结构（官方未公开）。

---

## 8. FTP / FTPS / SFTP

来源：`[MAN]` menu_file.htm、FTP Settings dialog box、Advanced FTP Settings dialog box、Upload Multiple dialog box、Open/Save As Remote File dialog box（documentation.pdf 4369-4465 行附近）；feature_internet.htm；`[OFF] new.txt`。

**VERIFIED**（命令，File → FTP 子菜单）：
- **FTP Upload**（Ctrl+Shift+S；上传本地文件；5.4 起也支持"上传远程文件"）、**Upload All**（Upload Multiple 对话框并加入所有打开文件）、**Open Remote**（直接编辑远端；Save 直接写回服务器）、**Save As Remote**（存为远端并继续直接编辑）、**FTP Settings**（FTP Accounts 对话框）、**Disconnect**（关闭全部 FTP 连接）。
- File → Git/SVN 子菜单（TortoiseSVN/TortoiseGit 或 5.4 起命令行 Git）：Update / Commit / Show Log / Diff / Checkout / Compare Files / Update Dir / Commit Dir / Show Log Dir / Use TortoiseGit / Use TortoiseSVN。

**VERIFIED**（FTP Settings / FTP Accounts 对话框字段）：
- **FTP Groups**：组合框，10 组（4.1 起最多 20 组）；账户 Add / Remove / Up / Down / Sort / Copy / Move（跨组复制/移动）。
- 账户字段：**Description、FTP server、Username、Password、Subdirectory**（留空用默认 FTP 目录）、**Advanced Options**（打开 Advanced FTP Settings）。
- 账户级选项：**Check file modification when saving**（保存时检测远端文件被他改）、**Disconnect automatically**（操作后断开）、**Force displaying hidden files**（UNIX LIST -la）、**Allow duplicated accounts**（允许同服务器+用户名多账户；启用后使用 2.xx 旧路径格式 `ftp(account):/directory` 而非新格式 `userid@server:/directory`）、**Cache directory content**（3.10；缓存目录列表，需手动刷新）、**Upload to a temp file then rename**（防上传中断丢数据）。

**VERIFIED**（Advanced FTP Settings 对话框）：**Encryption**（sftp：3des 或 aes128-cbc；以及 FTPS）、**Port**、**Default FTP port**、**Use Pageant**（Pageant 私钥代理）、**Try 'keyboard-interactive' authentication**、**Passive FTP mode**、**Use UTF-8 file names**、**Use STAT instead of LIST**、**Do not follow symbolic links**、**Keep local copy**（远端文件保留本地副本目录）、**Send PWD after each interval**（保活，0=禁用）、**Server type**（Automatic 自动探测；不可与 'Use Win32 Internet Functions' 同用）、**Transfer type**（ASCII 自动转 CR/LF / Binary）、**Firewall settings**。

**VERIFIED**（Upload Multiple 对话框）：Files to upload 列表、FTP account、Groups、Subdirectory、Restore last directory、Base local directory + Use base local directory option（本地子目录映射到远端子目录）、Transfer type、Close dialog box after transfer、Upload/Add/Remove/Settings；3.10 起 'Always binary type for gif, jpg, png files' 选项（Upload 对话框）。

**VERIFIED**（Open/Save As Remote File 对话框）：File list、Groups、FTP Account、Connect、Setting、File name、File of type、Encoding（含 Configure Encodings 对话框扩展代码页）、Open/Save、Close dialog box after transfer。5.2 起该对话框无阻塞模式（modeless）；5.1 起 Open/Save Remote 与 FTP Upload 非阻塞。

**VERIFIED**（协议演进，`[OFF] new.txt`）：FTPS(FTP over TLS) 3.60；FTPS TLS 1.1/1.2 4.3；sftp AES 3.60、aes128-ctr 4.1、aes256-ctr 5.1、SHA-256 3.80、curve25519-sha256 5.7、rsa-sha2-256 主机密钥 5.6、ecdsa-sha2-nistp256 6.0、diffie-hellman-group14-sha256 5.4；FTP HTTP 代理 4.1；SOCKS5 代理（带用户名/密码）4.1；IPv6 5.4 修复；'Use Pageant' 多密钥修复 6.1。

**UNCERTAIN（FTP 日志）**：
- 版本史 3.80/6.0 提到 **'Show FTP Log' option** 的存在与崩溃修复，但手册未描述该选项位置与日志窗口形态；Output 窗口官方仅记载承载用户工具输出与 Find in Files 结果。EditCraft 的 "Output 窗口 FTP 日志" 应按 "存在 Show FTP Log 选项（细节不详）" 处理。

---

## 9. 文档模板（Templates）

来源：`[MAN]` feature_template.htm、Templates page (Preferences)（documentation.pdf 1764-1798 行）、menu_file.htm；`[BIN]` 安装包字符串；`[OFF] new.txt`。

**VERIFIED**：
- 模板=纯文本文件；可选 `^!` Hot Spot（插入后光标落点）；File → New → Document Template 菜单；**最多 20 个用户模板**；默认提供 HTML、C/C++、Perl、Java 简单模板。
- Templates 页（Preferences）：Templates 列表、Add / Remove / **Reset Default** / Up / Down；**Menu text**（菜单显示描述）；**File path**（模板文件路径）；**Open**（把当前模板载入编辑器）。
- General 页 'Use XHTML tags' 会影响模板与 HTML 工具栏输出的标签形式；'New HTML Page' 自 3.60 生成 HTML 5 + UTF-8 文档。
- 模板路径在 Project/命令行层无特殊开关；File → New → Configure Templates 打开同页。

**UNCERTAIN**：
- 任务所述 `template.tpl`：官方未规定模板扩展名（Templates 页只有自由 File path）；安装包 payload **不含任何 .tpl 文件**；EXE 资源字符串含 `template.html`、`TEMPLATE.CPP`、`TEMPLATE.PL`、`template.javaclass`、`templatex.html`（默认模板内嵌于 editplus.exe，`[BIN]`）。社区/搜索摘要常称默认模板为 `html.tpl` 等，与安装包证据不符，**按 UNCERTAIN 处理**。

**NOT FOUND**：模板文件内的日期变量/宏。官方模板机制只文档化了 `^!`；Date/Time 宏 `$(d) $(dd) $(ddd) $(dddd) $(M) $(MM) $(MMM) $(MMMM) $(y) $(yy) $(yyyy) $(gg) $(h) $(hh) $(H) $(HH) $(m) $(mm) $(s) $(ss) $(t) $(tt)`（大小写敏感）属于 **Edit → Customize Date/Time 对话框**（插入日期时间命令的格式定制），不是模板变量。Cliptext 的 `^@`（当前日期）也仅文档化于 Cliptext 库。

---

## 10. 设置存储（INI 体系与目录约定）

来源：`[MAN]` Set Directories command/dialog（documentation.pdf 3425-3448、4838-4848 行）、commandline_option.htm、General page；`[OFF] faq.html`；`[SMP]` 颜色主题样本；`[3RD]` 社区（默认位置）。

**VERIFIED**：
- Tools → **Set Directories** 打开 Set Directories 对话框，两个字段：
  - **INI file directory** — 程序存放 `*.ini`（设置）文件与其它设置的目录；
  - **Syntax directory** — 存放语法文件 `*.stx`、自动完成 `*.acp`、剪辑文本 `*.ctl` 和模板的目录。
- FAQ：升级丢设置时用 Tools→Set Directories 指回旧 `*.ini` 目录（`[OFF]`）。
- 命令行：`-i directory` 指定 INI 目录；`-s directory` 指定语法目录；`-wd directory` 指定工作区保存目录；`-w` 不加载已保存工作区。
- **哪些内容在 INI、哪些在独立文件**（手册可证）：
  - INI 目录：主设置 `*.ini`（含 editplus.ini）、项目 `project_u.ini`（可多至 20 个项目 INI）、Export/Import Workspace 的 INI、Keyboard 页 Save As/Load 的快捷键文件（外部文件）。
  - 语法目录：`*.stx`、`*.acp`、`*.ctl`、模板文件；3.70 起支持 **MyFiles 子目录**，自定义文件放此处可"supersede"同名默认文件（覆盖官方默认文件的官方机制）。
  - 一般选项与颜色存在 INI（颜色主题分发物即 INI 片段，见下）；Document→Word Wrap 这类临时设置"不会存入 INI"（手册 Word Wrap 命令原文）。
- General 页选项清单（部分）：Combo Box history、Word delimiters（可被语法文件 `#DELIMITER` 覆盖）、Reload working files on startup、Reload unsaved buffers、Restore window state of recent files（50 个）、Allow multiple instances、Use XHTML tags、Close HTML tag automatically、Turn off sounds、File Open dialog restores previous directory、HOME key goes to first non-space character、Create new document on startup、Use EditPlus in Internet Explorer、Add EditPlus to right mouse button（注册 shell 扩展）。
- 程序目录数据文件：`codepage.txt`（代码页标识/语言对照）、`entities_u.txt`、Emmet 的 `snippets.json`（`[BIN]`；Emmet 于 3.51 引入，'Zen Coding'→'Use Emmet'）。

**UNCERTAIN**：
- INI 目录的**默认值**：官方手册未写明默认路径。社区证据（`[3RD]`，Narkive/Yahoo 群档及多篇资料）：默认为**程序安装目录（editplus.exe 旁）**，不写 `%APPDATA%`；新版另有 Reinitialize Configuration 迁移机制（来源弱，建议 EditCraft 用"可配置 + 默认旁挂 EXE"并实测 6.x 安装包）。
- `editplus.ini` 内部节/键结构：**NOT FOUND**（官方从不发布 INI 格式）。可观察到的片段：颜色主题文件为 **UTF-16 LE 编码 INI**，节如 `[Colors\Text]`、`[Colors\Embedded script]`、`[Colors\Active line]`、`[Colors\Text selection]`、`[Colors\Line number]`、`[Colors\Ruler]`、`[Colors\Output window]`，键 `Foreground=<int>`、`Background=<int>`、`Default=0|1`（`[SMP] dracula_for_editplus\dracula_for_editplus.ini`）。
- 双击文件打开时会在被编辑文件目录生成新 editplus.ini 的历史行为（`[3RD]` 社区报告）——与 `-i` 默认解析有关，需实测。

---

## 11. 打印

来源：`[MAN]` Print page (Preferences)（documentation.pdf 4369-4394 行）、Header/Footer Macros（5001-5020 行）、menu_file.htm。

**VERIFIED**（Print 页选项）：**Margins**（页边距）、**Draw margin in preview**、**Header and footer**（文本+宏）、**Beginning page number**、**Draw separating line**（正文与页眉/脚之间画线）、**Ignore header/footer**、**Default**（恢复默认页眉脚）、**Ignore text color**（黑白打印）、**Always apply word wrap**、**Hide line numbers**、**Printer Setup**（打印设置对话框）。
命令：Print（Ctrl+P）、Print Preview、Print Setup、Print Direct、Print All。

**VERIFIED**（Header/Footer 宏，手册全表）：

| 宏 | 说明 |
|---|---|
| `&f` | 当前文件名（不含路径） |
| `&F` | 当前文件名含完整路径 |
| `&p` | 当前页码 |
| `&P` | 总页数 |
| `&d` | 当前日期 |
| `&t` | 当前时间 |
| `&s` | 文件时间戳 |
| `&C` | 其后文本居中（未指定对齐时的默认） |
| `&L` | 其后文本左对齐 |
| `&R` | 其后文本右对齐 |

---

## 12. 拼写检查

来源：`[MAN]` Spell Checker page、Spell Checker dialog box（documentation.pdf 4117-4148、4898-4928 行）、feature_other.htm；`[OFF] download.html`。

**VERIFIED**：
- 内置拼写检查器；**"Currently, only English dictionary is supported."**（feature_other.htm）
- Spell Checker 页（Preferences）选项：**Ignore URLs and E-mail addresses**、**Ignore all-caps words**、**Ignore mixed case**、**Skip HTML tags**、**Check the Latin alphabet only**（ISO 8859-1）、**Use system Spell Checker API**（Windows 8+ 用系统拼写检查，3.60 引入）、**Language 1 / Language 2**（选择字典）。
- Spell Checker 对话框（Tools → Spell Check）：Not found / Change to / Suggestions / Replace / Replace All / Ignore / Ignore All / **Add**（加入用户字典；用户字典位置在 Spell Checker 页指定）/ **Add uncap**（忽略大小写加入）/ Options。
- 字典分发（`[OFF] download.html`）：官网提供独立下载 **"Spell Checker for EditPlus"**：US English Spell Checker (0.3 MB, `ftp.php?n=ssce-us.exe`)、UK English Spell Checker (0.3 MB, `ftp.php?n=ssce-uk.exe`)。文件名前缀 `ssce` 表明引擎系 Sentry Spell Checker Engine（Wintertree）系（**UNCERTAIN**，官网未明写引擎名）。
- 3.80 修复："Spell checker language option could not be saved in 64-bit version"。

---

## 13. 许可与版本（当前）

来源：`[OFF]` download.html、register.html、license.txt、new.html（均在本地 raw/dl）。

**VERIFIED**：
- 当前版本：**EditPlus 6.1**（64-bit 与 64-bit ARM；文件 `epp610_0780_64bit.exe`，build 字样 0780）。new.html 头部："Version 6.1 (2025-11-24)"。下载页另提供版本 5 与版本 4 下载、最新 bug patch。
- 支持系统：**Windows 10/11**（download.html "Supported Operating Systems"；另有 Microsoft Store 入口）。
- 分发方式：Shareware，**30 天**评估期；license.txt（EditPlus Version 6 License Agreement）要点：AS-IS 无任何担保；评估版可自由原样分发且不得收费；一份许可=单人多机或单机多人（二选一，不可同时）；网络使用需覆盖全部工作站的许可。
- 价格（register.html，EditPlus Version 6）：1-user **US $35**；5-user $150($30/each)；10-user $230($23)；20-user $420($21)；30-user $510($17)；50-user $700($14)；100-user $900($9)。联系 sales@editplus.com。
- 注册用户权益：永久使用权；个人 username/regcode 解锁；**免费小版本升级与 bug patch（如 6.0→6.1）；下一大版本一次免费升级（如 6.xx→7.xx）；邮件技术支持**。

---

## 14. 版本史中与格式/工具生态相关的要点

来源：`[OFF] new.txt`（https://www.editplus.com/new.html 文本版，覆盖 3.10(2008-12-03)→6.1(2025-11-24)；更早仅列版本日期：1.00 1998-03-20 … 3.01 2008-04-14）。

格式/生态直接相关（原文摘录，按版本）：
- **6.1 (2025-11-24)**：Adds 'View Recording' menu command ('Tools'->'Record')；sftp Pageant / keyboard-interactive 修复；'Select Word All' 命令；'File Type Multiple' 命令。
- **6.0 (2024-06-17)**：sftp ecdsa-sha2-nistp256；Output Window 关闭按钮；Playback Recording 屏幕刷新延迟到播放结束；ctags 'Go to Definition' 修复；Windows 11 右键菜单项。
- **5.7 (2023-01-30)**：sftp curve25519-sha256；**Updates emmet snippets.json**；**Updates Markdown syntax file (md.stx)**；**Adds a default php.acp file**；**Updates css.stx (Flexbox)**。
- **5.6 (2022-06-27)**：Windows 10/11 暗色模式（Colors→Follow system dark mode）；sftp rsa-sha2-256；'Show full path in the title bar' (Tools 页)。
- **5.5 (2021-08-11)**：文档标签项目图标右键=项目列表；'Run new instance when opening from command line' (General)。
- **5.4 (2021-03-17)**：Git 命令行可替代 TortoiseGit；目录窗口 Git 子菜单；**'Pre-run' option for user tools**；**'FTP Upload' 支持上传远程文件**；目录窗口上传目录；**'Capture output (new document)' action for user tools**；Find in Files Folders 支持环境变量；php.stx 更新。
- **5.3 (2020-01-08)**：见 new.txt 189-213 行（功能多为 UI 类）。
- **5.2 (2019-05-07)**：ARM 原生版；Open/Save Remote 对话框 modeless；'Insert matching tag automatically when typing >'；Sort 对话框 'Sort all open files'。
- **5.1 (2018-11-05)**：非阻塞 Open/Save Remote 与 FTP Upload；sftp aes256-ctr；**'Run as Text Filter (Browser)' 用户工具动作**；文件类型 'First line of file' 检测支持正则；**项目 Base directory 修改同步文件路径**；**`-pl` 命令行（选项目并加载全部文件）**；**'Copy Project' 按钮**；默认 SQL 语法高亮；JavaScript 模板字符串高亮；cpp.stx 补 C++11 关键字。
- **5.0 (2018-03-26)**：**cliptext 多 Hot Spot**；Function List 'Retain Filter Text'；录制可录文件打开命令；FTP 上传失败重试消息框；HTML 工具栏更新为 HTML5 元素。
- **4.3 (2017-05-12)**：**Updates Emmet integration**；FTPS TLS 1.1/1.2；HTTP 代理支持用户名密码；每文件类型默认编码；Browser Zoom。
- **4.2 (2017-01-05)**：**'Insert as New' command for Cliptext Window**；列标记增至 20。
- **4.1 (2016-08-02)**：sftp aes128-ctr；**FTP HTTP 代理**；**FTP SOCKS5 代理（用户名/密码）**；JSON Beautifier / HTML Tidy / URL Encode-Decode 命令；**FTP 组上限提高到 20**。
- **4.0 (2015-07-08)**：列选择键盘输入；'Reload unsaved buffers'；'Auto Indent on Paste'；Base64 Encode/Decode；'Insert spaces instead of tab' 不同空格数。
- **3.80 (2015-02-24)**：每文件类型不同字体（Settings & syntax）；**Function Pattern 对话框 'Display pattern' 选项**；**自动完成允许词中含分隔符**；**语法文件新增 `#CHECK_CLOSINGQUOTE=`**；Mac OS 9 文件格式恢复支持；可调整 Modify Cliptext Item 对话框。
- **3.70 (2014-03-27)**：**Markdown 语法高亮与浏览器预览**；原生 64 位；**MyFiles 子目录：自定义语法文件可取代默认文件**。
- **3.60 (2013-12-11)**：**Function List 作为 Side Panel 标签**；**FTPS (FTP over TLS)**；**Windows 8 Spell Checking API**；正则增强；sftp AES；**`$(Unicode) $(Ansi) $(UTF8)` 参数宏**；**Open/Save Filter 用户工具组**；**Auto Run 组 'Apply to' 选项**；**最多 20 个 Project INI 文件**；**'INI File Description' 命令**；**项目文件路径允许环境变量**。
- **3.51 (2013-03-12)**：**Emmet（'Zen Coding'→'Use Emmet'）**；Function List Find 输入框；**Function List Pattern 1/2 复选框**；Output 窗口 'Keyboard Input'；Output 行长上限 20000。
- **3.50 (2012-11-01)**：目录窗口 FTP 文件 'Copy to Local'；**`$(UTF8Stdin)` 宏**；Function List 支持…（见 new.txt 642-678 行）；FTP 'Upload to a temp file then rename' 相关修复。
- **3.41/3.40 (2012)**：TortoiseSVN 集成命令组；Emmet 前身 Zen Coding 相关项见 3.51。
- **3.30 (2011-04-19)**：代码折叠（Code Folding）等（new.txt 798-838 行）。
- **3.20 (2010-08-03)** / **3.21**：见 839-923 行。
- **3.12/3.11 (2009)**：见 924-975 行。
- **3.10 (2008-12-03)**：FTP Settings **'Cache directory content'**；'Next/Prev Function' 命令；项目对话框可调大小；**'Show project name on the title bar'（Project→Edit Project）**；拼写 'Check the Latin alphabet only'；Playback Multiple 'Stop at the end of file'；Function List 'Stay open'；Upload 对话框 'Always binary type for gif, jpg, png'；Output 'Remove Line'；'Cliptext Item 1-10' 命令（Edit→Cliptext）；**'Enable Auto Run Groups'**。

（各版本完整原文在 `dl/new.txt`；PDF 版 What's New 仅覆盖 4.3→6.1。）

---

## 附录 A：files.html 全部可下载用户文件包（973 项）

来源：`[OFF]` https://www.editplus.com/html.html / javacpp.html / others.html / colors.html（2026-11-23 抓取；原始 TSV：`dl/list_*.tsv`；filters 页当前为空）。


### HTML, ASP, PHP, Perl, VBScript, JavaScript, CSS, XML, XSLT, WML (192 entries)

- html_mathml_svg4 — HTML (inkluding MathML and SVG)  updated stx - Martin König (2019-02-12)
- css__4 — CSS for HTML, MathML and SVG  stx updated - Martin König (2019-02-12)
- reactjs — JavaScript for React.js  (incl. Web APIs) stx - Martin König (2019-01-09)
- html_vue4 — HTML for Vue.js & Vuetify  (incl. MathML and SVG) updated stx - Martin König (2018-12-06)
- vue4 — JavaScript for Vue.js   (incl. Web APIs) updated stx - Martin König (2018-12-06)
- javascript2018_ — JavaScript  (incl. Web APIs) stx - Martin König (2018-10-31)
- jquery — jQuery  ctl - Pyetro Sabaraense Ferreira da Costa (2018-08-29)
- php__ — PHP  stx - Martin König (2018-07-10)
- js_blackfactor — JavaScript  stx - blackfactor (2018-05-07)
- php-7.0 — PHP 7  stx - Stoyan Dimitrov (2015-12-07)
- php7rc1 — PHP 7 RC1  stx (updated) - Marc Leveille (2015-08-24)
- php_updated — PHP  stx (updated) - Andrey Zubkov (2013-08-20)
- php_stx_acp — PHP  updated stx, acp - Andrey Zubkov (2012-11-23)
- html5_stx — HTML 5  updated stx - Andrey Zubkov (2012-11-23)
- css3_stx — CSS 3  updated stx - Andrey Zubkov (2012-11-23)
- fb2 — FB2 format (FictionBooks)  stx - Antonio Jesús Henares (2012-10-06)
- php_acp4 — PHP  acp - Calin Uioreanu (2012-09-29)
- php5.4mysql — PHP 5.4  with mysql stx - Zubkov Andrey (2012-06-16)
- php5.4 — PHP 5.4  stx (includes curl, pdo, gd image, and the date objects) - Aron Duby (2012-06-11)
- jade — jade templating engine  stx - Osher El-Netanany (2012-05-28)
- coffee — CoffeeScript  stx - 거친마루 (2012-05-04)
- xul_ctl_acp_stx — XUL (XML_Based User_interface Language)  acp, stx, ctl - zhcbfly (2012-04-02)
- html5css3 — HTML5, CSS3, JavaScript Extended, jQuery 1.6  (Chrome 16 computed style, W3C School 5.0 beta) stx, ctl - 秦傅威 (2012-03-09)
- iso8859-1 — ISO 8859-1  character and symbol entities (HTML5 endorsed) ctl - Peter Anderson  (2012-02-29)
- html5 — HTML 5  compatible HTML toolbar (htmlbar.acp), template - Walter E. Irahola  (2012-01-14)
- css.pack — CSS 2 (IE8)  STX and ACP pack - W. Jordan (2011-12-16)
- xml.pack — XML 1.0, XHTML 1.1, XML Schema (XSD) 1.0 and XSLT 1.0  STX and ACP pack - W. Jordan (2011-12-16)
- js-jquery — JavaScript  with IE 8, WSH, and jQuery stx, acp updated - W. Jordan (2011-11-30)
- css3_ctl — CSS  ctl - Anurak Changram (2011-11-18)
- php20110930 — PHP  stx - Стоян Димитров (2011-10-01)
- php_stx_20110719 — PHP  stx, 2011.07.19 Full - BiHon(비혼) (2011-07-19)
- css123 — CSS1,2,3  properties - Paul van de Peut (2011-07-02)
- html5tmp — HTML 5  template - 翟党伟 (2011-05-19)
- perlasp — ASP with Perl  stx - Tomasz Konojacki (2011-04-07)
- perl512 — Perl 5.12  stx - Tomasz Konojacki (2011-03-19)
- xsd2 — W3C XML Schema 1.0  stx, ctl - W. Jordan (2010-08-04)
- html5ctl — HTML5  ctl - Ken Herbert (2010-08-02)
- html5acp — HTML5  acp - Dave McNally (2010-07-26)
- asp5 — ASP  stx - 장원석 (2010-07-01)
- gsp-1_2m4_1 — HTML and GSP (Grails)   acp - Mr. Prakart L. (2009-11-25)
- fbml — FBML   (FaceBook Markup Language) stx - Valerio Capello (GeodyLabs) (2009-09-28)
- hdml — HDML  (Handheld Device Markup Language) v3.0 stx - Valerio Capello (GeodyLabs) (2009-09-11)
- chtml — cHTML  (Compact HTML) stx - Valerio Capello (GeodyLabs) (2009-08-31)
- html5_ctl_stx — HTML 5  stx, ctl - Peter Anderson (2009-07-28)
- normal — HTML  ctl for word processing - Peter Anderson (2009-07-27)
- html5 — HTML 5  stx - 이현석 <ecst@monoless.com> (2009-07-07)
- html_css — HTML 4.01 and CSS 2  ctl - Peter Anderson (2009-04-09)
- html_ctl3 — HTML/CSS  ctl - Peter Anderson (2009-04-09)
- shtml — SHTML  stx, acp, ctl - Eugen Mischie (2009-01-21)
- js8 — JavaScript  stx, acp - 윤지성 (2008-11-12)
- dhtml_ctl — DHTML Properties  ctl - Meetrice (2008-06-11)
- php17 — PHP  stx - Denis Basta (2008-03-14)
- xslt2 — XSLT2  (*.xsl, *.xslt) stx, acp - W. Jordan (2008-03-03)
- js7 — JScript  stx, acp with JSSpec (BDD)- hiphapis (2007-12-04)
- js6 — JScript  stx with MooTools - Yangkun (2007-11-14)
- jscript — JScript  stx with Prototype.js - W. Jordan (2007-05-10)
- jscript.acp — JScript  acp, ctl with Prototype.js - W. Jordan (2007-05-10)
- asp_cs — ASP.net with C#  acp, ctl - W. Jordan (2007-05-10)
- wsdl — WSDL  stx - Derli Marcochi (2007-04-05)
- ansi_meu — ASCII to HTML  acp, ctl (Portuguese) - Armindo Lapa (2006-12-07)
- htmlbar3 — HTML toolbar  for HTML and XHTML updated - Kartros (2006-12-04)
- podcasting — Apple iPod iTunes Podcasting  (RSS/XML).stx - Valerio Capello (2006-06-16)
- filezilla — FileZilla  Settings file (XML) stx - Valerio Capello (2006-06-13)
- html_dotnet — Html with Asp.net  ctl - dp-U-To Solutions (2006-04-27)
- css3 — CSS  stx - W. Jordan (2006-04-19)
- htmlbar2 — HTML toolbar  for HTML and XHTML - Martin "Shuster" Švec (2006-03-30)
- asp_net_20 — ASP.NET  (C#, ASP/ADO.NET, VB) ctl, template - Dimitrios Markatos (2006-03-21)
- php16 — PHP  stx - Julien Perez (2006-02-22)
- php5x — PHP 5.x  stx - Will Buckner (2006-01-30)
- js5 — JavaScript  stx - Ze Thriller (2005-11-17)
- html_asp — HTML with ASP.net 2 Web Controls  stx - W. Jordan (2005-11-15)
- asp_cs2 — ASP.net with C# for .Net Framework 2  stx - W. Jordan (2005-11-15)
- dhtml — DHTML Events  ctl - Daniel Guinn (2005-10-20)
- ant_2020 — xml ANT (A Neat Tool)  stx - Greg Presedo-Floyd (2005-10-04)
- csdoc — C# XML Documentation  ctl - W. Jordan (2005-09-30)
- gps_xml — GPS xml  (Google Earth KML XML, Geocaching XML, GPX XML) stx - Valerio Capello (2005-09-19)
- xul — XUL  (XML-based User Interface Language) stx - rgv151 (2005-08-27)
- php504 — PHP  5.0.4 stx, acp - Bernhard Kirchen (2005-08-01)
- php.5.0.4 — php 5.0.4  stx - Ilya V. Glazkov (2005-05-07)
- php_stx2 — PHP 5.0.4  stx - Timofei Ivaschenko (2005-04-11)
- php-5.0.3 — PHP 5.0.3  stx - Stoyan Dimitrov (2005-03-25)
- php_acp3 — PHP  acp - Iuri Carraro (2005-03-24)
- wsf2 — Windows Script Host  with JScript stx, acp - W. Jordan (2004-08-27)
- php503 — PHP 5.0.3  stx - Seung Hwan Kang (2005-01-08)
- aspnet2 — ASP.NET 1.0  stx, acp - Andres Pompiglio (2004-12-18)
- php.ctl — PHP  ctl (splitted) - Nils (2004-11-10)
- vb_stx — VBScript  stx with VBScript constants - Semseddin Moldibi (2004-09-09)
- xhtml_stx — XHTML  1.0 stx - Alex Rembish (2004-08-15)
- dp_js — JavaScript  ctl - dp-U-To Solutions (2004-08-12)
- smarty2 — Smarty  PHP template engine stx - Alex Rembish (2004-07-05)
- xhtml_kit — XHTML  kit (html toolbar, stx, template) - Scyth (2004-05-17)
- dp_css — CSS  ctl - dp-U-To Solutions. (2004-04-23)
- js4 — JavaScript  updated stx - Maxwel Leite (2004-04-22)
- vbs — VBS and WSH  ctl - george (2004-03-20)
- smarty — Smarty  PHP template engine stx, acp - Galiba Péter (2004-02-07)
- num_entities — HTML 2.0 Numeric Entities  ctl - Andy Couch (2004-02-04)
- htmlbar — XHTML  compatible HTML toolbar (htmlbar.acp) - Gareth (2003-12-30)
- php15 — PHP 5  (including HereDoc) stx - Rémi VERNAY (2003-11-13)
- php.stx — PHP  (PHP5 keywords included) stx - Simon Harris (2003-11-12)
- css_properties_ctl — CSS properties expander  ctl - Janardan S. Sapre (2003-10-24)
- filters — MS filters for CSS  ctl - angiras (2003-10-03)
- cir_and_lat — YU HTML entities: latin + cirilic chars  ctl - Goran Aleksic (2003-07-25)
- js3 — JScript  for DHTML DOM of MSIE 5.0 stx - Stoyan Dimitrov (2003-07-03)
- js2 — JScript  stx - Vlad (2003-06-13)
- xhtml_1 — XHTML  ctl, template - Jim Granger (2003-05-11)
- vb-xsi.stx — VBScript + XSI  3.x stx - Felici Andrea (2003-04-30)
- lietuviu — Lithuanian chars  ctl - Virmantas Diktanas (2003-03-13)
- js — ASP JavaScript  stx - Jess Kim (2003-03-02)
- php5.stx — PHP 5  stx - Andrew Heebner (2003-02-25)
- php431 — PHP 4.3.1  stx - Seung Hwan Kang (2003-02-22)
- html2 — HTML  updated stx - Blaine Young (2003-01-01)
- xml_docbook — XML - Docbook  stx - Radek Budar (2002-10-07)
- perl_acp2 — Perl  acp - Rudi Farkas (2002-09-07)
- php14 — PHP  stx, ctl - Máté Helfrich (2002-08-05)
- php13 — PHP  stx - scooox (2002-07-29)
- asp4 — ASP  ctl - Marco (2002-07-27)
- asp_dw — ASP  stx, template - eswe (2002-06-24)
- php12 — PHP  acp - Rasel Khan (2002-05-09)
- phpcore412 — PHP 4.1.2  stx, acp, ctl - Maxim Maletsky (2002-04-04)
- asp3 — ASP  stx, acp, ctl - Michael G. Bronner (2002-03-25)
- html_ctl — HTML  ctl for various tags - John Morse (2002-03-22)
- ccodes — Character codes  ctl - Catherine Pinatiello (2002-03-14)
- php11 — PHP  acp - Calin Uioreanu (2002-03-09)
- html_entities — HTML entities  stx, ctl - rhatta (2002-03-05)
- vbs55wsh20 — VBScript 5.5/Windows Scripting Host 2.0  acp - Jacob Saaby Nielsen (2002-01-16)
- html_ctl2 — html-characters  ctl - Shoebuddy Jones (2002-01-14)
- php_acp2 — PHP  acp - Verdana (2002-01-02)
- php10 — PHP  (PHP 4.1.0) stx - Dr. Thierry Simonelli (2001-12-22)
- wml_script — WMLScript  acp, ctl, template - Tim Roden (2001-12-08)
- n2c — HTML color name  to values updated ctl - Tim Roden (2001-12-07)
- template_vml — VML  (Vector Markup Language) template - Tim Roden (2001-12-07)
- xhtml_template — XHTML 1.1  template - Tim Roden (2001-11-24)
- asphtml — HTML and ASP  acp - Upendra Chaturvedi (2001-11-22)
- template_php — PHP  template - Tim Roden (2001-11-01)
- ms2 — DHTML & CSS  stx for Internet Explorer 6.0+ - Rain1977 (2001-10-27)
- xmlschema — XML Schema  template - Tim Roden (2001-10-15)
- wml4 — WML  acp, template - Tim Roden (2001-10-15)
- xml3 — XML/XSL  stx, acp, ctl - Brian Lalonde (2001-10-05)
- php9 — PHP  stx - Jordie Bodlay (2001-10-05)
- xhtml — XHTML  1.0 stx - Brian Lalonde (2001-10-05)
- xml3 — XML/XSL  stx, acp, ctl - Brian Lalonde (2001-10-05)
- perlpod2 — PerlPOD  stx, ctl - Jaroslaw Wasilewski (2001-09-07)
- php8 — PHP  stx - Ruslan Y (2001-08-08)
- xhtml10 — XHTML  ctl - burnz (2001-08-02)
- php7 — PHP  stx - Lorenzo (2001-08-02)
- xml2 — XML  stx - Veiko (2001-07-16)
- php5 — PHP  updated stx - Geoff A. Virgo (2001-06-30)
- xsd — XMLSchema  (*.xsd) stx - rongcong (2001-06-22)
- metabase — Metabase  PHP Data Abstraction Library XML Schema Language - Aral Balkan (2001-06-18)
- xslt — XSLT  stx, ctl, acp, tmeplate - Jonathan Moore (2001-05-18)
- ssjs — Server Side JavaScript  stx - Rogus (2001-05-07)
- php6 — PHP  stx (with oci functions) - Kyo-soo, Shin (2001-05-07)
- htmlacp — HTML  acp - Dumack Wu (2001-05-03)
- asp_stx — ASP  stx - Daniel O. Bolognani (2001-04-12)
- phpacp — PHP  acp with PHPDoc - Daniel, Adam [EESUS] (2001-03-31)
- perlscript — Perlscript ASP/ADO  stx and ctl - David Dickinson (2001-03-31)
- html401s — HTML 4.01  DTD-conforming stx and ctl - David Dickinson (2001-03-31)
- webapp — webapp.xml  stx and ctl - Qian Weichun (2001-03-22)
- asci — ASCII to HTML  ctl - Östen Johansson (2001-02-24)
- vb4 — VBScript  5.5 stx with WSH objects/properties - Nick Morris (2001-03-07)
- perl_acp — Perl  acp - Calle (2001-02-16)
- xhtml1 — XHTML 1.0  template, ctl, toolbar - R. Kattan (2001-01-26)
- php4 — PHP 4  updated stx - Geoff A. Virgo (2000-12-11)
- asp2 — ASP 2  stx and acp - Peter Baker (2000-11-01)
- vb3 — VBScript  5.5 stx - Uwe Keim (2000-10-10)
- php_oracle — PHP  stx with Oracle functions - Lee Jae Bok (2000-08-11)
- vxml — Tellme's VXML  stx, acp and template - Jim Tong (2000-08-17)
- perlpod — Perl POD  stx - John Lewis (2000-07-01)
- php_stx — PHP  stx (php3 and the session handling functions of php4) - Fernando Olvera (2000-06-17)
- php_acp — PHP  acp - Chris Miller (2000-06-17)
- js4ep — JavaScript  stx, ctl, acp and template - Stefan van As (2000-05-12)
- tags — HTML tags and attributes  ctl - Keith Bennett (2000-05-12)
- javascript — JavaScript  ctl - SwordSlinger (2000-03-28)
- htmlcar — HTML special characters  ctl - Pierre (2000-03-11)
- php4func — PHP 4.0 functions  ctl - Jeremy Waite (2000-02-24)
- xml-xsl — XML and XSL  stx, ctl and template - Lee Hyoung Moon (2000-02-11)
- vb2 — VBScript  stx (extended) - Uwe Keim (1/22/2000)
- perltk — Perl/Tk Widgets  ctl - Andrew Prisk (11/17/1999)
- html — HTML  ctl (improved version) - Johnny Ronnenberg (11/13/1999)
- wml2 — WML 1.1 for WAP  stx and ctl - Sami Korban (8/19/99)
- cssstx — CSS  stx - Andre Hoefer (7/2/99)
- xmlstx — XML  stx - SLYtheShadow (3/28/99)
- perl — Perl  ctl - Nathaniel Cosgrove (3/26/99)
- colors — HTML color names  ctl - Scott Bednar (3/23/99)
- css — CSS 2  stx - Amnon Khen (12/23/98)
- xml — XML 1.0  ctl - Andrew Prisk (12/18/98)
- phpctl — PHP3  ctl and acp - Yvon Boulianne (11/23/98)
- html4 — HTML 4, CSS 2  Style sheet ctl - Robert Knowles (10/10/98)
- php3 — PHP3  stx - Leo West (10/6/98)
- vbscript — Alternate VBScript  stx - Manuel A Rodriguez (9/24/98)
- entities — HTML entities  (special characters) ctl - Jens Tienken (9/22/98)
- php — PHP  stx - Simon Renström (8/30/98)

### C/C++, Java, JSP, C#, .NET, SQL, Pascal, Python, Assembly, Basic (198 entries)

- jdk17_stx — Java version 17 (JDK17)  stx - Jason Kim (2026-03-09)
- jdk21_stx — Java version 21 (JDK21)  stx - Jason Kim (2026-03-07)
- asm6502_stx — 6502 Assembly  stx - 放飞的你们 (2025-10-03)
- asm_x86 — x86 Assembler  stx - Bogdan (2022-07-05)
- cpp_20 — POSIX/ANSI C11, C++20  updated stx - 안정일 (2019-02-13)
- sql6 — SQL  stx - Nabeel Hamad (2017-02-07)
- ustn-basic — Microstation(a.k.a. uStation) BASIC  stx - Oto (2015-04-28)
- asm65816 — Assembly 65816/65c816  stx - DARK-N  (2013-02-04)
- pbcc60 — Power Basic Console Compiler 6.0  stx - Larry Charlton (2012-04-07)
- pbwin10 — Power Basic Windows 10.0  stx - Larry Charlton (2012-04-07)
- c51asm — Assembler 8051  (C51ASM from ATMEL CORP) stx - JF Duhamel (2011-12-17)
- masm6.1 — MASM 6.1  assembly stx - 解析 (2011-04-20)
- pbcc90 — Power Basic 90  Console Compiler stx - Larry Charlton (2011-02-09)
- iphone — iPhone iOS4 Objective C  stx, acp, ctl - John Pope (2010-11-08)
- cs4mvc2 — C#.NET 4.0 with ASP.NET MVC 2  stx - W. Jordan (2010-04-23)
- fsl_asm — Freescale HCS12(X) CPU Assembly  stx - Tiger.Liang (2010-02-01)
- csharp_package — C#  syntax file package for .Net Framework - W. Jordan (2010-01-28)
- masm — 80x86 Assembly  stx, acp - fei_cong (2010-01-04)
- ora10g — Oracle 10g Release 2  ctl - Dong Wang (2009-09-22)
- glbasic — GLBasic  stx - Valerio Capello (GeodyLabs) (2009-09-11)
- blitzmax — BlitzMax Basic  stx - Valerio Capello (GeodyLabs) (2009-09-08)
- python3 — Python3  stx - Peter Anderson (2009-04-13)
- 80x96asm — 80x96  stx - Jesper Gissel (2009-02-17)
- pbwin — PowerBASIC  ver. PBWin90 stx - Rgds Dave (2009-01-10)
- db2_stx — DB2/SQL  stx - Anothai Akechotikun (2008-11-27)
- sql5 — Teradata SQL  stx - 陆翔 (2008-04-18)
- plsql4 — SQL/PLSQL  stx - SudheerReddy Sankaramaddi (2008-02-16)
- 68000 — 68000 Assembly (Amiga / AsmPro Assembler)  stx - Semseddin Moldibi (2008-01-05)
- mysql4 — MySQL 5.0  stx (fixed) - Phil Jeyapalan (2008-01-02)
- universe — IBM UniVerse v10.2, UVBasic, ProVerb  (UniData,D3) stx - Stuart Boydell (2007-12-06)
- plsql3 — pl/sql  Oracle's procedure language stx - Mark Huber (2007-10-22)
- mysql3 — MySQL 5.0  stx - Harry Long (2007-07-30)
- ms-tsql — Microsoft T-SQL 7.0  stx - Matthew Black (2007-06-04)
- evb — Envision Basic  stx, acp - William Furr (2007-04-12)
- java_1_6_0 — Java SE 6  (1.6.0) stx - Тимофей Иващенко (2007-02-06)
- xilinx — Xilinx Picoblaze Assembler  stx - Ahmed Zuhair Al-Wattar (2007-01-15)
- cpp_qt — C++ Qt 4.2.0/ANSI  stx - Павел Спицин Валерьевич (2006-11-21)
- esql — ESQL  for IBM Websphere Message Broker stx, acp - Sridar Swaminathan (2006-11-20)
- java — Java 2 SE Development Kit 5.0  (1.5.0) stx - Тимофей Иващенко (2006-08-17)
- avrasm2 — Atmel AVR Assembler 2  stx, acp - John O'Hara (2006-06-21)
- sql4 — SQL  stx - George Alatrash (2006-03-20)
- cpp7 — C++  stx (POSIX/ANSI/STL) - 임유빈 (2006-03-18)
- actuate — Actuate Basic  stx, acp - Teerachai Witchudakornkul (2006-03-13)
- velocity — Velocity for Java  (*.vm) stx - Alon Halimi (2006-02-01)
- ti — Texas Instruments' Basic  stx - Sebastiaan Dammann (2005-11-21)
- zxbasic — ZX Basic  for the Sinclair ZX Spectrum stx - Valerio Capello (2005-11-14)
- qbasicv71x — Microsoft QuickBasic Extended v7.1  stx - Valerio Capello (2005-11-14)
- darthmouth — Darthmouth Basic  stx - Valerio Capello (2005-11-14)
- bwbasic — Bywater BASIC (bwBASIC)  stx - Valerio Capello (2005-11-14)
- bbcbasic — Basic for the Micro BBC  stx - Valerio Capello (2005-11-14)
- basicode — Basicode  stx - Valerio Capello (2005-11-14)
- basicminimal — ANSI/ISO Basic minimal  (ISO 6373-1984) stx - Valerio Capello (2005-11-14)
- amos — Amos and Amos Professional  stx - Valerio Capello (2005-11-14)
- cbmbasic_pack — BASICs for Commodore  stx - Valerio Capello (2005-11-14)
- java_1_4_2 — Java 1.4.2  stx and Java syntax file generator software - Тим (2005-10-10)
- sql3 — C/C++ with SQL  stx - Marcos Moya (2005-09-17)
- dp_div — JavaScript  ctl - dp-U-To Solutions (2005-08-25)
- arm_asm — ARM Assembly  stx - Jim Parziale (2005-08-09)
- mayacpp — C++ with Maya API  class names stx - David Chen (2005-08-04)
- mysql2 — MySQL  stx - rgv151 (2005-07-23)
- delphibasics — Delphi Basics  stx, acp - Gennady Mogilner (2005-07-22)
- mobilec — Mobile C  (GVM, GNEX) stx, acp - 이근수 (2005-06-07)
- cpp_ctl — C++  ctl - Allen Varner 2005 (2005-04-27)
- assembler — Assembler  stx (integer commands, FPU, MMX, SSE, TASM, MASM) - Вячеслав Вовк (2005-04-18)
- cpp_sym — C++ Programming for Symbian OS  (Series 60) stx - Gaurav Jain (2005-03-23)
- plpg_postgre — PL/pgSQL and PostgreSQL (7.4.5)  stx, acp - Tomek Jakubas (2004-11-23)
- dotnet11 — C# with .Net Framework 1.1  stx - W. Jordan (2005-01-19)
- cpp8 — C/C++  (enhanced) stx - Tim (2005-01-18)
- pic18 — PIC18 assembly  stx - Luis Jiménez (2004-11-12)
- db2 — DB2 SQL  stx - Terry O'Brien (2004-11-10)
- asm7 — Assembler  stx - Andrija Matkovic (2004-11-04)
- sql2 — SQL  stx - Andrija Matkovic (2004-11-04)
- qbasic — QBasic  stx - Andrija Matkovic (2004-11-04)
- fasm — FASM  (Flat Assembler) stx - Ganesh Gunasegaran (2004-10-18)
- purebasic — PureBasic  3.91 stx - Semseddin Moldibi (2004-07-19)
- 9i_r2_sql2 — Oracle9i Release 2 sql  updated stx - Sajid Anwar (2004-06-12)
- java150stx — Java(TM) 2 Platform  v1.5.0. stx - Jean-Francois Barras (2004-03-24)
- csharpacp — CSharp  (ASP.net with C#) acp - W. Jordan (2003-12-31)
- nemisys — Nemisys Assembly  Language stx - skyhorse (2003-11-27)
- vbnet2 — VBasic NET  stx - Emilio Pérez Egido (2003-11-03)
- cchcpp — Ch  (C/C++ interpreter) stx, acp - Stephen Nestinger (2003-10-23)
- j2me — J2ME (java 2 micro edition)  stx, acp - Paresh Agrawal (2003-10-23)
- dlx — DLX assembly  stx - Orlando Alemán (2003-10-17)
- mapbasic — MapBasic 6.5  stx - Yan Bilik (2003-10-10)
- pbfiles — PureBasic  stx, acp, ctl - Semseddin Moldibi (2003-10-07)
- csharpn11 — C#  (.NET Framework 1.1) stx - Ken Arway (2003-09-16)
- java2acp — Java 2  acp - JavaClue.ORG (2003-08-04)
- java_acp — Java  acp - VinodKumar D (2003-08-02)
- mysql413 — MySQL 4.0.13  stx - Stoyan Dimitrov (2003-07-01)
- java_struts — Struts  (Java 1.4, Struts 1.1, Servlet 2.3, and JSP 1.2) stx - Matthew Sgarlata (6/23/2003)
- csharpn10 — C#  (.NET Framework 1.0) stx - Ken Arway (2003-05-14)
- java10 — Java  stx - Joey Hsiao (2003-04-09)
- pic_assembly — PIC16F877 Assembly  stx - Wayne Uroda (2003-03-30)
- ansic — ANSI C  stx, acp - Thanya Boonsiri (2003-01-14)
- fpc — Free Pascal  stx, batch file - Furuya Komyo (2003-01-05)
- mc — Mobile C  stx, acp - 나승찬 (2003-01-03)
- hla — High Level Assembly  (Randall Hyde's) stx - John Hughes (2002-12-23)
- purebasic340 — PureBasic  stx - Albert Chosky & Francois Weil (2002-11-19)
- ansi-sql — ANSI SQL  stx for MS sql 2000 server - Jongwoon Jeon (2002-11-12)
- lc2asm — LC-2 Assembler  stx - Jeff Pratt (2002-10-28)
- 9i_r2_sql — Oracle9i Release 2 sql  stx - Victor Cordiner (2002-10-23)
- delphi — Delphi  stx - Sten Uusvali (2002-10-17)
- mysql_v3.23 — MySQL  stx - Martin Stehle (2002-09-04)
- jsp1.2 — JSP 1.2  ctl - Giuseppe Capodieci (2002-08-02)
- cs_dotnet — C Sharp + .NET + HTML  stx - Lorenzo Varela (2002-07-09)
- oracle_plsql — Oracle PL/SQL  acp - Moshe Nativ (2002-04-27)
- cpp6 — C/C++  updated stx - Christopher Dearlove (2002-04-22)
- pickbasic — PICK Basic  (Universe, Prime/Information, etc.) stx - Greg Jorgensen (2002-04-03)
- jar2ctl — Jar to CTL converter  and Java ctl files - Luca Sepe (2002-03-27)
- tsql1 — TSQL  stx, acp, ctl, template - Murali Sivasubramanian (2002-03-12)
- pickbasic — PICK Basic  (Universe, Prime/Information, etc.) stx - Greg Jorgensen (2002-03-08)
- pythonfiles — python  stx, acp - Martin Stehle (2002-02-28)
- mypascal — Pascal  stx. - Pavel Vraj (2002-02-15)
- armasm — ARM Assember  stx - HyoJun, Kim (2002-01-08)
- java9 — Java2 SDK  1.4b3, Servlet2.3, XML(JAXP1.1.3) All of classes, methods and packages stx. - Sukhoi-37 (2001-12-18)
- csharp3 — C#(CSharp)  stx, acp - user2 (2001-12-17)
- cpp5 — C/C++  POSIX standard stx, acp - James Kelley (2001-11-28)
- mtxbasic — MTX Basic  for the MTX-500 stx - Valerio Capello (2001-10-29)
- tsrbasic — Terminate and Stay Resident BASIC  stx - Valerio Capello (2001-10-29)
- asm6502 — Assembly 6502  stx - Valerio Capello (2001-10-10)
- asmz80 — Assembly Z80  stx - Valerio Capello (2001-10-10)
- amigabasic — MicroSoft AmigaBasic  stx - Valerio Capello (2001-10-10)
- gwbasic — MicroSoft/IBM GW-Basic  stx - Valerio Capello (2001-10-10)
- csharp_acp — C#(Csharp)  acp - Verdana (2001-10-08)
- postgre — Postgre SQL  acp - Sam Lie (2001-09-19)
- dsp56300asm — DSP56300  assembly programming stx - Henry Wijaya (2001-08-23)
- krucsharp — C Sharp  stx - kunal (2001-08-13)
- unibasic — Unibasic  (by Informix/Ardent) stx - Peter Tijsma (2001-07-23)
- assembler_ppc — PowerPC assembler  stx - Dhaliwal, Jas (2001-07-20)
- java8 — Java with SpeechObjectC  stx - 허은수 (2001-06-13)
- epdarkb — Dark Basic  1.8 stx, acp - Carlos Barcala Pérez (2001-06-08)
- objc — Objective C  stx - Gareth Fleming (2001-05-08)
- pyt — Python  stx - Alexander Tsorlinis (2001-04-16)
- 8051 — 8051  Assembler stx - Jason Bauer (2001-03-31)
- vax11asm — VAX-11  assembly stx - John Hughes (2001-03-31)
- java7 — Java  stx with Methods - Rajeev Soni (2001-03-09)
- asm6 — Assembler  stx - Robert Dwyer (2001-02-27)
- proc — PRO*C/C++  stx - Bruce Bian (2001-02-02)
- asm11 — Motorola 68HC11  assembler stx - Schober, Bryce (2001-02-01)
- java6 — Java  updated stx - Guy Allard (2001-01-29)
- jsp2 — JSP  updated stx, ctl- Jongjin.Park (2001-01-23)
- sasstx — SAS/BASICS and SAS/STAT  stx - Fortune Wang (2000-12-26)
- java5 — Java  updated stx - Bornfree (2000-12-29)
- pascal3 — Turbo Pascal  stx, acp and template - James Binary (2000-12-13)
- csharp2 — C#  stx - Yangkun (2000-12-12)
- asm3 — Assembler  stx and template - Matthew Wadolkwski (2000-11-23)
- jsp1.1 — JSP 1.1  ctl - Giuseppe Capodieci (2000-10-28)
- sybase — Sybase SQL  stx and acp - José María Calvo (2000-10-20)
- java4 — Java  stx updated for JDK 1.3 - Jason Voegele (2000-10-18)
- asm2 — i80x86/i80x87  Assembler stx - Michał Jazłowiecki (2000-10-07)
- pas — Pascal/Delphi  stx - Michał Jazłowiecki (2000-10-07)
- csharp11 — CSharp  stx and ctl - Philip Mateescu (2000-09-19)
- javaapplication — Java  acp files for Java applications, classic applets and Swing applets - Olavi Kamppari (2000-09-18)
- plsql2 — PL/SQL  stx and acp - Bill Coulam (2000-09-07)
- csharp — C#  stx - Gerry Shaw (2000-08-09)
- mssql7 — Microsoft SQL7  stx - Philip (2000-06-28)
- jspservlet — JSP, Servlet  stx and ctl - Park Jong Jin (2000-06-17)
- java_stx — JDK 1.2.2, Servlet 2.2, JDBC 2.0(Core & Optional) & Resin 1.1  stx - softpoint.co.kr technical support (2000-06-17)
- pbcc10 — Power Basic  Console Compiler v 1.0 stx - Kevin Bell (2000-06-17)
- toplink — TOPLink  keywords for java.stx - Rick Barkhouse (2000-04-05)
- jdk1.2.2 — Java 1.2.2  stx and ctl with all keywords - Loweyson (2000-04-05)
- mysql — MySQL  stx - Korakot Chaovavanich (2000-03-31)
- java3 — Java 1.2.2  stx - Kenny Svensson (2000-03-18)
- uvb — UniVerse Basic  stx, acp and template - Ron Buchanan (2000-03-14)
- sqlstx3 — Tabula SQL  stx - Asaf Kabaz (2000-03-01)
- python4 — Python  stx and acp - Kaweh Kazemi (2000-02-29)
- cpp4 — C++  stx missing keywords added - Kaweh Kazemi (2000-02-29)
- mips — MIPS assembly  stx - Matt Gordon (2000-02-29)
- pdp11 — PDP11 Assembly  stx - IFireBall (2000-02-11)
- cpp3 — C++ with CORBA  stx - Lim Ju Hyok (1/18/2000)
- plsql — PL-SQL  stx and ctl - Christopher E. Maynard (1/12/2000)
- tsql — TSQL  stx - Alex Nobre (11/11/1999)
- pascal2 — Turbo Pascal 7  stx - Ravemax (10/30/99)
- scada — SCADA-Basic  stx - Sylvain DECAUX (10/15/99)
- netbasic — NetBasic  stx and acp - Gustavo Bauer (6/14/99)
- asm — 80x86 Assembly  stx - Chris Hobbs (6/4/99)
- cb — ClearBasic  stx - David Fawcett (5/21/99)
- java2 — Java 1.2, Java Servlet  stx - Michael Glenn (4/17/99)
- oracle8 — Oracle 8 PL/SQL  stx and ctl - Manfred Storr (3/1/99)
- sqlstx2 — Oracle PL/SQL  stx - George E. Eastlick Jr. (2/18/99)
- sqlstx — SQL  stx based on Oracle SQLPlus - Estelle Gargatte (1/26/99)
- pascalbat — Batch file for Free Pascal  compiler - chongkong (1/6/99)
- cpp2 — C++  stx including latest C++ standard keywords - Stefan Goessner (12/22/98)
- vb — Visual Basic  stx - Leo Kaminski (12/7/98)
- proc2 — ProC or C with embedded SQL  stx - Tom Petite (11/17/98)
- z86asm — Z86 assembly  stx for Zilog assembler ZASM v1.10 - John Holland (9/18/98)
- palm — PalmOS  application stx for the Pilot, PalmPilot, Palm III and IBM WorkPad Hand-Held Devices in assembly language - Art Dahm (9/17/98)
- java — Java  stx enhanced (all classes from JDK 1.1.6, JGL 3.1.0, OROMAtcher, PerlTools, NetComponents and the Servlet API) - Tim Delaney (9/6/98)
- jdk1.1.6 — JDK 1.1.6  all classes ctl - Tim Delaney (9/6/98)
- jgl3.1.0 — JGL 3.1.0  Java classes from ObjectSpace ctl - Tim Delaney (9/6/98)
- servlet — javax.servlet, javax.servlet.http  classes ctl - Tim Delaney (9/6/98)
- oroinc — Java classes from OROInc  (OROMatcher, PerlTools, NetComponents) ctl - Tim Delaney (9/6/98)
- cpp — C/C++  stx and acp with C run-time library support - Peter Clearkin (8/25/98)
- sql — SQL / Loader control  stx and acp - Johannes Järvinen (8/17/98)
- sqlctl — SQL  ctl - Dave Mays (8/11/98)
- pascal — Delphi/Pascal  stx, acp and ctl - Jim Wilt (8/11/98)
- python — Python  stx and acp - Jeff Darcy (8/11/98)
- basic — BASIC  (DocBasic) stx and acp - Phillip Jones (8/11/98)

### Other syntax files (577 entries)

- ahk_stx — AutoHotKey2.0  stx - jmisnow (2024-03-27)
- powershell2_new — Powershell  stx - Greg Valure (2023-01-13)
- httpdNmosquitto.conf — mosquitto.conf  stx - 윤재만 (2022-08-27)
- xsl2 — XSL  stx - Jignesh Rana (2022-06-29)
- EditPlusNsisSyntax — NSIS  stx, acp, ctl, template - NSIS (2022-03-29)
- Julia.7z — Julia  stx, acp, ctl, template - 정재우 (2021-10-18)
- mpl — Maple  stx, acp - Zhu Jerry (2021-05-17)
- MessageBuilder — Message Builder  stx, acp, ctl - Mohib Miah (2021-03-17)
- vcf — VCF  stx - Cleber Magalhães Gonçalves (2020-06-15)
- Markdown — Markdown  acp, template - Zoomla!CMS (2020-03-10)
- DOORSEdir — IBM Rational DOORS  (Classic) stx, acp - Chris Hardy (2020-02-17)
- json_2020 — JSON  stx - Greg Presedo-Floyd (2019-05-29)
- cmake_gpf — Cmake  compiler-independent build system stx - Greg Presedo-Floyd (2019-04-08)
- fastlane_mobile — Fastlane  Mobile Application Release Tool stx - Greg Presedo-Floyd (2019-04-02)
- color_names_to_rgb_hsv_hsl_v2 — Color Names to RGB/HSV/HSL  (X11, Web, RAL, Pantone, Crayola, ...) ctl - Martin König (2019-01-21)
- Unicode_Glyphs_Entities4 — Unicode Entities and Characters  ctl updated - Martin König (2019-01-03)
- WebFOCUS — FOCUS, WebFOCUS, EDA  files (updated) - Warren Hinchliffe (2018-09-21)
- red — Red programming language  stx, acp, ctl - Semseddin Moldibi (2018-06-19)
- Kotlin_v1.2.41 — Kotlin  stx - Jason Kim (2018-06-13)
- sass_compass_bourbon — SASS, Compass  stx - Martin König (2018-06-12)
- iim.stx — iMacros  scripting stx - Vikas (2018-01-20)
- forth — Forth  programming language stx - Howerd Oakford (2017-11-24)
- powershell5 — Powershell 5  stx - Nissim "Nick" Salinas (2017-04-10)
- bazel_blaze_2020 — Bazel / Blaze Build Tool  stx - Greg Presedo-Floyd (2016-10-08)
- class — Class language  stx - Nabin Kumar (2016-09-20)
- romannumerals — Roman numerals (Unicode)  ctl - Asparouh Kalyandjiev (2016-09-07)
- nginx_config — Nginx  server configuration stx, ctl - Igin Cui (2016-05-16)
- avs_260 — AviSynth  stx - Darryl Hirschler (2015-09-19)
- smv — Symbolic Model Verifier  stx - Bob Binder (2014-04-08)
- smtlibv2 — SMT-Lib version 2  stx - Tianyi Liang (2014-01-09)
- nco_rules — Netcool rules  (updated) stx - Aleks Mitrovic (2014-01-08)
- bori — Bori, Dittosql  stx, acp - 홍창호(C.H. HONG) (2013-12-10)
- wepro — 자료마을, We, Wepro  stx, acp - 홍창호(C.H. HONG) (2013-12-10)
- ahk — AutoHotKey  stx - Bob Whitley (2013-08-08)
- fortran90 — Fortran  stx, acp, template - Weicheng (2013-06-17)
- lsl — LSL  updated stx, acp, ctl, template - Connor Monaron (2013-06-14)
- mq5 — MetaQuotes  Language (mql4 and mql5) stx - Devenstudio (2013-06-06)
- nscript — Nscript  stx, acp - Darkness Angel (2012-12-22)
- panther — Panther  JAM ini and SMVARS stx - Derli Marcochi (2012-12-05)
- tcl86 — Tcl 8.6  stx - Tomasz Konojacki (2012-11-03)
- cfml2 — CFML (ColdFusion 10, OpenBlueDragon, or Railo)  stx, acp - Travis Peck (2012-09-25)
- bash2020 — Bash  stx - Greg Presedo-Floyd (2012-07-03)
- octave — GNU Octave  3.6.0 math engine stx - Brett Pantalone (2012-03-16)
- smali — Smali  stx, template - 非虫 (2011-11-18)
- essbase_maxl_calc — Essbase MaxL, Calc  script stx - Avishek Sarkar (2011-10-29)
- teraterm2 — TeraTerm  macro language stx - Brett Pantalone (2011-09-28)
- poi — Layar JSON responses  stx, acp - Menno Bieringa (2011-09-23)
- cl4_syntax — CL4  stx - Leslie (2011-07-27)
- lasso — Lasso 8.x  stx - Alfonso Perez-Gonzalez (2011-07-22)
- shell_stx_0.1 — Shell  stx - 肖俊斌 (2011-06-21)
- comal311 — UniComal  3.11 updated stx, ctl, acp - James Landis (2011-06-13)
- inno542 — Inno Setup Compiler   (5.4.2) stx - William Smith (2011-06-10)
- 4gl — Progress 4GL  stx - Harold Puentes (2011-05-28)
- go2 — Google's Go  programming language stx - sethborg (2011-01-17)
- erlang — Erlang  stx - Mastojun (2011-01-10)
- powershell2 — Powershell  stx - Tim Glen (2011-01-04)
- processing_1.2 — Processing 1.2.1  language stx, acp, ctl, templates - Royaljerry [Pócs Ádám] (2011-01-03)
- csv_2020consulting — CSV Comma Separated Values   stx - Greg Presedo-Floyd (2010-12-04)
- cmake — CMake  stx - Elias Bachaalany (2010-10-27)
- foo — foobar2000 media player language (”Tagz”)  stx - Royaljerry [Pócs Ádám] (2010-10-08)
- hlsl — HLSL  stx - jay zhang (2010-09-28)
- clojure — Clojure  stx - Hans Van Slooten (2010-09-11)
- ms_excel — Microsoft Excel  stx - Greg Presedo-Floyd (2010-08-05)
- jsx_adobe_illustrator_cs4 — Adobe Illustrator CS4 JavaScript  stx (including the ExtendScript Toolkit's objects and methods) - Royaljerry [Pócs Ádám] (2010-07-19)
- sas2 — SAS  stx - Jetti, Srikanth X -ND (2010-06-12)
- rebol2 — Rebol  V2.7.8 stx - Şemseddin Moldibi (2010-06-12)
- euphoria4 — Euphoria 4.0  stx - Brett Pantalone (2010-05-07)
- xib — XIB  stx - Suraj Indurkar (2010-04-22)
- cml — CML  stx - Pedro LV (2010-03-01)
- ps — PeopleCode  stx - Mukkapati, Ravi (2010-01-28)
- duino — Arduino/Freeduino Sketch  stx - Valerio Capello (2010-01-04)
- vlisp3 — Autolisp / Vlisp  AutoCAD 2010 stx - Jf Boyer (2009-12-17)
- movabletype4.33 — MovableType 4.33  (latest) stx, ctl - Sherzod Ruzmetov (2009-12-08)
- log — IP Messenger Log  stx - Aneesh Jayan V (2009-11-26)
- flex3_as3 — flex3/as3  stx - Abhishek Kumar (2009-11-21)
- go — Google's "Go"  stx - Nate Eriksmoen (2009-11-14)
- sqr4 — PeopleSoft SQR  stx, acp - Sandeep Pise (2009-10-26)
- pov — POV-Ray  ray tracing program stx - Phil Mainwaring (2009-10-05)
- cfdg_2.2.1 — Context Free  (CFDG) stx, acp, ctl, template - Pócs Ádám (2009-09-18)
- lsl2 — LSL  (Linden Scripting Language) stx, acp for Second Life - Siann Beck (2009-08-04)
- splstx — Spell  - CA Service Desk Scripting stx - Leonardo Astudillo (2009-07-30)
- nsec — nesC  stx - Pranesh Sthapit (2009-07-06)
- rtf2 — RTF v1.9.1  (March 2008) stx - Albert Law (2009-05-14)
- velocity2 — Jakarta Velocity  stx, acp - Praveen Gaurav (2009-03-27)
- webtest — Canoo Webtest  automation tool stx, acp, ctl - Rinkesh Bansal (2009-03-24)
- sass — sass  stx, acp - hiphapis (2009-03-20)
- newlisp — newLISP  stx - Александр К (2009-03-13)
- olap — Oracle OLAP DML Language  stx - Nasar Ali-Khan (2009-02-27)
- atg — ATG  .properties stx - Pavan Kondragunta (2009-02-21)
- gedcom — GEDCOM  stx - Robert McMurray (2009-02-10)
- latex4 — Latex  (minimalist) stx - AOS (2009-02-09)
- asterisk — Asterisk  dialplan ctl - nsnake (2009-02-06)
- ada2 — ADA  stx - Hanoch Kalmanovich (2009-01-30)
- as4 — ActionScript 3  stx - 윤지성 (2009-01-28)
- jass2 — vJass  stx - Francesco Belladonna (2009-01-02)
- fil — FIL  (Factory Interface language) stx - Chuan Fan (2008-11-28)
- fs1 — F#  stx - Claude Banta (2008-09-29)
- ansi_ctl — Unicode characters  ctl - Theedrich Yeat (2008-09-29)
- as2_3 — Flash ActionScript  stx, acp - Yoon js (2008-09-04)
- htaccess — .htaccess  stx - Chris Lam (2008-08-29)
- json — JSON (Javascript Object Notation)  stx - Gary C. (2008-08-13)
- nusmv — NuSMV  stx, acp, template - Minhyuk, Kwon (2008-06-14)
- typoscript — Typo3 TypoScript  stx - The Heist (2008-06-02)
- dyn — Dynamic Page  for Oracle Portal stx - Carlo Umberto Giorgi (2008-05-30)
- lsl — LSL  second life scripting language stx, acp - Robert Steger (2008-05-21)
- autoit — AutoIt3  version 3.2.12.0 stx, ctl - Brett Pantalone (2008-05-19)
- a — EasyLanguage  stx - Sergio Ross (2008-05-16)
- easy — EasyLanguage  stx - Sergio Ross (2008-05-16)
- scala — Scala  stx - Christopher Farnham (2008-05-08)
- pgn2 — Portable Game Notation(PGN)  stx, acp, ctl, template - Hugh Myers (2008-04-29)
- wadl — WADL files  (REST) stx - Yan Bilik (2008-04-08)
- hansa — HAL for HansaWorld ERP  stx, acp - Martin Salcedo (2008-04-02)
- openorange — pythonXML for OpenOrange ERP  stx, acp - Martin Salcedo (2008-04-02)
- commonlisp — Common Lisp  stx - Niek (2008-03-07)
- groovy1.5 — groovy  stx, acp - Hussachai Puripunpinyo (2008-02-28)
- dtml3 — DTML (Dynamic Template Markup Language)  stx, acp - Arivoli (2008-02-25)
- mirc_codes — mIRC control codes  ctl - Kein (2008-02-18)
- xquery — XQuery  stx - Nivaldo Fernandes (2008-02-06)
- abap2 — ABAP R/3, ABAP Objects / ABAP4  stx - Benjamin Frugoni Backhaus (2007-11-15)
- cue_sheet — CD Cuesheet  stx - Darryl Hirschler (2007-10-30)
- masm615 — MASM 6.15  stx - 吴文希 (2007-10-12)
- tcent2 — Teamcenter enterprise  stx, acp - Abhijit Patil (2007-09-19)
- as3 — Flash ActionScript 3.0 / Flex 2.0  stx - mike (2007-08-22)
- skill — Cadence SKILL  stx - Michael Moursalimov (2007-08-16)
- rhtml — Ruby HTML  stx - Chris Bloom (2007-08-09)
- opensees — OpenSees  (Open System for Earthquake Engineering Simulation) stx - Vagelis Plevris (2007-07-13)
- inform2 — INFORM  (interactive fiction development language) stx - Benjamin Lipovsek (2007-07-03)
- frm — ARM FRM(FileReadMaster)  stx - Chao CHEN (2007-07-02)
- vhdl2 — VHDL-200x  stx - Chao CHEN (2007-07-02)
- verilog2 — Verilog/SystemVerilog  stx - Chao CHEN (2007-07-02)
- scope — FLIGHTLAB/Scope  stx - Fahri Ersel OLCER (2007-06-25)
- rhapsody — Rhapsody v7.1 Property  stx - Dean Andreakis (2007-06-09)
- powershell — Powershell  stx - Alan Hockings (2007-05-28)
- r2 — R programming language  stx - Wei Wang (2007-05-15)
- yml — YAML  (Ruby on Rails .yml file) stx - Tim Huffam (2007-04-17)
- groovy — Groovy  stx - Michal Szklanowski (2007-03-26)
- tms320_f24x — DSP C24X  Texas Instruments TMS 320F24X stx - Lotfi (2007-02-06)
- fbsl_stx — FBSL  stx - Gérôme GUILLEMIN (2007-01-26)
- bash — Bash Script, Linux commands  stx, acp, ctl - Chris Lam (2007-01-04)
- csound — CSound 4  stx - Miodrag Milic (2006-12-11)
- elegant — OAG ELEGANT, lattice  stx - Donghoon Kuk (2006-11-17)
- batch2 — Windows Batch Script  stx - Xia Zuoling (2006-10-28)
- ntcmds — Command-Line & Batch Files  in Windows XP stx, acp, ctl - Steven (2006-10-05)
- ahdl — Altera AHDL  stx - Сергей (2006-09-27)
- jam — JAM  Programming and Test Language Specification stx - Eilrem Fernandez (2006-09-13)
- lua51 — Lua 5.1  stx - Barry Fam (2006-09-04)
- opal — ObjectPAL  stx - Mirco Malaguti c/o Ingenia (2006-08-28)
- bf42 — Battlefield 1942  stx - Craig Gruenwald (2006-08-22)
- easytrieve — CA-Easytrieve Plus 6.3  stx - Alex Mohan (2006-08-04)
- x3d2 — X3D  acp, template - Sven-Erik Tiberg (2006-07-24)
- nqc2 — nqc (not quite c)  stx - Splash (2006-06-27)
- ws_ftp — WS_FTP Setting files  (.ini) stx - Valerio Capello (2006-06-24)
- weblogiclog — WebLogic Logs  stx - Arvind Tiwari (2006-06-01)
- lua3 — LUA for FEMM  stx - Lotfi BAGHLI (2006-05-26)
- escript3 — POL 96 eScript  stx, acp, ctl - Danielle Elora (2006-05-03)
- mpasm — PIC Microcontroller  (MPASM) stx - Saugata Ghosh (2006-04-28)
- hx — haXe  stx - Michael Pliskin (2006-04-15)
- doxygen — Doxygen  configuration file stx - Elias Bachaalany (2006-04-06)
- mud — MUD  (Multi User Dungeon) stx - Valerio Capello (2006-04-04)
- monad — Monad  shell stx, acp - Troy Larson (2006-03-27)
- phouse — PowerHouse  stx - Roberto Carlos Arriaga (2006-03-07)
- tcent — Teamcenter enterprise  stx, acp - Tarun Dhillon (2006-03-07)
- d2 — D language  stx - Chris Nicholson-Sauls (2006-02-18)
- director — Macromedia Director MX 2004 JavaScript  stx - John Craig (2006-02-17)
- asm2 — Win32 ASM  stx - kylin (2006-02-03)
- pir — Parrot Virtual Machine PIR  stx, acp - Klaas-Jan Stol (2006-01-27)
- psft — PeopleCode  stx - Dean Morris (2006-01-26)
- sqr3 — SQR  (PeopleSoft) stx - Dean Morris (2006-01-26)
- ruby2 — Ruby  stx, acp - Jonghee Park (2006-01-24)
- xnu — Microsiga Protheus menu (*.xnu)  stx - Dellano, Winston (2006-01-21)
- livelink — LiveLink Script  stx - Steve Wilkinson (2006-01-18)
- cfdg — Content Free (CFDG)  stx, acp, ctl - Adam Pocs (2006-01-16)
- bbcode — phpBB BBCode  stx, acp, ctl - Andre Lorbach (2006-01-14)
- whf2 — WHF  stx - mlmworld (2005-12-26)
- au3 — AU3 | AutoIt Script 3  stx - rgv151 [phpirx] (2005-12-21)
- ti_c6000 — TI c6000 and ST10 C&C++  stx, acp - Qiu, John (2005-12-16)
- srl — SRL  stx, acp - Cyril George (2005-12-12)
- asm — ASM  stx - 翟党伟 (2005-12-07)
- zmud — zMUD settings  stx - Mathew Walls (2005-12-06)
- asm_acp — ASM  acp - XueZhi Xing (2005-11-23)
- d3 — D3Script(Doom3Script)  stx - Sebastiaan Dammann (2005-11-21)
- qpp — Qpp  (MasterCraft) stx - Sam Samander (2005-11-18)
- idc — IDA script  stx - Elias Bachaalany (2005-11-16)
- flash8 — Flash 8 AS2 + Zinc 2.5 mdm{script} 2.0  stx - Simon Robertson (2005-10-21)
- cicode — CiCode  stx, acp, ctl - Mark Davies (2005-10-07)
- mel70 — Maya 7.0 Embeded Language (Mel)  stx - David Chen (2005-09-24)
- e — e  (Cadence-Verisity Hardware Verification Language) stx - James Parker (2005-09-16)
- clearcase2 — ClearCase Software Configuration Managment  stx - Greg Presedo-Floyd (2005-09-07)
- abinitio — Ab Initio  stx - Saikat Basak (2005-09-02)
- as2-dc — Flash MX 2004 ActionScript  2.0 stx, acp, ctl, template - Darius Letterman (2005-08-26)
- openscript — OpenScript  of SumTotal's Toolbook II Instructor version 8.1 stx - Martin Blenk (2005-08-11)
- mapfile — Map  for Minnesota MapServer stx - Phanu Uthaisri (2005-08-08)
- nant — NAnt  0.85 rc3 stx - W. Jordan (2005-08-03)
- wac — WAC  stx, ctl - Mats Lindblad (2005-07-29)
- wap-jacl — WAP  (WSAdmin Automation Platform) for IBM Webshere stx - Andy Johnson (2005-06-30)
- trainz — Trainz Railroad Simulator  stx - Bill Waggoner (2005-06-20)
- train — Train Simulator  stx - Saikat Basak (2005-06-15)
- whf — WHF  stx - kelter (2005-06-13)
- escript2 — POL .095 eScript  ctl - Tim Barkus (2005-06-06)
- maki — MAKI  stx, acp, template - Rohan Prabhu (2005-05-19)
- abap_n_bsp — BSP & ABAP  stx, template - 이상민 (2005-05-18)
- phpbb — phpBB EasyMOD  stx - Brett Patterson (2005-05-04)
- perforce — Perforce  Software Configuration Managment stx - Greg Presedo-Floyd (2005-04-30)
- psl — PSL modified VHDL  (Accellera verification standard) stx - jim parker (2005-04-20)
- q2cfg — Quake 2 config  stx - wert (2005-03-26)
- ada_2020 — Ada Language  stx - Greg Presedo-Floyd (2005-03-22)
- wsc — WSC (Windows Script Components)  stx - Jason L. Musgrove (2005-03-18)
- aml — ArcInfo Macro Language (AML)  stx - Curtis Price (2005-03-03)
- autoit3 — AutoIt3  v3.0.103 stx, ctl - Jay Hegener (2005-02-10)
- olie — OLIE Scripting  stx - Travis Owens (2005-02-09)
- jbc — jBC  (jBase) stx - Wesley Hartford (2005-01-18)
- shader — Shader Language  (Dx8 or higher) stx - Siney (2005-01-13)
- acp — EditPlus auto completion file  stx - VolkaR (2004-12-08)
- ctl — EditPlus cliptext file  stx - VolkaR (2004-12-08)
- stx — EditPlus syntax file  stx - VolkaR (2004-12-08)
- haskell2 — Haskell  stx - Fred Lira (2004-11-22)
- euphoria2 — Euphoria  stx, acp - Ali Jahanshiri (2004-11-16)
- bat2 — DOS BAT  stx - Andrija Matkovic (2004-11-04)
- properties2 — .properties  stx - LO Siu (2004-10-19)
- x3d — X3D  stx - Ben S (2004-10-04)
- ubb — Tuxedo ubb.fd  stx - Shi, Nick (2004-10-01)
- spss — SPSS  stx - T-MOB (2004-09-21)
- doom3 — Doom3  file formats stx - The Duckman (2004-09-19)
- gsc1_1 — Call of Duty  script stx - The Duckman (2004-09-19)
- tomr5 — Tridion R5  stx - Thomas Hoffmann (2004-08-04)
- nagios — Nagios  Object Configuration stx - Kelvin Wu (2004-07-29)
- pvcs — PVCS  Configuration Builder stx - Derli Marcochi (2004-07-25)
- ferm — FERM  stx - Marti (2004-07-24)
- as2 — Flash MX 2004 ActionScript 2.0  stx, template - Roland Schaer (2004-07-15)
- epstx_d — D Programming Language  stx - Marti (2004-07-03)
- cfml — Coldfusion 4.5.1 CFML  stx, acp, ctl - 2RTFM (2004-06-20)
- brew — Brew  stx, template - Bae Hee-yeol (2004-05-24)
- symbian_bldinf — Symbian bld info file  stx - John Jeongwoo Kim (2004-05-12)
- symbian_mmp — Symbian mmp project file  stx - John Jeongwoo Kim (2004-05-12)
- symbian_rss_hrh_rh — Symbian/Nokia Series60 app resouce file  stx - John Jeongwoo Kim (2004-05-12)
- nsis2_stx — NSIS2  stx - Alexander Pham (2004-04-24)
- sumovolleyball — SumoVolleyBall  stx - Daniel Gimenez (2004-04-14)
- ttcn3 — TTCN-3  stx - Catalin Doras (2004-03-26)
- lua2 — Lua  stx - Aleksandar Zunic (2004-03-05)
- ci-link — CI-Link  script stx - Christian Gregoire (2004-03-03)
- sch — Amdocs Clarify  Database schema stx - Nick Shi (2004-02-16)
- tiki — Tiki Wiki  ctl - Steve (2004-02-03)
- vfp2 — Visual FoxPro 8  stx, acp, template - Luyis (2004-01-30)
- fractal — Fractal formulas  for ultra fractal - Mauricio Andrade (2004-01-23)
- xaraya — Xaraya  Block Layout Template, API and other module development - J. Cox (2004-01-21)
- amx — AMX  Small Script Engine stx - Jung In Jae (2004-01-20)
- rpl — RPL  stx, acp, ctl, template - Alejo Jimenez Chong (2004-01-19)
- ldml — Lasso Script  (LDML) stx - Don Rickman (2004-01-07)
- txl — Tree Xformation Language (TXL)  stx, acp, template - José Carlos Júnior (2004-01-02)
- ansys — ansys 5.7  stx - Jeroen Groenendijk (2003-12-30)
- sphere — SphereServer  stx - Swindler (2003-12-22)
- try — TRY  script language for Symbian OS stx, acp - John Dryselius (2003-12-13)
- gauss2 — GAUSS v6.0  stx - Yun Yeo In (2003-11-26)
- nmenu — Novell Menu System Script  stx - Esteban Bruno (2003-11-20)
- tg — True Grid  stx - Christophe DUFEY (2003-11-17)
- glpk — GLPK  stx - Samik Raychaudhuri (2003-11-04)
- bcx — BCX [Basic to C Translator]  stx - sokoo (2003-10-29)
- miva_ctl — Mivascript  version 3.x ctl - Tim Barkus (2003-10-22)
- lsrc — LiteStep  stx, acp - Alberto Cavalin (2003-10-21)
- maxscript — Maxscript  stx - H. W. Jones. (2003-10-09)
- d — D language  stx - Anttu Kalmbach (2003-10-06)
- sphere_99z — Sphere  stx, acp, ctl - Dennis Müller (2003-09-29)
- bolero — Bolero  stx - Marina Cuello (2003-09-04)
- mirc-stx — mIRC  6.03 stx, acp, ctl - Fazuul@StarChat (2003-08-16)
- jass — Jass  (Warcraft 3) stx, acp - Jan Fischer (2003-08-13)
- glslang — OpenGL Shading  stx, acp - Andriy Yaromenok (2003-07-31)
- properties — .properties  stx - VinodKumar D (2003-07-30)
- big5code — Big5 code  ctl - Edward Huang (2003-07-29)
- dbatch — DBatch  stx - Dorothy Molloy (2003-07-28)
- iptables — Linux IPTABLES  stx - Iván Stepaniuk (2003-07-24)
- nsis2 — NSIS 2.0 beta 4  stx - Yubin Lim (2003-07-23)
- asn.1 — Asn.1  stx, template - Avin Patel (2003-07-22)
- fff — Folio Flat File & Folio Definition File  stx - JPORTA (2003-07-17)
- ftpd — RaidenFTPD  stx, template - Roman Drouart (2003-07-16)
- cast3m — CASTEM  (Finite Element code) stx - François NUNIO (2003-07-10)
- tasker_script — Tasker Script  (Vista Software) stx, ctl - Mark Chong (2003-07-08)
- matlabr12 — Matlab  stx, acp - E. Arturo Solis N (2003-07-05)
- msil — MSIL  (Microsoft Intermediate Language) stx - Ken Arway (2003-07-04)
- httpd.conf — Apache2  stx - Stoyan Dimitrov (2003-07-02)
- clipper52 — Clipper 5.2  stx - tinb b (2003-06-28)
- fortran77pvm — Fortran 77  with the PVM (Parallel Virtual Machine) stx - Marco Lackovic (2003-06-25)
- robo-ftp — Robo-FTP  (1.44,1.50beta) stx, ctl, acp - DKMan (2003-06-16)
- latexctl — Latex  ctl - Pawel Mazur (2003-06-14)
- vlisp2 — VisualLisp  stx - Andrey Marinov (2003-06-11)
- adams_as_stx — ActionScript  (Flash MX) stx - Adam Danforth (2003-06-06)
-  — Zillions of Games 2  stx, ctl, acp for ZRF game rules files - Jeff Mallett (2003-05-14)
- mof — MOF  (Managed Object Format) used by WBEM stx - Joseph Crawford (2003-05-13)
- spin — Promela/SPIN  stx - Somogyi Erzsébet (2003-05-08)
- postscript2 — Postscript  stx - Daniel Dekany (2003-05-01)
- latex3 — LaTex  stx - ky anh (2003-04-29)
- sphere99x5 — Sphere 99x5  stx, acp - Michael Scarito (2003-04-28)
- toolsworks — Pitrinec Macro ToolsWorks  stx, acp, ctl, template - Steven (2003-04-21)
- renderman — Renderman  Shading Language, Interface Bytestream stx - Esteban Quijano (2003-04-18)
- dylan — Dylan  stx - Ralph Hinken (2003-04-10)
- coldfusionmx — ColdFusion MX  stx - Samuel Neff (2003-04-06)
- msm-m — MUMPS M  stx, acp - Vasily Vl. Suhachev (2003-04-05)
- nsis_v2.0b3 — NSIS  2.0b3 stx - Werner BEROUX (2003-04-01)
- bpal — BPAL  (BridgePoint Action Language) stx, acp - Leon Starr (2003-03-30)
- avs — AviSynth  2.5 stx - Maxim (2003-03-27)
- ksh — Korn Shell  stx - Blake Symonds (2003-03-26)
- abal — ABAL  stx - Damiani Lamberto (2003-03-25)
- clips — CLIPS  stx - Yu Luo (2003-03-15)
- vm — Velocity  stx - park sung bum (2003-03-03)
- nsis_2b1 — NSIS 2  beta 1 stx - LitOff (2003-02-20)
- 4test — 4Test  stx - Marc-André Genest (2003-02-19)
- autoit264 — AutoIt  2.64 stx, ctl - Robert Olsen (2003-02-14)
- scilab — Scilab  stx, acp, template - Surendu Korgaokar (2003-02-04)
- tcltk8 — Tcl/Tk  v.8.3 stx, acp - Thanya Boonsiri (2003-01-14)
- pgn — PGN  stx, ctl - Chazzz Fishburn (2003-01-04)
- aj_stx — AspectJ  stx - Eric Simmerman (2002-12-14)
- kal — KAL  Kappa-pc application language stx, acp - Juan Morato Moscardo (2002-12-14)
- funnelweb — FunnelWeb  stx, template - Min Huang (2002-12-10)
- cl — COOL  (Classroom Object Oriented Language) stx - Min Huang (2002-12-06)
- informix4gl — Informix 4gl  acp - Waxman, Xeth (2002-12-04)
- essbase — Hyperion Essbase  stx, acp - Cristiano Leite (2002-12-03)
- arff — ARFF  (Attribute Relation File Format) stx - Tiago Sousa & Vitor Tapadas (2002-11-23)
- flashmx2 — Flash MX Actionscript  stx - Joseph Magnani (2002-11-17)
- parallaxis — Parallaxis  language stx- Alexandru Savescu (2002-11-15)
- ut2003script — UT2003 Script  stx - Michiel 'El Muerte' Hendriks (2002-10-28)
- mason — Mason  stx - David R. Baird (2002-10-22)
- uc4 — UC4 Script  stx, acp - Sebastian Will (2002-10-12)
- mad_hdl — VHDL and Verilog  stx, acp, ctl, template - MAD (2002-09-26)
- dtd2 — DTD  ctl - daemorhedron (2002-09-17)
- oberon — Oberon  stx - Andrea Rezzonico (2002-09-06)
- webdna — WebDNA  (Webcatalog) stx, ctl - Gary Krockover (2002-08-31)
- escript_pol94 — POL .94 Core  scripting Language stx - Greetz Marco (2002-08-21)
- ml2mll — ML2/MLL  stx, acp - Mukund (2002-08-16)
- matlabr12.1 — Matlab R12  stx - Topvis Liu (2002-08-15)
- apache_config_perl_ssl — Apache configuration  with mod_perl and mod_ssl directives stx - Valerio Capello, Thomas Lochmatter (2002-08-03)
- c-al — Navision Financials C/AL  stx, acp, ctl - Alexander Zakharevich (2002-07-31)
- t900h2 — Toshiba /16 32 CPU  stx - Rex Gilfillan (2002-07-25)
- sml4 — Standard ML  stx - Florian Mücke (2002-07-08)
- reg2 — Registry  stx - Rohan Chopra (2002-06-28)
- coldfusion2 — ColdFusion  stx, acp - Brendon Dimasi (2002-06-25)
- abel — Abel  stx - 김홍준 (2002-06-08)
- gulzar-cobol — COBOL  stx ,acp, ctl, template - Gulzarilal Jena (2002-06-07)
- mqwcl — MoreQuakeWorld  stx - Scr34m (2002-05-25)
- mdl — MDL  (Microstation Development Language) stx - Amzad Ali Khan (2002-05-01)
- ep-gl — OpenGL & C/C++  stx, ctl - Edgard Lindner (2002-04-30)
- codewallet — Developer One CodeWallet Pro 3.x,4.x  stx, template - Kim Yong Woo (2002-04-26)
- pqs — Partition Magic Scripts  stx - Elias Bachaalany (2002-04-06)
- as — Flash MX ActionScript  stx, acp - Aqeel A Malik (2002-03-30)
- eggdroptcl — Eggdrop and TCL  stx - Ed Webber (2002-03-28)
- ant — Ant  stx - Paolo Miola (2002-03-20)
- lua — Lua  stx - Pridham, Paul (2002-03-15)
- autolev — Autolev  stx - Worapat Nukulwuthiopas (2002-03-13)
- 4voiceadl — 4Voice/ADL  stx, acp, ctl - Alex Keene (2002-03-08)
- gams — GAMS  stx - Martin Cicowiez (2002-03-07)
- inf — INF  files stx - Andrew Gray (2002-03-06)
- php_config — PHP configuration  stx - Valerio Capello (2002-03-04)
- mysql_config — MySQL configuration  stx - Valerio Capello (2002-03-04)
- encodings — yEnc (.ntx), UU (Unix2Unix), Base64, MIME  stx - Valerio Capello (2002-03-04)
- apache_config — Apache configuration  stx - Valerio Capello (2002-03-04)
- fill — Lorem Ipsum  filler text ctl - Daniel Amos (2002-03-02)
- tcal — TCAL  stx - 박상진 (2002-02-26)
- vp — VP  stx - Guillermo Rodriguez Garcia (2002-02-16)
- st — Smalltalk  stx - Marcio Marchini (2002-02-07)
- modula3 — Modula-3  stx - Marcio Marchini (2002-02-06)
- ehealth — Concord Network Health  customer development stx, ctl - Percy Piccoli (2002-01-31)
- nqc — NQC(Not Quite C)  stx - Shin Yoo (2002-01-30)
- ftp — FTP Scripting  stx, ctl, template - Sergey R. Lisin (2002-01-28)
- supr — Suprtool  4GL application stx - Eric Wahner (2002-01-18)
- informix2 — Informix  ctl, acp, template - Enrique Ferreyra (2002-01-15)
- kea31macro — KEAterm  v3.1 macros stx - David Kelly (2001-12-15)
- pmsl — Pagemaker Script Language  stx, ctl - Nikita (2001-12-14)
- mathematica — Mathematica  stx - Oleg Izmerly (2001-11-29)
- r — S programming language  stx, acp - Hans W. Borchers (2001-11-23)
- pml — Palm Markup Language (PML)  ctl - Alberto M.F. (2001-11-20)
- ofx — OFX  (Open Financial Exchange) / SGML stx - Valerio Capello (2001-11-16)
- flasm132 — Flasm 132  stx, acp, ctl - Albert C. Chosky (2001-11-12)
- sum — Sum specification language  stx - Jonathan Uy (2001-11-02)
- coldfusion — ColdFusion  4.5 and 5.0 stx - Mark Skeet (2001-11-02)
- ls — LScript  stx - KirillKirsanov (2001-10-29)
- comal2 — COMAL  stx - Valerio Capello (2001-10-29)
- svg-smil — SVG-SMIL  stx - Yan Bilik (2001-10-27)
- amigados — AmigaDOS  scripting stx - Valerio Capello (2001-10-10)
- dialupscp — Windows DialUp scripting  stx - Valerio Capello (2001-10-10)
- evel_plgin — Evidence Eliminator plugin  stx - Valerio Capello (2001-10-10)
- getrt_log — GetRight logs  stx - Valerio Capello (2001-10-10)
- logobk — Berkeley Logo  stx - Valerio Capello (2001-10-10)
- mirc_log — mIRC logs  stx - Valerio Capello (2001-10-10)
- msdos — MS-DOS / Windows scripting  stx - Valerio Capello (2001-10-10)
- nix — Unix/Linux  scripting stx - Valerio Capello (2001-10-10)
- rtf — RTF - Rich Text Format  stx - Valerio Capello (2001-10-10)
- irc_commands — IRC  commands stx - Valerio Capello (2001-10-09)
- mmbscript — MultimediBuilder  script language (MMS) 1.0 stx, acp, ctl, template - Babailiica (2001-10-09)
- autoit261 — AutoIt  2.61 stx, acp, ctl - Brian Lalonde (2001-10-05)
- rss — RDF Site Summary (RSS)  1.0 stx, acp, ctl - Brian Lalonde (2001-10-05)
- ws56 — Windows Scripting  5.6 Pack stx, acp, ctl - Brian Lalonde (2001-05-18)
- bibtex2 — bibtex  stx, acp template - Roman Morawek (2001-09-28)
- kix32 — KiXtart  stx, acp, ctl, template - Petr Navrátil (2001-09-28)
- bibtex — bibTeX  stx - Oleg Izmerly (2001-09-24)
- spl — Oracle Express SPL  stx - James Anderson (2001-09-01)
- mel_stx — Maya Embeded Language (Mel)  stx, acp, ctl - Perse Pers (2001-08-28)
- sql2000a — Microsoft SQL Server 2000  stx - Jeff Humphry fl (2001-08-24)
- dtd — DTD  stx - Pat Anderson (2001-08-22)
- analog — Analog Server Log Tool CFG  stx - Chris Bloom (2001-08-17)
- uscript — UnrealScript  stx - MegaBrian (2001-08-09)
- nftp — nFTP  stx - sOLARiZ (2001-08-07)
- flash5acp — Flash 5  acp - Robin Debreuil (2001-07-24)
- cisco — Cisco  Router Configuration file stx - Evandro Silva Stein (2001-07-19)
- xml2 — XML  stx - Veiko (2001-07-16)
- informix — Informix 4GL  stx - Adarsh Smitha Premalini and Rohan (2001-07-13)
- vrml2 — VRML  2.0 stx - Tanyi (2001-06-25)
- prolog2 — Prolog  stx - Martin Sondergaard (2001-06-21)
- nsi — NSIS  acp - Idan Cohen (2001-06-19)
- oui — Oracle Universal Installer  stx - Stefan Oehrli (2001-06-16)
- formula — FORMULA++  stx - IBIS (2001-06-15)
- ms_shell_scripts — Microsoft Shell Scripts  stx - Greg Presedo-Floyd (2001-03-22)
- pb — PowerBuilder  stx - Thomas Kromm (2001-05-31)
- configspec — Rational ClearCase  config spec stx - Brett Pantalone (2001-05-26)
- dtml — Zope DTML  stx, acp and ctl - Keks (2001-05-18)
- ms — Maple V  stx - Leon Zupancic (2001-05-18)
- top_modula — TopSpeed Modula 2  stx - Antonio Mana Gomez (2001-05-18)
- v%2b — V+  stx - Robert Walters (2001-05-17)
- clarion — Clarion  stx, ctl - Trond Eirik Paulsen (2001-05-15)
- progress2 — Progress v9  and Progress WebSpeed stx - Tim Huffam (2001-05-05)
- cmd — DOS/NT batch  stx - Tim Huffam (2001-05-05)
- flash5_ctl_file — Flash 5  ctl - Gregg G. Brown (2001-04-30)
- nsis14beta — Nullsoft Installation System  script *.nsi stx - Cha Gi-hyun (2001-04-26)
- asn — ASN.1  stx - Sandor Hojtsy (2001-04-21)
- midl2 — MIDL  stx - Joseph Dempsey (2001-04-19)
- asn1 — MIB  development stx - John-Paul Foster (2001-04-19)
- sasdata — SAS  ctl - Richard Rodger (2001-04-14)
- sml3 — SML  stx - Dave Thomas (2001-04-06)
- vfp — Visual FoxPro  6.0 and 7.0 stx, acp and ctl - Andres Martinez (2001-03-31)
- nasm — NASM/TASM/MASM  stx - Elias Bachaalany (2001-03-22)
- asx — Microsoft Windows Media Metafile  *.asx;*.wvx;*.wax;*.wmx stx - Cha Gi-hyun (2001-03-22)
- escript — eScript  stx - Marco Goetze (2001-03-15)
- rc — Litestep *.rc  stx - Ravindra Maharaj (2001-03-15)
- wfa — Q3A  script with WFA stx - Choppi-xHK- (2001-03-15)
- d2w — IBM Marco  stx - Edward Coyle (2001-03-15)
- sqr_oracle_peoplesoft — SQR  (PeopleSoft) stx and acp - Dean Morris (2001-03-15)
- sap2000 — SAP2000  stx - Lee Yong (2001-03-15)
- batch — DOS Batch files  stx - Eric (2001-03-09)
- sametime — Lotus Sametime  stx - Klaus Rusch (2001-03-09)
- quake3configs — Quake 3  Config stx - Dave (2001-03-03)
- asm5 — Win32 ASM  stx of MASM with API declaration stx - Unknown (2001-02-26)
- mel — MEL  (Maya Embedded Language) stx - Theodore Bialek (2001-02-24)
- asci — Visual LISP  (AutoCAD 2000) stx - Troy Gates (2001-02-24)
- ruby — Ruby  stx - Tomasz Machalski (2001-02-21)
- wsf — Windows Script File  (wsf) ctl and template - Bob Boffin (2001-02-16)
- 68k — 68k  stx - Eddy Lee (2001-02-12)
- ia32asm — IA32 asm  stx - Piotr Stolarz (2001-02-05)
- jrules — JRules2.0  stx - Lionel Schwarz (2001-02-03)
- realfiles — Real Networks  .smil, .pix, and text stx, ctl - Matt Fletcher (2001-01-26)
- fortran2 — Fortran77  stx - ERGUN KOCAK (2001-01-16)
- asm4 — Microchip's PIC16F84  ASM stx - Victor Marinov (2001-01-16)
- inno — Inno Setup Scripts  stx - Oort van, M.R.S.J. (2001-01-15)
- rebol — REBOL  stx - Gunjan Karun (2001-01-10)
- reg — Windows Registry  stx - Tibor Doza (2001-01-04)
- prolog — SWI Prolog  stx - Greg Gauthier (2000-12-29)
- ksx1001 — KS X 1001  special characters ctl - Lee Dae Kyu (2000-12-08)
- karel — Karel++  stx - T Brown (2000-12-06)
- comal — Unicomal  stx - Karlheinz Nester (2000-11-23)
- ocaml — Objective CAML  stx - Remik Ziemlinski (2000-11-14)
- symbols — Korean Symbols  ctl - JNGON (2000-11-04)
- endnotes — endnotes  ctl - Michael Mandelartz (2000-10-28)
- occam — Occam  stx - Andy Secker (2000-10-25)
- sas — SAS  stx - Brian Rosson (2000-10-25)
- tcltk2 — Tcl/Tk  stx - Prasun Kumar (2000-10-10)
- flash5 — Flash 5  action script stx - Torgny Bjers (2000-10-04)
- baanscript — Baan IV  script stx - Travis Kleckner (2000-10-04)
- dns — DNS  config files stx - Peter Forret (2000-09-22)
- dcl — DCL  stx file for AutoCAD - Alexander Sherman (2000-09-22)
- oscript — OScript  (OpenText's Livelink 8.1.5) stx, acp, ctl files - Frank Jordan (2000-09-22)
- vbnet — VB.NET  stx, acp and template - Wynn Netherland (2000-09-02)
- stata — Stata  6.0 stx file - Owen Williams (2000-09-02)
- hmtemplates — HyperMesh  export templates (Altair Engineering) stx file - Thierry Bersot (2000-09-02)
- templex — Templex  (Altair Engineering) stx file - Shawn Freeman (2000-09-01)
- tclss — tcl  with Vignette StoryServer Extensions stx file - Shaun Batterton (2000-09-01)
- svg — Scalable Vector Graphics  stx file - Stefan Goessner (2000-08-30)
- gauss — Gauss  stx file - Owen Williams (2000-08-29)
- abap — ABAP/4  stx file - Wander Rodrigues (2000-08-29)
- ldapschema — LDAP Schema  ctl and stx - Damian Gajda (2000-08-25)
- xsl — XSL  stx (updated) - Fotis Jannidis (2000-08-05)
- clipper — Clipper  stx - Anske Schaap (2000-08-02)
- smil3 — SMIL  stx - Chris Beswick (2000-07-19)
- apache — Apache and IBM HTTP Server httpd.conf  stx - Olivier Daury (2000-07-01)
- mirc — mIRC  Script stx (updated) - ]{arhu (2000-06-17)
- gle — GLE  professional graphics language stx - Vincent LaBella (2000-06-17)
- teraterm — Tera Term  macro and keymap stx - Leandro Lucarella (2000-06-17)
- unrealscript — UnrealScript  stx, acp and tmeplate - Brian Ober (2000-06-17)
- mivaacp — Miva Script  3.70 acp - Adam Denning (2000-06-17)
- ssi — Server Side Includes  ctl - Eduardo Rodriguez (2000-06-17)
- qc_stx — QuakeC  stx - SteP (2000-06-17)
- express — Oracle Express  stx, ctl, and acp - Tim Allen (2000-06-17)
- inform — Inform  stx - Stefano Gaburri (2000-06-17)
- lscript — Lightwave LScript  stx - Humasect (2000-05-08)
- swift — Swift Generator  stx - Torgny Bjers (2000-05-05)
- awk — AWK  stx, ctl and acp - Martin Freedman (2000-05-02)
- lingo — Lingo  stx - Martin Wood (2000-04-27)
- clearcase — Clearcase  Snapshot View Updates stx - Greg Presedo-Floyd (2000-04-12)
- lexyacc — Lex and Yacc  stx - Richard Spackmann (2000-04-10)
- vhdl_plus — VHDL  acp and template - Eldon Hiebert (2000-03-30)
- rose_database — Rose database  internal stx - Greg Presedo-Floyd (2000-03-24)
- rational_suite_menu — Rational Suite  Menu Extension stx - Greg Presedo-Floyd (2000-03-23)
- dataflex — Dataflex  stx and acp - Frank Juergen Knaesel (2000-03-10)
- iishield60 — InstallScript  for InstallShield 6.0 stx - Zhengrong Wang (2000-03-03)
- omnimark — Omnimark  stx and acp - Olivier Oudry (2000-03-01)
- makefile — Makefile  stx - Richard Spackmann (2000-02-18)
- avr — AVR processor  stx - Ingmar & Eija Meins (2000-02-18)
- latex2 — LaTeX  stx - Frank Dutenhoefer (2000-02-16)
- sml2 — SML/NJ 97  language stx, ctl and acp - Chris Gilman
- mtagi — Meta tags  ctl - Lukasz Pio Biegaj (2000-02-11)
- winbatch — WinBatch  stx - Kevin D. Bell (2000-02-01)
- sml — Standard ML  stx - Adam Hasselbalch Hansen (1/15/2000)
- vgl — VGL  stx and ctl - Christopher E. Maynard (1/12/2000)
- ctp — Civilization Call to Power  stx, acp and ctl - Olivier Daury (1/3/2000)
- adams — ADAMS  stx, acp and ctl - Jesper Slattengren (12/4/1999)
- cf_editplus_1beta1 — ColdFusion  stx - Tad Murphy (11/29/1999)
- dbase — DBASE V DOS  stx - Gerald Flossmann (11/23/1999)
- smil2 — SMIL  ctl - Jürgen Hentrich (11/13/1999)
- tcltk — TclTk  stx - George Moga (11/11/1999)
- pilrc — Palm Pilot's PilRC  stx and acp - Amir Harush (11/11/1999)
- sx — SX (Scenix Semiconductor)  micro-controllers stx - Wing Poon (11/4/1999)
- me10 — ME10-8.7  macro-script stx - Matthias Doescher (10/30/99)
- ada — Ada  stx,ctl and template - Andrew Wutke (10/18/99)
- vpro5 — Visual Pro/5  stx and acp - Daniel Ortiz (10/18/99)
- rexx — Rexx  stx and template - Chris Fierros (10/8/99)
- haskell — Haskell  stx - Alex Salamakha (10/7/99)
- mfcobol — Cobol  stx and ctl - James McMullan (10/5/99)
- tcl-acp — TCL  acp - Jason Manning (9/23/99)
- satellite — Satellite Forms  stx and template - Jack Wilkins (9/18/99)
- tsp — TSP  stx - Byungwook Choi (9/8/99)
- mrtgcfg — MRTG  mrtg.cfg stx and ctl - Olivier Daury (9/2/99)
- latex — LaTeX  stx - Choi Jin-Ho (8/24/99)
- wml2 — WML 1.1 for WAP  stx and ctl - Sami Korban (8/19/99)
- vhdl — VHDL  stx - Lee KwangHyun (8/17/99)
- dxl — DXL  stx and acp - Chris Caron (8/5/99)
- jamini — JAM INI  stx - Derli Marcochi (8/2/99)
- sqr — SQR  stx and acp - Daniel Damas (7/23/99)
- mush — Mush softcode  stx - Andrew Gray (7/21/99)
- taclMacr — Tandem  stx for TACL-macro's/aliases/routines/delta's - Jacobs, Raymond (7/16/99)
- kix — KIXtart 95  stx - Nick Morris (6/25/99)
- progress — Progress v8.0  stx, acp and ctl - Satian Sae-Tieo (6/24/99)
- miva — Miva Merchant v1.22  with Empressa Engine 3.57 stx and ctl. - Greg Donald (6/17/99)
- neuronc — Neuron C  stx, ctl and acp - Sylwester Kapanowski (6/15/99)
- jpl — JPL  stx, ctl and acp - Derli Marcochi (6/8/99)
- rgbcolors — RGB  ctl - Peter Norris (5/31/99)
- shell — Korn/Bourne Shell  stx - Presedo-Floyd, Greg (5/20/99)
- euphoria — Euphoria  stx - Brett Pantalone (5/15/99)
- tex — TeX  stx - Zuoliang Hou (5/12/99)
- postscript — PostScript  stx - Sangho Cho (5/5/99)
- csh — UNIX c-shell script  stx - Anders Lind (5/1/99)
- ample — AMPLE  stx, ctl, acp and template - Anders Lind (5/1/99)
- notes46nfc — Lotus Notes  @functions and @commands stx, ctl, acp and template - Benjamin Bellamy (4/27/99)
- notes46lss — Lotus Notes agents  stx, ctl, acp and template - Benjamin Bellamy (4/27/99)
- pierrectl — Smilies and country codes  ctl - Pierre Chopot (4/20/99)
- verilog — Verilog  stx - Shaun Reemeyer (4/20/99)
- admin — Policy templates  (*.adm) stx - Jasper Luiten (4/10/99)
- wml — Web+  language stx - Jerry Singh (4/9/99)
- pli — PL/1  stx for PLIV2R3 and PLI LE-MVS - Bub (4/9/99)
- command — DOS/NT Batch  stx - Jon Ormond (3/28/99)
- modula2 — Modula 2  stx, acp and ctl (3/12/99)
- cobol — COBOL  stx - Jean-Sebastien Bournival & Carl Godbout (3/4/99)
- autolisp — AutoCAD  AutoLisp stx - Steve Wildow (2/12/99)
- matlab42 — Matlab 4.2  stx - Yannick Sustrac (1/31/99)
- palm_casl — CASL for PalmPilot  stx, acp and ctl - Stefan Brueck (1/25/99)
- smil — SMIL  ctl - Greg Ste.Marie (1/17/99)
- uploadep — FTP Upload Extension  which can be incorporated into EditPlus as a user tool and used to automate an FTP upload, - Josh Reichard (1/13/99)
- verilog_stx — Verilog  stx - Brian S. Smith (1/6/99)
- gdl — ArchiCAD 6.0 GDL  stx, acp and ctl - Akos Somorjai & Gabor Kovacs P. (1/6/99)
- vrml — VRML  stx which includes all nodes and fields that exist on vrml - Amir Szekely (1/2/99)
- eiffel — Eiffel  stx - Koray Erkan (12/28/98)
- idl — OMG's IDL  stx - Renzo Zanelli (12/19/98)
- magik — Smallworld Magik  of Smallworld GIS Product stx and acp - Han, Man Yong (12/11/98)
- fortran — FORTRAN  stx - Federico Pohl (12/6/98)
- tms320_c3x — TI TMS320-C3x  compiled with TI ASM30 or starter kit DSK-C31 stx - Yannick Sustrac (11/25/98)
- adsp_2106x — ASM analog device adsp2106x  DSPs - Yannick Sustrac (11/22/98)
- ini — Windows .ini  file stx - Indrek Toom (11/21/98)
- midl — MIDL (*.IDL, *.ODL)  stx - Howard Kapustein (10/23/98)
- tcl — TCL  programming language stx - Peter J. Rzeminski II (10/9/98)
- vhdl_stx — VHDL  stx - Justin Scout (10/5/98)
- opl — Psion OPL  stx - Martin Teucher (8/12/98)
- acucobol — AcuCOBOL GT 4.0  stx, acp and ctl - Corrado Capponi (8/11/98)
- bat — DOS batch  stx - Thomas Lamshoeft (8/11/98)
- ishield — InstallShield  5.0 stx - Thomas Lamshoeft (8/11/98)

### Color settings (6 entries)

- coal_mine — Coal Mine theme (dark mode only)  -  Matthew Power (2025-10-02)
- ColorSettings_dark — Dark theme  -  윤재만 (2022-08-29)
- MonoType_theme — MonoType theme  -  Cheolmin Kim (2020-02-21)
- Editplus_dark_theme_by_Dean — Dark theme by Dean Householder  -  Dean Householder (2019-06-06)
- dracula_for_editplus — Dracula theme  for EditPlus -  Jaehyun Lee (2019-02-22)
- EditPlus_Light-Dark_Themes — Light and Dark themes  for EditPlus - Valerio Capello (2019-01-17)
