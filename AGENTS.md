# AGENTS.md — EditCraft 工作区说明

EditCraft：复刻 EditPlus（ES-Computing）完整功能面的跨平台文本编辑器。界面库为 [CUI](https://github.com/yappologistic/CUI)（MIT，C99），**内嵌**于本仓库。当前状态（2026-12-05）：M0 已验收；M1 的 WP-11..19 已交付，02 矩阵 P0·M1 尚余 13 条未就绪（`docs/07` §3 WP-20；第二批的核心层已备好，命令待接线），156 条命令就绪，Debug/Release 各五套测试通过。启动 <200 ms 尚未稳定达标。M2 已启动：Preferences 的 Settings & Syntax 页首个切片支持新增、编辑、删除自定义文件类型，持久化名称、扩展名、STX/Host STX 与行注释。Func Pattern 可按文件类型保存函数识别规则。ACP、配色等仍待实现。已支持基本列选区、Fill Selection 的 Insert、Replace 和 Repeat 模式、Virtual Space、Fixed Column Paste、Function List、Document Template 和 Cliptext 多库管理、插入和多热点跳转。已支持自动换行（窗口边缘或格式列，可按 CR/LF 保存折行）、按文件类型的 Tab/Indent、Go to Line/Offset 与 Go to Column、空白符标记。多输入点和换行布局下的列选区仍待实施。权威进度见 `docs/07-实施路线.md` §3 与 §6。

## 构建与测试（Git Bash / Win32）

```bash
cmake -S . -B build && cmake --build build --config Debug   # MSVC /W4 零警告是门禁；assets/ 会复制到 build/Debug/
ctest --test-dir build -C Debug --output-on-failure          # ec_doc、ec_view、ec_syntax、ec_search、selftest 五套
build/Debug/ec_selftest.exe "$(cygpath -w /tmp/shots)"       # 无窗口自检 + 42 张界面 PNG
build/Debug/editcraft.exe [文件...]                           # 真实窗口；程序旁有 config/ 即便携模式
build/Debug/test_ec_syntax.exe <某个.stx>                     # 打印一个语法文件的解析结果
powershell -File tools/perf_win32.ps1                         # Debug/Release Win32 性能复测
```

改了 `third_party/cui/` 之后必须跑 CUI 回归：

```bash
cmake -S . -B build-cui -DEC_CUI_TESTS=ON -DEC_BUILD_APP=OFF -DEC_BUILD_SELFTEST=OFF
cmake --build build-cui --config Debug && ctest --test-dir build-cui -C Debug   # 30 项，约 2–5 分钟
```

测试约定：`tests/test_util.h` 提供 CHECK/随机数；MSVC 调试运行时已把断言重定向到 stderr（勿删，否则坏堆会弹对话框挂住测试）。自检程序用与真实程序相同的 `ec_app_frame`，喂输入用 `cui_input_*`，**不要**在自检里绕过输入钩子直接调命令。

## 架构边界（改动前必读）

- **`src/core/` 不 include 任何 CUI 头文件**——`ec_doc`（间隙缓冲 + 行索引 + 撤销）、`ec_view`（光标/选区/编辑操作）是纯 C99，全部行为靠单元测试锁定。改这里必须同时补测试。
- **命令只在帧开始处执行**：输入钩子（`src/app/app.c` 的 `ec_input`）只入队；命令可能弹文件对话框（阻塞），回调期间不能构建界面。
- **编辑器收键的判定是"没东西占键盘"**（`!menu_open && !dialog_open && !field_focused`），不是"编辑器有焦点"——焦点标记滞后一两帧，按后者判定会丢键（自检抓到过）。
- **命令表是唯一事实源**（`src/app/commands.c` 的 X 宏）：菜单树、默认键位、就绪标志、右键菜单都从它渲染。加命令 = 加一行 X 宏 + （如需）加菜单行 + 实现分支 + 设 ready。
- **CUI 修改规则**：只做加法或修缺陷，不改既有 API 行为；每项登记 `third_party/README.md`（C-1..C-4）并带 CUI 套件内的新测试；配套脚本 `tools/cui_local_changes.sh` 生成对上游的差异补丁。
- **核心层 API 的语义以测试为准**：发现调用方用错了，改调用方，不要改语义（例：`ec_doc_copy` 返回的是**整个区间的长度**而不是已拷贝的字节数，`test_ec_doc` 锁定了这一点）。
- **语法高亮**：`.stx` 解析与词法在 `src/core/ec_syntax*.c`（纯 C99，`test_ec_syntax` 用"逐字节着色图"断言）；文件类型表与语法文件查找在 `src/app/filetype.c`；`assets/syntax/*.stx` 是**本项目自写**的关键字表——ES-Computing 的 `.stx` 版权不属我们，不得拷入仓库。语法颜色一律映射到 CUI 主题色槽，不写死 RGB。
- **自动换行**：布局在 `src/core/ec_view_wrap.c`。显示行的绘制、命中、输入法锚点一律用 `ec_view_caret_row`/`ec_view_caret_x`，不用 `ec_view_row_of`（折行边界处两者不同，见 `docs/04` §5.6）。`ec_view_init` 只用于还不是视图的内存；文档关闭/替换/重载处要 `ec_view_rows_free`（与 `ec_lex_cache_free` 并列）。
- **对话框**：命令能打开的对话框要加进 `ec_dialog_opened`，否则打开的那一帧编辑器会抢回键盘；内容用 `cui_push_id_int(代号)` 包一层，否则第二次打开时输入框拿不到键盘；CUI 输入框有键盘时第一下 Esc 只离开输入框。Tab/Indent 的设置属于文件类型（`ec_file_type_tab_indent`/`ec_file_type_set_tab_indent`），不属于文档。
- **`ec_document` 按值搬动**（页签重排/关闭时的 memmove），里面的指针字段（`view.doc`、`lex.doc`）靠 `ec_relink` 重新接上；给它加指针字段时要同步改 `ec_relink`，并在关闭/替换/重载文档时释放。
- **查找替换的分层**：匹配与替换逻辑在核心层 `src/core/ec_search.c`（正则引擎由应用层 `ec_find_init()` 注入）；面板 UI 在 `src/app/find.c`，叠放在主窗口的 `CUI_STACK` 上（`ec_app_frame`）；Replace All 必须保持在**一个复合撤销步**里（`ec_doc_begin_step/end_step`），且从最后一行往前替换。
- 实机冒烟只向程序窗口投递消息（`WM_SETFOCUS`、鼠标、`WM_KEYDOWN`、`WM_CHAR`），**不要用 `SendKeys`**：它是全局输入，窗口不在前台时按键会落到别的前台窗口。投递的修饰键不被识别，快捷键改走菜单点击；鼠标的移动、按下、抬起之间留出帧间隔。
- 用脚本改文件要保持行尾：`src/app/filetype.c` 在工作区是 CRLF，其余多为 LF（`git ls-files --eol` 可查）。
- **期望值不要手数**（见下）；改 `ec_doc_line_end` 相关代码先确认它**含**终止符（`ec_doc_line_term` 是 0/1/2 字节）。`ec_utf8_next` 返回下一个字符的**位置**而不是长度（取长度要减去起点）；以换行结尾的文档其后还有一个空的末行，按行处理整篇文档时要把它排除。

## 文档集（docs/，中文）

事实与决策的权威顺序：**附录 A/B**（EditPlus 6.1 事实底稿：菜单树、快捷键、对话框字段、格式指令）→ **02**（对等矩阵 + 决策 D-1..D-7）→ **04**（按实际代码写的架构）→ **07**（工作包 + 验收记录）。05 是 EditPlus 生态格式规格（`.stx/.acp/.ctl`），03 是界面设计。写作规则：EditPlus 标签一律保留英文原文；新增决策写进对应文档的"变更记录"。

## 环境已知问题

- 本机 `git clone` 连 GitHub 超时；用 `curl -L https://codeload.github.com/<owner>/<repo>/zip/refs/heads/<branch>`。
- Shell 是 Git Bash；临时目录用 `/c/Users/admin/AppData/Local/Temp/...` 形式。
- 编辑工具偶发"缺 file_path 参数"或把草稿残句写进文件——**写完大文件后自查**（`grep` 残句、跑编译），不要信任一次写入。用 Edit/perl 改过文件后要重新 Read 才能 Edit。
- 写测试期望值时**不要手数字符数**（反复出错）：位置一律用 `strstr(文本, 片段)` 取，多字符重复的期望串用 `printf | grep -bo` 之类的工具核对；断言失败时把"原文/期望/实际"上下对齐打印。
- 临时插桩用 Edit 工具写；perl 单行里的 `\\n` 会被写成真换行，弄坏 C 字符串。
- 用户偏好前台轻量的调研；EditPlus/CUI 的调研材料已固化为 docs/附录，不要重新调研。

## CUI 关键结论（已核实，勿重复调研）

- 内置 `cui_code_editor` 仅 10 种语言、定长缓冲、不可换行 → 产品编辑控件基于 `cui_canvas(.focusable, .component_input)` 自研（已实现于 `src/app/editor.c`）。
- 正则引擎无 lookaround/backref，捕获组 ≤10；EditPlus 方言与它几乎恒等（附录 A §11）。
- IME：提交文本可用、无行内合成；`cui_text_input()`（本地修改 C-3）让自绘控件上报光标位置定位候选窗。
- 无屏幕阅读器无障碍；Wayland 走 SDL2/GLFW。菜单可滚动、子菜单、扩展按键均为本地修改（C-1..C-4）。
