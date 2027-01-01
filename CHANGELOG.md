# Changelog

English | [简体中文](CHANGELOG.zh-CN.md)

All notable changes to **kitty-windows** are documented in this file.

Versioning follows `v<upstream-kitty-version>.<windows-release>` (e.g., `v0.51.1.5` is Windows release #5 based on upstream `kovidgoyal/kitty` `0.51.1`).

---

## [v0.51.1.17] - 2027-01-01

### Added
- **Windows 11 integrated title-bar menu (VS Code / Windows Terminal style)**: Implemented a DPI-aware custom title bar in `glfw/win32_window.c` paired with a dedicated child Vulkan surface HWND (`KittyGLFWSurfaceClass`) and `kitty/glfw.c` action wiring (`File`, `Edit`, `View`, `Window`, `Help` menus with native Windows 11 dark-mode dropdowns, app icon, centered window title, Fluent Icons caption buttons, rounded corners, Aero Snap, and automatic hiding in fullscreen or `hide_window_decorations yes`).

### Fixed
- **High-DPI titlebar scaling**: Used `SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, ...)` for the system menu font, corrected GDI point-to-pixel conversion (`dpi / 72`), and re-laid out the titlebar and Vulkan surface on `WM_DPICHANGED`.

---

## [v0.51.1.16] - 2027-01-01

### Fixed
- **Missing kitty icon in File Explorer, Task Manager, and third-party taskbars (e.g. Smooth-U)**: Embedded a multi-resolution `kitty.ico` (256×256 + 128×128) directly into `kitty.exe`'s PE resource table via `windres` in `setup.py`, loaded the embedded icon for `WNDCLASSEXW` (`hIcon` / `hIconSm`) in `glfw/win32_init.c`, and updated `kitty/windows/bundle.py` to generate the same multi-resolution `kitty.ico` for shortcuts and the installer.

---

## [v0.51.1.15] - 2026-12-15

### Fixed
- **Close button (`×`) unresponsive when launched from Start Menu / Explorer**: Bound unbound `stdin`/`stdout`/`stderr` handles to `NUL` in `kitty/windows/launcher-win32.c` when `kitty.exe` (`-mwindows` GUI subsystem) is launched without a parent console, preventing embedded Python from initializing `sys.stdout = None` and crashing with `AttributeError: 'NoneType' object has no attribute 'isatty'` inside `kitty/cli.py:surround()` during `close_windows_with_confirmation_msg()`. Also added a `sys.stdout is not None` guard in `kitty/cli.py`.

---

## [v0.51.1.14] - 2026-12-13

### Fixed
- **Reliable window/tab/quit close button (`×`) on Windows**: Replaced the ConPTY `kitten.exe ask` floating overlay confirmation on Windows with a native Win32 `MessageBoxW` dialog (`_win32_confirm_dialog()` in `kitty/boss.py`, using `ctypes.PyDLL('user32')` to keep the GIL held during modal message pumping). Eliminates subprocess/ConPTY/overlay failure modes that could leave the `×` close button unresponsive, makes close confirmation instant (<1ms), and still closes idle shells immediately with no prompt.

---

## [v0.51.1.13] - 2026-12-13

### Fixed
- **`Ctrl + .` and other `Ctrl`/`Alt`/`Super` shortcuts intercepted by Windows CJK IMEs (e.g., `<C-.>` in Neovim)**: Updated `dispatchKeyEventWin32()` in `glfw/win32_window.c` to recover the underlying virtual key via `ImmGetVirtualKey()` (with hardware scancode fallback) when a modifier shortcut arrives as `VK_PROCESSKEY` while no IME composition is active, and forwarded `VK_PROCESSKEY` to `DefWindowProcW` so normal CJK input continues unaffected.

---

## [v0.51.1.12] - 2026-12-12

### Fixed
- **Chinese / CJK characters turning into tofu boxes (`□`) after ~100 distinct characters**: Updated `create_fallback_face()` in `kitty/windows/directwrite-fonts.c` to reuse already-loaded fallback faces via `iter_fallback_faces()` + `face_equals_descriptor()` (and return `Py_None` when unmatched), preventing duplicate `Microsoft YaHei UI` / Nerd Font face allocations from hitting kitty's 100-fallback-font limit.
- **UTF-8 / GBK mojibake in PowerShell (`git`, `rg`, CLI pipes)**: Updated `shell-integration/powershell/kitty.ps1` to set `[Console]::InputEncoding`, `[Console]::OutputEncoding`, and `$Global:OutputEncoding` to UTF-8 (CP65001, no BOM) on startup.

---

## [v0.51.1.11] - 2026-12-12

### Fixed
- **Windows clipboard copy (`Ctrl+Shift+C`, `copy_on_select`, `OSC 52`)**: Fixed `collectClipboardMimeWin32()` in `glfw/win32_window.c` where the clipboard data iterator protocol (`cd->get_data(mime, NULL, t)` initializes the iterator and returns an empty first chunk) caused an immediate early exit before reading any bytes, preventing all text/image copies from reaching the Windows clipboard. Also properly releases the iterator and retries `OpenClipboard()` briefly if another app temporarily holds the clipboard.

---

## [v0.51.1.10] - 2026-12-11

### Fixed
- **Window close button unresponsive after running `wsl` inside `pwsh`**:
  - Fixed `add_child()` in `kitty/boss.py` to validate Windows `cwd` before `spawn_conpty_child` (falling back to user home `~`), preventing `HRESULT 0x8007010b` (`ERROR_DIRECTORY`) crashes when WSL reports a Linux `OSC 7` path (e.g., `/home/<user>`) and kitty spawns the `kitten ask` close confirmation dialog.
  - Updated `CwdRequest.cwd_of_child` in `kitty/window.py` on Windows to translate WSL `/mnt/<drive>/...` paths to `<DRIVE>:/...` and ignore non-existent Linux-only paths.
  - Assigned every ConPTY/direct-pipe child process to a Windows Job Object (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) in `kitty/windows/conpty.c` and updated `watch_child()` in `kitty/windows/conpty-monitor.c` to terminate the process tree before waiting on the output reader (with `CancelSynchronousIo` fallback), ensuring nested `wsl.exe` / grandchild process trees always close cleanly.

---

## [v0.51.1.9] - 2026-12-11

### Added
- **Windows automatic config hot-reload (`auto_reload_config`, `kitten themes`, `kitten choose-fonts`)**: Implemented Win32 named event signaling (`Local\kitty-reload-<pid>`) in `tools/utils/access_windows.go`, `tools/config/reload_windows.go`, and `kitty/boss.py` so saving `kitty.conf` or applying themes/fonts refreshes running kitty windows automatically.

### Fixed
- **New-tab title width flash**: Normalized ConPTY full `.exe` path titles (e.g., `Administrator: C:\...\pwsh.exe`) in `kitty/window.py` to short names (`pwsh` / `cmd`), eliminating the brief wide-capsule flash when opening new tabs.
- **Default startup & new-tab directory**: Changed Windows startup in `kitty/main.py` to switch to user home (`~`) when launched from the kitty install directory or `System32`, and set `WorkingDir: "{%USERPROFILE}"` on Start Menu / Desktop shortcuts in `kitty/windows/installer.iss`.
- **Scrollback & debug config viewer (`Ctrl+Shift+H` / `Ctrl+Shift+F6`)**: Passed scrollback data via a temp file (auto-cleaned on exit) with `more.com` fallback when `less` is unavailable in `kitty/boss.py`, and replaced `os.uname()` with `platform.uname()` on Windows in `kitty/debug_config.py`.

---

## [v0.51.1.8] - 2026-12-10

### Added
- **Theme-matched Windows 11 titlebar color**: Updated `kitty/glfw.c` to apply `DWMWA_CAPTION_COLOR` and `DWMWA_USE_IMMERSIVE_DARK_MODE` from kitty's active window `background` color, so the titlebar seamlessly matches dark and light themes (e.g., Catppuccin Mocha `#1e1e2e`) regardless of Windows system theme.

### Fixed
- **PowerShell tab/window title (`OSC 2`)**: Updated `shell-integration/powershell/kitty.ps1` to emit `OSC 2` with the current working directory (abbreviating `$HOME` to `~`, matching macOS/Linux kitty), replacing Windows ConPTY's long `Administrator: C:\Program Files\...\pwsh.exe` title in tabs and capsules.
- **Clickable URLs on Windows (`open_url`)**: Updated `command_for_open()` in `kitty/utils.py` to use `cmd.exe /c start ""` instead of Linux `xdg-open`.
- **Edit config shortcut (`Ctrl+Shift+F2`) on Windows**: Fixed `read_resolved_shell_environment()` (`os.openpty` crash on Windows) and added `code` / `notepad.exe` to Windows fallback editors in `get_editor_from_env_vars()`.
- **`command_on_bell` on Windows**: Guarded `preexec_fn` and added `CREATE_NO_WINDOW` in `kitty/window.py`.

---

## [v0.51.1.7] - 2026-12-10

### Added
- **Native Windows `AF_UNIX` socket remote control**: Implemented `_Win32UnixSocket` over `ws2_32.dll` in `kitty/windows/remote_control.py`, enabling `listen_on unix:...` and `kitten @ --to=unix:...` natively on Windows 10/11 without needing `socket.AF_UNIX` in MSYS2 Python. POSIX `/tmp/...` paths (such as `listen_on unix:/tmp/kitty` from macOS/Linux configs) are automatically mapped to `%TEMP%` and cleaned up on exit.

### Fixed
- **`show_error` popup under Windows ConPTY**: Passed the error JSON payload via `KITTY_SHOW_ERROR_FILE` in `kitty/boss.py` and `tools/cmd/show_error/main.go`, fixing `"Input data for this kitten must be piped as JSON to STDIN"` when displaying startup or config error popups.

---

## [v0.51.1.6] - 2026-12-10

### Changed
- **Default Windows Shell**: Changed default shell resolution order to `SHELL` → `pwsh.exe` (PowerShell 7) → `powershell.exe` (Windows PowerShell) → `COMSPEC` (`cmd.exe`), enabling PowerShell shell integration (`OSC 7` / `OSC 133`) out of the box.

### Fixed
- **Unified `~/.config/kitty` config directory**: Fixed `kitty/constants.py` so `kitty.exe` resolves `KITTY_CONFIG_DIRECTORY` → `$XDG_CONFIG_HOME/kitty` → `~/.config/kitty` on Windows, matching Linux and `kitten.exe` (previously fell back to a temporary directory).
- **Nested idle shells & forced close reliability**:
  - Updated `_win32_has_running_program()` in `kitty/window.py` to walk the descendant process tree so nested idle shells (e.g., running `pwsh` inside `cmd.exe`) close immediately when clicking `×`, while non-shell foreground programs still trigger the confirmation dialog.
  - Added a 1.5s graceful-exit timeout with `TerminateProcess` fallback in `kitty/windows/conpty-monitor.c` on `close_requested`, preventing window teardown from ever hanging on stubborn child processes.

---

## [v0.51.1.5] - 2026-12-10

### Fixed
- **Window close button unresponsive**:
  - Fixed a Windows console TUI exit deadlock in `tools/tty/tty_windows.go` (`ReadWithTimeout`) where non-character `CONIN$` events (`FOCUS_EVENT`, `WINDOW_BUFFER_SIZE_EVENT`, key-up) woke `WaitForSingleObject` and caused `ReadFile` to block indefinitely on shutdown. This unblocks `kitten.exe ask` confirmation dialogs and all interactive Go kittens on exit.
  - Fixed idle shell close detection in `kitty/window.py` (`_win32_has_running_program`): idle `cmd.exe` / `powershell.exe` / `pwsh.exe` windows with no active child processes now close immediately when clicking `×`, while shells running foreground commands show the native `kitten ask` confirmation dialog.

---

## [v0.51.1.4] - 2026-12-10

### Fixed
- **Extra `kitten.exe` console windows on launch**: Passed `CREATE_NO_WINDOW` to background helper subprocesses (`kitten.exe __atexit__`, `kitten.exe __watch_conf__`, `kitten.exe __convert_image__`, update check, and `open_cmd`), eliminating stray console windows when launching `kitty.exe` from Explorer or Start Menu.
- **README on GitHub**: Removed upstream `README.asciidoc` so GitHub renders `README.md` directly.

---

## [v0.51.1.3] - 2026-12-10

### Fixed
- **Single-window native GUI launcher**: Linked `kitty.exe` with `-mwindows` (Windows GUI subsystem) and added `attach_parent_console_if_needed()` so double-clicking `kitty.exe` opens only the native kitty window without spawning an extra Windows Terminal / console window, while CLI flags (`--version`, `--help`) still print cleanly in terminals and scripts.
- **OpenConsole `CSI 1 t` noise**: Quietly ignore XTWINOPS `CSI 1 t` / `CSI 2 t` emitted by OpenConsole ConPTY.

### Added
- **4-part release versioning (`v0.51.1.x`)**: Automatically injects version from Git tags into the Inno Setup installer (`AppVersion`) and publishes `SHA256SUMS.txt` with every release.
- **Scoop bucket manifest (`bucket/kitty-windows.json`)**: Supports one-line installation and updates via Scoop without SmartScreen browser download warnings.
- **Code signing & privacy policy (`SIGNING.md`)**: Published policy prepared for SignPath Foundation open-source code signing.

---

## [v0.51.1-win2] - 2026-12-09

### Added
- **Native Windows ports of remaining kittens**:
  - `kitten transfer` (using Win32 `GetDiskFreeSpaceEx` and `GetFileInformationByHandle`)
  - `kitten dnd` (using Win32 file identity & `CreationTime`)
  - `kitten ssh` & `kitten remote-file` (auto-detects Git for Windows / MSYS2 `ssh.exe` for full `ControlMaster` connection sharing, and gracefully falls back to per-session connections on Microsoft's `System32\OpenSSH\ssh.exe`)
- **Modern `OpenConsole 1.25` ConPTY**: Bundled Microsoft `conpty.dll` + `OpenConsole.exe` (`1.25.261109001`) with `PSEUDOCONSOLE_GLYPH_WIDTH_GRAPHEMES` enabled and automatic fallback to `kernel32.dll`.
- **WSL Direct-PTY Bridge (`kitty-wsl-bridge`)**: Static Linux ELF bridge automatically used for interactive `wsl.exe` sessions, bypassing ConPTY for 100% raw byte passthrough (`icat` graphics, Kitty Keyboard Protocol, and `SIGWINCH` resize).

---

## [v0.51.1-win1] - 2026-12-09

### Added
- Initial native **Windows 11 (`x86_64`)** release of `kitty 0.51.1`:
  - Win32 native GLFW backend (`glfw-win32.pyd`) with Per-Monitor DPI v2, Windows 11 dark titlebar, Acrylic backdrop blur, RGBA `HICON` icons & cursors, drag-and-drop, UTF-16 & `image/png` clipboard, and CJK IME cursor tracking.
  - Vulkan 1.4 rendering (`vulkan.pyd`) with all 41 built-in `.slang` shaders compiled to SPIR-V 1.6.
  - Native DirectWrite font discovery (`DWrite.dll`, zero `libfontconfig` dependency) + bundled Symbols Nerd Font.
  - Windows ConPTY integration + automatic PowerShell shell integration (`OSC 7` / `OSC 133`).
  - Standalone `kitty.exe`, native Go `kitten.exe`, TCP remote control (`kitten @`), Windows 11 Toast notifications, Portable ZIP, and Inno Setup installer.
