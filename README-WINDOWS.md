# kitty-windows

Native **Windows 11** port of [kitty](https://github.com/kovidgoyal/kitty) — the fast, feature-rich, GPU-accelerated terminal emulator.

> Based on upstream `kovidgoyal/kitty` under the GPLv3 license.

## Highlights

- **Win32 Native Windowing (`glfw-win32.pyd`)**: Per-Monitor DPI v2 scaling, Windows 11 dark titlebar (`DWMWA_USE_IMMERSIVE_DARK_MODE`), Acrylic backdrop blur (`DWMWA_SYSTEMBACKDROP_TYPE`), native RGBA `HICON` window icons & custom cursors, `WM_DROPFILES` drag-and-drop, UTF-16 & `image/png` clipboard, and CJK IME cursor/candidate tracking.
- **Vulkan 1.4 GPU Rendering (`vulkan.pyd`)**: Native `VK_KHR_win32_surface` swapchain with all 41 built-in `.slang` shaders compiled to SPIR-V 1.6 (`spirv-16`).
- **Native DirectWrite Font Discovery**: Zero `libfontconfig` dependency — directly enumerates Windows system fonts via `DWrite.dll` (`Cascadia Mono` default monospace, `Microsoft YaHei UI` CJK fallback, `Segoe UI Emoji` color emoji, plus bundled Symbols Nerd Font).
- **Windows ConPTY Integration**: Full bidirectional pseudo-console support with `resize_pty`, full UTF-16 environment block (`TERM=xterm-kitty`, `COLORTERM=truecolor`, `KITTY_WINDOW_ID`), and automatic PowerShell shell integration (`OSC 7` CWD + `OSC 133` prompt markers).
- **Native Launchers & Kittens**: Standalone `kitty.exe` (embedded Python 3.14) and Go `kitten.exe` (`ask`, `icat`, `themes`, `diff`, `clipboard`, `hints`, `unicode-input`, `choose-files`, `hyperlinked-grep`, `__atexit__`, `@`, etc.).
- **Remote Control (`--listen-on tcp:127.0.0.1:0`)**: Non-blocking TCP remote control server compatible with `kitten.exe @`.
- **Windows 11 Toast Notifications**: Native OSC 9 / OSC 99 desktop notifications.

## Quick Start (Portable ZIP)

Download `kitty-windows-x86_64.zip` from [Releases](../../releases) or GitHub Actions artifacts, extract anywhere, and run `kitty.exe` directly — no MSYS2, Python, or `mise` required.

## Building from Source (MSYS2 UCRT64 + Go)

```powershell
# Build C extensions (fast_data_types.pyd, glfw-win32.pyd, vulkan.pyd) + kitty.exe
mise run build

# Compile built-in .slang shaders to shaders/spirv-16/
mise run shaders

# Build native Go kitten.exe
mise run build-kitten

# Run Windows regression tests (Python + Go)
mise run test

# Create self-contained portable bundle in dist/kitty-windows/
mise run bundle

# Launch kitty (cmd.exe or pwsh.exe)
mise run run
mise run run-pwsh
```
