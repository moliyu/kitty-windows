# kitty-windows

[![Windows Build & Release](https://github.com/moliyu/kitty-windows/actions/workflows/windows-release.yml/badge.svg)](https://github.com/moliyu/kitty-windows/actions/workflows/windows-release.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)

English | [简体中文](README.zh-CN.md) | [Changelog](CHANGELOG.md)

Native **Windows 11 (x86_64)** port of [kitty](https://github.com/kovidgoyal/kitty) — the fast, feature-rich, GPU-accelerated terminal emulator.

> Based on upstream `kovidgoyal/kitty` (`0.51.1`) under the GPLv3 license.

---

## Download & Install

Grab the latest build from [GitHub Releases](https://github.com/moliyu/kitty-windows/releases):

1. **Windows Installer (Recommended)**: `kitty-windows-x86_64-setup.exe`
   - Per-user installation (no administrator privileges required)
   - Automatically adds `kitty.exe` and `kitten.exe` to your user `PATH`
   - Optional Start Menu / Desktop shortcuts and Explorer *"Open kitty here"* context menu
   - Standard uninstall via Windows Settings → Apps
2. **Portable ZIP**: `kitty-windows-x86_64.zip`
   - Self-contained (embedded Python 3.14 + runtime DLLs + SPIR-V shaders + Nerd Font)
   - Extract anywhere and run `kitty.exe` directly — no MSYS2, Python, or `mise` required
3. **Scoop (No SmartScreen prompt)**:
   ```powershell
   scoop bucket add kitty-windows https://github.com/moliyu/kitty-windows
   scoop install kitty-windows
   ```

> **Note on Windows SmartScreen**: Release binaries are currently unsigned (see [SIGNING.md](SIGNING.md)). On first launch of a browser-downloaded installer, click **"More info" → "Run anyway"**, or install via Scoop above.

---

## What's Completed

| Area | Status | Details |
| --- | :---: | --- |
| **Win32 Windowing (`glfw-win32.pyd`)** | ✅ | Native Win32 GLFW backend, Per-Monitor DPI v2 scaling, multi-monitor, Windows 11 dark titlebar (`DWMWA_USE_IMMERSIVE_DARK_MODE`), Acrylic backdrop blur (`DWMWA_SYSTEMBACKDROP_TYPE`), native RGBA `HICON` icons & custom cursors, `WM_DROPFILES` drag-and-drop |
| **Clipboard & CJK IME** | ✅ | UTF-16 text (`CF_UNICODETEXT`) and `image/png` clipboard; CJK IME composition & candidate window cursor tracking |
| **Vulkan 1.4 Rendering (`vulkan.pyd`)** | ✅ | Native `VK_KHR_win32_surface` swapchain, all 41 built-in `.slang` shaders compiled to SPIR-V 1.6 (`spirv-16`), Kitty Graphics Protocol (`icat`), ligatures, cursor trail & alpha transparency |
| **DirectWrite Font Engine** | ✅ | Native `DWrite.dll` COM font discovery with **zero `libfontconfig` dependency** (`Cascadia Mono` default monospace, `Microsoft YaHei UI` CJK fallback, `Segoe UI Emoji` color emoji, plus bundled Symbols Nerd Font) |
| **Windows ConPTY (`OpenConsole`) & WSL Direct-PTY** | ✅ | Bundled Microsoft `conpty.dll` + `OpenConsole.exe` (`1.25`, grapheme-cluster width & modern VT passthrough) with automatic fallback to `kernel32.dll`; plus a native **WSL Direct-PTY bridge (`kitty-wsl-bridge`)** that bypasses ConPTY completely for interactive `wsl.exe` sessions (100% raw byte passthrough for `icat` graphics, Kitty Keyboard Protocol & `SIGWINCH` resize) |
| **PowerShell Shell Integration** | ✅ | Automatic `OSC 7` working directory tracking & `OSC 133` prompt markers (`shell-integration/powershell/kitty.ps1`) for `pwsh` / `powershell.exe` |
| **Native Launchers & `kitten.exe`** | ✅ | Standalone `kitty.exe` + native Go `kitten.exe` with Win32 Console VT raw mode & TUI loop; **all Windows-applicable kittens supported** (`ask`, `icat`, `diff`, `themes`, `clipboard`, `hints`, `unicode-input`, `choose-files`, `choose-app`, `hyperlinked-grep`, `notify`, `show-key`, `resize-window`, `broadcast`, `command-palette`, `query-terminal`, `edit-in-kitty`, `transfer`, `dnd`, `ssh`, `remote-file`, `__atexit__`, `@`) |
| **Remote Control (`kitten @`)** | ✅ | Non-blocking TCP (`--listen-on tcp:127.0.0.1:0` / `tcp6:...`) **and native Windows `AF_UNIX` sockets** (`--listen-on unix:/tmp/kitty`, auto-mapped to `%TEMP%`), verified end-to-end with `kitten.exe @ ls`, `set-window-title`, `launch`, `set-colors`, etc. |
| **Desktop Notifications** | ✅ | Native Windows 11 Toast notifications (`OSC 9` / `OSC 99`) |
| **CI/CD & Packaging** | ✅ | Automated GitHub Actions build + 118 Python & Go regression tests + Portable ZIP & Inno Setup installer |

---

## What's Still Missing / Known Limitations

| Area | Status | Notes |
| --- | :---: | --- |
| **SSH `ControlMaster` on Built-in Windows OpenSSH** | ⚠️ | `kitten ssh` and `kitten remote-file` auto-detect `ssh.exe` capabilities: full `ControlMaster` connection sharing works with Git for Windows / MSYS2 `ssh.exe`; Microsoft's `System32\OpenSSH\ssh.exe` lacks `ControlMaster` (`SCM_RIGHTS`), so `share_connections` gracefully falls back to per-session connections |
| **`kitten desktop-ui`** | ➖ | Linux XDG Desktop Portal (D-Bus) only — not applicable to Windows |
| **Single-Instance Mode (`-1`)** | 🚧 | `--single-instance` multi-window IPC is not yet implemented (remote control works over both `unix:` and `tcp:`) |
| **Shell Integration for `cmd.exe` / Git Bash** | 🚧 | `cmd.exe`, Git Bash, and WSL run fine inside kitty, but automatic `OSC 7` / `OSC 133` injection is currently implemented for PowerShell only |
| **Vulkan-only GPU Backend** | ⚠️ | No WGL / OpenGL / software rendering fallback yet; requires a GPU/driver with Vulkan support |
| **Desktop Panel & Quick-Access Hotkey** | 🚧 | `kitten panel` and `kitten quick-access-terminal` are compiled into `kitten.exe`, but Win32 AppBar / global `RegisterHotKey` integration is not yet wired |
| **Code Signing & ARM64** | 🚧 | Binaries are unsigned (SmartScreen prompt on first run); CI currently builds `x86_64` only |

---

## Quick Usage Tips

- **Remote Control**:
  Add to `kitty.conf` (or pass via CLI):
  ```conf
  allow_remote_control yes
  listen_on tcp:127.0.0.1:0
  ```
  Then inside kitty:
  ```powershell
  kitten @ ls
  kitten @ set-window-title "Hello kitty"
  ```
- **Close Confirmation**:
  By default (`confirm_os_window_close -1`), kitty closes immediately when PowerShell is idle at the prompt and opens the native `kitten ask` confirmation dialog when a foreground command is running. Set `confirm_os_window_close 1` to always prompt.

---

## Building from Source (MSYS2 UCRT64 + Go)

Prerequisites: MSYS2 UCRT64 toolchain (see [`.github/workflows/windows-release.yml`](.github/workflows/windows-release.yml) for the exact `pacman` package list), Go 1.27+, `shader-slang`, SIMDe headers, and [`mise`](https://mise.jdx.dev/).

```powershell
# Build C extensions (fast_data_types.pyd, glfw-win32.pyd, vulkan.pyd) + kitty.exe
mise run build

# Compile built-in .slang shaders to shaders/spirv-16/
mise run shaders

# Generate Go bindings and build native Go kitten.exe
python3 gen/go_code.py
mise run build-kitten

# Run Windows regression tests (Python + Go)
mise run test

# Create self-contained portable bundle in dist/kitty-windows/
mise run bundle

# Launch kitty (cmd.exe or pwsh.exe)
mise run run
mise run run-pwsh
```
