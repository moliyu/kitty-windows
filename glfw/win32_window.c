//========================================================================
// GLFW 3.4 Win32 - www.glfw.org
//------------------------------------------------------------------------
// Distributed under terms of the GPL3 license (kitty Win32 backend).
//========================================================================

#include "internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static const WCHAR *KITTY_WINDOW_CLASS_NAME = L"KittyGLFWWindowClass";
static const WCHAR *KITTY_SURFACE_CLASS_NAME = L"KittyGLFWSurfaceClass";

#define WIN32_TB_HEIGHT_DIP 34
#define WIN32_TB_CAP_BTN_W_DIP 46
#define WIN32_TB_ICON_SIZE_DIP 18
#define WIN32_TB_MENU_COUNT 5

#define WIN32_TB_HIT_NONE -1
#define WIN32_TB_HIT_MIN 100
#define WIN32_TB_HIT_MAX 101
#define WIN32_TB_HIT_CLOSE 102
#define WIN32_TB_HIT_ICON 103

typedef struct Win32MenuEntry {
    const WCHAR *label;
    const char *action; // NULL = separator; "__win32_min__" / "__win32_max__" = native window cmd
} Win32MenuEntry;

static const WCHAR *WIN32_MENU_TITLES[WIN32_TB_MENU_COUNT] = {
    L"File", L"Edit", L"View", L"Window", L"Help"
};

static const Win32MenuEntry WIN32_MENU_FILE[] = {
    {L"New OS Window\tCtrl+Shift+N", "new_os_window"},
    {L"New Tab\tCtrl+Shift+T", "new_tab"},
    {L"New Split Window\tCtrl+Shift+Enter", "new_window"},
    {NULL, NULL},
    {L"Edit Config...\tCtrl+Shift+F2", "edit_config_file"},
    {L"Reload Config\tCtrl+Shift+F5", "load_config_file"},
    {L"Debug Config", "debug_config"},
    {NULL, NULL},
    {L"Close Window\tCtrl+Shift+W", "close_window"},
    {L"Close Tab\tCtrl+Shift+Q", "close_tab"},
    {L"Quit kitty", "quit"},
};

static const Win32MenuEntry WIN32_MENU_EDIT[] = {
    {L"Copy\tCtrl+Shift+C", "copy_to_clipboard"},
    {L"Paste\tCtrl+Shift+V", "paste_from_clipboard"},
    {NULL, NULL},
    {L"View Scrollback\tCtrl+Shift+H", "show_scrollback"},
    {L"Clear Scrollback", "clear_terminal scrollback active"},
    {L"Reset Terminal", "clear_terminal reset active"},
};

static const Win32MenuEntry WIN32_MENU_VIEW[] = {
    {L"Increase Font Size\tCtrl+Shift+=", "change_font_size all +2.0"},
    {L"Decrease Font Size\tCtrl+Shift+-", "change_font_size all -2.0"},
    {L"Reset Font Size\tCtrl+Shift+Backspace", "change_font_size all 0"},
    {NULL, NULL},
    {L"Toggle Full Screen\tF11", "toggle_fullscreen"},
    {L"Next Layout\tCtrl+Shift+L", "next_layout"},
};

static const Win32MenuEntry WIN32_MENU_WINDOW[] = {
    {L"Previous Tab\tCtrl+Shift+Left", "previous_tab"},
    {L"Next Tab\tCtrl+Shift+Right", "next_tab"},
    {L"Move Tab to New Window", "detach_tab"},
    {NULL, NULL},
    {L"Minimize", "__win32_min__"},
    {L"Maximize / Restore", "__win32_max__"},
};

static const Win32MenuEntry WIN32_MENU_HELP[] = {
    {L"kitty Documentation", "open_url https://sw.kovidgoyal.net/kitty/"},
    {L"kitty-windows Releases", "open_url https://github.com/moliyu/kitty-windows/releases"},
};

typedef struct Win32TitlebarLayout {
    int height;
    RECT iconRect;
    RECT menuRects[WIN32_TB_MENU_COUNT];
    int visibleMenus;
    RECT titleRect;
    RECT minRect;
    RECT maxRect;
    RECT closeRect;
} Win32TitlebarLayout;

static UINT
win32WindowDpi(HWND hwnd) {
    UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 96;
    return dpi ? dpi : 96;
}

static bool
win32HasCustomTitlebar(const _GLFWwindow *window) {
    return window && window->decorated && !window->win32.fullscreen;
}

static int
win32TitlebarHeight(const _GLFWwindow *window) {
    if (!win32HasCustomTitlebar(window)) return 0;
    return MulDiv(WIN32_TB_HEIGHT_DIP, (int)win32WindowDpi(window->win32.handle), 96);
}

static COLORREF
win32BlendColor(COLORREF bg, COLORREF fg, int alpha255) {
    int inv = 255 - alpha255;
    int r = (GetRValue(bg) * inv + GetRValue(fg) * alpha255) / 255;
    int g = (GetGValue(bg) * inv + GetGValue(fg) * alpha255) / 255;
    int b = (GetBValue(bg) * inv + GetBValue(fg) * alpha255) / 255;
    return RGB(r, g, b);
}

static HFONT
win32CreateTitlebarFont(UINT dpi) {
    NONCLIENTMETRICSW ncm = {0};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi)) {
        ncm.lfMenuFont.lfQuality = CLEARTYPE_QUALITY;
        HFONT f = CreateFontIndirectW(&ncm.lfMenuFont);
        if (f) return f;
    }
    return CreateFontW(
        -MulDiv(9, (int)dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
}

static HFONT
win32CreateCaptionGlyphFont(UINT dpi) {
    return CreateFontW(
        -MulDiv(10, (int)dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe Fluent Icons");
}

static void
computeTitlebarLayoutWin32(const _GLFWwindow *window, int clientW, Win32TitlebarLayout *out) {
    memset(out, 0, sizeof(*out));
    int tbH = win32TitlebarHeight(window);
    out->height = tbH;
    if (tbH <= 0 || clientW <= 0) return;

    UINT dpi = win32WindowDpi(window->win32.handle);
    int capW = MulDiv(WIN32_TB_CAP_BTN_W_DIP, (int)dpi, 96);
    int iconSz = MulDiv(WIN32_TB_ICON_SIZE_DIP, (int)dpi, 96);
    int padL = MulDiv(10, (int)dpi, 96);
    int iconGap = MulDiv(8, (int)dpi, 96);
    int menuPadX = MulDiv(8, (int)dpi, 96);
    int menuGap = MulDiv(2, (int)dpi, 96);

    out->closeRect = (RECT){clientW - capW, 0, clientW, tbH};
    out->maxRect = (RECT){clientW - 2 * capW, 0, clientW - capW, tbH};
    out->minRect = (RECT){clientW - 3 * capW, 0, clientW - 2 * capW, tbH};
    int rightLimit = out->minRect.left - MulDiv(8, (int)dpi, 96);

    int iconY = (tbH - iconSz) / 2;
    out->iconRect = (RECT){padL, iconY, padL + iconSz, iconY + iconSz};
    int x = out->iconRect.right + iconGap;

    HDC hdc = GetDC(window->win32.handle);
    HFONT font = win32CreateTitlebarFont(dpi);
    HFONT oldFont = hdc ? (HFONT)SelectObject(hdc, font) : NULL;

    for (int i = 0; i < WIN32_TB_MENU_COUNT; i++) {
        SIZE sz = {MulDiv(36, (int)dpi, 96), tbH};
        if (hdc) {
            GetTextExtentPoint32W(hdc, WIN32_MENU_TITLES[i], (int)wcslen(WIN32_MENU_TITLES[i]), &sz);
        }
        int itemW = sz.cx + 2 * menuPadX;
        if (x + itemW > rightLimit) break;
        out->menuRects[i] = (RECT){x, 0, x + itemW, tbH};
        out->visibleMenus = i + 1;
        x += itemW + menuGap;
    }

    if (hdc) {
        if (oldFont) SelectObject(hdc, oldFont);
        ReleaseDC(window->win32.handle, hdc);
    }
    if (font) DeleteObject(font);

    int titleLeft = x + MulDiv(10, (int)dpi, 96);
    if (titleLeft < rightLimit) {
        out->titleRect = (RECT){titleLeft, 0, rightLimit, tbH};
    }
}

static int
hitTestTitlebarItemWin32(const Win32TitlebarLayout *lay, int x, int y) {
    if (lay->height <= 0 || y < 0 || y >= lay->height) return WIN32_TB_HIT_NONE;
    POINT pt = {x, y};
    if (PtInRect(&lay->closeRect, pt)) return WIN32_TB_HIT_CLOSE;
    if (PtInRect(&lay->maxRect, pt)) return WIN32_TB_HIT_MAX;
    if (PtInRect(&lay->minRect, pt)) return WIN32_TB_HIT_MIN;
    RECT iconHit = {0, 0, lay->iconRect.right + 4, lay->height};
    if (PtInRect(&iconHit, pt)) return WIN32_TB_HIT_ICON;
    for (int i = 0; i < lay->visibleMenus; i++) {
        if (PtInRect(&lay->menuRects[i], pt)) return i;
    }
    return WIN32_TB_HIT_NONE;
}

void
_glfwInvalidateTitlebarWin32(_GLFWwindow *window) {
    if (!window || !window->win32.handle) return;
    int tbH = win32TitlebarHeight(window);
    if (tbH <= 0) return;
    RECT client = {0};
    GetClientRect(window->win32.handle, &client);
    RECT tbRect = {0, 0, client.right, tbH};
    InvalidateRect(window->win32.handle, &tbRect, FALSE);
}

static void
updateSurfaceLayoutWin32(_GLFWwindow *window) {
    if (!window || !window->win32.handle) return;
    RECT client = {0};
    GetClientRect(window->win32.handle, &client);
    int clientW = client.right - client.left;
    int clientH = client.bottom - client.top;
    int tbH = win32TitlebarHeight(window);
    int surfW = clientW > 0 ? clientW : 1;
    int surfH = (clientH - tbH) > 0 ? (clientH - tbH) : 1;

    if (window->win32.surfaceHandle) {
        SetWindowPos(
            window->win32.surfaceHandle, NULL,
            0, tbH, surfW, surfH,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (surfW != window->win32.width || surfH != window->win32.height) {
        window->win32.width = surfW;
        window->win32.height = surfH;
        _glfwInputFramebufferSize(window, surfW, surfH);
        _glfwInputWindowSize(window, surfW, surfH);
    }
    _glfwInvalidateTitlebarWin32(window);
}

static void
paintTitlebarWin32(_GLFWwindow *window, HDC hdc, int clientW) {
    int tbH = win32TitlebarHeight(window);
    if (tbH <= 0 || clientW <= 0) return;

    UINT dpi = win32WindowDpi(window->win32.handle);
    Win32TitlebarLayout lay;
    computeTitlebarLayoutWin32(window, clientW, &lay);

    bool isDark = window->win32.titlebarColorSet ? window->win32.titlebarDark : _glfwIsSystemDarkModeWin32();
    COLORREF bg;
    if (window->win32.titlebarColorSet) {
        uint32_t c = window->win32.titlebarColor;
        bg = RGB((c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff);
    } else {
        bg = isDark ? RGB(30, 30, 30) : RGB(243, 243, 243);
    }
    COLORREF fg = isDark ? RGB(238, 238, 238) : RGB(28, 28, 28);
    COLORREF fgDim = win32BlendColor(bg, fg, window->win32.titlebarFocused ? 185 : 120);
    COLORREF hoverBg = win32BlendColor(bg, fg, 26);
    COLORREF activeBg = win32BlendColor(bg, fg, 44);
    COLORREF borderCol = win32BlendColor(bg, fg, 24);

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, clientW, tbH);
    HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

    RECT fullRect = {0, 0, clientW, tbH};
    HBRUSH bgBrush = CreateSolidBrush(bg);
    FillRect(memDC, &fullRect, bgBrush);
    DeleteObject(bgBrush);

    // Subtle 1px bottom separator
    RECT sepRect = {0, tbH - 1, clientW, tbH};
    HBRUSH sepBrush = CreateSolidBrush(borderCol);
    FillRect(memDC, &sepRect, sepBrush);
    DeleteObject(sepBrush);

    // App icon
    HICON icon = window->win32.smallIcon;
    if (!icon) icon = (HICON)(ULONG_PTR)GetClassLongPtrW(window->win32.handle, GCLP_HICONSM);
    if (!icon) icon = (HICON)(ULONG_PTR)GetClassLongPtrW(window->win32.handle, GCLP_HICON);
    if (icon) {
        DrawIconEx(
            memDC,
            lay.iconRect.left, lay.iconRect.top,
            icon,
            lay.iconRect.right - lay.iconRect.left,
            lay.iconRect.bottom - lay.iconRect.top,
            0, NULL, DI_NORMAL);
    }

    // Menu labels
    SetBkMode(memDC, TRANSPARENT);
    HFONT uiFont = win32CreateTitlebarFont(dpi);
    HFONT oldFont = (HFONT)SelectObject(memDC, uiFont);
    int pillPadY = MulDiv(4, (int)dpi, 96);
    int pillRad = MulDiv(6, (int)dpi, 96);

    for (int i = 0; i < lay.visibleMenus; i++) {
        bool active = (window->win32.titlebarActiveMenu == i);
        bool hovered = (window->win32.titlebarHoverItem == i);
        if (active || hovered) {
            HBRUSH b = CreateSolidBrush(active ? activeBg : hoverBg);
            HPEN p = CreatePen(PS_NULL, 0, 0);
            HBRUSH ob = (HBRUSH)SelectObject(memDC, b);
            HPEN op = (HPEN)SelectObject(memDC, p);
            RoundRect(
                memDC,
                lay.menuRects[i].left, lay.menuRects[i].top + pillPadY,
                lay.menuRects[i].right, lay.menuRects[i].bottom - pillPadY,
                pillRad, pillRad);
            SelectObject(memDC, ob);
            SelectObject(memDC, op);
            DeleteObject(b);
            DeleteObject(p);
        }
        SetTextColor(memDC, (active || hovered || window->win32.titlebarFocused) ? fg : fgDim);
        RECT tr = lay.menuRects[i];
        DrawTextW(memDC, WIN32_MENU_TITLES[i], -1, &tr, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }

    // Window title
    if (lay.titleRect.right > lay.titleRect.left + 20) {
        WCHAR titleBuf[256] = {0};
        if (GetWindowTextW(window->win32.handle, titleBuf, (int)arraysz(titleBuf)) > 0) {
            SetTextColor(memDC, fgDim);
            RECT tr = lay.titleRect;
            DrawTextW(memDC, titleBuf, -1, &tr, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }

    // Windows 11 caption buttons
    HFONT glyphFont = win32CreateCaptionGlyphFont(dpi);
    SelectObject(memDC, glyphFont);
    const bool isMax = IsZoomed(window->win32.handle) != 0;
    const struct { RECT r; int id; const WCHAR *glyph; } btns[3] = {
        {lay.minRect, WIN32_TB_HIT_MIN, L"\xE921"},
        {lay.maxRect, WIN32_TB_HIT_MAX, isMax ? L"\xE923" : L"\xE922"},
        {lay.closeRect, WIN32_TB_HIT_CLOSE, L"\xE8BB"},
    };
    for (int i = 0; i < 3; i++) {
        bool hov = (window->win32.titlebarHoverItem == btns[i].id);
        if (hov) {
            COLORREF btnBg = (btns[i].id == WIN32_TB_HIT_CLOSE) ? RGB(196, 43, 28) : hoverBg;
            HBRUSH bb = CreateSolidBrush(btnBg);
            FillRect(memDC, &btns[i].r, bb);
            DeleteObject(bb);
        }
        SetTextColor(memDC, (hov && btns[i].id == WIN32_TB_HIT_CLOSE) ? RGB(255, 255, 255)
            : (window->win32.titlebarFocused || hov ? fg : fgDim));
        RECT br = btns[i].r;
        DrawTextW(memDC, btns[i].glyph, 1, &br, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }

    SelectObject(memDC, oldFont);
    DeleteObject(glyphFont);
    DeleteObject(uiFont);

    BitBlt(hdc, 0, 0, clientW, tbH, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

static void
openTitlebarMenuWin32(_GLFWwindow *window, int menuIdx) {
    if (!window || menuIdx < 0 || menuIdx >= WIN32_TB_MENU_COUNT) return;
    HWND hwnd = window->win32.handle;
    RECT client = {0};
    GetClientRect(hwnd, &client);
    Win32TitlebarLayout lay;
    computeTitlebarLayoutWin32(window, client.right - client.left, &lay);
    if (menuIdx >= lay.visibleMenus) return;

    const Win32MenuEntry *entries = NULL;
    size_t count = 0;
    switch (menuIdx) {
        case 0: entries = WIN32_MENU_FILE; count = arraysz(WIN32_MENU_FILE); break;
        case 1: entries = WIN32_MENU_EDIT; count = arraysz(WIN32_MENU_EDIT); break;
        case 2: entries = WIN32_MENU_VIEW; count = arraysz(WIN32_MENU_VIEW); break;
        case 3: entries = WIN32_MENU_WINDOW; count = arraysz(WIN32_MENU_WINDOW); break;
        case 4: entries = WIN32_MENU_HELP; count = arraysz(WIN32_MENU_HELP); break;
        default: return;
    }

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;
    for (size_t i = 0; i < count; i++) {
        if (!entries[i].label) {
            AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
        } else {
            AppendMenuW(hMenu, MF_STRING, (UINT_PTR)(i + 1), entries[i].label);
        }
    }

    POINT pt = {lay.menuRects[menuIdx].left, lay.height};
    ClientToScreen(hwnd, &pt);

    window->win32.titlebarActiveMenu = menuIdx;
    _glfwInvalidateTitlebarWin32(window);
    UpdateWindow(hwnd);

    UINT cmd = TrackPopupMenuEx(
        hMenu,
        TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_RIGHTBUTTON,
        pt.x, pt.y, hwnd, NULL);
    DestroyMenu(hMenu);

    window->win32.titlebarActiveMenu = WIN32_TB_HIT_NONE;
    window->win32.titlebarHoverItem = WIN32_TB_HIT_NONE;
    _glfwInvalidateTitlebarWin32(window);

    if (cmd >= 1 && cmd <= count) {
        const char *action = entries[cmd - 1].action;
        if (!action) return;
        if (strcmp(action, "__win32_min__") == 0) {
            ShowWindow(hwnd, SW_MINIMIZE);
        } else if (strcmp(action, "__win32_max__") == 0) {
            ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        } else if (window->win32.menuActionCallback) {
            window->win32.menuActionCallback((GLFWwindow *)window, action);
        }
    }
}

static DWORD
getWindowStyle(const _GLFWwindow *window) {
    DWORD style = WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    if (window->decorated) {
        style |= WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        if (window->resizable) style |= WS_MAXIMIZEBOX | WS_THICKFRAME;
    } else {
        style |= WS_POPUP;
    }
    return style;
}

static DWORD
getWindowExStyle(const _GLFWwindow *window) {
    DWORD style = WS_EX_APPWINDOW;
    if (window->floating) style |= WS_EX_TOPMOST;
    return style;
}

static int
getKeyModsWin32(void) {
    int mods = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) mods |= GLFW_MOD_SHIFT;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= GLFW_MOD_CONTROL;
    if (GetKeyState(VK_MENU) & 0x8000) mods |= GLFW_MOD_ALT;
    if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) mods |= GLFW_MOD_SUPER;
    if (GetKeyState(VK_CAPITAL) & 1) mods |= GLFW_MOD_CAPS_LOCK;
    if (GetKeyState(VK_NUMLOCK) & 1) mods |= GLFW_MOD_NUM_LOCK;
    return mods;
}

static uint32_t
translateVkToGlfwKey(WPARAM vk, LPARAM lParam) {
    bool extended = (HIWORD(lParam) & KF_EXTENDED) != 0;
    UINT scancode = (HIWORD(lParam) & 0xFF);
    if (vk == VK_SHIFT) {
        vk = MapVirtualKeyW(scancode, MAPVK_VSC_TO_VK_EX);
    } else if (vk == VK_CONTROL) {
        vk = extended ? VK_RCONTROL : VK_LCONTROL;
    } else if (vk == VK_MENU) {
        vk = extended ? VK_RMENU : VK_LMENU;
    }

    switch (vk) {
        case VK_ESCAPE: return GLFW_FKEY_ESCAPE;
        case VK_RETURN: return extended ? GLFW_FKEY_KP_ENTER : GLFW_FKEY_ENTER;
        case VK_TAB: return GLFW_FKEY_TAB;
        case VK_BACK: return GLFW_FKEY_BACKSPACE;
        case VK_INSERT: return GLFW_FKEY_INSERT;
        case VK_DELETE: return GLFW_FKEY_DELETE;
        case VK_LEFT: return GLFW_FKEY_LEFT;
        case VK_RIGHT: return GLFW_FKEY_RIGHT;
        case VK_UP: return GLFW_FKEY_UP;
        case VK_DOWN: return GLFW_FKEY_DOWN;
        case VK_PRIOR: return GLFW_FKEY_PAGE_UP;
        case VK_NEXT: return GLFW_FKEY_PAGE_DOWN;
        case VK_HOME: return GLFW_FKEY_HOME;
        case VK_END: return GLFW_FKEY_END;
        case VK_CAPITAL: return GLFW_FKEY_CAPS_LOCK;
        case VK_SCROLL: return GLFW_FKEY_SCROLL_LOCK;
        case VK_NUMLOCK: return GLFW_FKEY_NUM_LOCK;
        case VK_SNAPSHOT: return GLFW_FKEY_PRINT_SCREEN;
        case VK_PAUSE: return GLFW_FKEY_PAUSE;
        case VK_APPS: return GLFW_FKEY_MENU;
        case VK_LSHIFT: return GLFW_FKEY_LEFT_SHIFT;
        case VK_RSHIFT: return GLFW_FKEY_RIGHT_SHIFT;
        case VK_LCONTROL: return GLFW_FKEY_LEFT_CONTROL;
        case VK_RCONTROL: return GLFW_FKEY_RIGHT_CONTROL;
        case VK_LMENU: return GLFW_FKEY_LEFT_ALT;
        case VK_RMENU: return GLFW_FKEY_RIGHT_ALT;
        case VK_LWIN: return GLFW_FKEY_LEFT_SUPER;
        case VK_RWIN: return GLFW_FKEY_RIGHT_SUPER;
        case VK_NUMPAD0: return GLFW_FKEY_KP_0;
        case VK_NUMPAD1: return GLFW_FKEY_KP_1;
        case VK_NUMPAD2: return GLFW_FKEY_KP_2;
        case VK_NUMPAD3: return GLFW_FKEY_KP_3;
        case VK_NUMPAD4: return GLFW_FKEY_KP_4;
        case VK_NUMPAD5: return GLFW_FKEY_KP_5;
        case VK_NUMPAD6: return GLFW_FKEY_KP_6;
        case VK_NUMPAD7: return GLFW_FKEY_KP_7;
        case VK_NUMPAD8: return GLFW_FKEY_KP_8;
        case VK_NUMPAD9: return GLFW_FKEY_KP_9;
        case VK_DECIMAL: return GLFW_FKEY_KP_DECIMAL;
        case VK_DIVIDE: return GLFW_FKEY_KP_DIVIDE;
        case VK_MULTIPLY: return GLFW_FKEY_KP_MULTIPLY;
        case VK_SUBTRACT: return GLFW_FKEY_KP_SUBTRACT;
        case VK_ADD: return GLFW_FKEY_KP_ADD;
        default: break;
    }
    if (vk >= VK_F1 && vk <= VK_F24) {
        return GLFW_FKEY_F1 + (uint32_t)(vk - VK_F1);
    }
    // Map printable virtual key to unshifted lowercase Unicode codepoint
    UINT ch = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_CHAR) & 0xFFFF;
    if (ch >= 'A' && ch <= 'Z') ch = ch - 'A' + 'a';
    if (ch > 0) return (uint32_t)ch;
    return 0;
}

static bool
isImeComposingWin32(HWND hWnd) {
    if (!hWnd) return false;
    HIMC himc = ImmGetContext(hWnd);
    if (!himc) return false;
    LONG comp_bytes = ImmGetCompositionStringW(himc, GCS_COMPSTR, NULL, 0);
    ImmReleaseContext(hWnd, himc);
    return comp_bytes > 0;
}

static void
dispatchKeyEventWin32(_GLFWwindow *window, WPARAM vk, LPARAM lParam, GLFWKeyAction action) {
    int mods = getKeyModsWin32();
    // Chinese/CJK IMEs (e.g. Microsoft Pinyin) intercept shortcut combos such as
    // Ctrl+. (punctuation toggle) as VK_PROCESSKEY even in English mode or when
    // no composition is active. Recover the underlying virtual key so terminal
    // shortcuts (e.g. <C-.> in Neovim) still work when not actively composing.
    if (vk == VK_PROCESSKEY) {
        if ((mods & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER)) &&
            !isImeComposingWin32(window->win32.handle)) {
            UINT real_vk = ImmGetVirtualKey(window->win32.handle);
            if (real_vk == 0 || real_vk == VK_PROCESSKEY) {
                UINT sc = (HIWORD(lParam) & 0xFF);
                real_vk = MapVirtualKeyW(sc, MAPVK_VSC_TO_VK);
            }
            if (real_vk == 0 || real_vk == VK_PROCESSKEY) return;
            vk = real_vk;
        } else {
            return;
        }
    }

    uint32_t key = translateVkToGlfwKey(vk, lParam);
    uint32_t shifted_key = 0;
    char utf8[32] = {0};
    UINT scancode = (HIWORD(lParam) & 0xFF);
    HKL layout = GetKeyboardLayout(0);

    if (action != GLFW_RELEASE && key < GLFW_FKEY_FIRST) {
        BYTE kbState[256] = {0};
        if (GetKeyboardState(kbState)) {
            WCHAR wbuf[8] = {0};
            // Only synthesize text when Ctrl/Alt/Super are not held (except AltGr = Ctrl+Alt)
            bool ctrl = (mods & GLFW_MOD_CONTROL) != 0;
            bool alt = (mods & GLFW_MOD_ALT) != 0;
            bool super = (mods & GLFW_MOD_SUPER) != 0;
            if ((!ctrl && !alt && !super) || (ctrl && alt && !super)) {
                int n = ToUnicodeEx((UINT)vk, scancode, kbState, wbuf, (int)arraysz(wbuf) - 1, 0, layout);
                if (n > 0) {
                    wbuf[n] = 0;
                    // Ignore control chars < 0x20 since functional keys/Ctrl-combos handle them
                    if (wbuf[0] >= 0x20 && wbuf[0] != 0x7f) {
                        WideCharToMultiByte(CP_UTF8, 0, wbuf, n, utf8, (int)sizeof(utf8) - 1, NULL, NULL);
                        if ((mods & GLFW_MOD_SHIFT) && n == 1 && (uint32_t)wbuf[0] != key) {
                            shifted_key = (uint32_t)wbuf[0];
                        }
                    }
                }
            } else if (mods & GLFW_MOD_SHIFT) {
                // Compute shifted_key for Ctrl+Shift+... / Alt+Shift+... shortcuts
                BYTE shiftOnly[256] = {0};
                shiftOnly[VK_SHIFT] = 0x80;
                int n = ToUnicodeEx((UINT)vk, scancode, shiftOnly, wbuf, (int)arraysz(wbuf) - 1, 0, layout);
                if (n == 1 && wbuf[0] >= 0x20 && wbuf[0] != 0x7f && (uint32_t)wbuf[0] != key) {
                    shifted_key = (uint32_t)wbuf[0];
                }
            }
        }
    }

    GLFWkeyevent ev = {
        .key = key,
        .shifted_key = shifted_key,
        .native_key = (int)vk,
        .native_key_id = (int)((HIWORD(lParam) & 0x1FF)),
        .action = action,
        .mods = mods,
        .text = utf8[0] ? utf8 : NULL,
    };
    _glfwInputKeyboard(window, &ev);
}

static void
handleImeCompositionWin32(_GLFWwindow *window, HWND hWnd, LPARAM lParam) {
    HIMC himc = ImmGetContext(hWnd);
    if (!himc) return;

    if (lParam & GCS_RESULTSTR) {
        LONG bytes = ImmGetCompositionStringW(himc, GCS_RESULTSTR, NULL, 0);
        if (bytes > 0) {
            WCHAR *wbuf = calloc((size_t)(bytes / sizeof(WCHAR)) + 1, sizeof(WCHAR));
            if (wbuf) {
                ImmGetCompositionStringW(himc, GCS_RESULTSTR, wbuf, (DWORD)bytes);
                char *utf8 = _glfwCreateUTF8FromWideStringWin32(wbuf);
                if (utf8) {
                    GLFWkeyevent ev = {.ime_state = GLFW_IME_COMMIT_TEXT, .text = utf8};
                    _glfwInputKeyboard(window, &ev);
                    free(utf8);
                }
                free(wbuf);
            }
        }
    }
    if (lParam & GCS_COMPSTR) {
        LONG bytes = ImmGetCompositionStringW(himc, GCS_COMPSTR, NULL, 0);
        if (bytes >= 0) {
            WCHAR *wbuf = calloc((size_t)(bytes / sizeof(WCHAR)) + 1, sizeof(WCHAR));
            if (wbuf) {
                if (bytes > 0) ImmGetCompositionStringW(himc, GCS_COMPSTR, wbuf, (DWORD)bytes);
                char *utf8 = _glfwCreateUTF8FromWideStringWin32(wbuf);
                GLFWkeyevent ev = {.ime_state = GLFW_IME_PREEDIT_CHANGED, .text = utf8 ? utf8 : ""};
                _glfwInputKeyboard(window, &ev);
                free(utf8);
                free(wbuf);
            }
        }
    }
    ImmReleaseContext(hWnd, himc);
}

LRESULT CALLBACK
_glfwWindowProcWin32(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    _GLFWwindow *window = (_GLFWwindow *)GetPropW(hWnd, L"GLFW");
    if (!window) {
        return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    }

    switch (uMsg) {
        case WM_KITTY_WAKEUP:
            _glfw.win32.wakeupReceived = true;
            return 0;

        case WM_KITTY_DROP_READY: {
            if (window->win32.dropUriList) {
                const char *mimes[1] = {"text/uri-list"};
                _glfwInputDropEvent(window, GLFW_DROP_DATA_AVAILABLE, 0, 0, mimes, 1, false);
            }
            return 0;
        }

        case WM_DROPFILES: {
            HDROP hDrop = (HDROP)wParam;
            POINT pt = {0};
            DragQueryPoint(hDrop, &pt);
            UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);
            free(window->win32.dropUriList);
            window->win32.dropUriList = NULL;
            window->win32.dropUriListLen = 0;
            window->win32.dropUriListOffset = 0;

            if (count > 0) {
                size_t cap = 256, len = 0;
                char *buf = malloc(cap);
                if (buf) {
                    for (UINT i = 0; i < count; i++) {
                        UINT wlen = DragQueryFileW(hDrop, i, NULL, 0);
                        if (wlen == 0) continue;
                        WCHAR *wpath = calloc((size_t)wlen + 1, sizeof(WCHAR));
                        if (!wpath) continue;
                        if (DragQueryFileW(hDrop, i, wpath, wlen + 1)) {
                            char *utf8 = _glfwCreateUTF8FromWideStringWin32(wpath);
                            if (utf8) {
                                size_t slen = strlen(utf8);
                                // Worst case: "file:///" + 3*slen + "\r\n" + NUL
                                size_t need = len + 8 + slen * 3 + 4;
                                if (need > cap) {
                                    size_t ncap = MAX(cap * 2, need);
                                    char *nb = realloc(buf, ncap);
                                    if (!nb) {
                                        free(utf8);
                                        free(wpath);
                                        break;
                                    }
                                    buf = nb;
                                    cap = ncap;
                                }
                                memcpy(buf + len, "file:///", 8);
                                len += 8;
                                static const char hex[] = "0123456789ABCDEF";
                                for (size_t j = 0; j < slen; j++) {
                                    unsigned char c = (unsigned char)utf8[j];
                                    if (c == '\\') c = '/';
                                    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                                        c == '/' || c == ':' || c == '-' || c == '_' || c == '.' || c == '~') {
                                        buf[len++] = (char)c;
                                    } else {
                                        buf[len++] = '%';
                                        buf[len++] = hex[c >> 4];
                                        buf[len++] = hex[c & 0xF];
                                    }
                                }
                                buf[len++] = '\r';
                                buf[len++] = '\n';
                                free(utf8);
                            }
                        }
                        free(wpath);
                    }
                    buf[len] = 0;
                    window->win32.dropUriList = buf;
                    window->win32.dropUriListLen = len;
                }
            }
            DragFinish(hDrop);
            if (window->win32.dropUriList && window->win32.dropUriListLen > 0) {
                int tbH = win32TitlebarHeight(window);
                int dropY = pt.y >= tbH ? (pt.y - tbH) : 0;
                const char *mimes[1] = {"text/uri-list"};
                window->drop_operation.preferred = GLFW_DRAG_OPERATION_COPY;
                window->drop_operation.allowed = GLFW_DRAG_OPERATION_COPY;
                window->drop_operation.source_actions = GLFW_DRAG_OPERATION_COPY;
                _glfwInputDropEvent(window, GLFW_DROP_ENTER, (double)pt.x, (double)dropY, mimes, 1, false);
                _glfwInputDropEvent(window, GLFW_DROP_DROP, (double)pt.x, (double)dropY, mimes, 1, false);
            }
            return 0;
        }

        case WM_NCCALCSIZE: {
            if (wParam == TRUE && win32HasCustomTitlebar(window)) {
                NCCALCSIZE_PARAMS *params = (NCCALCSIZE_PARAMS *)lParam;
                UINT dpi = win32WindowDpi(hWnd);
                int fx = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                int fy = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                params->rgrc[0].left += fx;
                params->rgrc[0].right -= fx;
                params->rgrc[0].bottom -= fy;
                if (IsZoomed(hWnd)) {
                    params->rgrc[0].top += fy;
                }
                return 0;
            }
            break;
        }

        case WM_NCHITTEST: {
            if (win32HasCustomTitlebar(window)) {
                POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hWnd, &pt);
                RECT client = {0};
                GetClientRect(hWnd, &client);
                int clientW = client.right - client.left;
                int clientH = client.bottom - client.top;
                UINT dpi = win32WindowDpi(hWnd);
                int tbH = win32TitlebarHeight(window);

                if (!IsZoomed(hWnd) && window->resizable) {
                    int border = MulDiv(6, (int)dpi, 96);
                    if (pt.y >= 0 && pt.y < border) {
                        if (pt.x >= 0 && pt.x < border) return HTTOPLEFT;
                        if (pt.x >= clientW - border && pt.x < clientW) return HTTOPRIGHT;
                        if (pt.x >= 0 && pt.x < clientW) return HTTOP;
                    }
                }
                if (pt.y >= 0 && pt.y < tbH && pt.x >= 0 && pt.x < clientW) {
                    Win32TitlebarLayout lay;
                    computeTitlebarLayoutWin32(window, clientW, &lay);
                    if (hitTestTitlebarItemWin32(&lay, pt.x, pt.y) != WIN32_TB_HIT_NONE) {
                        return HTCLIENT;
                    }
                    return HTCAPTION;
                }
                if (pt.x >= 0 && pt.x < clientW && pt.y >= tbH && pt.y < clientH) {
                    return HTCLIENT;
                }
            }
            break;
        }

        case WM_CLOSE:
            _glfwInputWindowCloseRequest(window);
            return 0;

        case WM_SETFOCUS:
            window->win32.titlebarFocused = true;
            _glfwInvalidateTitlebarWin32(window);
            _glfwInputWindowFocus(window, true);
            return 0;

        case WM_KILLFOCUS:
            window->win32.titlebarFocused = false;
            window->win32.titlebarHoverItem = WIN32_TB_HIT_NONE;
            _glfwInvalidateTitlebarWin32(window);
            _glfwInputWindowFocus(window, false);
            return 0;

        case WM_ENTERSIZEMOVE:
            window->win32.liveResize = true;
            _glfwInputLiveResize(window, true);
            return 0;

        case WM_EXITSIZEMOVE:
            window->win32.liveResize = false;
            _glfwInputLiveResize(window, false);
            return 0;

        case WM_SIZE: {
            const bool iconified = (wParam == SIZE_MINIMIZED);
            const bool maximized = (wParam == SIZE_MAXIMIZED);

            if (window->win32.iconified != iconified) {
                window->win32.iconified = iconified;
                _glfwInputWindowIconify(window, iconified);
            }
            if (window->win32.maximized != maximized) {
                window->win32.maximized = maximized;
                _glfwInputWindowMaximize(window, maximized);
            }
            if (!iconified) {
                updateSurfaceLayoutWin32(window);
            }
            return 0;
        }

        case WM_MOVE: {
            int xpos = GET_X_LPARAM(lParam);
            int ypos = GET_Y_LPARAM(lParam);
            _glfwInputWindowPos(window, xpos, ypos);
            return 0;
        }

        case WM_DPICHANGED: {
            float xscale = (float)LOWORD(wParam) / 96.0f;
            float yscale = (float)HIWORD(wParam) / 96.0f;
            window->win32.xscale = xscale;
            window->win32.yscale = yscale;
            const RECT *suggested = (const RECT *)lParam;
            if (suggested) {
                SetWindowPos(
                    hWnd, NULL,
                    suggested->left, suggested->top,
                    suggested->right - suggested->left,
                    suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
            }
            updateSurfaceLayoutWin32(window);
            _glfwInputWindowContentScale(window, xscale, yscale);
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hWnd, &ps);
            if (win32HasCustomTitlebar(window)) {
                RECT client = {0};
                GetClientRect(hWnd, &client);
                paintTitlebarWin32(window, ps.hdc, client.right - client.left);
            }
            EndPaint(hWnd, &ps);
            _glfwInputWindowDamage(window);
            return 0;
        }

        case WM_ERASEBKGND:
            return TRUE;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                int tbH = win32TitlebarHeight(window);
                if (tbH > 0) {
                    POINT pt = {0};
                    if (GetCursorPos(&pt) && ScreenToClient(hWnd, &pt) && pt.y < tbH) {
                        SetCursor(LoadCursorW(NULL, IDC_ARROW));
                        return TRUE;
                    }
                }
                if (window->cursorMode == GLFW_CURSOR_HIDDEN) {
                    SetCursor(NULL);
                } else if (window->cursor && window->cursor->win32.handle) {
                    SetCursor(window->cursor->win32.handle);
                } else {
                    SetCursor(LoadCursorW(NULL, IDC_ARROW));
                }
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const int tbH = win32TitlebarHeight(window);
            if (!window->win32.cursorTracked) {
                TRACKMOUSEEVENT tme = {.cbSize = sizeof(tme), .dwFlags = TME_LEAVE, .hwndTrack = hWnd};
                TrackMouseEvent(&tme);
                window->win32.cursorTracked = true;
                if (y >= tbH) _glfwInputCursorEnter(window, true);
            }
            if (tbH > 0 && y < tbH) {
                RECT client = {0};
                GetClientRect(hWnd, &client);
                Win32TitlebarLayout lay;
                computeTitlebarLayoutWin32(window, client.right - client.left, &lay);
                int hit = hitTestTitlebarItemWin32(&lay, x, y);
                if (hit != window->win32.titlebarHoverItem) {
                    window->win32.titlebarHoverItem = hit;
                    _glfwInvalidateTitlebarWin32(window);
                }
                return 0;
            }
            if (window->win32.titlebarHoverItem != WIN32_TB_HIT_NONE) {
                window->win32.titlebarHoverItem = WIN32_TB_HIT_NONE;
                _glfwInvalidateTitlebarWin32(window);
            }
            int sy = y - tbH;
            window->win32.lastCursorPosX = x;
            window->win32.lastCursorPosY = sy;
            _glfwInputCursorPos(window, (double)x, (double)sy, monotonic());
            return 0;
        }

        case WM_MOUSELEAVE:
            window->win32.cursorTracked = false;
            if (window->win32.titlebarHoverItem != WIN32_TB_HIT_NONE) {
                window->win32.titlebarHoverItem = WIN32_TB_HIT_NONE;
                _glfwInvalidateTitlebarWin32(window);
            }
            _glfwInputCursorEnter(window, false);
            return 0;

        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_XBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
        case WM_XBUTTONUP: {
            const int mx = GET_X_LPARAM(lParam);
            const int my = GET_Y_LPARAM(lParam);
            const int tbH = win32TitlebarHeight(window);
            if (tbH > 0 && my < tbH) {
                if (uMsg == WM_LBUTTONDOWN) {
                    RECT client = {0};
                    GetClientRect(hWnd, &client);
                    Win32TitlebarLayout lay;
                    computeTitlebarLayoutWin32(window, client.right - client.left, &lay);
                    int hit = hitTestTitlebarItemWin32(&lay, mx, my);
                    if (hit >= 0 && hit < WIN32_TB_MENU_COUNT) {
                        openTitlebarMenuWin32(window, hit);
                    } else if (hit == WIN32_TB_HIT_MIN) {
                        ShowWindow(hWnd, SW_MINIMIZE);
                    } else if (hit == WIN32_TB_HIT_MAX) {
                        ShowWindow(hWnd, IsZoomed(hWnd) ? SW_RESTORE : SW_MAXIMIZE);
                    } else if (hit == WIN32_TB_HIT_CLOSE) {
                        PostMessageW(hWnd, WM_CLOSE, 0, 0);
                    } else if (hit == WIN32_TB_HIT_ICON) {
                        HMENU sysMenu = GetSystemMenu(hWnd, FALSE);
                        if (sysMenu) {
                            POINT pt = {0, tbH};
                            ClientToScreen(hWnd, &pt);
                            UINT cmd = TrackPopupMenuEx(sysMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, hWnd, NULL);
                            if (cmd) PostMessageW(hWnd, WM_SYSCOMMAND, cmd, 0);
                        }
                    }
                }
                return 0;
            }

            int button, action;
            if (uMsg == WM_LBUTTONDOWN || uMsg == WM_LBUTTONUP) button = GLFW_MOUSE_BUTTON_LEFT;
            else if (uMsg == WM_RBUTTONDOWN || uMsg == WM_RBUTTONUP) button = GLFW_MOUSE_BUTTON_RIGHT;
            else if (uMsg == WM_MBUTTONDOWN || uMsg == WM_MBUTTONUP) button = GLFW_MOUSE_BUTTON_MIDDLE;
            else if (GET_XBUTTON_WPARAM(wParam) == XBUTTON1) button = GLFW_MOUSE_BUTTON_4;
            else button = GLFW_MOUSE_BUTTON_5;

            if (uMsg == WM_LBUTTONDOWN || uMsg == WM_RBUTTONDOWN || uMsg == WM_MBUTTONDOWN || uMsg == WM_XBUTTONDOWN) {
                action = GLFW_PRESS;
                SetCapture(hWnd);
            } else {
                action = GLFW_RELEASE;
                ReleaseCapture();
            }
            _glfwInputMouseClick(window, button, action, getKeyModsWin32(), monotonic());
            if (uMsg == WM_XBUTTONDOWN || uMsg == WM_XBUTTONUP) return TRUE;
            return 0;
        }

        case WM_MOUSEWHEEL: {
            double delta = (double)(SHORT)HIWORD(wParam) / (double)WHEEL_DELTA;
            GLFWScrollEvent ev = {
                .y_offset = delta,
                .unscaled = {.y = delta},
                .offset_type = GLFW_SCROLL_OFFSET_LINES,
                .keyboard_modifiers = getKeyModsWin32(),
                .source = GLFW_SCROLL_SOURCE_WHEEL,
                .phase = GLFW_SCROLL_PHASE_NONE,
                .timestamp = monotonic(),
            };
            _glfwInputScroll(window, &ev);
            return 0;
        }

        case WM_MOUSEHWHEEL: {
            double delta = -(double)(SHORT)HIWORD(wParam) / (double)WHEEL_DELTA;
            GLFWScrollEvent ev = {
                .x_offset = delta,
                .unscaled = {.x = delta},
                .offset_type = GLFW_SCROLL_OFFSET_LINES,
                .keyboard_modifiers = getKeyModsWin32(),
                .source = GLFW_SCROLL_SOURCE_WHEEL_TILT,
                .phase = GLFW_SCROLL_PHASE_NONE,
                .timestamp = monotonic(),
            };
            _glfwInputScroll(window, &ev);
            return 0;
        }

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            bool is_repeat = (HIWORD(lParam) & KF_REPEAT) != 0;
            dispatchKeyEventWin32(window, wParam, lParam, is_repeat ? GLFW_REPEAT : GLFW_PRESS);
            if (uMsg == WM_SYSKEYDOWN && wParam == VK_F4) break; // Allow Alt+F4
            if (wParam == VK_PROCESSKEY) break; // Let DefWindowProcW finish IME processing
            return 0;
        }

        case WM_KEYUP:
        case WM_SYSKEYUP:
            dispatchKeyEventWin32(window, wParam, lParam, GLFW_RELEASE);
            return 0;

        case WM_CHAR:
        case WM_SYSCHAR:
            // Handled via ToUnicodeEx in WM_KEYDOWN; consume to prevent system beep
            return 0;

        case WM_IME_COMPOSITION:
            handleImeCompositionWin32(window, hWnd, lParam);
            if (lParam & (GCS_RESULTSTR | GCS_COMPSTR)) return 0;
            break;

        case WM_IME_ENDCOMPOSITION: {
            GLFWkeyevent ev = {.ime_state = GLFW_IME_PREEDIT_CHANGED, .text = ""};
            _glfwInputKeyboard(window, &ev);
            break;
        }

        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO *)lParam;
            DWORD style = (DWORD)GetWindowLongW(hWnd, GWL_STYLE);
            DWORD exStyle = (DWORD)GetWindowLongW(hWnd, GWL_EXSTYLE);
            UINT dpi = GetDpiForWindow(hWnd);
            if (dpi == 0) dpi = 96;
            if (window->minwidth != GLFW_DONT_CARE && window->minheight != GLFW_DONT_CARE) {
                RECT r = {0, 0, window->minwidth, window->minheight};
                AdjustWindowRectExForDpi(&r, style, FALSE, exStyle, dpi);
                mmi->ptMinTrackSize.x = r.right - r.left;
                mmi->ptMinTrackSize.y = r.bottom - r.top;
            }
            if (window->maxwidth != GLFW_DONT_CARE && window->maxheight != GLFW_DONT_CARE) {
                RECT r = {0, 0, window->maxwidth, window->maxheight};
                AdjustWindowRectExForDpi(&r, style, FALSE, exStyle, dpi);
                mmi->ptMaxTrackSize.x = r.right - r.left;
                mmi->ptMaxTrackSize.y = r.bottom - r.top;
            }
            return 0;
        }
    }

    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

// Window lifecycle {{{

int
_glfwPlatformCreateWindow(
    _GLFWwindow *window,
    const _GLFWwndconfig *wndconfig,
    const _GLFWfbconfig *fbconfig,
    const GLFWLayerShellConfig *lsc) {
    (void)lsc;

    DWORD style = getWindowStyle(window);
    DWORD exStyle = getWindowExStyle(window);

    int width = wndconfig->width > 0 ? wndconfig->width : 800;
    int height = wndconfig->height > 0 ? wndconfig->height : 600;

    RECT rect = {0, 0, width, height};
    AdjustWindowRectEx(&rect, style, FALSE, exStyle);

    WCHAR *wideTitle = _glfwCreateWideStringFromUTF8Win32(wndconfig->title ? wndconfig->title : "kitty");
    window->win32.handle = CreateWindowExW(
        exStyle,
        KITTY_WINDOW_CLASS_NAME,
        wideTitle ? wideTitle : L"kitty",
        style,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rect.right - rect.left,
        rect.bottom - rect.top,
        NULL,
        NULL,
        _glfw.win32.instance,
        NULL);
    free(wideTitle);

    if (!window->win32.handle) {
        _glfwInputError(GLFW_PLATFORM_ERROR, "Win32: Failed to create window");
        return false;
    }

    SetPropW(window->win32.handle, L"GLFW", window);

    window->win32.transparent = fbconfig ? fbconfig->transparent : false;
    window->win32.scaleToMonitor = wndconfig->scaleToMonitor;
    window->win32.titlebarHoverItem = WIN32_TB_HIT_NONE;
    window->win32.titlebarActiveMenu = WIN32_TB_HIT_NONE;
    window->win32.titlebarFocused = wndconfig->focused;
    _glfwGetWindowContentScaleWin32(window->win32.handle, &window->win32.xscale, &window->win32.yscale);

    // Enable Windows 11 rounded corners + thin top DWM shadow for custom titlebar
    if (win32HasCustomTitlebar(window)) {
        DWORD cornerPref = DWMWCP_ROUND;
        DwmSetWindowAttribute(window->win32.handle, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
        MARGINS margins = {0, 0, 1, 0};
        DwmExtendFrameIntoClientArea(window->win32.handle, &margins);
        SetWindowPos(
            window->win32.handle, NULL, 0, 0, 0, 0,
            SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    RECT client = {0};
    GetClientRect(window->win32.handle, &client);
    int tbH = win32TitlebarHeight(window);
    int surfW = (client.right - client.left) > 0 ? (client.right - client.left) : 1;
    int surfH = (client.bottom - client.top - tbH) > 0 ? (client.bottom - client.top - tbH) : 1;
    window->win32.width = surfW;
    window->win32.height = surfH;

    window->win32.surfaceHandle = CreateWindowExW(
        0,
        KITTY_SURFACE_CLASS_NAME,
        L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, tbH, surfW, surfH,
        window->win32.handle,
        NULL,
        _glfw.win32.instance,
        NULL);

    // Apply Windows 11 dark titlebar matching current system color scheme
    _glfwApplyWindowDarkModeWin32(window->win32.handle, _glfwIsSystemDarkModeWin32());
    DragAcceptFiles(window->win32.handle, TRUE);

    if (wndconfig->visible) {
        ShowWindow(window->win32.handle, wndconfig->focused ? SW_SHOW : SW_SHOWNA);
        if (wndconfig->focused) {
            BringWindowToTop(window->win32.handle);
            SetForegroundWindow(window->win32.handle);
            SetFocus(window->win32.handle);
        }
    }
    return true;
}

void
_glfwPlatformDestroyWindow(_GLFWwindow *window) {
    free(window->win32.dropUriList);
    window->win32.dropUriList = NULL;
    window->win32.dropUriListLen = 0;
    window->win32.dropUriListOffset = 0;
    window->win32.surfaceHandle = NULL;
    if (window->win32.handle) {
        RemovePropW(window->win32.handle, L"GLFW");
        DestroyWindow(window->win32.handle);
        window->win32.handle = NULL;
    }
    if (window->win32.bigIcon) {
        DestroyIcon(window->win32.bigIcon);
        window->win32.bigIcon = NULL;
    }
    if (window->win32.smallIcon) {
        DestroyIcon(window->win32.smallIcon);
        window->win32.smallIcon = NULL;
    }
}

void
_glfwPlatformSetWindowTitle(_GLFWwindow *window, const char *title) {
    WCHAR *wideTitle = _glfwCreateWideStringFromUTF8Win32(title ? title : "");
    if (wideTitle) {
        SetWindowTextW(window->win32.handle, wideTitle);
        free(wideTitle);
        _glfwInvalidateTitlebarWin32(window);
    }
}

static HICON
createIconWin32(const GLFWimage *image, int xhot, int yhot, bool isIcon) {
    if (!image || !image->pixels || image->width <= 0 || image->height <= 0) return NULL;

    BITMAPV5HEADER bi = {0};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = image->width;
    bi.bV5Height = -image->height;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00ff0000;
    bi.bV5GreenMask = 0x0000ff00;
    bi.bV5BlueMask = 0x000000ff;
    bi.bV5AlphaMask = 0xff000000;

    HDC dc = GetDC(NULL);
    unsigned char *target = NULL;
    HBITMAP color = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&target, NULL, 0);
    ReleaseDC(NULL, dc);
    if (!color || !target) {
        if (color) DeleteObject(color);
        return NULL;
    }

    HBITMAP mask = CreateBitmap(image->width, image->height, 1, 1, NULL);
    if (!mask) {
        DeleteObject(color);
        return NULL;
    }

    const unsigned char *source = image->pixels;
    for (int i = 0; i < image->width * image->height; i++) {
        target[0] = source[2];
        target[1] = source[1];
        target[2] = source[0];
        target[3] = source[3];
        target += 4;
        source += 4;
    }

    ICONINFO ii = {0};
    ii.fIcon = isIcon ? TRUE : FALSE;
    ii.xHotspot = (DWORD)xhot;
    ii.yHotspot = (DWORD)yhot;
    ii.hbmMask = mask;
    ii.hbmColor = color;

    HICON handle = CreateIconIndirect(&ii);
    DeleteObject(color);
    DeleteObject(mask);
    return handle;
}

static const GLFWimage *
chooseImageWin32(int count, const GLFWimage *images, int width, int height) {
    int leastDiff = INT_MAX;
    const GLFWimage *closest = NULL;
    for (int i = 0; i < count; i++) {
        int currDiff = abs(images[i].width * images[i].height - width * height);
        if (currDiff < leastDiff) {
            closest = images + i;
            leastDiff = currDiff;
        }
    }
    return closest;
}

void
_glfwPlatformSetWindowIcon(_GLFWwindow *window, int count, const GLFWimage *images) {
    HICON bigIcon = NULL, smallIcon = NULL;
    if (count > 0 && images) {
        const GLFWimage *bigImage = chooseImageWin32(
            count, images, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
        const GLFWimage *smallImage = chooseImageWin32(
            count, images, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
        bigIcon = createIconWin32(bigImage, 0, 0, true);
        smallIcon = createIconWin32(smallImage, 0, 0, true);
    }

    SendMessageW(window->win32.handle, WM_SETICON, ICON_BIG, (LPARAM)bigIcon);
    SendMessageW(window->win32.handle, WM_SETICON, ICON_SMALL, (LPARAM)smallIcon);

    if (window->win32.bigIcon) DestroyIcon(window->win32.bigIcon);
    if (window->win32.smallIcon) DestroyIcon(window->win32.smallIcon);
    window->win32.bigIcon = bigIcon;
    window->win32.smallIcon = smallIcon;
    _glfwInvalidateTitlebarWin32(window);
}

bool
_glfwPlatformSetLayerShellConfig(_GLFWwindow *window, const GLFWLayerShellConfig *value) {
    (void)window;
    (void)value;
    return false;
}

const GLFWLayerShellConfig *
_glfwPlatformGetLayerShellConfig(_GLFWwindow *window) {
    (void)window;
    return NULL;
}

void
_glfwPlatformGetWindowPos(_GLFWwindow *window, int *xpos, int *ypos) {
    POINT pos = {0, 0};
    ClientToScreen(window->win32.handle, &pos);
    if (xpos) *xpos = pos.x;
    if (ypos) *ypos = pos.y;
}

void
_glfwPlatformSetWindowPos(_GLFWwindow *window, int xpos, int ypos) {
    RECT rect = {xpos, ypos, xpos, ypos};
    DWORD style = (DWORD)GetWindowLongW(window->win32.handle, GWL_STYLE);
    DWORD exStyle = (DWORD)GetWindowLongW(window->win32.handle, GWL_EXSTYLE);
    UINT dpi = GetDpiForWindow(window->win32.handle);
    AdjustWindowRectExForDpi(&rect, style, FALSE, exStyle, dpi ? dpi : 96);
    SetWindowPos(window->win32.handle, NULL, rect.left, rect.top, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE);
}

void
_glfwPlatformGetWindowSize(_GLFWwindow *window, int *width, int *height) {
    RECT area = {0};
    GetClientRect(window->win32.handle, &area);
    int tbH = win32TitlebarHeight(window);
    int w = area.right - area.left;
    int h = (area.bottom - area.top) - tbH;
    if (width) *width = w > 0 ? w : 1;
    if (height) *height = h > 0 ? h : 1;
}

void
_glfwPlatformSetWindowSize(_GLFWwindow *window, int width, int height) {
    UINT dpi = win32WindowDpi(window->win32.handle);
    int outerW, outerH;
    if (win32HasCustomTitlebar(window)) {
        int fx = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
        int fy = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
        outerW = width + 2 * fx;
        outerH = height + win32TitlebarHeight(window) + fy;
    } else {
        RECT rect = {0, 0, width, height};
        DWORD style = (DWORD)GetWindowLongW(window->win32.handle, GWL_STYLE);
        DWORD exStyle = (DWORD)GetWindowLongW(window->win32.handle, GWL_EXSTYLE);
        AdjustWindowRectExForDpi(&rect, style, FALSE, exStyle, dpi);
        outerW = rect.right - rect.left;
        outerH = rect.bottom - rect.top;
    }
    SetWindowPos(
        window->win32.handle, HWND_TOP, 0, 0,
        outerW, outerH,
        SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOMOVE | SWP_NOZORDER);
}

void
_glfwPlatformSetWindowSizeLimits(_GLFWwindow *window, int minwidth, int minheight, int maxwidth, int maxheight) {
    (void)minwidth;
    (void)minheight;
    (void)maxwidth;
    (void)maxheight;
    RECT area;
    GetWindowRect(window->win32.handle, &area);
    MoveWindow(window->win32.handle, area.left, area.top, area.right - area.left, area.bottom - area.top, TRUE);
}

void
_glfwPlatformSetWindowAspectRatio(_GLFWwindow *window, int numer, int denom) {
    (void)window;
    (void)numer;
    (void)denom;
}

void
_glfwPlatformSetWindowSizeIncrements(_GLFWwindow *window, int widthincr, int heightincr) {
    (void)window;
    (void)widthincr;
    (void)heightincr;
}

void
_glfwPlatformGetFramebufferSize(_GLFWwindow *window, int *width, int *height) {
    _glfwPlatformGetWindowSize(window, width, height);
}

void
_glfwPlatformGetWindowFrameSize(_GLFWwindow *window, int *left, int *top, int *right, int *bottom) {
    RECT rect = {0};
    int w = 0, h = 0;
    _glfwPlatformGetWindowSize(window, &w, &h);
    rect.right = w;
    rect.bottom = h;
    DWORD style = (DWORD)GetWindowLongW(window->win32.handle, GWL_STYLE);
    DWORD exStyle = (DWORD)GetWindowLongW(window->win32.handle, GWL_EXSTYLE);
    UINT dpi = GetDpiForWindow(window->win32.handle);
    AdjustWindowRectExForDpi(&rect, style, FALSE, exStyle, dpi ? dpi : 96);
    if (left) *left = -rect.left;
    if (top) *top = -rect.top;
    if (right) *right = rect.right - w;
    if (bottom) *bottom = rect.bottom - h;
}

void
_glfwPlatformGetWindowContentScale(_GLFWwindow *window, float *xscale, float *yscale) {
    _glfwGetWindowContentScaleWin32(window->win32.handle, xscale, yscale);
}

monotonic_t
_glfwPlatformGetDoubleClickInterval(_GLFWwindow *window) {
    (void)window;
    UINT ms = GetDoubleClickTime();
    return ms_to_monotonic_t((int64_t)(ms ? ms : 500));
}

void
_glfwPlatformGetKeyboardRepeatDelay(monotonic_t *delay, monotonic_t *interval) {
    DWORD d = 1, s = 31;
    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &d, 0);
    SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &s, 0);
    if (delay) *delay = ms_to_monotonic_t((int64_t)(250 + d * 250));
    if (interval) {
        int hz = 2 + (int)((s * 28) / 31);
        *interval = ms_to_monotonic_t((int64_t)(1000 / (hz > 0 ? hz : 30)));
    }
}

void
_glfwPlatformIconifyWindow(_GLFWwindow *window) {
    ShowWindow(window->win32.handle, SW_MINIMIZE);
}

void
_glfwPlatformRestoreWindow(_GLFWwindow *window) {
    ShowWindow(window->win32.handle, SW_RESTORE);
}

void
_glfwPlatformMaximizeWindow(_GLFWwindow *window) {
    ShowWindow(window->win32.handle, SW_MAXIMIZE);
}

void
_glfwPlatformShowWindow(_GLFWwindow *window, bool move_to_active_screen) {
    (void)move_to_active_screen;
    ShowWindow(window->win32.handle, SW_SHOWNA);
}

void
_glfwPlatformHideWindow(_GLFWwindow *window) {
    ShowWindow(window->win32.handle, SW_HIDE);
}

void
_glfwPlatformSetWindowAttention(_GLFWwindow *window, bool requested) {
    FLASHWINFO fi = {
        .cbSize = sizeof(fi),
        .hwnd = window->win32.handle,
        .dwFlags = requested ? (FLASHW_TRAY | FLASHW_TIMERNOFG) : FLASHW_STOP,
        .uCount = requested ? 3 : 0,
    };
    FlashWindowEx(&fi);
}

int
_glfwPlatformWindowBell(_GLFWwindow *window) {
    (void)window;
    MessageBeep(MB_OK);
    return true;
}

void
_glfwPlatformFocusWindow(_GLFWwindow *window) {
    BringWindowToTop(window->win32.handle);
    SetForegroundWindow(window->win32.handle);
    SetFocus(window->win32.handle);
}

void
_glfwPlatformSetWindowMonitor(
    _GLFWwindow *window, _GLFWmonitor *monitor, int xpos, int ypos, int width, int height, int refreshRate) {
    (void)refreshRate;
    if (monitor) {
        MONITORINFO mi = {.cbSize = sizeof(mi)};
        if (GetMonitorInfoW(monitor->win32.handle, &mi)) {
            SetWindowLongW(window->win32.handle, GWL_STYLE, WS_POPUP | WS_VISIBLE);
            SetWindowPos(
                window->win32.handle, HWND_TOP,
                mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        }
    } else {
        SetWindowLongW(window->win32.handle, GWL_STYLE, (LONG)getWindowStyle(window));
        SetWindowPos(window->win32.handle, HWND_NOTOPMOST, xpos, ypos, width, height, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
}

bool
_glfwPlatformToggleFullscreen(_GLFWwindow *window, unsigned int flags) {
    (void)flags;
    HWND hwnd = window->win32.handle;
    if (!window->win32.fullscreen) {
        window->win32.savedStyle = (DWORD)GetWindowLongW(hwnd, GWL_STYLE);
        window->win32.savedExStyle = (DWORD)GetWindowLongW(hwnd, GWL_EXSTYLE);
        window->win32.savedPlacement.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(hwnd, &window->win32.savedPlacement);
        MONITORINFO mi = {.cbSize = sizeof(mi)};
        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            window->win32.fullscreen = true;
            SetWindowLongW(hwnd, GWL_STYLE, (LONG)(window->win32.savedStyle & ~(WS_CAPTION | WS_THICKFRAME)));
            SetWindowLongW(hwnd, GWL_EXSTYLE, (LONG)(window->win32.savedExStyle & ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)));
            SetWindowPos(
                hwnd, HWND_TOP,
                mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            updateSurfaceLayoutWin32(window);
        }
    } else {
        window->win32.fullscreen = false;
        SetWindowLongW(hwnd, GWL_STYLE, (LONG)window->win32.savedStyle);
        SetWindowLongW(hwnd, GWL_EXSTYLE, (LONG)window->win32.savedExStyle);
        SetWindowPlacement(hwnd, &window->win32.savedPlacement);
        SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        updateSurfaceLayoutWin32(window);
    }
    return window->win32.fullscreen;
}

bool
_glfwPlatformIsFullscreen(_GLFWwindow *window, unsigned int flags) {
    (void)flags;
    return window->win32.fullscreen;
}

int
_glfwPlatformWindowFocused(_GLFWwindow *window) {
    return window->win32.handle == GetActiveWindow();
}

int
_glfwPlatformWindowOccluded(_GLFWwindow *window) {
    return IsIconic(window->win32.handle);
}

int
_glfwPlatformWindowIconified(_GLFWwindow *window) {
    return IsIconic(window->win32.handle);
}

int
_glfwPlatformWindowVisible(_GLFWwindow *window) {
    return IsWindowVisible(window->win32.handle);
}

int
_glfwPlatformWindowMaximized(_GLFWwindow *window) {
    return IsZoomed(window->win32.handle);
}

int
_glfwPlatformWindowHovered(_GLFWwindow *window) {
    POINT pos;
    if (!GetCursorPos(&pos)) return false;
    HWND h = WindowFromPoint(pos);
    return h == window->win32.handle || (window->win32.surfaceHandle && h == window->win32.surfaceHandle);
}

int
_glfwPlatformFramebufferTransparent(_GLFWwindow *window) {
    return window->win32.transparent;
}

float
_glfwPlatformGetWindowOpacity(_GLFWwindow *window) {
    BYTE alpha = 255;
    DWORD flags = 0;
    if ((GetWindowLongW(window->win32.handle, GWL_EXSTYLE) & WS_EX_LAYERED) &&
        GetLayeredWindowAttributes(window->win32.handle, NULL, &alpha, &flags) &&
        (flags & LWA_ALPHA)) {
        return (float)alpha / 255.0f;
    }
    return 1.0f;
}

void
_glfwPlatformSetWindowResizable(_GLFWwindow *window, bool enabled) {
    LONG style = GetWindowLongW(window->win32.handle, GWL_STYLE);
    if (enabled) style |= (WS_THICKFRAME | WS_MAXIMIZEBOX);
    else style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
    SetWindowLongW(window->win32.handle, GWL_STYLE, style);
    SetWindowPos(window->win32.handle, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

void
_glfwPlatformSetWindowDecorated(_GLFWwindow *window, bool enabled) {
    window->decorated = enabled;
    SetWindowLongW(window->win32.handle, GWL_STYLE, (LONG)getWindowStyle(window));
    SetWindowPos(window->win32.handle, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    updateSurfaceLayoutWin32(window);
}

void
_glfwPlatformSetWindowFloating(_GLFWwindow *window, bool enabled) {
    SetWindowPos(window->win32.handle, enabled ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
}

void
_glfwPlatformSetWindowMousePassthrough(_GLFWwindow *window, bool enabled) {
    LONG exStyle = GetWindowLongW(window->win32.handle, GWL_EXSTYLE);
    if (enabled) exStyle |= (WS_EX_TRANSPARENT | WS_EX_LAYERED);
    else exStyle &= ~WS_EX_TRANSPARENT;
    SetWindowLongW(window->win32.handle, GWL_EXSTYLE, exStyle);
}

void
_glfwPlatformSetWindowOpacity(_GLFWwindow *window, float opacity) {
    HWND hwnd = window->win32.handle;
    LONG exStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
    if (opacity < 1.0f) {
        if (!(exStyle & WS_EX_LAYERED)) SetWindowLongW(hwnd, GWL_EXSTYLE, exStyle | WS_EX_LAYERED);
        BYTE alpha = (BYTE)(opacity * 255.0f);
        SetLayeredWindowAttributes(hwnd, 0, alpha, LWA_ALPHA);
    } else if (exStyle & WS_EX_LAYERED) {
        SetWindowLongW(hwnd, GWL_EXSTYLE, exStyle & ~WS_EX_LAYERED);
    }
}

int
_glfwPlatformSetWindowBlur(_GLFWwindow *window, int value) {
    window->win32.blurValue = value;
    MARGINS margins = value > 0 ? (MARGINS){-1, -1, -1, -1} : (MARGINS){0, 0, 0, 0};
    DwmExtendFrameIntoClientArea(window->win32.handle, &margins);
    int backdrop = value > 0 ? DWMSBT_TRANSIENTWINDOW : DWMSBT_NONE;
    DwmSetWindowAttribute(window->win32.handle, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    return true;
}

void
_glfwPlatformUpdateIMEState(_GLFWwindow *window, const GLFWIMEUpdateEvent *ev) {
    if (!window || !window->win32.handle || !ev) return;
    if (ev->type == GLFW_IME_UPDATE_CURSOR_POSITION) {
        HIMC himc = ImmGetContext(window->win32.handle);
        if (himc) {
            COMPOSITIONFORM cf = {
                .dwStyle = CFS_POINT,
                .ptCurrentPos = {.x = ev->cursor.left, .y = ev->cursor.top + ev->cursor.height},
            };
            ImmSetCompositionWindow(himc, &cf);
            CANDIDATEFORM cand = {
                .dwIndex = 0,
                .dwStyle = CFS_EXCLUDE,
                .ptCurrentPos = {.x = ev->cursor.left, .y = ev->cursor.top + ev->cursor.height},
                .rcArea = {
                    .left = ev->cursor.left,
                    .top = ev->cursor.top,
                    .right = ev->cursor.left + (ev->cursor.width > 0 ? ev->cursor.width : 1),
                    .bottom = ev->cursor.top + (ev->cursor.height > 0 ? ev->cursor.height : 1),
                },
            };
            ImmSetCandidateWindow(himc, &cand);
            ImmReleaseContext(window->win32.handle, himc);
        }
    }
}

void
_glfwPlatformChangeCursorTheme(void) {}

void
_glfwPlatformTitlebarSettingsChanged(void) {}

void
_glfwPlatformWindowContentsPresented(_GLFWwindow *window) {
    (void)window;
}

void
_glfwPlatformInputColorScheme(GLFWColorScheme scheme) {
    bool dark = (scheme == GLFW_COLOR_SCHEME_DARK) ||
                (scheme == GLFW_COLOR_SCHEME_NO_PREFERENCE && _glfwIsSystemDarkModeWin32());
    for (_GLFWwindow *w = _glfw.windowListHead; w; w = w->next) {
        _glfwApplyWindowDarkModeWin32(w->win32.handle, dark);
    }
}

bool
_glfwPlatformGrabKeyboard(bool grab) {
    (void)grab;
    return false;
}
// }}}

// Cursor & input {{{

void
_glfwPlatformGetCursorPos(_GLFWwindow *window, double *xpos, double *ypos) {
    POINT pos = {0, 0};
    if (GetCursorPos(&pos)) ScreenToClient(window->win32.handle, &pos);
    int tbH = win32TitlebarHeight(window);
    if (xpos) *xpos = (double)pos.x;
    if (ypos) *ypos = (double)(pos.y - tbH);
}

void
_glfwPlatformSetCursorPos(_GLFWwindow *window, double xpos, double ypos) {
    int tbH = win32TitlebarHeight(window);
    POINT pos = {(LONG)xpos, (LONG)ypos + tbH};
    ClientToScreen(window->win32.handle, &pos);
    SetCursorPos(pos.x, pos.y);
}

void
_glfwPlatformSetCursorMode(_GLFWwindow *window, int mode) {
    if (mode == GLFW_CURSOR_HIDDEN) SetCursor(NULL);
    else if (window->cursor && window->cursor->win32.handle) SetCursor(window->cursor->win32.handle);
    else SetCursor(LoadCursorW(NULL, IDC_ARROW));
}

void
_glfwPlatformSetRawMouseMotion(_GLFWwindow *window, bool enabled) {
    (void)window;
    (void)enabled;
}

bool
_glfwPlatformRawMouseMotionSupported(void) {
    return false;
}

int
_glfwPlatformCreateCursor(_GLFWcursor *cursor, const GLFWimage *image, int xhot, int yhot, int count) {
    (void)count;
    HCURSOR h = (HCURSOR)createIconWin32(image, xhot, yhot, false);
    if (h) {
        cursor->win32.handle = h;
        cursor->win32.owned = true;
        return true;
    }
    cursor->win32.handle = LoadCursorW(NULL, IDC_ARROW);
    cursor->win32.owned = false;
    return true;
}

int
_glfwPlatformCreateStandardCursor(_GLFWcursor *cursor, GLFWCursorShape shape) {
    LPCWSTR id = IDC_ARROW;
    switch (shape) {
        case GLFW_TEXT_CURSOR:
        case GLFW_VERTICAL_TEXT_CURSOR: id = IDC_IBEAM; break;
        case GLFW_CROSSHAIR_CURSOR:
        case GLFW_CELL_CURSOR: id = IDC_CROSS; break;
        case GLFW_POINTER_CURSOR:
        case GLFW_GRAB_CURSOR:
        case GLFW_GRABBING_CURSOR: id = IDC_HAND; break;
        case GLFW_EW_RESIZE_CURSOR:
        case GLFW_E_RESIZE_CURSOR:
        case GLFW_W_RESIZE_CURSOR: id = IDC_SIZEWE; break;
        case GLFW_NS_RESIZE_CURSOR:
        case GLFW_N_RESIZE_CURSOR:
        case GLFW_S_RESIZE_CURSOR: id = IDC_SIZENS; break;
        case GLFW_NWSE_RESIZE_CURSOR:
        case GLFW_NW_RESIZE_CURSOR:
        case GLFW_SE_RESIZE_CURSOR: id = IDC_SIZENWSE; break;
        case GLFW_NESW_RESIZE_CURSOR:
        case GLFW_NE_RESIZE_CURSOR:
        case GLFW_SW_RESIZE_CURSOR: id = IDC_SIZENESW; break;
        case GLFW_MOVE_CURSOR: id = IDC_SIZEALL; break;
        case GLFW_NOT_ALLOWED_CURSOR:
        case GLFW_NO_DROP_CURSOR: id = IDC_NO; break;
        case GLFW_WAIT_CURSOR: id = IDC_WAIT; break;
        case GLFW_PROGRESS_CURSOR: id = IDC_APPSTARTING; break;
        case GLFW_HELP_CURSOR: id = IDC_HELP; break;
        default: id = IDC_ARROW; break;
    }
    cursor->win32.handle = LoadCursorW(NULL, id);
    cursor->win32.owned = false;
    return cursor->win32.handle != NULL;
}

void
_glfwPlatformDestroyCursor(_GLFWcursor *cursor) {
    if (cursor->win32.handle && cursor->win32.owned) {
        DestroyIcon((HICON)cursor->win32.handle);
    }
    cursor->win32.handle = NULL;
    cursor->win32.owned = false;
}

void
_glfwPlatformSetCursor(_GLFWwindow *window, _GLFWcursor *cursor) {
    if (window->cursorMode == GLFW_CURSOR_NORMAL) {
        SetCursor((cursor && cursor->win32.handle) ? cursor->win32.handle : LoadCursorW(NULL, IDC_ARROW));
    }
}

const char *
_glfwPlatformGetNativeKeyName(int native_key) {
    (void)native_key;
    return NULL;
}

int
_glfwPlatformGetNativeKeyForKey(uint32_t key) {
    (void)key;
    return 0;
}
// }}}

// Clipboard {{{

static bool
collectClipboardMimeWin32(_GLFWClipboardData *cd, GLFWClipboardType t, const char *mime, char **out_buf, size_t *out_len) {
    char *buf = NULL;
    size_t buf_len = 0, buf_cap = 0;
    GLFWDataChunk init = cd->get_data(mime, NULL, t);
    void *iter = init.iter;
    if (!iter) return false;
    for (;;) {
        GLFWDataChunk chunk = cd->get_data(mime, iter, t);
        if (chunk.data && chunk.sz > 0) {
            if (buf_len + chunk.sz > buf_cap) {
                size_t new_cap = MAX(buf_cap * 2, buf_len + chunk.sz + 64);
                char *nb = realloc(buf, new_cap);
                if (!nb) {
                    if (chunk.free) chunk.free(chunk.free_data);
                    cd->get_data(NULL, iter, t);
                    free(buf);
                    return false;
                }
                buf = nb;
                buf_cap = new_cap;
            }
            memcpy(buf + buf_len, chunk.data, chunk.sz);
            buf_len += chunk.sz;
        }
        if (chunk.free) chunk.free(chunk.free_data);
        if (!chunk.data || chunk.sz == 0) break;
    }
    cd->get_data(NULL, iter, t);
    if (!buf || buf_len == 0) {
        free(buf);
        return false;
    }
    *out_buf = buf;
    *out_len = buf_len;
    return true;
}

void
_glfwPlatformSetClipboard(GLFWClipboardType t) {
    if (t != GLFW_CLIPBOARD) return;
    _GLFWClipboardData *cd = &_glfw.clipboard;
    if (!cd->get_data) return;

    char *text_buf = NULL, *png_buf = NULL;
    size_t text_len = 0, png_len = 0;
    for (size_t i = 0; i < cd->num_mime_types; i++) {
        if (!text_buf && (strcmp(cd->mime_types[i], "text/plain") == 0 || strcmp(cd->mime_types[i], "text/plain;charset=utf-8") == 0)) {
            collectClipboardMimeWin32(cd, t, cd->mime_types[i], &text_buf, &text_len);
        } else if (!png_buf && strcmp(cd->mime_types[i], "image/png") == 0) {
            collectClipboardMimeWin32(cd, t, cd->mime_types[i], &png_buf, &png_len);
        }
    }
    if (!text_buf && !png_buf) return;

    HGLOBAL htext = NULL, hpng = NULL;
    if (text_buf) {
        int wlen = MultiByteToWideChar(CP_UTF8, 0, text_buf, (int)text_len, NULL, 0);
        if (wlen > 0) {
            htext = GlobalAlloc(GMEM_MOVEABLE, (size_t)(wlen + 1) * sizeof(WCHAR));
            if (htext) {
                WCHAR *dst = GlobalLock(htext);
                if (dst) {
                    MultiByteToWideChar(CP_UTF8, 0, text_buf, (int)text_len, dst, wlen);
                    dst[wlen] = 0;
                    GlobalUnlock(htext);
                } else {
                    GlobalFree(htext);
                    htext = NULL;
                }
            }
        }
        free(text_buf);
    }
    if (png_buf) {
        hpng = GlobalAlloc(GMEM_MOVEABLE, png_len);
        if (hpng) {
            void *dst = GlobalLock(hpng);
            if (dst) {
                memcpy(dst, png_buf, png_len);
                GlobalUnlock(hpng);
            } else {
                GlobalFree(hpng);
                hpng = NULL;
            }
        }
        free(png_buf);
    }
    if (!htext && !hpng) return;

    BOOL opened = FALSE;
    for (int attempt = 0; attempt < 5; attempt++) {
        opened = OpenClipboard(_glfw.win32.helperWindowHandle);
        if (opened) break;
        Sleep(5);
    }
    if (!opened) {
        if (htext) GlobalFree(htext);
        if (hpng) GlobalFree(hpng);
        return;
    }
    EmptyClipboard();
    if (htext && !SetClipboardData(CF_UNICODETEXT, htext)) GlobalFree(htext);
    if (hpng) {
        UINT pngFmt = RegisterClipboardFormatW(L"PNG");
        if (!pngFmt || !SetClipboardData(pngFmt, hpng)) GlobalFree(hpng);
    }
    CloseClipboard();
}

void
_glfwPlatformGetClipboard(
    GLFWClipboardType clipboard_type, const char *mime_type, GLFWclipboardwritedatafun write_data, void *object) {
    if (clipboard_type != GLFW_CLIPBOARD || !write_data) return;
    bool want_png = mime_type && strcmp(mime_type, "image/png") == 0;
    bool want_text = !mime_type || strcmp(mime_type, "text/plain") == 0 ||
                     strcmp(mime_type, "text/plain;charset=utf-8") == 0 || strcmp(mime_type, "UTF8_STRING") == 0;
    if (!want_png && !want_text) return;

    if (!OpenClipboard(_glfw.win32.helperWindowHandle)) return;
    if (want_png) {
        UINT pngFmt = RegisterClipboardFormatW(L"PNG");
        HANDLE hdata = pngFmt ? GetClipboardData(pngFmt) : NULL;
        if (hdata) {
            SIZE_T sz = GlobalSize(hdata);
            const char *ptr = GlobalLock(hdata);
            if (ptr && sz > 0) {
                write_data(object, ptr, (size_t)sz);
            }
            if (ptr) GlobalUnlock(hdata);
        }
    } else {
        HANDLE hdata = GetClipboardData(CF_UNICODETEXT);
        if (hdata) {
            const WCHAR *wstr = GlobalLock(hdata);
            if (wstr) {
                char *utf8 = _glfwCreateUTF8FromWideStringWin32(wstr);
                if (utf8) {
                    write_data(object, utf8, strlen(utf8));
                    free(utf8);
                }
                GlobalUnlock(hdata);
            }
        }
    }
    CloseClipboard();
}
// }}}

// Event loop & timers {{{

static monotonic_t
dispatchExpiredTimersWin32(void) {
    monotonic_t now = monotonic();
    monotonic_t next_wait = -1;

    for (size_t i = 0; i < _glfw.win32.timersCount; ) {
        _GLFWtimerWin32 *t = &_glfw.win32.timers[i];
        if (!t->enabled) {
            i++;
            continue;
        }
        if (now >= t->trigger_at) {
            unsigned long long id = t->id;
            GLFWuserdatafun cb = t->callback;
            void *cb_data = t->callback_data;
            if (t->repeats) {
                t->trigger_at = now + t->interval;
                i++;
            } else {
                GLFWuserdatafun free_cb = t->free_callback;
                remove_i_from_array(_glfw.win32.timers, i, _glfw.win32.timersCount);
                if (cb) cb(id, cb_data);
                if (free_cb) free_cb(id, cb_data);
                now = monotonic();
                continue;
            }
            if (cb) cb(id, cb_data);
            now = monotonic();
        } else {
            monotonic_t rem = t->trigger_at - now;
            if (next_wait < 0 || rem < next_wait) next_wait = rem;
            i++;
        }
    }
    return next_wait;
}

void
_glfwPlatformPollEvents(void) {
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            _glfw.win32.keepGoing = false;
            for (_GLFWwindow *w = _glfw.windowListHead; w; w = w->next) {
                _glfwInputWindowCloseRequest(w);
            }
        } else {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    dispatchExpiredTimersWin32();
}

void
_glfwPlatformWaitEventsTimeout(monotonic_t timeout) {
    monotonic_t timer_wait = dispatchExpiredTimersWin32();
    monotonic_t wait_ns = timeout;
    if (timer_wait >= 0 && (wait_ns < 0 || timer_wait < wait_ns)) wait_ns = timer_wait;

    DWORD ms = INFINITE;
    if (wait_ns >= 0) {
        int64_t m = monotonic_t_to_ms(wait_ns);
        ms = m < 0 ? 0 : (m > (int64_t)UINT_MAX ? INFINITE : (DWORD)m);
    }

    MSG msg;
    if (!PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE)) {
        MsgWaitForMultipleObjectsEx(0, NULL, ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    _glfwPlatformPollEvents();
}

void
_glfwPlatformWaitEvents(void) {
    _glfwPlatformWaitEventsTimeout(-1);
}

void
_glfwPlatformPostEmptyEvent(void) {
    if (_glfw.win32.helperWindowHandle) {
        PostMessageW(_glfw.win32.helperWindowHandle, WM_KITTY_WAKEUP, 0, 0);
    }
}

void
_glfwPlatformRunMainLoop(GLFWtickcallback tick_callback, void *data) {
    _glfw.win32.keepGoing = true;
    while (_glfw.win32.keepGoing) {
        _glfwPlatformWaitEvents();
        if (_glfw.win32.wakeupReceived) {
            _glfw.win32.wakeupReceived = false;
            if (tick_callback) tick_callback(data);
        }
    }
}

void
_glfwPlatformStopMainLoop(void) {
    if (_glfw.win32.keepGoing) {
        _glfw.win32.keepGoing = false;
        _glfwPlatformPostEmptyEvent();
    }
}

unsigned long long
_glfwPlatformAddTimer(
    monotonic_t interval, bool repeats, GLFWuserdatafun callback, void *callback_data, GLFWuserdatafun free_callback) {
    if (_glfw.win32.timersCount >= _GLFW_WIN32_MAX_TIMERS) return 0;
    _GLFWtimerWin32 *t = &_glfw.win32.timers[_glfw.win32.timersCount++];
    t->id = _glfw.win32.nextTimerId++;
    t->interval = interval;
    t->trigger_at = monotonic() + interval;
    t->repeats = repeats;
    t->enabled = true;
    t->callback = callback;
    t->callback_data = callback_data;
    t->free_callback = free_callback;
    _glfwPlatformPostEmptyEvent();
    return t->id;
}

void
_glfwPlatformUpdateTimer(unsigned long long timer_id, monotonic_t interval, bool enabled) {
    for (size_t i = 0; i < _glfw.win32.timersCount; i++) {
        if (_glfw.win32.timers[i].id == timer_id) {
            _glfw.win32.timers[i].interval = interval;
            _glfw.win32.timers[i].enabled = enabled;
            if (enabled) _glfw.win32.timers[i].trigger_at = monotonic() + interval;
            _glfwPlatformPostEmptyEvent();
            return;
        }
    }
}

void
_glfwPlatformRemoveTimer(unsigned long long timer_id) {
    for (size_t i = 0; i < _glfw.win32.timersCount; i++) {
        if (_glfw.win32.timers[i].id == timer_id) {
            GLFWuserdatafun free_cb = _glfw.win32.timers[i].free_callback;
            void *cb_data = _glfw.win32.timers[i].callback_data;
            remove_i_from_array(_glfw.win32.timers, i, _glfw.win32.timersCount);
            if (free_cb) free_cb(timer_id, cb_data);
            return;
        }
    }
}
// }}}

// Vulkan integration {{{

void
_glfwPlatformGetRequiredInstanceExtensions(char **extensions) {
    if (!_glfw.vk.KHR_surface || !_glfw.vk.KHR_win32_surface) return;
    extensions[0] = "VK_KHR_surface";
    extensions[1] = "VK_KHR_win32_surface";
}

int
_glfwPlatformGetPhysicalDevicePresentationSupport(VkInstance instance, VkPhysicalDevice device, uint32_t queuefamily) {
    PFN_vkGetPhysicalDeviceWin32PresentationSupportKHR fn =
        (PFN_vkGetPhysicalDeviceWin32PresentationSupportKHR)(void *)vkGetInstanceProcAddr(
            instance, "vkGetPhysicalDeviceWin32PresentationSupportKHR");
    if (!fn) {
        _glfwInputError(GLFW_API_UNAVAILABLE, "Win32: Vulkan instance missing VK_KHR_win32_surface extension");
        return false;
    }
    return fn(device, queuefamily) != 0;
}

VkResult
_glfwPlatformCreateWindowSurface(
    VkInstance instance, _GLFWwindow *window, const VkAllocationCallbacks *allocator, VkSurfaceKHR *surface) {
    PFN_vkCreateWin32SurfaceKHR fn =
        (PFN_vkCreateWin32SurfaceKHR)(void *)vkGetInstanceProcAddr(instance, "vkCreateWin32SurfaceKHR");
    if (!fn) {
        _glfwInputError(GLFW_API_UNAVAILABLE, "Win32: Vulkan instance missing VK_KHR_win32_surface extension");
        return VK_ERROR_EXTENSION_NOT_PRESENT;
    }
    VkWin32SurfaceCreateInfoKHR sci = {
        .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
        .hinstance = _glfw.win32.instance,
        .hwnd = window->win32.handle,
    };
    return fn(instance, &sci, allocator, surface);
}
// }}}

// Drag & drop (WM_DROPFILES -> text/uri-list) {{{

void
_glfwPlatformRequestDropUpdate(_GLFWwindow *window) {
    (void)window;
}

ssize_t
_glfwPlatformReadAvailableDropData(GLFWwindow *w, GLFWDropEvent *ev, char *buffer, size_t sz) {
    (void)ev;
    _GLFWwindow *window = (_GLFWwindow *)w;
    if (!window || !window->win32.dropUriList) return 0;
    if (window->win32.dropUriListOffset >= window->win32.dropUriListLen) return 0;
    size_t avail = window->win32.dropUriListLen - window->win32.dropUriListOffset;
    size_t to_copy = avail < sz ? avail : sz;
    if (to_copy > 0 && buffer) {
        memcpy(buffer, window->win32.dropUriList + window->win32.dropUriListOffset, to_copy);
        window->win32.dropUriListOffset += to_copy;
    }
    return (ssize_t)to_copy;
}

void
_glfwPlatformEndDrop(GLFWwindow *w, GLFWDragOperationType op) {
    (void)op;
    _GLFWwindow *window = (_GLFWwindow *)w;
    if (!window) return;
    free(window->win32.dropUriList);
    window->win32.dropUriList = NULL;
    window->win32.dropUriListLen = 0;
    window->win32.dropUriListOffset = 0;
}

int
_glfwPlatformRequestDropData(_GLFWwindow *window, const char *mime) {
    if (!window || !window->win32.dropUriList || !mime) return -1;
    if (strcmp(mime, "text/uri-list") != 0) return -1;
    window->win32.dropUriListOffset = 0;
    PostMessageW(window->win32.handle, WM_KITTY_DROP_READY, 0, 0);
    return 0;
}

int
_glfwPlatformStartDrag(_GLFWwindow *window, const GLFWimage *thumbnail) {
    (void)window;
    (void)thumbnail;
    return -1;
}

void
_glfwPlatformCancelDrag(_GLFWwindow *window) {
    (void)window;
}

void
_glfwPlatformFreeDragSourceData(void) {}

int
_glfwPlatformDragDataReady(const char *mime_type, const char *data, size_t sz, int type) {
    (void)mime_type;
    (void)data;
    (void)sz;
    (void)type;
    return -1;
}

int
_glfwPlatformChangeDragImage(const GLFWimage *thumbnail) {
    (void)thumbnail;
    return -1;
}
// }}}
