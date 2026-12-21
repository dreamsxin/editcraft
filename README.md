# <img src="assets/wordmark.png" alt="EditCraft" width="360">

EditCraft 是一个用 C99 和 [CUI](https://github.com/yappologistic/CUI) 编写的桌面文本与代码编辑器，菜单和快捷键参考 EditPlus 6.1。既可以在窗口中编辑代码，也可以让 Agent 通过 **`editcraft-cli` 直接查找和修改磁盘文件**。CLI 无需启动图形界面，不依赖鼠标、键盘模拟或常驻服务。

## 版本与功能范围

下表按 2026-12-21 的代码核对。构建号可能相同，判断 CLI 能力时请查看 `editcraft-cli --help` 输出。

| 从哪里取得 | 这个版本能做什么 |
| --- | --- |
| [Windows x64 Beta 1](https://github.com/dreamsxin/editcraft/releases/tag/v0.1.0-beta.1) | 基础编辑、查找替换、折叠、打印预览、用户工具、FTP / 显式 FTPS。CLI 仅有 `--version` 和 `inspect`。 |
| [开发分支基线 `07f49a1`](https://github.com/dreamsxin/editcraft/tree/07f49a14998bf4a1b13ce4e8d1644843ffb336ff) | 增加 Agent 文件编辑 CLI、项目、Ctags、HTML 工具、系统 Git、拼写检查和只读的 Compare Files。下文的 Agent 示例适用于此基线及后续版本。 |
| WP-24 首批开发版 | 增加差异块双向复制、Search Web 和 Context Help，补齐源码与自检文件，使用新的 EditCraft 程序图标。 |
| WP-24 第二批 | Preferences 三组导航、标准工具栏定制、Compare Files 比较规则和 `editcraft-cli diff`。 |
| [WP-24 第三批 `59d40c6`](https://github.com/dreamsxin/editcraft/tree/59d40c67e08b9db084aad4dd9b82c751a2de87a0) | 修复从文件管理器拖入文件无法打开的问题，支持多文件和已打开页签复用。 |
| [WP-24 第四批 `094e281`](https://github.com/dreamsxin/editcraft/tree/094e281ee118270fe213220135dbee8486f11a97) | 手动行对齐、差异导航条、右键菜单宽度及外部点击关闭修复。 |
| WP-24 第五批本地提交 `70783d1` | File > Compare Files、页签右键、磁盘快照、拖入比较、与保存版本比较。 |
| WP-24 第六批工作区 | Compare Files 可分帧比较大文件，支持取消、重试和长行分段预览。 |

[功能规格 §9](docs/02-功能规格.md#9-后续功能与验收条件) 列出后续需求及验收条件。[实施路线 §3](docs/07-实施路线.md#3-工作包) 记录交付范围和验证结果。

## Agent 快速上手

以下示例使用 Git Bash，假定已按[源码构建](#源码构建)生成 Release 版本。示例在一个新的临时目录中工作，不会覆盖项目文件。

```bash
cli=./build/Release/editcraft-cli.exe
dir=$(mktemp -d) || exit 1
file="$dir/hello.txt"
printf 'Hello, World!\n' | "$cli" create "$file" --stdin
"$cli" read "$file"
"$cli" find "$file" --text World
"$cli" replace "$file" --old World --new EditCraft --dry-run
"$cli" replace "$file" --old World --new EditCraft
"$cli" read "$file"
```

最后一次 `read` 的 `text` 为 `Hello, EditCraft!\n`。`--dry-run` 只返回预览。`replace` 默认要求恰好一次匹配，避免同名变量或重复段落被意外修改。

### 推荐接入流程：查找 → 预览 → 按版本写入 → 校验

下面的 Python 示例只用标准库。Agent 用参数数组传参，不拼接 shell 命令；多行内容通过标准输入传递。示例故意在中文和 emoji 后面编辑，位置直接取自 CLI，不用字符数猜字节偏移。

```python
import json
from pathlib import Path
import subprocess
import tempfile

cli = Path("build/Release/editcraft-cli.exe").resolve()

def call(*args, text=None):
    p = subprocess.run([str(cli), *map(str, args)], capture_output=True,
                       input=None if text is None else text.encode("utf-8"), timeout=15)
    result = json.loads(p.stdout.decode("utf-8"))
    if p.returncode == 3:
        raise RuntimeError("文件或匹配条件已变化，请重新读取：" + result["error"])
    if p.returncode or not result["ok"]:
        raise RuntimeError(result["error"])
    return result

with tempfile.TemporaryDirectory() as folder:
    path = Path(folder) / "任务 清单.md"
    call("create", path, "--stdin", text="进度 🚀：待办\r\n")
    found = call("find", path, "--text", "待办")
    if found["count"] != 1:
        raise RuntimeError("目标不唯一，停止修改")
    hit = found["matches"][0]
    edit = ["edit", path, "--start", hit["start"], "--end", hit["end"],
            "--if-revision", found["revision"], "--stdin"]
    preview = call(*edit, "--dry-run", text="完成")
    if preview["text"] != "进度 🚀：完成\r\n":
        raise RuntimeError("预览与预期不符")
    saved = call(*edit, text="完成")
    actual = call("read", path)
    assert saved["revision"] == actual["revision"] == preview["result_revision"]
    print(actual["text"])
```

### CLI 命令

| 命令 | 行为 |
| --- | --- |
| `read FILE [--start N] [--end N]` | 读取全文或指定范围。返回 `text`、`start`、`end`、全文 `bytes`、`bom` 和 `revision`。 |
| `find FILE --text STRING` | 区分大小写的字面查找，不使用正则。返回不重叠匹配总数 `count`、前 1000 条 `matches`、`truncated` 和 `revision`。未命中是成功的空列表。 |
| `create FILE --text STRING` | 仅新建文件。父目录须存在；目标已存在则拒绝覆盖。 |
| `edit FILE --start N --end N --text STRING` | 替换半开区间 `[start,end)`。起止相同即插入；传空文本即删除；在 `bytes` 处插入即追加。 |
| `replace FILE --old STRING --new STRING [--all]` | 替换唯一匹配；显式加 `--all` 才替换所有匹配。未命中返回冲突。 |

- **输入与位置**：只接受无 NUL 的 UTF-8 文本，文件和结果各不超过 16 MiB。保留原文件的 UTF-8 BOM。`start`、`end` 是从 0 开始的 UTF-8 字节偏移，不含 BOM；不得切开多字节字符或 CRLF。`find` 的 `line`、`column` 从 1 开始，列按 Unicode 码点计，不是屏幕宽度。
- **多行和特殊字符**：`create`、`edit` 可用 `--stdin` 代替 `--text`，`replace` 可用它代替 `--new`。原样读取至 EOF，不自动添加换行，不转换 CRLF/LF。要删除一段内容，可以传入空的标准输入。
- **预览和冲突**：三个写命令均支持 `--dry-run`，预览返回改后全文 `text`、`written:false` 和预计的 `result_revision`。对现有文件写入时，推荐始终传 `--if-revision TOKEN`，值取自上一次 `read` 或 `find`。版本不符时应重新读取并重新定位，不要去掉检查强行重试。相同内容不重写。
- **返回约定**：上述五个命令在 stdout 输出一个 UTF-8 JSON 对象，含 `version:1` 和 `ok`。失败时含 `code`、`error`。退出码：`0` 成功，`1` 文件或权限错误，`2` 参数错误，`3` 版本、匹配或写入冲突，`4` 文本、范围、大小或文件类型不支持。
- **文件边界**：写入使用同目录排他暂存文件和原子发布，拒绝末端符号链接、硬链接及非普通文件。`revision` 用于检测内容变化，不是身份凭证。外部写入者仍可能在最后一次核对和替换之间修改文件。只给 Agent 授权的工作目录，避免与其他写入者同时修改。

### 只读比较（WP-24 第二批）

```bash
editcraft-cli diff before.ini after.ini --json --ignore-space --ignore-case --ignore-eol --ignore-regex 'build=[0-9]+'
```

成功退出码为 `0`，用 `equal` 区分相同与有差异。`stats` 给出过滤后的行数、增删行和差异块数。`hunks` 中的 `left` / `right` 为去掉 BOM 后的原文 UTF-8 字节范围 `[start,end)`，包含行尾和块内部跳过的行。结果不包含正文。`approximate` 为真时需人工复核。写入前请检查原文和对应侧的 `revision`，不要直接覆盖过滤后的范围。

每侧最多 1 MiB、10,000 行、每行 1,024 字节（不计换行）。`--ignore-regex` 接受最多 255 字节的单行 CUI 正则，拒绝空匹配和部分复杂重复模式。先去除匹配文本，再由 `--ignore-space` 去掉空格与水平制表符，`--ignore-case` 忽略 ASCII 大小写并作用于正则，`--ignore-blank-lines` 跳过空白行，`--ignore-eol` 忽略换行格式及末尾换行差异。

### 和桌面窗口配合

CLI 编辑的是**磁盘文件**，不读取或修改窗口中的未保存缓冲，也不会加入窗口的撤销栈。请先保存手工修改，CLI 写入后再核对文件变化；必要时对干净文档使用 Document > Reload。Windows 下开启 Lock Files 可能阻止 CLI 写入。

如需让 Agent 知道光标和选区位置，可在启动 GUI 时显式启用只读快照：

```powershell
$state = Join-Path $env:TEMP ("editcraft-" + [guid]::NewGuid() + ".json")
& .\build\Release\editcraft.exe --inspect-file $state
# 窗口就绪后读取；脚本调用时应等待文件出现且 status 为 ready
& .\build\Release\editcraft-cli.exe inspect $state
```

快照路径必须是尚不存在的新文件。`inspect` 原样输出快照，状态为 `starting`、`ready` 或 `closed`。默认不包含正文；仅当确实需要分享当前行时，启动 GUI 再加 `--inspect-text`（最多 4096 个 UTF-8 字节）。不要将敏感快照加入版本库。详见[快照协议](docs/04-技术架构.md#本地输入状态快照)。

## 桌面编辑功能

**拖入打开文件（WP-24 第三批）**：从资源管理器把一个或多个文件拖到 EditCraft 主窗口即可打开。重复拖入只切换页签，保留未保存的修改。文件夹和无法打开的文件会跳过。若有保存确认或设置对话框，请先关闭它再拖入。无需开启编辑区的 Allow Drag & Drop。详见 [文件拖放交互](docs/03-界面设计.md#421-从文件管理器拖入文件)。

| 场景 | 功能 |
| --- | --- |
| 日常编辑 | 多文档页签、分栏、自动换行、列选区、Select Word All、复合撤销、返回上次保存点 |
| 代码阅读 | 语法高亮、代码折叠、括号和标签配对、函数列表、书签、Ctags 定义跳转与补全 |
| 批量处理 | 正则查找替换、跨文件查找、过滤粘贴、排序、行操作、编码和换行格式转换 |
| Web 开发 | HTML Toolbar、浏览器预览、实体转换、JSON 格式化、外部 HTML Tidy |
| 项目与工具 | 项目 INI、User Tools、输出窗口、键击录制、工作区恢复、远端文件编辑 |

HTML Tidy 需将 `EDITCRAFT_TIDY` 设为可信可执行文件的绝对路径。Auto Run Groups 默认为关闭，仅在本次会话中显式启用。CLI 文件操作不会触发 GUI 的自动工具组。

### 首选项（WP-24 第二批）

Tools > Preferences 提供 General、File、Tools 三个可折叠分组，共 13 个页面。单击分组名称打开对应页，单击箭头收起或展开。左栏获得焦点后可用上下键选页、左右键折叠和展开。Apply 立即应用并保留窗口，Cancel 只放弃上次 Apply 之后的改动。

- General 可以设置最近文件数量（0–32，0 清空并停用列表）、重开文件时恢复光标和滚动位置，以及 Home 键是否先到首个非空白字符。
- Tools > Toolbar 可筛选、增删、排序或隐藏标准工具栏按钮，设置分隔线或恢复默认。最多 32 个按钮。User Toolbar 和 HTML Toolbar 仍使用各自的配置方式。

### Git 与 SSH

打开仓库中的本地文件，在 **File > Git/SVN** 选择操作。默认的 **Use Git CLI** 直接调用系统 `git`，不需要安装 TortoiseGit。Git 可执行文件需位于 `PATH` 中的绝对目录，或者用 `EDITCRAFT_GIT` 指定可信的完整路径（Windows 需指向 `git.exe`，不是 `git-bash.exe`）。

| 菜单 | 系统 Git 的行为 |
| --- | --- |
| Show Log / Show Log Dir | 看当前文件或所在目录最近 50 条提交摘要 |
| Diff | 将磁盘上的当前文件与 `HEAD` 比较，包含已暂存和未暂存的修改 |
| Commit / Commit Dir | 确认后执行 `git commit --only`，范围是当前已跟踪文件或所在目录。会包含该范围内未暂存的磁盘修改，不会自动添加未跟踪文件，也不会推送 |
| Update / Update Dir | 确认后执行 `git pull --ff-only`，更新当前分支，不能快进时停止 |
| Checkout | 确认后执行 `git switch --no-guess`，切换到已有本地分支 |
| Compare Files | 比较文本页签或磁盘快照，包含未保存的编辑，不依赖 Git |

`pull` 和 `switch` 影响整个工作区。请先保存修改，并只在可信仓库中执行命令。结果显示在 Output Window。Git 使用仓库已有的上游和远端地址。SSH 地址沿用现有 SSH 配置与 `ssh-agent`，HTTPS 地址沿用 Git 的凭据管理器。EditCraft 不要求粘贴私钥，不提供交互式终端。如果需要首次认证或确认主机，请先在终端完成。`Use TortoiseGit` 和 `Use TortoiseSVN` 是可选后端。

桌面菜单直接调用系统 Git。Agent 可先用 `editcraft-cli` 修改文件，再在仓库中运行 `git diff -- 文件名` 审查结果。

### 比较文件与页签（WP-24）

第五批起直接选择 **File > Compare Files**（`Ctrl+Alt+D`），无需先打开文档。原来的 **File > Git/SVN > Compare Files** 仍可用。不需要 Git 或 Beyond Compare。

| 想比较什么 | 操作 |
| --- | --- |
| 两个未打开的文件 | 用 Browse Left / Browse Right 选文件或输入路径，点 Compare。也可把两个文件一起拖进比较窗口。若已显示比较结果，点 Files... 返回选择页。 |
| 两个已打开的页签 | 依次激活两个页签，按 `Ctrl+Alt+D`。也可在第一个页签右键选 Select for Compare，再在第二个页签右键选 Compare with Selected。 |
| 当前文本与另一个文件 | 右键页签 → Compare with File...，选择文件，点 Compare。 |
| 未保存修改与磁盘版本 | 在有本地路径的页签上右键 → Compare with Saved Version。左边是磁盘版本，右边是当前文本。 |

磁盘快照只读，Reload 重新读取快照，不重载正在编辑的页签。需要合并时，点 Open Left 或 Open Right 将目标切换为编辑页签；文件已经打开时复用现有内容。检查差异后再复制，保存仍由你决定。详见[文件比较入口和截图](docs/03-界面设计.md#51-compare-files)。

1. 用 Left / Right 选择页签，或点 Swap 交换两侧。用 Previous / Next 跳到差异块，也可以直接点中差异行。
2. 用 Inline 改为行内显示，Show All 展开未变化的行。Ignore EOL 忽略 CRLF、LF 和末尾换行的差异，复制时使用目标文档的换行格式。
3. **Copy to Right** 将左侧选中的差异块复制到右侧，**Copy to Left** 方向相反。源侧为空会删除目标块。只修改目标页签，不写入磁盘。
4. 点击 Undo Copy 撤销最近一次复制，或关闭比较窗口，在目标页签按 `Ctrl+Z`。检查结果后再保存。只读目标及近似差异不允许合并。

第二批增加 Rules，与 CLI 的 `diff` 共用规则。启用空白、大小写、空行或正则过滤时，简化视图显示过滤后的文本和行号，暂停双向复制。点击 Show Original 可回到原文继续合并。仅勾选 Ignore EOL 时可以复制。

**大文件比较（第六批工作区）**。任一侧超过 1 MiB、10,000 行或单行 1,024 字节时，点 **Compare Read-Only** 进入只读模式。每侧上限为解码后 16 MiB、250,000 行。扫描中可点 Cancel，重试会从头比较。文件读取与解码仍为同步操作。

用 Previous / Next 或导航条切换差异，Page Up / Page Down 翻阅长块，Earlier / Later 查看同一长行的其他部分。全行参与比较，预览只显示一段。大文件模式只支持 Ignore EOL，差异块边界可能近似，禁用复制合并。`editcraft-cli diff` 保持原规模限制。详见[大文件比较界面](docs/03-界面设计.md#52-大文件只读比较)。

**手动对齐（第四批起）**。例如右侧在 `host` 前插入了一行，自动比较把 `host` 和 `port` 合成了一个大块。点 Align，输入左侧第 2 行、右侧第 3 行，核对原文预览后点 Add Pair → Apply。现在可以单独复制 `host`，保留右边新增的行和 `port`。点右侧导航条的色块可直接跳转，点空白处跳到最近的差异。

行号从 1 开始，最多配对 32 组。选中一组点 Remove，或用 Clear All → Apply 恢复自动对齐。取消、切换页签和编辑后的行为见[比较界面](docs/03-界面设计.md#81-比较界面与后续设计)。

### 查找与帮助（WP-24 首批）

- `Shift+F8`（Search Web）：预览选区或光标处的词，可以编辑查询。按 Search 才会通过浏览器将查询发送给 DuckDuckGo。请勿发送敏感信息。
- `Shift+F1`（Context Help）：点击控件或菜单，或按要了解的快捷键，查看本地说明而不执行该操作。`Esc` 取消。

### 拼写检查

Tools > Spell Check 检查当前文档。Windows 默认使用系统拼写 API。如果没有安装相应语言，请在 Options > Spell checker 取消 Use system Spell Checker API，用 Language 1 / Language 2 选择本地 UTF-8 词表（每行一个英文单词）。支持跳过网址、邮箱、全大写词、混合大小写词和 HTML 标签。Add 与 Add uncap 写入 EditCraft 自己的 `spell-user.txt`，不修改系统词典。

## 后续功能（尚未实现）

- **文件比较**。计划增加只读目录递归比较与三方合并。
- **Agent CLI**。`compare-dir`、`merge`、按行编辑、正则替换与批量文件预览仍在规划中。
- **编辑和迁移**。任意位置的多光标、自动换行下的列选区、Emmet、设置导入向导和 SFTP 仍有待开发。真实打印和完整的 macOS/Linux 验证仍待进行。

## 源码构建

Windows x64 建议使用 Visual Studio Build Tools（C++ 桌面开发工作负载及 Windows SDK）和 CMake 3.21+。CUI 已内嵌，不需要另行下载。安装 Python 3.9+ 后，CTest 会额外注册 CLI 真实进程测试。

```bash
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
./build/Release/editcraft-cli.exe --help
```

只构建命令行程序可用 `cmake --build build --config Release --target editcraft_cli`。启动桌面程序用 `./build/Release/editcraft.exe`。在程序旁放置 `config/` 目录可使用便携模式。当前以 Windows 为验证平台，macOS/Linux 的系统集成与验证尚不完整。

### 更新标志和图标

[logo.png](logo.png) 是原始设计图。README 与 About EditCraft 使用上方字标，Windows 程序、命令行程序和托盘使用下方图标。派生资源已纳入仓库，普通构建无需运行转换脚本。原图更新后，在 Windows 仓库根目录执行 `powershell -NoProfile -File tools/make_icons.ps1`，检查 `assets/wordmark.png` 和 `src/platform/editcraft.ico` 后一同提交。

## 项目文档

- [文档索引](docs/README.md) · [功能矩阵](docs/02-功能规格.md) · [实施路线与验收记录](docs/07-实施路线.md)
- [技术架构](docs/04-技术架构.md) · [格式兼容与迁移](docs/05-兼容性与迁移.md) · [CUI 本地修改](third_party/README.md)
