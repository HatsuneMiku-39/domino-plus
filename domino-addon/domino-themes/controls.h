// The windows in Domino that Windows draws: buttons, lists, toolbars, tabs, dialogs, borders and title bars.
#pragma once

enum Kind {
    kOwn,         // Domino's own window or a dialog: its background and the colours it gives to its controls
    kRedraw,      // painted into a picture and recoloured
    kPlain,       // text fields and lists: they ask for their colours
    kTree,
    kMenu
};

struct Themed {
    WNDPROC proc;
    bool unicode;
    Kind kind;
    bool dark, darkTitle;                              // has Windows' dark scroll bars, or title bar
    LRESULT back, text;                                // a tree's own colours
};
static std::unordered_map<HWND, Themed> g_windows;     // only used by Domino's main thread
static HHOOK g_hook;
static int g_redrawing = 0;                             // PaintRedraw is at work

static COLORREF Mapped(int sysColor) { return MapColor(g_controls, GetSysColor(sysColor)); }

static HBRUSH MappedBrush(COLORREF c) {                // c: already in the theme's colours
    static std::map<COLORREF, HBRUSH> brushes;
    HBRUSH& b = brushes[c];
    if (!b) b = CreateSolidBrush(c);
    return b;
}

static std::string ClassOf(HWND w) {
    char cls[100];
    GetClassNameA(w, cls, sizeof cls);
    return cls;
}

static bool KindOf(HWND w, Kind* kind) {
    static const struct { const char* cls; Kind kind; } kKnown[] = {
        {"Button", kRedraw},           {"Static", kRedraw},           {"ComboBox", kRedraw},
        {"ToolbarWindow32", kRedraw},  {"msctls_statusbar32", kRedraw}, {"SysTabControl32", kRedraw},
        {"msctls_updown32", kRedraw},  {"SysHeader32", kRedraw},      {"msctls_trackbar32", kRedraw},
        {"msctls_progress32", kRedraw}, {"ReBarWindow32", kRedraw},   {"Edit", kPlain},
        {"ListBox", kPlain},           {"ComboLBox", kPlain},         {"SysTreeView32", kTree},
        {"SysListView32", kRedraw},      {"#32770", kOwn}};
    char cls[100];
    GetClassNameA(w, cls, sizeof cls);
    auto instance = (HMODULE)GetWindowLongPtrA(w, GWLP_HINSTANCE);
    HWND parent = GetAncestor(w, GA_PARENT);
    bool ours = instance == GetModuleHandleA(nullptr) || instance == GetModuleHandleA("Domino Link.dll") ||
                g_windows.count(parent) || !_stricmp(cls, "ComboLBox");
    if (!strcmp(cls, "#32768")) {
        *kind = kMenu;
        return true;
    }
    if (!ours) return false;                           // e.g. Windows' own "Open" window
    for (auto& k : kKnown)
        if (!_stricmp(cls, k.cls)) {
            *kind = k.kind;
            return true;
        }
    if (instance != GetModuleHandleA(nullptr)) return false;
    *kind = kOwn;
    return true;
}

static LRESULT Old(const Themed& t, HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    return t.unicode ? CallWindowProcW(t.proc, w, msg, wp, lp) : CallWindowProcA(t.proc, w, msg, wp, lp);
}

static void PaintRedraw(const Themed& t, HWND w) {
    std::string cls = ClassOf(w);
    if (!_stricmp(cls.c_str(), "SysListView32") || !_stricmp(cls.c_str(), "ToolbarWindow32"))
        for (int i = 0; i < 2; i++) {
            auto list = (HIMAGELIST)(cls[0] == 'T' ? Old(t, w, i ? TB_GETHOTIMAGELIST : TB_GETIMAGELIST, 0, 0) : Old(t, w, LVM_GETIMAGELIST, i, 0));
            if (list && OriginalList(list) != list) MarkedList(OriginalList(list));
        }
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(w, &ps);
    for (HWND c = GetWindow(w, GW_CHILD); dc && c; c = GetWindow(c, GW_HWNDNEXT)) {   // e.g. the header of a list
        RECT r;
        if (!IsWindowVisible(c) || !GetWindowRect(c, &r)) continue;
        MapWindowPoints(nullptr, w, (POINT*)&r, 2);
        ExcludeClipRect(dc, r.left, r.top, r.right, r.bottom);
    }
    Buffer b;
    bool title = !_stricmp(cls.c_str(), "Static") && (GetWindowLongPtrA(w, GWL_STYLE) & SS_TYPEMASK) == SS_OWNERDRAW;
    b.theme = !_stricmp(cls.c_str(), "SysTabControl32") ? &g_tabs : title ? &g_titles : &g_controls;
    b.onlyText = !_stricmp(cls.c_str(), "msctls_statusbar32");
    if (dc && b.Begin(dc, ps.rcPaint)) {
        g_redrawing++;
        Old(t, w, WM_ERASEBKGND, (WPARAM)b.dc, 0);
        Old(t, w, WM_PAINT, (WPARAM)b.dc, 0);
        g_redrawing--;
        b.End();
    }
    EndPaint(w, &ps);
}

// A control asks for its colours. If its picture is recoloured later, it gets Domino's own ones. Text fields and lists
// aren't recoloured, so they get the theme's.
static LRESULT ControlColors(const Themed& t, HWND w, UINT msg, HDC dc, LPARAM control) {
    bool plain = msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX || (msg == WM_CTLCOLORSTATIC && !_stricmp(ClassOf((HWND)control).c_str(), "Edit"));
    if (g_redrawing || (!plain && !OnScreen(dc))) return Old(t, w, msg, (WPARAM)dc, control);
    HDC ask = CreateCompatibleDC(dc);
    SetTextColor(ask, GetSysColor(COLOR_WINDOWTEXT));
    auto brush = (HBRUSH)Old(t, w, msg, (WPARAM)ask, control);
    SetTextColor(dc, MapColor(g_controls, GetTextColor(ask)));
    SetBkColor(dc, MapColor(g_controls, GetBkColor(ask)));
    DeleteDC(ask);
    LOGBRUSH lb;
    if (brush && GetObjectA(brush, sizeof lb, &lb) && lb.lbStyle == BS_SOLID) brush = MappedBrush(MapColor(g_controls, lb.lbColor));
    return (LRESULT)brush;
}

static void Frame(HDC dc, RECT r, COLORREF c) { FrameRect(dc, &r, MappedBrush(c)); }

static void PaintBorder(HWND w) {
    LONG_PTR ex = GetWindowLongPtrA(w, GWL_EXSTYLE), style = GetWindowLongPtrA(w, GWL_STYLE);
    if (!(style & WS_CHILD) || !(ex & (WS_EX_CLIENTEDGE | WS_EX_STATICEDGE) || style & WS_BORDER)) return;
    HDC dc = GetWindowDC(w);
    RECT r;
    GetWindowRect(w, &r);
    OffsetRect(&r, -r.left, -r.top);
    Frame(dc, r, Mapped(COLOR_3DSHADOW));
    if (ex & WS_EX_CLIENTEDGE) {
        InflateRect(&r, -1, -1);
        Frame(dc, r, Mapped(COLOR_WINDOW));
    }
    ReleaseDC(w, dc);
}

static void MenuBorder(HWND w, HDC dc) {
    RECT r;
    GetWindowRect(w, &r);
    OffsetRect(&r, -r.left, -r.top);
    Frame(dc, r, Mapped(COLOR_3DSHADOW));
    for (int i = 0; i < 2; i++) {
        InflateRect(&r, -1, -1);
        Frame(dc, r, g_theme.dark ? RGB(43, 43, 43) : ToColor(g_theme.panel));   // the colour of Windows' dark menus
    }
}

// Windows' controls get the marked copies of their icons.
static bool Icons(const Themed& t, HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT* done) {
    if (t.kind != kRedraw || (msg < WM_USER && msg != BM_SETIMAGE && msg != STM_SETICON && msg != STM_SETIMAGE)) return false;
    static const struct { const char* cls; UINT msg; } kSet[] = {
        {"ToolbarWindow32", TB_SETIMAGELIST}, {"ToolbarWindow32", TB_SETHOTIMAGELIST}, {"ToolbarWindow32", TB_SETDISABLEDIMAGELIST},
        {"SysListView32", LVM_SETIMAGELIST}, {"SysTabControl32", TCM_SETIMAGELIST}, {"SysHeader32", HDM_SETIMAGELIST}};
    if (msg == BM_SETIMAGE || msg == STM_SETIMAGE || msg == STM_SETICON) {
        bool button = !_stricmp(ClassOf(w).c_str(), "Button");
        if (msg != (button ? BM_SETIMAGE : msg) || (msg != STM_SETICON && wp != IMAGE_ICON)) return false;
        if (msg == STM_SETICON) *done = Old(t, w, msg, (WPARAM)MarkedIcon((HICON)wp), lp);
        else *done = Old(t, w, msg, wp, (LPARAM)MarkedIcon((HICON)lp));
        InvalidateRect(w, nullptr, FALSE);
        return true;
    }
    for (auto& s : kSet)
        if (msg == s.msg && !_stricmp(ClassOf(w).c_str(), s.cls)) {
            *done = (LRESULT)OriginalList((HIMAGELIST)Old(t, w, msg, wp, (LPARAM)MarkedList((HIMAGELIST)lp)));
            if (msg == TB_SETIMAGELIST && s.cls[0] == 'T' && !Old(t, w, TB_GETDISABLEDIMAGELIST, 0, 0))
                if (HIMAGELIST greyed = GreyedList((HIMAGELIST)lp)) Old(t, w, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)greyed);
            return true;
        }
    return false;
}

static LRESULT Themes(const Themed& t, HWND w, UINT msg, WPARAM wp, LPARAM lp);
static bool MenuBar(HWND w, UINT msg, LPARAM lp);      // menus.h
static void MenuBarLine(HWND w);

static LRESULT CALLBACK ThemedProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto it = g_windows.find(w);
    if (it == g_windows.end()) return DefWindowProcA(w, msg, wp, lp);
    Themed t = it->second;
    if (msg == WM_NCDESTROY) {
        g_windows.erase(it);
        return Old(t, w, msg, wp, lp);
    }
    return Themes(t, w, msg, wp, lp);
}

static LRESULT Themes(const Themed& t, HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_normal) return Old(t, w, msg, wp, lp);
    switch (msg) {
        case WM_PAINT:
            if (t.kind != kRedraw || wp) break;
            PaintRedraw(t, w);
            return 0;
        case WM_ERASEBKGND: {
            if (!OnScreen((HDC)wp) || t.kind == kPlain || t.kind == kTree) break;
            if (t.kind == kRedraw) return 1;           // PaintRedraw does it
            RECT r;
            Buffer b;
            if (GetClipBox((HDC)wp, &r) == NULLREGION || !b.Begin((HDC)wp, r)) break;
            LRESULT done = Old(t, w, msg, (WPARAM)b.dc, lp);
            b.End();
            return done;
        }
        case WM_CTLCOLORBTN: case WM_CTLCOLORDLG: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLORSCROLLBAR: case WM_CTLCOLORSTATIC:
            if (t.kind == kRedraw && !_stricmp(ClassOf(w).c_str(), "ComboBox")) break;            // a combo box passes it on to its parent
            return ControlColors(t, w, msg, (HDC)wp, lp);
        case WM_DRAWITEM: {
            auto d = *(DRAWITEMSTRUCT*)lp;
            Buffer b;
            if (!OnScreen(d.hDC) || !b.Begin(d.hDC, d.rcItem)) break;
            b.theme = &g_controls;
            HFONT grey = nullptr;                      // letters with coloured edges can't be recoloured well
            LOGFONTW f;
            if (d.CtlType == ODT_MENU && GetObjectW(GetCurrentObject(b.dc, OBJ_FONT), sizeof f, &f)) {
                f.lfQuality = ANTIALIASED_QUALITY;
                SelectObject(b.dc, grey = CreateFontIndirectW(&f));
            }
            d.hDC = b.dc;
            LRESULT done = Old(t, w, msg, wp, (LPARAM)&d);
            if (grey) {
                SelectObject(b.dc, GetStockObject(SYSTEM_FONT));
                DeleteObject(grey);
            }
            b.End();
            return done;
        }
        case WM_NCPAINT: {
            if (t.kind == kMenu) {
                LRESULT done = Old(t, w, msg, wp, lp);
                HDC dc = GetWindowDC(w);
                MenuBorder(w, dc);
                ReleaseDC(w, dc);
                return done;
            }
            LRESULT done = Old(t, w, msg, wp, lp);
            PaintBorder(w);
            MenuBarLine(w);
            return done;
        }
        case WM_NCACTIVATE: {
            LRESULT done = Old(t, w, msg, wp, lp);
            MenuBarLine(w);
            return done;
        }
        case WM_DESTROY:                               // a list deletes its icons: not our copy
            if (t.kind == kRedraw && !_stricmp(ClassOf(w).c_str(), "SysListView32"))
                for (int i = 0; i < 2; i++)
                    if (auto list = (HIMAGELIST)Old(t, w, LVM_GETIMAGELIST, i, 0); list && OriginalList(list) != list)
                        Old(t, w, LVM_SETIMAGELIST, i, (LPARAM)OriginalList(list));
            break;
        case WM_PRINT: {
            LRESULT done = Old(t, w, msg, wp, lp);
            if (t.kind == kMenu) MenuBorder(w, (HDC)wp);
            return done;
        }
        // Some controls draw at once here, without WM_PAINT.
        case WM_SETTEXT: case WM_ENABLE: case WM_SETFOCUS: case WM_KILLFOCUS: case WM_LBUTTONDOWN: case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK: case WM_KEYDOWN: case WM_KEYUP: case WM_CAPTURECHANGED: case WM_UPDATEUISTATE:
        case BM_SETSTATE: case BM_SETCHECK: case BM_SETSTYLE: case CB_SETCURSEL:
        case CB_SHOWDROPDOWN: {
            if (t.kind != kRedraw) break;
            LRESULT done = Old(t, w, msg, wp, lp);
            if (g_windows.count(w)) InvalidateRect(w, nullptr, FALSE);
            return done;
        }
    }
    if (LRESULT done = 0; Icons(t, w, msg, wp, lp, &done)) return done;
    if (MenuBar(w, msg, lp)) return 0;
    return Old(t, w, msg, wp, lp);
}

static void TitleBar(HWND w) {
    static auto set = (decltype(&DwmSetWindowAttribute))GetProcAddress(LoadLibraryA("dwmapi.dll"), "DwmSetWindowAttribute");
    BOOL dark = !g_normal && g_theme.dark;
    if (set && FAILED(set(w, 20, &dark, sizeof dark))) set(w, 19, &dark, sizeof dark);   // 19: Windows 10 before 2004
}

// The controls keep their icons: with a theme the marked copies, without one Domino's.
static void SwapIcons(const Themed& t, HWND w) {
    if (t.kind != kRedraw) return;
    static const struct { const char* cls; UINT get, set; int first, last; } kLists[] = {
        {"ToolbarWindow32", TB_GETIMAGELIST, TB_SETIMAGELIST, 0, 0}, {"ToolbarWindow32", TB_GETHOTIMAGELIST, TB_SETHOTIMAGELIST, 0, 0},
        {"ToolbarWindow32", TB_GETDISABLEDIMAGELIST, TB_SETDISABLEDIMAGELIST, 0, 0}, {"SysListView32", LVM_GETIMAGELIST, LVM_SETIMAGELIST, 0, 2},
        {"SysTabControl32", TCM_GETIMAGELIST, TCM_SETIMAGELIST, 0, 0}, {"SysHeader32", HDM_GETIMAGELIST, HDM_SETIMAGELIST, 0, 1}};
    std::string cls = ClassOf(w);
    LRESULT done;
    for (auto& s : kLists)
        for (int i = s.first; i <= s.last && !_stricmp(cls.c_str(), s.cls); i++) {
            auto list = (HIMAGELIST)Old(t, w, s.get, i, 0);
            if (!list) continue;
            if (g_normal) Old(t, w, s.set, i, (LPARAM)(IsGreyedList(list) ? nullptr : OriginalList(list)));
            else if (!IsGreyedList(list) && OriginalList(list) == list) Icons(t, w, s.set, i, (LPARAM)list, &done);
        }
    bool button = !_stricmp(cls.c_str(), "Button");
    if (!button && _stricmp(cls.c_str(), "Static")) return;
    if (!button && (GetWindowLongPtrA(w, GWL_STYLE) & SS_TYPEMASK) != SS_ICON) return;
    auto icon = (HICON)Old(t, w, button ? BM_GETIMAGE : STM_GETIMAGE, IMAGE_ICON, 0);
    if (!icon) return;
    HICON other = nullptr;
    for (auto& i : g_icons)
        if (i.second == icon) other = i.first;         // Domino's icon for our copy
    if (!g_normal && !other) other = g_icons.count(icon) ? g_icons[icon] : MarkedIcon(icon);
    else if (!g_normal) return;
    if (other) Old(t, w, button ? BM_SETIMAGE : STM_SETIMAGE, IMAGE_ICON, (LPARAM)other);
}

// What Windows itself draws darker or in other colours.
static void Dress(Themed& t, HWND w) {
    static auto setTheme = (decltype(&SetWindowTheme))GetProcAddress(LoadLibraryA("uxtheme.dll"), "SetWindowTheme");
    bool dark = !g_normal && g_theme.dark && (t.kind == kTree || GetWindowLongPtrA(w, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL) ||
                                             strstr("ListBox ComboLBox SysListView32", ClassOf(w).c_str()));
    if (setTheme && dark != t.dark) setTheme(w, dark ? L"DarkMode_Explorer" : nullptr, nullptr);   // dark scroll bars
    t.dark = dark;
    if (t.kind == kTree) {
        Old(t, w, TVM_SETBKCOLOR, 0, g_normal ? t.back : (LPARAM)Mapped(COLOR_WINDOW));
        Old(t, w, TVM_SETTEXTCOLOR, 0, g_normal ? t.text : (LPARAM)Mapped(COLOR_WINDOWTEXT));
    }
    dark = !g_normal && g_theme.dark;
    if (GetWindowLongPtrA(w, GWL_STYLE) & WS_CHILD || dark == t.darkTitle) return;
    t.darkTitle = dark;
    TitleBar(w);
    if (!IsWindowVisible(w)) return;
    bool active = GetActiveWindow() == w;              // Windows only draws the title again when this changes
    DefWindowProcA(w, WM_NCACTIVATE, !active, 0);      // Domino itself would stop it while a dialog is open
    DefWindowProcA(w, WM_NCACTIVATE, active, 0);
}

static void AddTheme(HWND w) {
    Kind kind;
    if (g_windows.count(w) || !KindOf(w, &kind)) return;
    bool unicode = IsWindowUnicode(w) != 0;
    auto old = (WNDPROC)(unicode ? SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)&ThemedProc)
                                 : SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)&ThemedProc));
    if (!old) return;
    Themed& t = g_windows[w] = {old, unicode, kind, false, false, -1, -1};
    if (kind == kTree) t.back = Old(t, w, TVM_GETBKCOLOR, 0, 0), t.text = Old(t, w, TVM_GETTEXTCOLOR, 0, 0);
    if (!g_normal) Dress(t, w);
}

static LRESULT CALLBACK WindowMade(int code, WPARAM wp, LPARAM lp) {
    auto m = (CWPRETSTRUCT*)lp;
    if (code == HC_ACTION && m->message == WM_CREATE && m->lResult != -1) AddTheme(m->hwnd);
    return CallNextHookEx(g_hook, code, wp, lp);
}
