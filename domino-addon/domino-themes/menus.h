// The menu bar is drawn here, the menus by Windows in its dark mode.
#pragma once

// What Windows sends while it draws a menu bar. Not documented, but the same since Windows Vista.
struct BarMenu { HMENU menu; HDC dc; DWORD flags; };
struct BarItem { DRAWITEMSTRUCT draw; BarMenu bar; int position; };
static const UINT kDrawBar = 0x91, kDrawBarItem = 0x92;

static bool BarRect(HWND w, RECT* r) {                 // in the window
    MENUBARINFO info = {sizeof info};
    if (!GetMenu(w) || !GetMenuBarInfo(w, OBJID_MENU, 0, &info)) return false;
    RECT win;
    GetWindowRect(w, &win);
    *r = info.rcBar;
    OffsetRect(r, -win.left, -win.top);
    return true;
}

static bool MenuBar(HWND w, UINT msg, LPARAM lp) {
    if (msg == kDrawBar && lp) {
        RECT r;
        if (!BarRect(w, &r)) return false;
        FillRect(((BarMenu*)lp)->dc, &r, MappedBrush(ToColor(g_theme.panel)));
        return true;
    }
    if (msg == kDrawBarItem && lp) {
        auto item = (BarItem*)lp;
        wchar_t text[256] = L"";
        GetMenuStringW(item->bar.menu, item->position, text, 256, MF_BYPOSITION);
        UINT state = item->draw.itemState;
        bool lit = (state & (ODS_HOTLIGHT | ODS_SELECTED)) != 0, grey = (state & (ODS_GRAYED | ODS_DISABLED | ODS_INACTIVE)) != 0;
        HDC dc = item->bar.dc;
        FillRect(dc, &item->draw.rcItem, MappedBrush(ToColor(lit ? g_theme.selection : g_theme.panel)));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, grey ? Mapped(COLOR_GRAYTEXT) : ToColor(g_theme.text));
        DrawTextW(dc, text, -1, &item->draw.rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE | (state & ODS_NOACCEL ? DT_HIDEPREFIX : 0));
        return true;
    }
    return false;
}

static void MenuBarLine(HWND w) {                      // Windows draws a bright line under the menu bar
    RECT r;
    if (!BarRect(w, &r)) return;
    r.top = r.bottom;
    r.bottom++;
    HDC dc = GetWindowDC(w);
    FillRect(dc, &r, MappedBrush(ToColor(g_theme.panel)));
    ReleaseDC(w, dc);
}

static void MenuMode() {                               // Windows' own menus: dark, or as always
    static bool isDark = false;
    bool dark = !g_normal && g_theme.dark;
    typedef int(WINAPI* AppModeFn)(int);
    typedef LONG(WINAPI* VersionFn)(OSVERSIONINFOW*);
    static HMODULE ux = LoadLibraryA("uxtheme.dll");
    auto version = (VersionFn)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion");
    OSVERSIONINFOW os = {sizeof os};
    if (dark == isDark || !ux || !version || version(&os) || os.dwBuildNumber < 18362) return;   // Windows 10 1903
    auto appMode = (AppModeFn)GetProcAddress(ux, MAKEINTRESOURCEA(135));             // SetPreferredAppMode
    auto flush = (void(WINAPI*)())GetProcAddress(ux, MAKEINTRESOURCEA(136));          // FlushMenuThemes
    if (appMode) appMode(dark ? 2 : 0);                                              // always dark, or the normal look
    if (flush) flush();
    isDark = dark;
}

static void HookWindows() {
    g_hook = SetWindowsHookExA(WH_CALLWNDPROCRET, WindowMade, nullptr, GetCurrentThreadId());
    if (!g_hook) Log("themes: Domino's windows can't be reached (error %lu)", GetLastError());
}
