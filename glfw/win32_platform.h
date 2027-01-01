//========================================================================
// GLFW 3.4 Win32 - www.glfw.org
//------------------------------------------------------------------------
// Copyright (c) 2002-2006 Marcus Geelnard
// Copyright (c) 2006-2019 Camilla Löwy <elmindreda@glfw.org>
//
// Distributed under terms of the GPL3 license (kitty Win32 backend).
//========================================================================

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdbool.h>

#include "posix_thread.h"
#include "null_joystick.h"

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif
#ifndef DWMSBT_AUTO
#define DWMSBT_AUTO 0
#define DWMSBT_NONE 1
#define DWMSBT_MAINWINDOW 2
#define DWMSBT_TRANSIENTWINDOW 3
#define DWMSBT_TABBEDWINDOW 4
#endif

#define WM_KITTY_WAKEUP (WM_APP + 1)
#define WM_KITTY_DROP_READY (WM_APP + 2)

typedef VkFlags VkWin32SurfaceCreateFlagsKHR;

typedef struct VkWin32SurfaceCreateInfoKHR {
    VkStructureType sType;
    const void *pNext;
    VkWin32SurfaceCreateFlagsKHR flags;
    HINSTANCE hinstance;
    HWND hwnd;
} VkWin32SurfaceCreateInfoKHR;

typedef VkResult(APIENTRY *PFN_vkCreateWin32SurfaceKHR)(
    VkInstance, const VkWin32SurfaceCreateInfoKHR *, const VkAllocationCallbacks *, VkSurfaceKHR *);
typedef VkBool32(APIENTRY *PFN_vkGetPhysicalDeviceWin32PresentationSupportKHR)(VkPhysicalDevice, uint32_t);

#define _glfw_dlopen(name) LoadLibraryA(name)
#define _glfw_dlclose(handle) FreeLibrary((HMODULE)(handle))
#define _glfw_dlsym(handle, name) GetProcAddress((HMODULE)(handle), name)

#define _GLFW_PLATFORM_WINDOW_STATE _GLFWwindowWin32 win32
#define _GLFW_PLATFORM_LIBRARY_WINDOW_STATE _GLFWlibraryWin32 win32
#define _GLFW_PLATFORM_MONITOR_STATE _GLFWmonitorWin32 win32
#define _GLFW_PLATFORM_CURSOR_STATE _GLFWcursorWin32 win32

#define _GLFW_WIN32_MAX_TIMERS 128

typedef struct _GLFWtimerWin32 {
    unsigned long long id;
    monotonic_t interval;
    monotonic_t trigger_at;
    bool repeats;
    bool enabled;
    GLFWuserdatafun callback;
    void *callback_data;
    GLFWuserdatafun free_callback;
} _GLFWtimerWin32;

typedef struct _GLFWwindowWin32 {
    HWND handle;
    HWND surfaceHandle;
    HICON bigIcon;
    HICON smallIcon;

    bool cursorTracked;
    bool frameAction;
    bool iconified;
    bool maximized;
    bool transparent;
    bool scaleToMonitor;
    bool fullscreen;
    bool liveResize;

    uint32_t titlebarColor;
    bool titlebarDark;
    bool titlebarColorSet;
    bool titlebarFocused;
    int titlebarHoverItem;
    int titlebarActiveMenu;
    void (*menuActionCallback)(GLFWwindow *, const char *);

    int width, height;
    float xscale, yscale;
    int lastCursorPosX, lastCursorPosY;
    int blurValue;
    DWORD savedStyle;
    DWORD savedExStyle;
    WINDOWPLACEMENT savedPlacement;
    wchar_t highSurrogate;
    char *dropUriList;
    size_t dropUriListLen;
    size_t dropUriListOffset;
} _GLFWwindowWin32;

typedef struct _GLFWlibraryWin32 {
    HINSTANCE instance;
    ATOM windowClassAtom;
    ATOM surfaceClassAtom;
    HWND helperWindowHandle;
    DWORD mainThreadId;
    bool keepGoing;
    bool wakeupReceived;

    _GLFWtimerWin32 timers[_GLFW_WIN32_MAX_TIMERS];
    size_t timersCount;
    unsigned long long nextTimerId;

    char *clipboardString;
} _GLFWlibraryWin32;

typedef struct _GLFWmonitorWin32 {
    HMONITOR handle;
    WCHAR adapterName[32];
    WCHAR displayName[32];
    char publicAdapterName[32];
    char publicDisplayName[32];
    bool modesPruned;
    bool modeChanged;
} _GLFWmonitorWin32;

typedef struct _GLFWcursorWin32 {
    HCURSOR handle;
    bool owned;
} _GLFWcursorWin32;

// Internal Win32 helpers
WCHAR *_glfwCreateWideStringFromUTF8Win32(const char *source);
char *_glfwCreateUTF8FromWideStringWin32(const WCHAR *source);
void _glfwPollMonitorsWin32(void);
void _glfwGetMonitorContentScaleWin32(HMONITOR handle, float *xscale, float *yscale);
void _glfwGetWindowContentScaleWin32(HWND hwnd, float *xscale, float *yscale);
LRESULT CALLBACK _glfwWindowProcWin32(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK _glfwSurfaceWindowProcWin32(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
void _glfwApplyWindowDarkModeWin32(HWND hwnd, bool dark);
void _glfwSetAppDarkModeMenusWin32(bool dark);
bool _glfwIsSystemDarkModeWin32(void);
void _glfwInvalidateTitlebarWin32(_GLFWwindow *window);
