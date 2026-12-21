# third_party

## cui — [CUI](https://github.com/yappologistic/CUI)

CUI 是本项目的界面库（MIT 许可，见 `cui/LICENSE`；第三方声明见 `cui/THIRD_PARTY.md`）。`cui/` 目录是上游仓库的一份**内嵌副本**，本项目的修改直接做在这份副本上。

| | |
| --- | --- |
| 上游提交 | 见 `CUI_UPSTREAM_COMMIT`（`e0124ea`，2026-11-22，版本 1.4.0） |
| 导出方式 | `git archive <commit>`，内容与上游一致；未带入 `docs/images/`（文档图片，约 39 MB）、`web/`（文档站）、`.github/` |
| 构建接入 | 顶层 `CMakeLists.txt` 以子工程方式接入（`cui::cui`）；`-DEC_CUI_DIR=<路径>` 可改用别的 CUI 源码树 |
| 测试 | `-DEC_CUI_TESTS=ON` 会构建并注册 CUI 自带的测试套件，用来检查对内嵌副本的修改有没有破坏原有行为 |

### 本地对 CUI 的修改

每项修改都记在这里，便于日后与上游同步。修改原则：**只做加法或修正错误，不改变既有 API 的行为**；每项都尽量能作为独立补丁提交回上游。

| # | 状态 | 内容 | 原因 |
| --- | --- | --- | --- |
| C-1 | 完成 | 扩展 `cui_key`：补上 `[` `]` `\` `;` `'` `` ` ``、Insert、小键盘 0–9 与四则键；五个平台后端的按键映射与键名表同步 | 上游只有约 45 个键，EditPlus 的默认快捷键（`Ctrl+]`、`Ctrl+[`、`Ctrl+Num +/-`、`Ins`）无法识别 |
| C-2 | 完成 | 新增 `cui_submenu()`：菜单/右键菜单内的多级子菜单（悬停停留展开、点击立即展开、键盘 右/Enter 展开、Left/Esc 收起）；弹出层关闭时连带关闭其子层 | 上游菜单是平铺的，EditPlus 的菜单几乎都是两级 |
| C-3 | 完成 | 新增 `cui_text_input()` / `cui_caret_moved()` / `cui_caret_visible()`：自绘文本控件声明光标位置（输入法候选窗随之定位、按闪烁节奏唤醒）并查询光标是否可见 | 上游只在内部文本控件里做这两件事，公开 API 下的自绘控件拿不到 |
| C-4 | 完成 | 菜单内容超过窗口高度时可滚动（面板高度上限改为窗口可用高度，内容装入滚动区；滚轮滚动，键盘高亮自动滚入视野） | 上游菜单面板高度上限固定 420 点，EditPlus 的 File、Edit > Format 等菜单会画出面板之外 |
| C-5 | 完成 | `cui_input_opts` 末尾新增 `select_all`：与 `autofocus` 一起用时，输入框拿到键盘的那一帧全选其文本，输入即替换 | 上游的全选只在表格、树表的内联编辑里内部触发，没有公开入口；对话框里预填的字段（Starting column #、Tab size、New file name）光标落在文本前面，直接输入会得到拼接的结果 |
| C-6 | 完成 | 新增 `cui_app_set_close_callback()`：用户请求关闭窗口（关闭按钮、退出快捷键、任务栏或 Dock 的关闭）时先问应用；回调返回 false 则窗口保留，由应用在问完自己的事之后用 `cui_app_quit` 关闭。五个后端（Win32、X11、Cocoa、SDL2、GLFW）的关闭处理各改一处 | 上游里窗口的关闭请求直接结束帧循环，应用无从插手：EditPlus 关闭窗口前要逐个询问未保存的文档。GLFW 在回调前已置关闭标志，保留窗口时要再清掉。只有 Win32 后端在本机编译并测试过 |
| C-7 | 完成 | `cui_hex_view_opts` 末尾新增 `focus`：置位的那些帧里十六进制视图取得键盘，如同被点击过一样（与输入框的 `autofocus` 同一种用法） | 上游的视图只在被点击之后才有键盘。EditPlus 的 Edit > Hex Viewer 把编辑控件换成这个视图，键盘却还停在原处，要再点一下才能用方向键选字节 |
| C-8 | 完成 | 新增 `cui_diff_compute_anchored` 与 `cui_diff_opts` 尾部的 `anchors`、`anchor_count`。两边零基行号均严格递增，分段共享搜索预算，零对时沿用自动比较 | Compare Files 的手动对齐必须同时约束差异计算和视图，不能靠插入标记文本模拟；不同的配对行各自形成独立块 |
| C-9 | 完成 | `cui_context_menu_begin` 用前一控件检测右键，按鼠标位置弹出，不把该控件作为下拉按钮传给 `cui__popup_begin` | 之前菜单会继承整个编辑区宽度，且点击同一编辑区内的菜单外空白被当作点击触发按钮，无法关闭 |
| C-10 | 完成 | `cui_hovered_id` 返回命中 ID；`cui_context_menu_for_begin` 指定触发子控件，配对 `cui_context_menu_end`，目标为 0 时仅续绘 | 原生页签栏最后一个控件并非鼠标命中的页签。多页签共用弹层，不为每个标签分配菜单状态。原 `cui_context_menu_begin` 仍使用前一个控件 |

新增测试：`tests/test_submenu.c`（42 项检查）、`tests/test_text_input.c`（12 项检查）、`tests/test_text_select_all.c`（4 项检查）、`tests/test_close_request.c`（Windows，8 项检查；其他平台报告跳过）；C-7 的 3 项检查加在 `tests/test_main.c` 的十六进制视图部分。C-8 的 `tests/test_main.c:test_diff_anchors` 覆盖重复行、非法锚点、相邻差异、切换和清空行对、缓存及分栏显示。C-9 的 `tests/test_main.c:test_wide_context_menu` 检查宽控件上的菜单尺寸、弹出位置、点回控件关闭和点菜单项执行。C-10 的 `tests/test_main.c:test_shared_context_menu` 验证只由指定目标打开、续绘和菜单项激活。

### 与上游同步

把上游检出到任意目录后运行：

```
tools/cui_local_changes.sh <上游源码目录>
```

它会生成 `third_party/CUI-LOCAL-CHANGES.patch`（内嵌副本相对上游的差异，忽略换行符差异）。
