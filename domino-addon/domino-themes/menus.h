// The menu bar and open menus. Domino draws most of its menus itself, the rest is drawn in menu_items.h. Only the menu of
// a window's title bar is Windows' own, in its dark mode.
#pragma once

static const int g_percent = 100;                      // a larger Domino: "Domino Size.dll" does all of it
static int Real(int n) { return n; }
static int RealDown(int n) { return n; }

static bool ThemeColors(MenuColors* c) {
    if (g_normal) return false;
    const Theme& t = g_menus;
    *c = {ToColor(t.menu), ToColor(t.menuText), ToColor(t.selection), ToColor(t.grey[0x6D]), ToColor(t.grey[0xD7]),
          ToColor(g_theme.panel), ToColor(g_theme.text), ToColor(g_theme.selection), Mapped(COLOR_GRAYTEXT)};
    if (g_theme.colorMenus) return true;
    c->back = RGB(242, 242, 242), c->text = GetSysColor(COLOR_MENUTEXT), c->lit = RGB(145, 201, 247);
    c->grey = GetSysColor(COLOR_GRAYTEXT), c->line = RGB(215, 215, 215);
    return true;
}
#include "../common/menu_items.h"

static bool SizeIsOn() {
    static HMODULE m = GetModuleHandleA("Domino Size.dll");
    static auto on = m ? (bool (*)())GetProcAddress(m, "DominoSizeOn") : nullptr;
    return on && on();
}

// The space around the entries, and the background.
static std::set<HMENU> g_backs;                        // menus with our colour
static void MenuBack(HMENU menu, bool ours) {
    static HBRUSH brush = nullptr;
    static COLORREF color = 0;
    if (!ours && !g_backs.count(menu)) return;
    if (ours && (!brush || color != ToColor(g_theme.menu))) {   // a menu may still have the old one: it gets the new one when it opens
        if (brush) for (HMENU m : std::set<HMENU>(g_backs)) if (m != menu) MenuBack(m, false);
        if (brush) DeleteObject(brush);
        brush = CreateSolidBrush(color = ToColor(g_theme.menu));
    }
    MENUINFO info = {sizeof info, MIM_BACKGROUND};
    info.hbrBack = ours ? brush : nullptr;
    if (IsMenu(menu)) SetMenuInfo(menu, &info);
    if (ours) g_backs.insert(menu);
    else g_backs.erase(menu);
}

// The letters of an entry that Domino has drawn, black or grey on its own background.
static void EntryText(Pixel* p, int stride, int w, int h, Pixel back, Pixel text) {
    Pixel own = p[w - 1] & 0xFFFFFF;                   // beside them
    if (p[w - 1] == kUntouched || Brightness(own) < 200) return;
    bool lessColor = !SizeIsOn() && Brightness(text) > Brightness(back);   // the size add-on looks for the letters again
    auto part = [&](Pixel c, int s) { int o = own >> s & 255; return max(0, o - (int)(c >> s & 255)) * 255 / o; };
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            Pixel& c = p[(size_t)y * stride + x];
            if (!Done(c) && c != kUntouched) c = ToColor(LetterDot(ToColor(back), ToColor(text), part(c, 16), part(c, 8), part(c, 0), lessColor)) | kDone;
        }
}

// Behind a tick Windows draws light blue. Icons are marked, so they aren't changed.
static void TickBack(Pixel* p, int stride, int w, int h, const Theme& t, Pixel back) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            Pixel& c = p[(size_t)y * stride + x];
            if (!Done(c) && c != kUntouched && Colorfulness(c & 0xFFFFFF) >= 30) c = Mix(t.menuText, back, min(190, Brightness(c & 0xFFFFFF)), 190) | kDone;
        }
}

static LRESULT DrawDominos(const Themed& t, HWND w, WPARAM wp, const DRAWITEMSTRUCT& from) {
    DRAWITEMSTRUCT d = from;
    Buffer b;
    if (!g_theme.colorMenus || !b.Begin(d.hDC, d.rcItem)) {
        t_asAlways = true;
        LRESULT done = Old(t, w, WM_DRAWITEM, wp, (LPARAM)&d);
        t_asAlways = false;
        return done;
    }
    bool lit = (d.itemState & ODS_SELECTED) && !(d.itemState & (ODS_GRAYED | ODS_DISABLED));
    b.theme = lit ? &g_menuLit : &g_menus;
    d.hDC = b.dc;
    d.itemState &= ~ODS_SELECTED;                      // the colour under the mouse is ours
    d.itemAction = ODA_DRAWENTIRE;
    LRESULT done = Old(t, w, WM_DRAWITEM, wp, (LPARAM)&d);
    Pixel back = lit ? Mix(g_theme.selection, g_theme.menuText, 1, 4) : g_theme.selection;
    RECT icon = d.rcItem, text = d.rcItem;
    icon.right = text.left = min(d.rcItem.right, d.rcItem.left + MulDiv(d.rcItem.bottom - d.rcItem.top, 28, 22));
    b.Area(icon, [&](Pixel* p, int stride, int pw, int ph) { TickBack(p, stride, pw, ph, g_theme, back); });
    b.Area(text, [&](Pixel* p, int stride, int pw, int ph) { EntryText(p, stride, pw, ph, b.theme->panel, b.theme->text); });
    b.End();
    if (!SizeIsOn()) FinishItem(&from);                // else "Domino Size.dll" does it
    return done;
}

// While a menu fades in, Windows can leave out what is between its entries and around them. So it is drawn once more
// when it is there, and again when it has faded in.
static HMENU g_opened = nullptr;                       // not drawn again yet
static HWND g_openedWindow = nullptr;
static void DrawAgain(HWND menu) {
    char cls[16];
    if (IsWindowVisible(menu) && GetClassNameA(menu, cls, sizeof cls) && !strcmp(cls, "#32768"))
        RedrawWindow(menu, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW);
}
static void MenuIsThere(HWND menu) {
    if (!g_opened || (HMENU)SendMessageA(menu, 0x1E1, 0, 0) != g_opened) return;   // MN_GETHMENU
    g_opened = nullptr;
    DrawAgain(g_openedWindow = menu);
    static UINT_PTR timer = 0;
    timer = SetTimer(nullptr, timer, 300, [](HWND, UINT, UINT_PTR id, DWORD) {
        KillTimer(nullptr, id);
        timer = 0;
        DrawAgain(g_openedWindow);
    });
}

static void PrepareMenu(HMENU menu) {                  // it opens now; Domino or Domino Link has set its entries up
    if (g_normal) return;
    g_opened = g_theme.colorMenus ? menu : nullptr;
    if (g_theme.colorMenus && !SizeIsOn()) MenuOpens(menu);
    MenuBack(menu, g_theme.colorMenus);
}

static bool OpenMenu(const Themed& t, HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT* done) {
    switch (msg) {
        case WM_UNINITMENUPOPUP:
            MenuCloses((HMENU)wp);
            return false;
        case WM_ENTERIDLE:
            if (wp == MSGF_MENU) MenuIsThere((HWND)lp);
            return false;
        case WM_MEASUREITEM: {
            auto m = (MEASUREITEMSTRUCT*)lp;
            Item* i = m->CtlType == ODT_MENU ? Known(m->itemData) : nullptr;
            if (i) MeasureItem(m, *i);
            return i != nullptr && (*done = TRUE);
        }
        case WM_DRAWITEM: {
            auto d = (DRAWITEMSTRUCT*)lp;
            if (d->CtlType != ODT_MENU) return false;
            Item* i = Known(d->itemData);
            if (i && i->bar) {
                BarSurface surface(d);
                MenuColors c;
                ThemeColors(&c);
                Fill(d->hDC, d->rcItem, d->itemState & (ODS_HOTLIGHT | ODS_SELECTED) ? c.barLit : c.bar);
                BarText(d, *i, true, c);
            } else if (i) DrawItem(d, *i);
            *done = i ? TRUE : DrawDominos(t, w, wp, *d);
            return true;
        }
        case WM_MENUCHAR:
            *done = LetterInMenu((wchar_t)LOWORD(wp), (HMENU)lp);
            return *done != 0;
    }
    return false;
}

static void BarInPlugin(HWND w) { if (!SizeIsOn()) CheckBar(w, !g_normal); }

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
        COLORREF back = ToColor(lit ? g_theme.selection : g_theme.panel);
        FillRect(dc, &item->draw.rcItem, MappedBrush(back));
        RECT r = item->draw.rcItem;
        COLORREF dot;
        MENUITEMINFOW i = {sizeof i, MIIM_DATA};
        if (GetMenuItemInfoW(item->bar.menu, item->position, TRUE, &i) && DotOf(i.dwItemData, &dot)) r = DrawDot(dc, r, text, dot, back);
        MenuText(dc, text, r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | (state & ODS_NOACCEL ? DT_HIDEPREFIX : 0),
                 grey ? Mapped(COLOR_GRAYTEXT) : ToColor(g_theme.text), back);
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
    bool dark = !g_normal && g_theme.dark && g_theme.colorMenus;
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
