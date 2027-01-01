//========================================================================
// GLFW 3.4 Win32 - www.glfw.org
//------------------------------------------------------------------------
// Distributed under terms of the GPL3 license (kitty Win32 backend).
//========================================================================

#include "internal.h"
#include <stdlib.h>
#include <string.h>

static const WCHAR *KITTY_WINDOW_CLASS = L"KittyGLFWWindowClass";

WCHAR *
_glfwCreateWideStringFromUTF8Win32(const char *source) {
    if (!source) return NULL;
    int count = MultiByteToWideChar(CP_UTF8, 0, source, -1, NULL, 0);
    if (!count) return NULL;
    WCHAR *target = calloc((size_t)count, sizeof(WCHAR));
    if (!target) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, 0, source, -1, target, count)) {
        free(target);
        return NULL;
    }
    return target;
}

char *
_glfwCreateUTF8FromWideStringWin32(const WCHAR *source) {
    if (!source) return NULL;
    int size = WideCharToMultiByte(CP_UTF8, 0, source, -1, NULL, 0, NULL, NULL);
    if (!size) return NULL;
    char *target = calloc((size_t)size, 1);
    if (!target) return NULL;
    if (!WideCharToMultiByte(CP_UTF8, 0, source, -1, target, size, NULL, NULL)) {
        free(target);
        return NULL;
    }
    return target;
}

bool
_glfwIsSystemDarkModeWin32(void) {
    DWORD value = 1;
    DWORD size = sizeof(value);
    HKEY hkey = NULL;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0,
            KEY_READ,
            &hkey) == ERROR_SUCCESS) {
        RegQueryValueExW(hkey, L"AppsUseLightTheme", NULL, NULL, (LPBYTE)&value, &size);
        RegCloseKey(hkey);
    }
    return value == 0;
}

void
_glfwApplyWindowDarkModeWin32(HWND hwnd, bool dark) {
    if (!hwnd) return;
    BOOL use_dark = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &use_dark, sizeof(use_dark));
}

void
_glfwSetAppDarkModeMenusWin32(bool dark) {
    typedef int (WINAPI *PFN_SetPreferredAppMode)(int);
    typedef void (WINAPI *PFN_FlushMenuThemes)(void);
    static PFN_SetPreferredAppMode set_mode = NULL;
    static PFN_FlushMenuThemes flush_menus = NULL;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        HMODULE ux = LoadLibraryW(L"uxtheme.dll");
        if (ux) {
            set_mode = (PFN_SetPreferredAppMode)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(135));
            flush_menus = (PFN_FlushMenuThemes)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(136));
        }
    }
    // 2 = ForceDark, 3 = ForceLight (Windows 10 1903+ / Windows 11)
    if (set_mode) set_mode(dark ? 2 : 3);
    if (flush_menus) flush_menus();
}

LRESULT CALLBACK
_glfwSurfaceWindowProcWin32(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == WM_NCHITTEST) return HTTRANSPARENT;
    if (uMsg == WM_ERASEBKGND) return TRUE;
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

static LRESULT CALLBACK
helperWindowProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == WM_KITTY_WAKEUP) {
        _glfw.win32.wakeupReceived = true;
        return 0;
    }
    if (uMsg == WM_DISPLAYCHANGE) {
        _glfwPollMonitorsWin32();
        return 0;
    }
    if (uMsg == WM_SETTINGCHANGE && lParam && wcscmp((const WCHAR *)lParam, L"ImmersiveColorSet") == 0) {
        bool dark = _glfwIsSystemDarkModeWin32();
        _glfwInputColorScheme(dark ? GLFW_COLOR_SCHEME_DARK : GLFW_COLOR_SCHEME_LIGHT, false);
        for (_GLFWwindow *w = _glfw.windowListHead; w; w = w->next) {
            _glfwApplyWindowDarkModeWin32(w->win32.handle, dark);
        }
        return 0;
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

int
_glfwPlatformInit(bool *supports_window_occlusion) {
    if (supports_window_occlusion) *supports_window_occlusion = false;

    // Enable Per-Monitor DPI Awareness v2 on Windows 10 1703+ / Windows 11
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    _glfw.win32.instance = GetModuleHandleW(NULL);
    _glfw.win32.mainThreadId = GetCurrentThreadId();
    _glfw.win32.nextTimerId = 1;

    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = _glfwWindowProcWin32;
    wc.hInstance = _glfw.win32.instance;
    wc.hIcon = (HICON)LoadImageW(_glfw.win32.instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    if (!wc.hIcon) wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wc.hIconSm = (HICON)LoadImageW(_glfw.win32.instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!wc.hIconSm) wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = KITTY_WINDOW_CLASS;
    _glfw.win32.windowClassAtom = RegisterClassExW(&wc);
    if (!_glfw.win32.windowClassAtom) {
        _glfwInputError(GLFW_PLATFORM_ERROR, "Win32: Failed to register window class");
        return false;
    }

    WNDCLASSEXW swc = {0};
    swc.cbSize = sizeof(swc);
    swc.style = CS_OWNDC;
    swc.lpfnWndProc = _glfwSurfaceWindowProcWin32;
    swc.hInstance = _glfw.win32.instance;
    swc.lpszClassName = L"KittyGLFWSurfaceClass";
    _glfw.win32.surfaceClassAtom = RegisterClassExW(&swc);

    _glfwSetAppDarkModeMenusWin32(_glfwIsSystemDarkModeWin32());

    WNDCLASSEXW hwc = {0};
    hwc.cbSize = sizeof(hwc);
    hwc.lpfnWndProc = helperWindowProc;
    hwc.hInstance = _glfw.win32.instance;
    hwc.lpszClassName = L"KittyGLFWHelperClass";
    RegisterClassExW(&hwc);

    _glfw.win32.helperWindowHandle = CreateWindowExW(
        0, hwc.lpszClassName, L"Kitty Helper", WS_OVERLAPPED,
        0, 0, 0, 0, HWND_MESSAGE, NULL, _glfw.win32.instance, NULL);
    if (!_glfw.win32.helperWindowHandle) {
        _glfwInputError(GLFW_PLATFORM_ERROR, "Win32: Failed to create helper window");
        return false;
    }

    _glfwPollMonitorsWin32();
    _glfwInputColorScheme(_glfwIsSystemDarkModeWin32() ? GLFW_COLOR_SCHEME_DARK : GLFW_COLOR_SCHEME_LIGHT, false);
    return true;
}

void
_glfwPlatformTerminate(void) {
    for (size_t i = 0; i < _glfw.win32.timersCount; i++) {
        if (_glfw.win32.timers[i].free_callback) {
            _glfw.win32.timers[i].free_callback(_glfw.win32.timers[i].id, _glfw.win32.timers[i].callback_data);
        }
    }
    _glfw.win32.timersCount = 0;
    free(_glfw.win32.clipboardString);
    _glfw.win32.clipboardString = NULL;

    if (_glfw.win32.helperWindowHandle) {
        DestroyWindow(_glfw.win32.helperWindowHandle);
        _glfw.win32.helperWindowHandle = NULL;
    }
    UnregisterClassW(L"KittyGLFWHelperClass", _glfw.win32.instance);
    if (_glfw.win32.surfaceClassAtom) {
        UnregisterClassW(L"KittyGLFWSurfaceClass", _glfw.win32.instance);
        _glfw.win32.surfaceClassAtom = 0;
    }
    if (_glfw.win32.windowClassAtom) {
        UnregisterClassW(KITTY_WINDOW_CLASS, _glfw.win32.instance);
        _glfw.win32.windowClassAtom = 0;
    }
}

const char *
_glfwPlatformGetVersionString(void) {
    return _GLFW_VERSION_NUMBER " Win32 Vulkan";
}

GLFWAPI void *
glfwGetWin32Window(GLFWwindow *handle) {
    _GLFWwindow *window = (_GLFWwindow *)handle;
    _GLFW_REQUIRE_INIT_OR_RETURN(NULL);
    return window ? (void *)window->win32.handle : NULL;
}

GLFWAPI void *
glfwGetWin32SurfaceWindow(GLFWwindow *handle) {
    _GLFWwindow *window = (_GLFWwindow *)handle;
    _GLFW_REQUIRE_INIT_OR_RETURN(NULL);
    if (!window) return NULL;
    return window->win32.surfaceHandle ? (void *)window->win32.surfaceHandle : (void *)window->win32.handle;
}

GLFWAPI void *
glfwGetWin32Instance(void) {
    _GLFW_REQUIRE_INIT_OR_RETURN(NULL);
    return (void *)_glfw.win32.instance;
}

GLFWAPI void
glfwSetWin32TitlebarColor(GLFWwindow *handle, uint32_t rgb, bool is_dark) {
    _GLFWwindow *window = (_GLFWwindow *)handle;
    _GLFW_REQUIRE_INIT();
    if (!window) return;
    window->win32.titlebarColor = rgb;
    window->win32.titlebarDark = is_dark;
    window->win32.titlebarColorSet = true;
    _glfwApplyWindowDarkModeWin32(window->win32.handle, is_dark);
    _glfwSetAppDarkModeMenusWin32(is_dark);
    _glfwInvalidateTitlebarWin32(window);
}

GLFWAPI void
glfwSetWin32MenuActionCallback(GLFWwindow *handle, void (*callback)(GLFWwindow *, const char *)) {
    _GLFWwindow *window = (_GLFWwindow *)handle;
    _GLFW_REQUIRE_INIT();
    if (!window) return;
    window->win32.menuActionCallback = callback;
}

GLFWAPI bool
glfwIsLayerShellSupported(void) {
    return false;
}

GLFWAPI GLFWColorScheme
glfwGetCurrentSystemColorTheme(bool query_if_uninitialized) {
    (void)query_if_uninitialized;
    return _glfwIsSystemDarkModeWin32() ? GLFW_COLOR_SCHEME_DARK : GLFW_COLOR_SCHEME_LIGHT;
}
