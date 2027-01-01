# 更新日志

[English](CHANGELOG.md) | 简体中文

本文档记录 **kitty-windows** 的所有重要变更。

版本号采用 `v<上游 kitty 版本>.<Windows 发布序号>` 格式（例如 `v0.51.1.9` 表示基于上游 `kovidgoyal/kitty` `0.51.1` 的第 9 个 Windows 版本）。

---

## [v0.51.1.17] - 2027-01-01

### 新增
- **Windows 11 标题栏内嵌菜单（VS Code / Windows Terminal 风格）**：在 `glfw/win32_window.c` 与 `kitty/glfw.c` 中实现高分屏自适应 34dp 紧凑自定义标题栏与独立子窗口 Vulkan surface（`KittyGLFWSurfaceClass`），内嵌 `File` / `Edit` / `View` / `Window` / `Help` 五组原生暗色下拉菜单（覆盖新建窗口/标签/分屏、编辑与重载配置、复制粘贴、滚动历史、字号缩放、全屏与布局切换等），自动跟随 kitty 背景色与系统 DPI，保留圆角、阴影、拖动、Aero Snap 与 Fluent Icons 窗口控制按钮（全屏或 `hide_window_decorations yes` 时自动隐藏）。

### 修复
- **高分屏标题栏缩放**：使用 `SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, ...)` 获取系统原生菜单字体，修正 GDI 点数换算（`dpi / 72`），并在 `WM_DPICHANGED` 跨屏切换缩放比时即时重排标题栏与终端视图。

---

## [v0.51.1.16] - 2027-01-01

### 修复
- **修复资源管理器、任务管理器及第三方任务栏（如 Smooth-U）中 kitty 图标不显示**：在 `setup.py` 构建 `kitty.exe` 时通过 `windres` 将多分辨率 `kitty.ico`（256×256 + 128×128）嵌入 PE 图标资源表（资源 ID `1`），在 `glfw/win32_init.c` 注册 `KittyGLFWWindowClass` 时通过 `LoadImageW` 设置 `wc.hIcon` 与 `wc.hIconSm`，并同步更新 `kitty/windows/bundle.py` 生成多分辨率 `kitty.ico`。

---

## [v0.51.1.15] - 2026-12-15

### 修复
- **从开始菜单/资源管理器启动 kitty 时关闭按钮（`×`）无反应**：修复 `kitty/windows/launcher-win32.c` 在 Windows GUI 子系统（`-mwindows`）无父控制台启动时未绑定标准输入输出的问题，通过 `freopen("NUL", ...)` 确保嵌入式 Python 不会将 `sys.stdin`/`sys.stdout`/`sys.stderr` 初始化为 `None`，彻底根治有前台程序（如 `pi`、`nvim`、`wsl`）运行时点击 `×` 触发 `kitty/cli.py:surround()` 抛出 `AttributeError: 'NoneType' object has no attribute 'isatty'` 导致关闭流程静默中断的问题；同时在 `kitty/cli.py` 中补充 `sys.stdout is not None` 保护。

---

## [v0.51.1.14] - 2026-12-13

### 修复
- **彻底修复 Windows 窗口/标签页/退出关闭按钮（`×`）偶发无反应**：在 `kitty/boss.py` 中新增 `_win32_confirm_dialog()`（通过 `ctypes.PyDLL('user32')` 调用原生 Win32 `MessageBoxW` 并在模态消息循环期间保持 GIL），取代原先需要临时启动 `OpenConsole.exe` ConPTY 与 `kitten.exe ask` 浮动覆盖层的关闭确认链路。消除一切子进程/ConPTY/覆盖层异常导致的点 `×` 失效问题，确认框毫秒级弹出，空闲 Shell 依然直接秒关。

---

## [v0.51.1.13] - 2026-12-13

### 修复
- **Windows 中文输入法下 `Ctrl + .` 等快捷键失效（如 Neovim `<C-.>`）**：更新 `glfw/win32_window.c` 中的 `dispatchKeyEventWin32()`，在未处于拼音组字状态且按下 `Ctrl` / `Alt` / `Super` 修饰键时，通过 `ImmGetVirtualKey()`（及硬件扫描码回退）还原被微软拼音等输入法拦截改写为 `VK_PROCESSKEY` 的原始按键，并将 `VK_PROCESSKEY` 交由 `DefWindowProcW` 收尾，保证正常中文输入不受影响。

---

## [v0.51.1.12] - 2026-12-12

### 修复
- **中文/CJK 字符累计超过 100 个不同字后显示为方块（`□`）**：修复 `kitty/windows/directwrite-fonts.c` 中 `create_fallback_face()` 未复用已加载回退字体的问题，通过 `iter_fallback_faces()` 与 `face_equals_descriptor()` 对 DirectWrite 回退字体及内置 Nerd Font 去重复用（未匹配时返回 `Py_None`），避免重复创建 `Microsoft YaHei UI` 字体实例触发 kitty 的 100 个回退字体上限，同时显著降低内存占用。
- **PowerShell 下中文输出 GBK 乱码（`git`、`rg`、管道等）**：在 `shell-integration/powershell/kitty.ps1` 启动时将 `[Console]::InputEncoding`、`[Console]::OutputEncoding` 与 `$Global:OutputEncoding` 统一设置为 UTF-8（CP65001，无 BOM）。

---

## [v0.51.1.11] - 2026-12-12

### 修复
- **Windows 无法复制文本（`Ctrl+Shift+C`、`copy_on_select`、`OSC 52`）**：修复 `glfw/win32_window.c` 中 `collectClipboardMimeWin32()` 对剪贴板数据迭代器协议的处理缺陷（首次调用 `cd->get_data(mime, NULL, t)` 仅用于初始化迭代器并返回空块，原逻辑误判为空并直接退出，导致所有复制操作均未写入系统剪贴板）；同时补全迭代器释放，并为 `OpenClipboard()` 增加短暂重试以应对剪贴板被其他工具短暂占用的情况。

---

## [v0.51.1.10] - 2026-12-11

### 修复
- **在 `pwsh` 中输入 `wsl` 后关闭按钮失效**：
  - 在 `kitty/boss.py`（`add_child`）中启动子进程前校验 Windows `cwd` 是否存在（不存在时回退至用户主目录 `~`），修复 WSL 上报 Linux `OSC 7` 路径（如 `/home/<user>`）后，启动 `kitten ask` 关闭确认弹窗时触发 `HRESULT 0x8007010b`（`ERROR_DIRECTORY`）崩溃的问题。
  - 在 `kitty/window.py`（`CwdRequest.cwd_of_child`）中将 WSL `/mnt/<盘符>/...` 自动映射为 `<盘符>:/...`，并忽略 Windows 不存在的纯 Linux 路径。
  - 在 `kitty/windows/conpty.c` 中为每个子进程绑定带 `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` 的 Windows Job Object，并在 `kitty/windows/conpty-monitor.c`（`watch_child`）收到关闭请求时先终止整个进程树再收尾输出读线程（超时自动 `CancelSynchronousIo`），彻底防止 `wsl.exe` 及孙进程阻塞窗口关闭。

---

## [v0.51.1.9] - 2026-12-11

### 新增
- **Windows 配置自动热重载（`auto_reload_config`、`kitten themes`、`kitten choose-fonts`）**：在 `tools/utils/access_windows.go`、`tools/config/reload_windows.go` 与 `kitty/boss.py` 中基于 Win32 命名事件（`Local\kitty-reload-<pid>`）替代 `SIGUSR1`，保存 `kitty.conf` 或应用主题/字体后，所有运行中的 kitty 窗口会自动刷新。

### 修复
- **新建标签页标题宽度闪烁**：在 `kitty/window.py` 中将 ConPTY 启动时发出的完整 `.exe` 路径标题（如 `Administrator: C:\...\pwsh.exe`）规范化为短名称（`pwsh` / `cmd`），消除新建标签页时胶囊先拉长再缩回的闪烁。
- **默认启动目录与新建标签目录**：修改 `kitty/main.py`，当从 kitty 安装目录或 `System32` 启动时自动切换到用户主目录（`~`），并在 `kitty/windows/installer.iss` 中为开始菜单与桌面快捷方式添加 `WorkingDir: "{%USERPROFILE}"`。
- **滚动历史与调试配置查看器（`Ctrl+Shift+H` / `Ctrl+Shift+F6`）**：在 `kitty/boss.py` 中改用临时文件（退出自动清理）传递分页内容并在未安装 `less` 时自动回退到 `more.com`，同时修复 `kitty/debug_config.py` 在 Windows 上调用 `os.uname()` 报错的问题。

---

## [v0.51.1.8] - 2026-12-10

### 新增
- **Windows 11 标题栏自动匹配主题背景色**：在 `kitty/glfw.c` 中根据当前活动窗口的 `background` 背景色动态设置 `DWMWA_CAPTION_COLOR` 与 `DWMWA_USE_IMMERSIVE_DARK_MODE`，无论 Windows 系统处于浅色还是深色模式，标题栏都能与 kitty 主题（如 Catppuccin Mocha `#1e1e2e`）无缝融合。

### 修复
- **PowerShell 标签/窗口标题（`OSC 2`）**：更新 `shell-integration/powershell/kitty.ps1`，每次回到提示符时发送 `OSC 2` 将标题更新为当前工作目录（用户主目录自动缩写为 `~`，与 macOS/Linux 版一致），取代 ConPTY 默认的超长 `Administrator: C:\Program Files\...\pwsh.exe` 标题。
- **终端超链接点击打开（`open_url`）**：将 `kitty/utils.py` 中 `command_for_open()` 在 Windows 下的默认命令由 `xdg-open` 改为 `cmd.exe /c start ""`。
- **编辑配置快捷键（`Ctrl+Shift+F2`）**：修复 `read_resolved_shell_environment()` 在 Windows 下调用 `os.openpty` 报错的问题，并在 `get_editor_from_env_vars()` 中加入 `code` 与 `notepad.exe` 作为回退编辑器。
- **`command_on_bell` 兼容性**：在 `kitty/window.py` 中移除 Windows 不支持的 `preexec_fn` 并附加 `CREATE_NO_WINDOW`。

---

## [v0.51.1.7] - 2026-12-10

### 新增
- **Windows 原生 `AF_UNIX` 套接字远程控制**：在 `kitty/windows/remote_control.py` 中基于 `ws2_32.dll` 实现 `_Win32UnixSocket`，无需 MSYS2 Python 内置 `socket.AF_UNIX` 即可在 Windows 10/11 原生支持 `listen_on unix:...` 与 `kitten @ --to=unix:...`。从 macOS/Linux 配置文件拷贝的 `/tmp/...` 路径（如 `listen_on unix:/tmp/kitty`）会自动映射到 `%TEMP%` 并在退出时自动清理。

### 修复
- **Windows ConPTY 下的 `show_error` 错误弹窗**：在 `kitty/boss.py` 与 `tools/cmd/show_error/main.go` 中改为通过 `KITTY_SHOW_ERROR_FILE` 传递错误 JSON，修复启动或配置出错时弹窗显示 `"Input data for this kitten must be piped as JSON to STDIN"` 的问题。

---

## [v0.51.1.6] - 2026-12-10

### 变更
- **默认 Windows Shell**：默认探测顺序调整为 `SHELL` → `pwsh.exe`（PowerShell 7）→ `powershell.exe`（Windows PowerShell）→ `COMSPEC`（`cmd.exe`），开箱即享 PowerShell 自动 Shell 集成（`OSC 7` / `OSC 133`）。

### 修复
- **统一 `~/.config/kitty` 配置目录**：修复 `kitty/constants.py`，使 `kitty.exe` 在 Windows 上按 `KITTY_CONFIG_DIRECTORY` → `$XDG_CONFIG_HOME/kitty` → `~/.config/kitty` 解析配置，与 Linux 版和 `kitten.exe` 保持一致（此前会意外回退到临时目录）。
- **嵌套空闲 Shell 关闭与退出防卡死**：
  - `kitty/window.py` 中的 `_win32_has_running_program()` 改为递归遍历子进程树，在 `cmd.exe` 内启动空闲 `pwsh.exe` 后点击 `×` 可直接关闭，仅在运行非 Shell 前台程序时弹出确认框。
  - 在 `kitty/windows/conpty-monitor.c` 中为 `close_requested` 增加 1.5 秒优雅退出超时与 `TerminateProcess` 兜底，防止顽固子进程阻塞窗口关闭。

---

## [v0.51.1.5] - 2026-12-10

### 修复
- **点击窗口关闭按钮无反应**：
  - 修复 `tools/tty/tty_windows.go`（`ReadWithTimeout`）在 Windows 控制台下的退出死锁：此前非字符 `CONIN$` 事件（`FOCUS_EVENT`、`WINDOW_BUFFER_SIZE_EVENT`、按键抬起）会唤醒 `WaitForSingleObject` 并导致 `ReadFile` 永久阻塞，进而卡死 `kitten.exe ask` 确认弹窗及所有交互式 Go kitten 的退出流程。
  - 修复 `kitty/window.py`（`_win32_has_running_program`）对空闲 Shell 的检测：无活动子进程的空闲 `cmd.exe` / `powershell.exe` / `pwsh.exe` 窗口点击 `×` 直接关闭，运行前台命令时正常弹出 `kitten ask` 确认框。

---

## [v0.51.1.4] - 2026-12-10

### 修复
- **启动时弹出多余 `kitten.exe` 控制台窗口**：为后台辅助子进程（`kitten.exe __atexit__`、`kitten.exe __watch_conf__`、`kitten.exe __convert_image__`、更新检查及 `open_cmd`）传入 `CREATE_NO_WINDOW`，消除从资源管理器或开始菜单启动 `kitty.exe` 时的多余控制台窗口。
- **GitHub 仓库首页展示**：移除上游 `README.asciidoc`，使 GitHub 直接渲染 `README.md`。

---

## [v0.51.1.3] - 2026-12-10

### 修复
- **单窗口原生 GUI 启动器**：使用 `-mwindows`（Windows GUI 子系统）链接 `kitty.exe` 并新增 `attach_parent_console_if_needed()`，双击 `kitty.exe` 仅打开原生 kitty 窗口而不再额外弹出 Windows Terminal / 控制台窗口，同时在终端与脚本中执行 `--version` / `--help` 仍可正常输出。
- **消除 OpenConsole `CSI 1 t` 噪声**：静默忽略 OpenConsole ConPTY 发出的 XTWINOPS `CSI 1 t` / `CSI 2 t` 序列。

### 新增
- **四段式版本号（`v0.51.1.x`）**：自动从 Git 标签向 Inno Setup 安装程序注入 `AppVersion`，每次发布均附带 `SHA256SUMS.txt`。
- **Scoop 安装清单（`bucket/kitty-windows.json`）**：支持通过 Scoop 一键安装与升级，免去浏览器下载 SmartScreen 提示。
- **代码签名与隐私政策（`SIGNING.md`）**：发布面向 SignPath Foundation 开源代码签名申请的合规声明。

---

## [v0.51.1-win2] - 2026-12-09

### 新增
- **补全剩余 kitten 的 Windows 原生移植**：
  - `kitten transfer`（基于 Win32 `GetDiskFreeSpaceEx` 与 `GetFileInformationByHandle`）
  - `kitten dnd`（基于 Win32 文件标识与 `CreationTime`）
  - `kitten ssh` 与 `kitten remote-file`（自动检测 Git for Windows / MSYS2 `ssh.exe` 以启用 `ControlMaster` 连接复用，在微软自带 `System32\OpenSSH\ssh.exe` 下自动降级为单会话模式）
- **内置现代版 `OpenConsole 1.25` ConPTY**：打包微软 `conpty.dll` + `OpenConsole.exe`（`1.25.261109001`），启用 `PSEUDOCONSOLE_GLYPH_WIDTH_GRAPHEMES` 并支持自动回退到系统 `kernel32.dll`。
- **WSL Direct-PTY 桥接器（`kitty-wsl-bridge`）**：静态编译的 Linux ELF 桥接器，在交互式 `wsl.exe` 会话中自动启用并绕过 ConPTY，实现 100% 原始字节透传（`icat` 图片显示、Kitty 键盘协议与 `SIGWINCH` 窗口缩放）。

---

## [v0.51.1-win1] - 2026-12-09

### 新增
- 首个基于 `kitty 0.51.1` 的原生 **Windows 11 (`x86_64`)** 移植版本：
  - Win32 原生 GLFW 后端（`glfw-win32.pyd`），支持每显示器 DPI v2、Windows 11 深色标题栏、Acrylic 毛玻璃模糊、RGBA `HICON` 图标与光标、拖放、UTF-16 与 `image/png` 剪贴板以及 CJK 输入法光标跟随。
  - Vulkan 1.4 渲染后端（`vulkan.pyd`），内置全部 41 个 `.slang` 着色器编译生成的 SPIR-V 1.6 二进制。
  - 原生 DirectWrite 字体发现（`DWrite.dll`，零 `libfontconfig` 依赖）并内置 Symbols Nerd Font。
  - Windows ConPTY 集成 + PowerShell 自动 Shell 集成（`OSC 7` / `OSC 133`）。
  - 独立 `kitty.exe`、原生 Go `kitten.exe`、TCP 远程控制（`kitten @`）、Windows 11 Toast 通知、绿色便携版 ZIP 与 Inno Setup 安装包。
