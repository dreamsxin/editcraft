# AGENTS.md — EditCraft 工作区说明

EditCraft：复刻 EditPlus（ES-Computing）完整功能面的跨平台文本编辑器。界面库为 [CUI](https://github.com/yappologistic/CUI)（MIT，C99），**内嵌**于本仓库。当前状态（2026-12-21）：M0、M1 已验收。02 §2 的 P0·M2（31/31）与 P1·M2（44/44）菜单行均已就绪，Windows x64 `v0.1.0-beta.1` 已预发布。WP-23 已实现 Open Header、Copy URL、Go to File、Select Word All 与 Copy as HTML，第三批新增过滤粘贴、粘贴缩进和 HTML/JSON 转换。第四批加入行反转、空格合并、数字选择、Sum 和跨文档导航。第五批加入 ACP 展开、Cliptext 补全、Quick Insert 和批量文档设置。第六批接入 Project 菜单和项目 INI。第七批加入 Ctags 导航、补全、分类与项目关联。第八批加入窗口状态、跨行页签、同步滚动、光标指示、文件锁、属性页和保存点。第九批加入 HTML 工具、Permanent Settings、自动运行组和 Agent 文件编辑 CLI。第十批默认调用系统 Git，另支持 Tortoise 后端、页签比较和拼写检查。P1·M3 53/53 行就绪，WP-24 首批加入差异块合并、Search Web 和 Context Help，命令表 343/357 个 ID 就绪，WP-24 第二批接入三组 13 页首选项、标准工具栏配置、比较规则及 CLI diff。第三批修复外部文件拖入。第四批接入 Compare Files 手动行对齐和差异导航条。第五批增加直接菜单、页签右键和磁盘快照。第六批增加大文件只读比较。Windows Debug/Release 各十六套测试通过。WP-22 已接入 Suggest、Hex Viewer、分栏、浏览器预览、打印、折叠、键击录制和远端文件。任意位置的多输入点、换行布局下的列选区、真实打印与完整跨平台验证仍待完成。启动 <200 ms 尚未稳定达标。权威进度与兼容缺口见 `docs/07-实施路线.md` §3、§6。

## 构建与测试（Git Bash / Win32）

```bash
cmake -S . -B build && cmake --build build --config Debug   # MSVC /W4 零警告是门禁；assets/ 会复制到 build/Debug/
ctest --test-dir build -C Debug --output-on-failure          # ec_doc、ec_view、ec_syntax、ec_search、ec_font、ec_datetime、ec_print、ec_tags、ec_history_limit、diff、large_diff、compare_map、spell_dict、cli、selftest、file_drop_win32 十六套（cli 需 Python 3.9+，最后一项限 Win32）
build/Debug/ec_selftest.exe "$(cygpath -w /tmp/shots)"       # 无窗口自检 + 141 张界面 PNG（带截图约三分钟，不带截图目录时整套约数秒）
build/Debug/editcraft.exe [文件...]                           # 真实窗口；程序旁有 config/ 即便携模式
build/Debug/test_ec_syntax.exe <某个.stx>                     # 打印一个语法文件的解析结果
powershell -File tools/perf_win32.ps1                         # Debug/Release Win32 性能复测
```

改了 `third_party/cui/` 之后必须跑 CUI 回归：

```bash
cmake -S . -B build-cui -DEC_CUI_TESTS=ON -DEC_BUILD_APP=OFF -DEC_BUILD_SELFTEST=OFF
cmake --build build-cui --config Debug && ctest --test-dir build-cui -C Debug   # 39 项（含 9 项核心测试），约 3–8 分钟；命令外套 timeout，新测试先单独跑
```

测试约定：`tests/test_util.h` 提供 CHECK/随机数；MSVC 调试运行时已把断言重定向到 stderr（勿删，否则坏堆会弹对话框挂住测试）。自检程序用与真实程序相同的 `ec_app_frame`，喂输入用 `cui_input_*`，**不要**在自检里绕过输入钩子直接调命令。

## 架构边界（改动前必读）

- **`src/core/` 不 include 任何 CUI 头文件**——`ec_doc`（间隙缓冲 + 行索引 + 撤销）、`ec_view`（光标/选区/编辑操作）是纯 C99，全部行为靠单元测试锁定。改这里必须同时补测试。
- **命令只在帧开始处执行**：输入钩子（`src/app/app.c` 的 `ec_input`）只入队；命令可能弹文件对话框（阻塞），回调期间不能构建界面。
- **编辑器收键的判定是"没东西占键盘"**（`!menu_open && !dialog_open && !field_focused`），不是"编辑器有焦点"——焦点标记滞后一两帧，按后者判定会丢键（自检抓到过）。
- **命令表是唯一事实源**（`src/app/commands.c` 的 X 宏）：菜单树、默认键位、就绪标志、右键菜单都从它渲染。加命令 = 加一行 X 宏 + （如需）加菜单行 + 实现分支 + 设 ready。
- **CUI 修改规则**：只做加法或修缺陷，不改既有 API 行为；每项登记 `third_party/README.md`（C-1..C-10）并带 CUI 套件内的新测试；配套脚本 `tools/cui_local_changes.sh` 生成对上游的差异补丁。CUI 全量重编译时上游代码自带两条警告（`cui_planning.c` 的 C4456、CUI 测试目标包含 `cui.h` 的 C4819），不是本项目引入的，不必处理。
- **核心层 API 的语义以测试为准**：发现调用方用错了，改调用方，不要改语义（例：`ec_doc_copy` 返回的是**整个区间的长度**而不是已拷贝的字节数，`test_ec_doc` 锁定了这一点）。
- **语法高亮**：`.stx` 解析与词法在 `src/core/ec_syntax*.c`（纯 C99，`test_ec_syntax` 用"逐字节着色图"断言）；文件类型表与语法文件查找在 `src/app/filetype.c`；`assets/syntax/*.stx` 是**本项目自写**的关键字表——ES-Computing 的 `.stx` 版权不属我们，不得拷入仓库。语法颜色一律映射到 CUI 主题色槽，不写死 RGB。
- **自动换行**：布局在 `src/core/ec_view_wrap.c`。显示行的绘制、命中、输入法锚点一律用 `ec_view_caret_row`/`ec_view_caret_x`，不用 `ec_view_row_of`（折行边界处两者不同，见 `docs/04` §5.6）。`ec_view_init` 只用于还不是视图的内存；文档关闭/替换/重载处要 `ec_view_rows_free`（与 `ec_lex_cache_free` 并列）。
- **对话框**：命令能打开的对话框要加进 `ec_dialog_opened`，否则打开的那一帧编辑器会抢回键盘；内容用 `cui_push_id_int(代号)` 包一层，否则第二次打开时输入框拿不到键盘；CUI 输入框有键盘时第一下 Esc 只离开输入框。Tab/Indent 的设置属于文件类型（`ec_file_type_tab_indent`/`ec_file_type_set_tab_indent`），不属于文档。
- **对话框在帧的末尾运行**，那时编辑控件已经按"当前显示的文档"建好。对话框的动作可以关掉或换掉这个文档（保存确认的 Don't save、Delete File），`ec_paint_editor` 靠文档的 `serial` 核对才不去读失效的指针（去掉核对会死循环卡死）——别绕过它。对话框里定下的延迟动作（打开点中的最近文件）记在状态里，下一帧开始再做（`ec_doc_options_pending`）。
- **对话框里的文件路径放只读的 `cui_input(.read_only)` 字段**，不放 `.description`：说明文字只在空白处折行，长路径会把标题行连同关闭按钮推出框外。
- **预填的 autofocus 输入框要加 `select_all`**（C-5），否则光标落在文本前面，用户直接输入会得到拼接的结果。
- **窗口的关闭请求先问应用**（C-6）：`main.c` 用 `cui_app_set_close_callback` 登记 `ec_app_close_requested`，它只把 File > Exit 入队并返回 false（窗口保留），程序在全部文档有了答复后自己 `cui_app_quit`。回调里不要直接关窗口，也不要在回调里构建界面。
- **自检里点滚动区（`cui_scroll`）里的控件前，先用滚轮把它滚进视野**：按名字能取到被裁掉的控件的矩形，点下去却不生效。
- **`ec_document` 按值搬动**（页签重排/关闭时的 memmove），里面的指针字段（`view.doc`、`lex.doc`）靠 `ec_relink` 重新接上；给它加指针字段时要同步改 `ec_relink`，并在关闭/替换/重载文档时释放。
- **查找替换的分层**：匹配与替换逻辑在核心层 `src/core/ec_search.c`（正则引擎由应用层 `ec_find_init()` 注入）；面板 UI 在 `src/app/find.c`，叠放在主窗口的 `CUI_STACK` 上（`ec_app_frame`）；Replace All 必须保持在**一个复合撤销步**里（`ec_doc_begin_step/end_step`），且从最后一行往前替换。
- 实机冒烟只向程序窗口投递消息（`WM_SETFOCUS`、鼠标、`WM_KEYDOWN`、`WM_CHAR`），**不要用 `SendKeys`**：它是全局输入，窗口不在前台时按键会落到别的前台窗口。投递的修饰键不被识别，快捷键改走菜单点击；鼠标的移动、按下、抬起之间留出帧间隔。截图用 `PrintWindow`（只拍到程序自己的窗口）；看小细节（光标、预填的一个字符）先把截图局部放大再下结论。PowerShell 脚本的参数不要叫 `$Pid`（只读自动变量，赋值会报错）。
- 用脚本改文件要保持行尾：工作区里是 CRLF 的有 `src/app/filetype.c`、`src/app/host.h`、`src/platform/host_*.c`、`tests/test_ec_doc.c` 等（`git ls-files --eol` 可查），Edit 工具会保持行尾。Git Bash 的 `sed -i` 会把 CRLF 写成 LF：`src/`、`tests/` 下有 autocrlf 兜底，但 **`third_party/cui/` 在索引里就是 CRLF（`-text`）**，变成 LF 就是整文件差异，改完必须转回。
- **期望值不要手数**（见下）；改 `ec_doc_line_end` 相关代码先确认它**含**终止符（`ec_doc_line_term` 是 0/1/2 字节）。`ec_utf8_next` 返回下一个字符的**位置**而不是长度（取长度要减去起点）；以换行结尾的文档其后还有一个空的末行，按行处理整篇文档时要把它排除，**也不能拿"末行有没有终止符"判断文档是否以换行结尾**（两种情况末行都没有终止符；要看末行是不是空行），否则重建文档时会丢掉末尾的换行。
- **实参表里不要放会填输出参数的调用**（`f(g(&out), out)`：求值顺序未定，MSVC 报 C4700），先赋值再传参。
- **编辑器字体是 `a->editor_font`**，不要在编辑控件里写死 `CUI_FONT_MONO`：View > Screen Font > Set Font（`src/app/fonts.c`）会把它换成从文件加载的字体。字体文件的名字与等宽判定在核心层 `ec_font`；列表只收"每个字占一格或两格"的字体（文件声明的，或 `hmtx` 实测只有一种宽度、或一半与一整），因为编辑控件按固定网格绘制。CUI 只能加载集合文件的第 0 个字面，也没有释放字体的 API（加载过的留到程序结束，不要随手加载）。
- **真实窗口没有输入时没有新帧**（`cui_app_frame` 一直等输入）：按帧计数的"过一会儿再做"（样例加载等）必须 `cui_request_wakeup`，否则自检里能过（自检每帧都跑）、实机里永远不发生。周期轮询每次检查后也要预约下一帧（`watch.c`）。
- **自绘的选择状态与 CUI 的键盘焦点是两回事**：列表行各自能获焦，焦点停在先前点击的那一行。自绘列表的键盘操作（Up/Down/Home/End/Enter）以自己的状态为准，按 Enter 的那一帧要忽略 CUI 对行的激活，否则它替你选了另一行。`cui_list_item` 返回 true 也不等于"被点击"（键盘激活它获得焦点的那一行时同样返回 true）：要区分时，只在鼠标松开的那一帧（上一帧按着、这一帧松开）认点击，修饰键取 `cui_key_mods`。自检里按住修饰键用 `cui_input_key(ui, CUI_KEY_NONE, true, mods)`（只设修饰键、不带键，照常经过应用的输入钩子），松开传 `false, 0`；实机投递的消息带不上修饰键，Ctrl/Shift+单击只有自检能测。
- **对话框里挪动页签也要推迟到下一帧开始**（Window List 的 Up/Down/Sort，`src/app/winlist.c`）：这一帧的编辑控件是按原来的页签位置建的，而 `ec_paint_editor` 的 `serial` 核对只管"当前显示的文档换了没有"，被挪动的当前文档 serial 没变，核对不住它。
- **撤销之后下一步的起始选区是刚恢复出来的那个**（`ec_doc_undo` / `ec_doc_redo` 的 `sel`）：它曾记成撤销前光标所在的位置，撤销后那里已在文本之外，再输入再撤销就把光标放到空文档之外，编辑器一画光标就在 `ec_view_col` 里死循环。视图的不变量是光标不超过文档长度；`ec_view_col` 对越界位置按末尾算。给撤销相关的地方写测试时要有"撤销后不移动光标，直接再输入、再撤销"的序列，这种序列以前没有覆盖。
- **日期时间一律经 `ec_app_datetime(a, which)`**（`src/app/datetime.c`）：Edit > Insert 的四条命令和剪辑文本的 `^@` 都用它，不要再用 `strftime` 写死格式。宏的展开在核心层 `ec_datetime`；名字由平台层 `ec_host_dt_names` 给（系统的星期从周一起编号，结构里从周日起），系统格式由 `ec_host_dt_format` 给（已翻译成宏）。
- **对话框里比窗口高的下拉菜单**（`cui_menu`）会被 CUI 翻到窗口顶部、盖住它自己的按钮：用鼠标打开时高亮的是指针下面那一项，按键从那里数。自检里按标识取菜单项的矩形（触发按钮的标识作用域 + 弹出层标识 `cui_make_id(ui, 标签) ^ 0x3E40` + 菜单项文字），不要按"按钮下方"的几何推；对话框里的 `cui_select` 用"点一下打开、方向键、Enter"操作。
- **自检卡住时先取栈再猜**：不带截图目录跑只要两秒；怀疑死循环就用 `cdb -pv -p <pid> -cf <命令文件>`（`.lines -e`、`~*knL`、`?? 变量`）附上去看停在哪一行、变量是多少。工具调用有十分钟上限，可能卡住的运行要加 `timeout` 并放后台。
- **实机冒烟的窗口会弹到前台抢键盘**：用户在机器旁时按键可能落进去（文档里出现过不是我投递的字符）。步骤尽量少，做完立刻关窗；截图全白时先重启实例再看（主线程在 `NtUserMsgWaitForMultipleObjectsEx` 里就是空闲，不是卡死）。
- 对话框里出现错误文字后**高度要过几帧才稳定**：自检紧接着按坐标点按钮前先 `run(4)`，否则会点空。
- 实机截图不要凭眼睛判断字形间距（放大后容易看错），用脚本按像素量。
- 平台层 POSIX 一侧的改动在本机（Windows）编译不到：改了 `host_posix.c` 要在文档的已知限制里写明"没有编译和运行过"。

## WP-22 维护注意事项

- 折叠锚点是文档里的行首字节偏移，与书签分开维护，随编辑、撤销和重做移动。可见行映射属于各自的视图，分栏时两边都要更新。
- 录制时排除 Record Keystrokes 与 Playback Recording 的快捷键。回放在帧首第一阶段末用 `cui_input_*` 注入，随即再跑一次 `ec_run_queue`。钩子读到上一帧的对话框状态，按钮关框后再跑两帧才送编辑键。
- `ec_host_remove_dir` 在 Windows 只删空目录，先清理远端副本与上传快照。`ec_host_publish` 替换文件时对短暂的共享冲突已有有限重试。
- 自检不要只凭控件矩形判定界面已关闭，旧矩形会保留几帧。`cui_select` 返回是否有变化，选中项由传入的索引读取。Win32 头文件有 `small` 和 `near` 宏，变量避开这两个名字。

## 文档集（docs/，中文）

事实与决策的权威顺序：**附录 A/B**（EditPlus 6.1 事实底稿：菜单树、快捷键、对话框字段、格式指令）→ **02**（对等矩阵 + 决策 D-1..D-7）→ **04**（按实际代码写的架构）→ **07**（工作包 + 验收记录）。05 是 EditPlus 生态格式规格（`.stx/.acp/.ctl`），03 是界面设计。写作规则：EditPlus 标签一律保留英文原文；新增决策写进对应文档的"变更记录"。

## 环境已知问题

- 本机 `git clone` 连 GitHub 超时；用 `curl -L https://codeload.github.com/<owner>/<repo>/zip/refs/heads/<branch>`。`git push` 曾遇到直连超时，短暂停顿后重试成功。
- Shell 是 Git Bash，Python 用 `python -I` 调用，临时目录用 `/c/Users/admin/AppData/Local/Temp/...` 形式。
- 编辑工具偶发"缺 file_path 参数"或把草稿残句写进文件——**写完大文件后自查**（`grep` 残句、跑编译），不要信任一次写入；大段替换同样会中招（替换内容里混进过草稿文字，`tools/selftest.c` 被写坏十几行）。用 Edit/perl 改过文件后要重新 Read 才能 Edit。
- 写测试期望值时**不要手数字符数**（反复出错）：位置一律用 `strstr(文本, 片段)` 取，多字符重复的期望串用 `printf | grep -bo` 之类的工具核对；断言失败时把"原文/期望/实际"上下对齐打印。
- 临时插桩用 Edit 工具写；perl 单行里的 `\\n` 会被写成真换行，弄坏 C 字符串。Bash 工具的 heredoc 同样会把 `\\n` 变成真换行：带转义序列的 Python/Perl 脚本用 Write 工具写成文件再跑，别用 heredoc。
- 用户偏好前台轻量的调研；EditPlus/CUI 的调研材料已固化为 docs/附录，不要重新调研。

## CUI 关键结论（已核实，勿重复调研）

- 内置 `cui_code_editor` 仅 10 种语言、定长缓冲、不可换行 → 产品编辑控件基于 `cui_canvas(.focusable, .component_input)` 自研（已实现于 `src/app/editor.c`）。
- 正则引擎无 lookaround/backref，CUI 的 10 个组槽中 0 是完整匹配，1–9 是捕获组，适配层 `ec_cui_regex` 把第 1 组放到核心输出数组下标 0；EditPlus 方言与它几乎恒等（附录 A §11）。
- IME：提交文本可用、无行内合成；`cui_text_input()`（本地修改 C-3）让自绘控件上报光标位置定位候选窗。
- 无屏幕阅读器无障碍；Wayland 走 SDL2/GLFW。菜单可滚动、子菜单、扩展按键、输入框全选、关闭窗口前征求应用意见、十六进制视图取得键盘（`cui_hex_view_opts.focus`）、强制行配对（`cui_diff_compute_anchored`）、右键菜单定位与关闭修复、共享右键菜单均为本地修改（C-1..C-10）。输入框全选的入口只有 `cui_input_opts.select_all`（C-5）；表格、树表内联编辑的全选是库内部触发的。
- 用 `cui_app`（真实窗口）写的 CUI 测试每帧要 `cui_request_wakeup`：`cui_app_frame` 在没有任何请求时会一直等输入，不返回。
