# EditCraft 产品文档集

> 使用 [CUI](https://github.com/yappologistic/CUI)（MIT，C99 原生界面库）完整复刻 EditPlus（ES-Computing）功能面的桌面文本/代码编辑器。
> **当前状态（2026-12-07）**：M0、M1 已验收（02 矩阵 P0·M1 的 66 条命令全部就绪，07 §3 WP-20），P0·M2 的 31 个命令行已接入（兼容缺口见 WP-21 验收）；220 个命令 ID 就绪，Debug/Release 各七套测试全绿。微软拼音候选窗通过 Win32 实测；提供显式启用的本地只读 CLI 状态快照。10 MB Win32 Debug/Release 性能基线已记录，但启动 <200 ms 尚未稳定达标。M2 已支持自定义文件类型、基本列选区、Fill Selection 三种模式、Virtual Space、Fixed Column Paste、可按文件类型配置的 Function List、Document Template、Cliptext 多库管理、插入、多热点跳转和转义，以及自动换行、按文件类型的 Tab/Indent、Go to Line/Offset 与 Go to Column、空白符标记、行排序、Begin/End Selection、Rename/Delete File/Save Copy As、Reload As 与 Convert Encoding、Full Screen（Windows）、Cut/Copy Append、Cut/Copy Marked Lines、Insert File、Set Font、Window List、Customize Date/Time、Monitor Clipboard、Log File Watch、Workspace 导出/导入/重载、Set Directories、User Tools、Help 和 Window List 上传；关闭窗口前会询问未保存的文档；完整范围见 07 §3。见 [07 实施路线](07-实施路线.md) §6。

## 文档导航

| 编号 | 文档 | 内容 |
| --- | --- | --- |
| 01 | [产品概述](01-产品概述.md) | 背景、定位、目标用户、对标分析、产品原则、范围与非范围、成功指标 |
| 02 | [功能规格](02-功能规格.md) | EditPlus 功能对等矩阵（234 行，P0/P1/P2）、菜单级需求条目、决策记录 D-1..D-7 |
| 03 | [界面设计](03-界面设计.md) | 信息架构、窗口布局、菜单树（已实现）、工具栏/页签/状态栏、对话框、首选项 13 页、CUI 组件映射 |
| 04 | [技术架构](04-技术架构.md) | 按实际代码编写：分层、输入流、文档模型、视图模型、语法引擎、括号/标签配对、编辑控件、文件类型、会话、CUI 本地修改、测试体系 |
| 05 | [兼容性与迁移](05-兼容性与迁移.md) | EditPlus 生态文件格式与迁移，含 [语法着色规则与配置示例](05-兼容性与迁移.md#45-着色规则与配置示例) |
| 06 | [路线图与风险](06-路线图与风险.md) | 里程碑 M0–M4、风险登记册、开放问题 |
| 07 | [实施路线](07-实施路线.md) | 施工顺序、工作包、构建与验证命令、**验收记录** |
| 附录 A | [EditPlus 界面与菜单调研](附录/A-EditPlus界面与菜单调研.md) | 事实底稿：完整菜单树、125 条默认快捷键、27 组对话框字段、首选项 13 页、编辑行为 |
| 附录 B | [EditPlus 生态与格式调研](附录/B-EditPlus生态与格式调研.md) | 事实底稿：`.stx/.acp/.ctl` 指令全表、用户工具 21 宏、FTP、模板、设置存储、973 个官网包清单 |

## 一页速览

- **产品名**：EditCraft（工作代号，与仓库目录一致）
- **一句话**：把 EditPlus 的全部功能与工作流，用 CUI 在 Windows / macOS / Linux 上原生复刻，并兼容其用户文件生态。
- **界面库**：CUI 1.4，**内嵌**于 `third_party/cui`（上游提交 `e0124ea`）+ 六项本地修改（按键扩展、多级子菜单、自绘文本输入接口、菜单滚动、输入框全选、关闭窗口前征求应用意见），全部登记并有回归测试
- **产品语言**：C99 + CMake；核心层（文档/视图模型）为纯 C99 不依赖界面库
- **复刻基准**：EditPlus 6.1（2025-11-24），以附录 A/B 的事实底稿为准
- **构建与测试**：见 [07 §5](07-实施路线.md)

## 术语约定

- **EditPlus 术语**：菜单、对话框、选项标签一律保留 EditPlus 英文原文（如 `Use output window`、`Capture output`），这是"复刻"的验收基准，不翻译。
- **需求编号**：`F-<域>-<名称>`（行为）、`D-<序号>`（决策）、`C-<序号>`（CUI 本地修改）、`R-<序号>`（风险）、`Q-<序号>`（开放问题）、`WP-<序号>`（工作包）。
- **优先级**：P0 = EditPlus 对等必需（1.0 不可缺）；P1 = 对等必需但可次期交付；P2 = 现代化增益；× = 明确不复刻。
