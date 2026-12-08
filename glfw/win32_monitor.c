//========================================================================
// GLFW 3.4 Win32 - www.glfw.org
//------------------------------------------------------------------------
// Distributed under terms of the GPL3 license (kitty Win32 backend).
//========================================================================

#include "internal.h"
#include <shellscalingapi.h>
#include <stdlib.h>
#include <string.h>

void
_glfwGetMonitorContentScaleWin32(HMONITOR handle, float *xscale, float *yscale) {
    UINT xdpi = 96, ydpi = 96;
    if (handle) {
        if (GetDpiForMonitor(handle, MDT_EFFECTIVE_DPI, &xdpi, &ydpi) != S_OK) {
            xdpi = ydpi = 96;
        }
    } else {
        HDC dc = GetDC(NULL);
        if (dc) {
            xdpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
            ydpi = (UINT)GetDeviceCaps(dc, LOGPIXELSY);
            ReleaseDC(NULL, dc);
        }
    }
    if (xscale) *xscale = (float)xdpi / 96.0f;
    if (yscale) *yscale = (float)ydpi / 96.0f;
}

void
_glfwGetWindowContentScaleWin32(HWND hwnd, float *xscale, float *yscale) {
    if (hwnd) {
        UINT dpi = GetDpiForWindow(hwnd);
        if (dpi > 0) {
            float scale = (float)dpi / 96.0f;
            if (xscale) *xscale = scale;
            if (yscale) *yscale = scale;
            return;
        }
        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        _glfwGetMonitorContentScaleWin32(mon, xscale, yscale);
        return;
    }
    _glfwGetMonitorContentScaleWin32(NULL, xscale, yscale);
}

static BOOL CALLBACK
monitorEnumProc(HMONITOR handle, HDC dc, LPRECT rect, LPARAM data) {
    (void)dc;
    (void)rect;
    (void)data;

    MONITORINFOEXW mi = {0};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(handle, (MONITORINFO *)&mi)) return TRUE;

    // Check if monitor already exists
    for (int i = 0; i < _glfw.monitorCount; i++) {
        if (_glfw.monitors[i]->win32.handle == handle) return TRUE;
    }

    char *name = _glfwCreateUTF8FromWideStringWin32(mi.szDevice);
    if (!name) name = _glfw_strdup("Win32 Monitor");

    int widthMM = 0, heightMM = 0;
    HDC mdc = CreateDCW(L"DISPLAY", mi.szDevice, NULL, NULL);
    if (mdc) {
        widthMM = GetDeviceCaps(mdc, HORZSIZE);
        heightMM = GetDeviceCaps(mdc, VERTSIZE);
        DeleteDC(mdc);
    }

    _GLFWmonitor *monitor = _glfwAllocMonitor(name, widthMM, heightMM);
    free(name);
    if (!monitor) return TRUE;

    monitor->win32.handle = handle;
    wcsncpy(monitor->win32.adapterName, mi.szDevice, arraysz(monitor->win32.adapterName) - 1);
    WideCharToMultiByte(
        CP_UTF8, 0, mi.szDevice, -1,
        monitor->win32.publicAdapterName, (int)sizeof(monitor->win32.publicAdapterName), NULL, NULL);

    int placement = (mi.dwFlags & MONITORINFOF_PRIMARY) ? _GLFW_INSERT_FIRST : _GLFW_INSERT_LAST;
    _glfwInputMonitor(monitor, GLFW_CONNECTED, placement);
    return TRUE;
}

void
_glfwPollMonitorsWin32(void) {
    EnumDisplayMonitors(NULL, NULL, monitorEnumProc, 0);
}

void
_glfwPlatformFreeMonitor(_GLFWmonitor *monitor) {
    (void)monitor;
}

void
_glfwPlatformGetMonitorPos(_GLFWmonitor *monitor, int *xpos, int *ypos) {
    MONITORINFOEXW mi = {0};
    mi.cbSize = sizeof(mi);
    if (monitor && GetMonitorInfoW(monitor->win32.handle, (MONITORINFO *)&mi)) {
        if (xpos) *xpos = mi.rcMonitor.left;
        if (ypos) *ypos = mi.rcMonitor.top;
    } else {
        if (xpos) *xpos = 0;
        if (ypos) *ypos = 0;
    }
}

void
_glfwPlatformGetMonitorContentScale(_GLFWmonitor *monitor, float *xscale, float *yscale) {
    _glfwGetMonitorContentScaleWin32(monitor ? monitor->win32.handle : NULL, xscale, yscale);
}

void
_glfwPlatformGetMonitorWorkarea(_GLFWmonitor *monitor, int *xpos, int *ypos, int *width, int *height) {
    MONITORINFOEXW mi = {0};
    mi.cbSize = sizeof(mi);
    if (monitor && GetMonitorInfoW(monitor->win32.handle, (MONITORINFO *)&mi)) {
        if (xpos) *xpos = mi.rcWork.left;
        if (ypos) *ypos = mi.rcWork.top;
        if (width) *width = mi.rcWork.right - mi.rcWork.left;
        if (height) *height = mi.rcWork.bottom - mi.rcWork.top;
    } else {
        if (xpos) *xpos = 0;
        if (ypos) *ypos = 0;
        if (width) *width = GetSystemMetrics(SM_CXSCREEN);
        if (height) *height = GetSystemMetrics(SM_CYSCREEN);
    }
}

MonitorGeometry
_glfwPlatformGetMonitorGeometry(_GLFWmonitor *monitor) {
    MonitorGeometry g = {0};
    MONITORINFOEXW mi = {0};
    mi.cbSize = sizeof(mi);
    if (monitor && GetMonitorInfoW(monitor->win32.handle, (MONITORINFO *)&mi)) {
        g.full.x = mi.rcMonitor.left;
        g.full.y = mi.rcMonitor.top;
        g.full.width = mi.rcMonitor.right - mi.rcMonitor.left;
        g.full.height = mi.rcMonitor.bottom - mi.rcMonitor.top;
        g.workarea.x = mi.rcWork.left;
        g.workarea.y = mi.rcWork.top;
        g.workarea.width = mi.rcWork.right - mi.rcWork.left;
        g.workarea.height = mi.rcWork.bottom - mi.rcWork.top;
    }
    return g;
}

GLFWvidmode *
_glfwPlatformGetVideoModes(_GLFWmonitor *monitor, int *count) {
    int modeIndex = 0, size = 0;
    GLFWvidmode *result = NULL;
    *count = 0;
    if (!monitor) return NULL;

    for (;;) {
        DEVMODEW dm = {0};
        dm.dmSize = sizeof(dm);
        if (!EnumDisplaySettingsW(monitor->win32.adapterName, modeIndex++, &dm)) break;
        if (dm.dmBitsPerPel < 15) continue;

        GLFWvidmode mode = {0};
        mode.width = (int)dm.dmPelsWidth;
        mode.height = (int)dm.dmPelsHeight;
        mode.refreshRate = (int)dm.dmDisplayFrequency;
        _glfwSplitBPP((int)dm.dmBitsPerPel, &mode.redBits, &mode.greenBits, &mode.blueBits);

        int i;
        for (i = 0; i < *count; i++) {
            if (_glfwCompareVideoModes(result + i, &mode) == 0) break;
        }
        if (i < *count) continue;

        if (*count == size) {
            size += 64;
            GLFWvidmode *grown = realloc(result, (size_t)size * sizeof(GLFWvidmode));
            if (!grown) {
                free(result);
                *count = 0;
                return NULL;
            }
            result = grown;
        }
        result[(*count)++] = mode;
    }
    if (!*count) {
        result = calloc(1, sizeof(GLFWvidmode));
        if (result && _glfwPlatformGetVideoMode(monitor, result)) *count = 1;
    }
    return result;
}

bool
_glfwPlatformGetVideoMode(_GLFWmonitor *monitor, GLFWvidmode *mode) {
    DEVMODEW dm = {0};
    dm.dmSize = sizeof(dm);
    if (!monitor || !EnumDisplaySettingsW(monitor->win32.adapterName, ENUM_CURRENT_SETTINGS, &dm)) {
        return false;
    }
    mode->width = (int)dm.dmPelsWidth;
    mode->height = (int)dm.dmPelsHeight;
    mode->refreshRate = (int)dm.dmDisplayFrequency;
    _glfwSplitBPP((int)dm.dmBitsPerPel, &mode->redBits, &mode->greenBits, &mode->blueBits);
    return true;
}

bool
_glfwPlatformGetGammaRamp(_GLFWmonitor *monitor, GLFWgammaramp *ramp) {
    (void)monitor;
    (void)ramp;
    return false;
}

void
_glfwPlatformSetGammaRamp(_GLFWmonitor *monitor, const GLFWgammaramp *ramp) {
    (void)monitor;
    (void)ramp;
}
