# kitty-windows

[![Windows Build & Release](https://github.com/moliyu/kitty-windows/actions/workflows/windows-release.yml/badge.svg)](https://github.com/moliyu/kitty-windows/actions/workflows/windows-release.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)

[English](README.md) | 简体中文 | [更新日志](CHANGELOG.zh-CN.md)

[kitty](https://github.com/kovidgoyal/kitty) 终端模拟器的原生 **Windows 11 (x86_64)** 移植版 —— 高性能、功能丰富、基于 GPU 加速的现代终端。

> 基于上游 `kovidgoyal/kitty`（`0.51.1`），遵循 GPLv3 开源协议。

---

## 下载与安装

前往 [GitHub Releases](https://github.com/moliyu/kitty-windows/releases) 下载最新版本：

1. **标准安装包（推荐）**：`kitty-windows-x86_64-setup.exe`
   - 默认安装到当前用户目录，**无需管理员权限**
   - 自动将 `kitty.exe` 与 `kitten.exe` 加入用户 `PATH`
   - 可选创建开始菜单 / 桌面快捷方式、资源管理器右键菜单「Open kitty here」
   - 支持在 Windows「设置 → 应用」中标准卸载
2. **绿色便携版**：`kitty-windows-x86_64.zip`
   - 完全自包含（内置精简 Python 3.14 运行时、所需 DLL、41 个 SPIR-V 着色器与 Symbols Nerd Font）
   - 解压到任意目录即可直接双击 `kitty.exe` 运行，无需安装 MSYS2、Python 或 `mise`
3. **Scoop 安装（免 SmartScreen 拦截）**：
   ```powershell
   scoop bucket add kitty-windows https://github.com/moliyu/kitty-windows
   scoop install kitty-windows
   ```

> **SmartScreen 提示说明**：当前发布包尚未接入代码签名（详见 [SIGNING.md](SIGNING.md)）。首次运行浏览器下载的安装包时，点击 **「更多信息」→「仍要运行」** 即可，或直接使用上方的 Scoop 安装。

---

## 已完成功能

| 模块 | 状态 | 说明 |
| --- | :---: | --- |
| **Win32 原生窗口（`glfw-win32.pyd`）** | ✅ | 原生 Win32 GLFW 后端、Per-Monitor DPI v2 高分屏缩放、多显示器支持、Windows 11 深色标题栏（`DWMWA_USE_IMMERSIVE_DARK_MODE`）、亚克力背景模糊（`DWMWA_SYSTEMBACKDROP_TYPE`）、原生 RGBA `HICON` 图标与自定义光标、`WM_DROPFILES` 文件拖放 |
| **剪贴板与中文输入法（IME）** | ✅ | 支持 UTF-16 文本（`CF_UNICODETEXT`）与 `image/png` 图片剪贴板；支持中文/CJK 输入法候选框跟随光标定位 |
| **Vulkan 1.4 GPU 渲染（`vulkan.pyd`）** | ✅ | 原生 `VK_KHR_win32_surface` 交换链，全部 41 个内置 `.slang` 着色器编译为 SPIR-V 1.6（`spirv-16`），支持 Kitty 图形协议（`icat` 显示图片）、连字、光标拖尾与窗口透明 |
| **原生 DirectWrite 字体引擎** | ✅ | 直接通过 `DWrite.dll` COM 接口发现系统字体，**彻底移除 `libfontconfig` 依赖**（默认等宽 `Cascadia Mono`、中文回退 `Microsoft YaHei UI`、彩色 Emoji `Segoe UI Emoji`，并内置 Symbols Nerd Font） |
| **新版 `OpenConsole` ConPTY + WSL 直连 PTY** | ✅ | 内置微软官方新版 `conpty.dll` + `OpenConsole.exe`（`1.25`，支持 Unicode 字素簇宽度与现代 VT 透传，缺失时自动回退系统 `kernel32.dll`）；针对交互式 `wsl.exe` 会话新增 **WSL Direct-PTY 桥接（`kitty-wsl-bridge`）**，彻底绕过 ConPTY 直连 Linux `/dev/ptmx`，支持 `icat` 图形协议、Kitty 键盘协议与 `SIGWINCH` 缩放 100% 原样透传（设 `KITTY_WSL_BRIDGE=0` 可切回 ConPTY） |
| **PowerShell Shell 集成** | ✅ | 自动注入 `shell-integration/powershell/kitty.ps1`，支持 `OSC 7` 工作目录同步与 `OSC 133` 提示符标记（智能关闭确认、提示符跳转等） |
| **原生启动器与 Go `kitten.exe`** | ✅ | 独立 `kitty.exe` + 原生 Go `kitten.exe`（基于 Win32 Console VT 原始模式与 Windows TUI 事件循环）；**全部适用于 Windows 的内置 kitten 均已支持**：`ask`、`icat`、`diff`、`themes`、`clipboard`、`hints`、`unicode-input`、`choose-files`、`choose-app`、`hyperlinked-grep`、`notify`、`show-key`、`resize-window`、`broadcast`、`command-palette`、`query-terminal`、`edit-in-kitty`、`transfer`、`dnd`、`ssh`、`remote-file`、`__atexit__`、`@` |
| **远程控制（`kitten @`）** | ✅ | 基于主线程非阻塞 `selectors` 的 TCP（`--listen-on tcp:127.0.0.1:0`）与 **Windows 原生 `AF_UNIX` 套接字**（`--listen-on unix:/tmp/kitty`，自动映射至 `%TEMP%`）远程控制服务端，与 `kitten.exe @`（`ls`、`set-window-title`、`launch`、`set-colors` 等）全链路打通 |
| **系统通知** | ✅ | 原生 Windows 11 Toast 桌面通知（支持 `OSC 9` / `OSC 99`） |
| **CI/CD 与自动打包发布** | ✅ | GitHub Actions 自动编译 + 118 项 Python 核心测试与 Go 测试 + 自动打包便携版 ZIP 与 Inno Setup 安装包 |

---

## 当前还缺什么 / 已知限制

| 项目 | 状态 | 说明 |
| --- | :---: | --- |
| **系统自带 OpenSSH 的 `ControlMaster` 复用** | ⚠️ | `kitten ssh` 与 `kitten remote-file` 会自动探测 `ssh.exe` 能力：使用 Git for Windows / MSYS2 的 `ssh.exe` 时自动启用完整 `ControlMaster` 连接复用；使用系统自带 `System32\OpenSSH\ssh.exe` 时自动优雅降级为单连接模式 |
| **`kitten desktop-ui`** | ➖ | 仅用于 Linux XDG Desktop Portal（D-Bus），Windows 无需此组件 |
| **单实例模式（`-1`）** | 🚧 | `--single-instance` 多窗口复用暂未实现（远程控制已原生支持 `unix:` 套接字与 `tcp:`） |
| **`cmd.exe` / Git Bash 的 Shell 集成** | 🚧 | `cmd.exe`、Git Bash、WSL 均可正常在 kitty 内运行，但自动 `OSC 7` / `OSC 133` 集成目前仅适配了 PowerShell |
| **仅支持 Vulkan 渲染后端** | ⚠️ | 暂未提供 WGL / OpenGL 或纯软件渲染回退，需要支持 Vulkan 的显卡驱动 |
| **桌面面板与全局下拉热键** | 🚧 | `kitten panel` 和 `kitten quick-access-terminal` 已编入 `kitten.exe`，但尚未接入 Win32 AppBar 与系统级 `RegisterHotKey` |
| **代码签名与 ARM64 构建** | 🚧 | 产物暂未代码签名；CI 目前仅构建 Windows `x86_64` 版本 |

---

## 常用提示

- **开启远程控制**：
  在 `kitty.conf` 中添加（或启动参数传入）：
  ```conf
  allow_remote_control yes
  listen_on tcp:127.0.0.1:0
  ```
  之后即可在终端内直接执行：
  ```powershell
  kitten @ ls
  kitten @ set-window-title "Hello kitty"
  ```
- **关闭窗口确认提示**：
  默认配置 `confirm_os_window_close -1` 会在 PowerShell 处于空闲提示符时直接关闭，当有前台命令正在运行时自动弹出 `kitten ask` 确认框。若希望每次关闭都弹窗提示，可在 `kitty.conf` 中设置 `confirm_os_window_close 1`。

---

## 从源码构建（MSYS2 UCRT64 + Go）

环境依赖：MSYS2 UCRT64 工具链（完整 `pacman` 依赖列表见 [`.github/workflows/windows-release.yml`](.github/workflows/windows-release.yml)）、Go 1.27+、`shader-slang`、SIMDe 头文件及 [`mise`](https://mise.jdx.dev/)。

```powershell
# 编译原生 C 扩展（fast_data_types.pyd、glfw-win32.pyd、vulkan.pyd）和 kitty.exe
mise run build

# 编译内置 .slang 着色器到 shaders/spirv-16/
mise run shaders

# 生成 Go 绑定并编译原生 kitten.exe
python3 gen/go_code.py
mise run build-kitten

# 运行 Windows 回归测试（Python + Go）
mise run test

# 生成绿色便携包到 dist/kitty-windows/
mise run bundle

# 启动 kitty（cmd.exe 或 pwsh.exe）
mise run run
mise run run-pwsh
```
