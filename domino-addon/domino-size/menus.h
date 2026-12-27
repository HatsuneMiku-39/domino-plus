// Menus. Windows draws them in its own size. The bar gets a larger font; the items of an open menu are drawn here,
// and are Windows' again when the menu closes.
#pragma once
#include <string>

struct MenuColors { COLORREF back, text, lit, grey, line, bar; };   // of "Domino Themes.dll"
static bool ThemeColors(MenuColors* c) {
    static HMODULE m = GetModuleHandleA("Domino Themes.dll");
    static auto get = m ? (bool (*)(MenuColors*))GetProcAddress(m, "DominoThemesMenu") : nullptr;
    return get && get(c);
}

static HFONT MenuFont() {
    static HFONT font = [] {
        NONCLIENTMETRICSW n = {sizeof n};
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof n, &n, 0);
        n.lfMenuFont.lfHeight = MulDiv(n.lfMenuFont.lfHeight, g_percent, 100);
        n.lfMenuFont.lfWidth = 0;
        return CreateFontIndirectW(&n.lfMenuFont);
    }();
    return font;
}
static SIZE TextSize(const std::wstring& s) {
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, MenuFont());
    RECT r = {};
    DrawTextW(dc, s.c_str(), -1, &r, DT_CALCRECT | DT_SINGLELINE);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    return {r.right, r.bottom};
}
static void Fill(HDC dc, const RECT& r, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

// -------------------------------------------------------------------------------- the menu bar --
// What Windows sends for it. Not documented, but the same since Windows Vista.
struct BarMenu { HMENU menu; HDC dc; DWORD flags; };
struct BarItem { DRAWITEMSTRUCT draw; BarMenu bar; int position; };
struct BarSize { MEASUREITEMSTRUCT size; BarMenu bar; int position; };
static const UINT kDrawBarItem = 0x92, kMeasureBarItem = 0x94;

static bool MenuBar(const Window& win, HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT* done);

// ------------------------------------------------------------------------------- an open menu --
struct Item {
    std::wstring text, keys;                           // "Save", "Ctrl+S"
    UINT type = 0, state = 0;
    HMENU sub = nullptr;
    HBITMAP picture = nullptr, checked = nullptr, unchecked = nullptr;
    ULONG_PTR data = 0;
    bool bar = false;                                  // of the menu bar
};
static std::map<HMENU, std::vector<Item*>> g_open;     // [position], nullptr: not ours

static Item* Known(ULONG_PTR data) {
    for (auto& m : g_open)
        for (Item* i : m.second) if (i && (ULONG_PTR)i == data) return i;
    return nullptr;
}

static void MenuCloses(HMENU menu) {
    auto it = g_open.find(menu);
    if (it == g_open.end()) return;
    for (size_t n = 0; n < it->second.size(); n++) {
        Item* i = it->second[n];
        MENUITEMINFOW info = {sizeof info, MIIM_DATA | MIIM_FTYPE};
        if (i && GetMenuItemInfoW(menu, (UINT)n, TRUE, &info) && info.dwItemData == (ULONG_PTR)i) {
            info.fType &= ~MFT_OWNERDRAW;
            info.dwItemData = i->data;
            SetMenuItemInfoW(menu, (UINT)n, TRUE, &info);
        }
        delete i;
    }
    g_open.erase(it);
}

static void MenuOpens(HMENU menu) {
    MenuCloses(menu);
    int count = GetMenuItemCount(menu);
    if (count <= 0) return;
    auto& items = g_open[menu];
    for (int n = 0; n < count; n++) {
        wchar_t text[512] = L"";
        MENUITEMINFOW info = {sizeof info, MIIM_FTYPE | MIIM_STATE | MIIM_SUBMENU | MIIM_DATA | MIIM_BITMAP | MIIM_CHECKMARKS | MIIM_STRING};
        info.dwTypeData = text;
        info.cch = 512;
        if (!GetMenuItemInfoW(menu, n, TRUE, &info) || (info.fType & (MFT_OWNERDRAW | MFT_BITMAP))) {
            items.push_back(nullptr);
            continue;
        }
        auto i = new Item;
        i->text = text;
        size_t tab = i->text.find(L'\t');
        if (tab != std::wstring::npos) i->keys = i->text.substr(tab + 1), i->text.resize(tab);
        i->type = info.fType;
        i->state = info.fState;
        i->sub = info.hSubMenu;
        i->picture = (INT_PTR)info.hbmpItem > 11 ? info.hbmpItem : nullptr;
        i->checked = info.hbmpChecked;
        i->unchecked = info.hbmpUnchecked;
        i->data = info.dwItemData;
        items.push_back(i);
        MENUITEMINFOW set = {sizeof set, MIIM_FTYPE | MIIM_DATA};
        set.fType = info.fType | MFT_OWNERDRAW;
        set.dwItemData = (ULONG_PTR)i;
        SetMenuItemInfoW(menu, n, TRUE, &set);
    }
}

static const int kLeft = 32, kRight = 20, kGap = 24;   // before the text, after it, and between text and keys

static void MeasureItem(MEASUREITEMSTRUCT* m, const Item& i) {
    if (i.bar) {
        m->itemWidth = max(0, TextSize(i.text).cx + Real(14) - GetSystemMetrics(SM_CXMENUCHECK));
        m->itemHeight = Real(max(19, GetSystemMetrics(SM_CYMENU) - 1));
        return;
    }
    if (i.type & MFT_SEPARATOR) {
        m->itemWidth = 0;
        m->itemHeight = Real(7);
        return;
    }
    SIZE text = TextSize(i.text), keys = i.keys.empty() ? SIZE{0, 0} : TextSize(i.keys);
    m->itemWidth = max(0, Real(kLeft + kRight) + text.cx + (keys.cx ? Real(kGap) + keys.cx : 0) - GetSystemMetrics(SM_CXMENUCHECK));   // Windows adds that
    m->itemHeight = max((int)text.cy + Real(6), Real(22));
}

static void DrawMark(HDC dc, const RECT& r, bool round, COLORREF c) {
    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, s = Real(1);
    HGDIOBJ brush = SelectObject(dc, GetStockObject(DC_BRUSH)), pen = SelectObject(dc, CreatePen(PS_SOLID, round ? 1 : max(1, s), c));
    SetDCBrushColor(dc, c);
    if (round) Ellipse(dc, cx - 3 * s, cy - 3 * s, cx + 3 * s + 1, cy + 3 * s + 1);
    else {
        POINT p[] = {{cx - 4 * s, cy}, {cx - s, cy + 3 * s}, {cx + 5 * s, cy - 4 * s}};
        Polyline(dc, p, 3);
    }
    DeleteObject(SelectObject(dc, pen));
    SelectObject(dc, brush);
}

static void DrawArrow(HDC dc, int right, int middle, COLORREF color) {   // to a submenu
    int x = right - Real(12), y = middle, s = Real(1);
    HGDIOBJ pen = SelectObject(dc, CreatePen(PS_SOLID, max(1, RealDown(1)), color));
    POINT p[] = {{x, y - 4 * s}, {x + 4 * s, y}, {x, y + 4 * s}};
    Polyline(dc, p, 3);
    DeleteObject(SelectObject(dc, pen));
}

static void DrawItem(DRAWITEMSTRUCT* d, const Item& i) {
    RECT all = d->rcItem;
    int w = all.right - all.left, h = all.bottom - all.top;
    HDC dc = CreateCompatibleDC(d->hDC);
    HBITMAP picture = CreateCompatibleBitmap(d->hDC, w, h);
    HGDIOBJ old = SelectObject(dc, picture), oldFont = SelectObject(dc, MenuFont());
    RECT r = {0, 0, w, h};
    MenuColors c = {RGB(242, 242, 242), GetSysColor(COLOR_MENUTEXT), RGB(145, 201, 247), GetSysColor(COLOR_GRAYTEXT), RGB(215, 215, 215), 0};
    ThemeColors(&c);
    bool grey = (d->itemState & (ODS_GRAYED | ODS_DISABLED)) != 0, lit = (d->itemState & ODS_SELECTED) && !grey;
    Fill(dc, r, c.back);
    if (i.type & MFT_SEPARATOR) {
        Fill(dc, {Real(kLeft) - Real(4), h / 2, w - Real(4), h / 2 + max(1, RealDown(1))}, c.line);
    } else {
        if (d->itemState & ODS_SELECTED) {
            RECT a = {Real(2), 0, w - Real(2), h};
            if (lit) Fill(dc, a, c.lit);
        }
        COLORREF color = grey ? c.grey : c.text;
        RECT mark = {Real(4), 0, Real(26), h};
        HBITMAP b = i.picture ? i.picture : (d->itemState & ODS_CHECKED) ? i.checked : i.unchecked;
        BITMAP m;
        if (b && GetObjectW(b, sizeof m, &m)) {
            HDC from = CreateCompatibleDC(dc);
            HGDIOBJ was = SelectObject(from, b);
            int bw = Real(m.bmWidth), bh = Real(abs(m.bmHeight)), x = (mark.left + mark.right - bw) / 2, y = (h - bh) / 2;
            SetStretchBltMode(dc, HALFTONE);
            if (m.bmBitsPixel == 32) GdiAlphaBlend(dc, x, y, bw, bh, from, 0, 0, m.bmWidth, abs(m.bmHeight), {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA});
            else StretchBlt(dc, x, y, bw, bh, from, 0, 0, m.bmWidth, abs(m.bmHeight), SRCCOPY);
            SelectObject(from, was);
            DeleteDC(from);
        } else if (d->itemState & ODS_CHECKED) DrawMark(dc, mark, (i.type & MFT_RADIOCHECK) != 0, color);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        RECT t = {Real(kLeft), 0, w - Real(kRight), h};
        DrawTextW(dc, i.text.c_str(), -1, &t, DT_SINGLELINE | DT_VCENTER | (d->itemState & ODS_NOACCEL ? DT_HIDEPREFIX : 0));
        if (!i.keys.empty()) DrawTextW(dc, i.keys.c_str(), -1, &t, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
        if (i.sub) DrawArrow(dc, w, h / 2, color);
    }
    BitBlt(d->hDC, all.left, all.top, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldFont);
    SelectObject(dc, old);
    DeleteObject(picture);
    DeleteDC(dc);
    ExcludeClipRect(d->hDC, all.left, all.top, all.right, all.bottom);   // Windows would draw its own small arrow over it
}

// Most of Domino's menus are drawn by Domino itself.
static LRESULT MeasureDominos(const Window& win, HWND w, WPARAM wp, LPARAM lp) {
    auto m = (MEASUREITEMSTRUCT*)lp;
    LRESULT done = Pass(win, w, WM_MEASUREITEM, wp, lp);
    int mark = GetSystemMetrics(SM_CXMENUCHECK);       // Windows adds that
    m->itemWidth = Real(m->itemWidth + mark) - mark;
    m->itemHeight = Real(m->itemHeight);
    return done;
}
static LRESULT DrawDominos(const Window& win, HWND w, WPARAM wp, LPARAM lp) {
    auto d = (DRAWITEMSTRUCT*)lp;
    RECT all = d->rcItem;
    ItemPicture p(w, NormalUp(all.right - all.left), NormalUp(all.bottom - all.top));
    if (!p.dc) return FALSE;
    SelectObject(p.dc, GetCurrentObject(d->hDC, OBJ_FONT));
    SetTextColor(p.dc, GetTextColor(d->hDC));
    SetBkColor(p.dc, GetBkColor(d->hDC));
    DRAWITEMSTRUCT normal = *d;
    normal.hDC = p.dc;
    normal.rcItem = {0, 0, p.w, p.h};
    LRESULT done = Pass(win, w, WM_DRAWITEM, wp, (LPARAM)&normal);
    p.ShowAt(d->hDC, all);
    auto menu = (HMENU)d->hwndItem;
    bool sub = false;
    for (int n = GetMenuItemCount(menu) - 1; n >= 0 && !sub; n--) {
        HMENU s = GetSubMenu(menu, n);
        sub = s && (UINT)(UINT_PTR)s == d->itemID;
    }
    if (sub) {
        MenuColors c = {0, GetSysColor(COLOR_MENUTEXT), 0, 0, 0, 0};
        ThemeColors(&c);
        DrawArrow(d->hDC, all.right, (all.top + all.bottom) / 2, c.text);
    }
    ExcludeClipRect(d->hDC, all.left, all.top, all.right, all.bottom);
    return done;
}

// Inside of the plugin's window Domino has no title, and then Windows draws the menu bar the old way, without the
// messages for it. There its items are ours too.
static Item* OursAt(HMENU menu, int n) {
    MENUITEMINFOW i = {sizeof i, MIIM_DATA};
    return GetMenuItemInfoW(menu, n, TRUE, &i) && i.dwItemData ? Known(i.dwItemData) : nullptr;
}
static void CheckBar(HWND w) {
    HMENU menu = IsPart(w) || (GetWindowLongPtrA(w, GWL_STYLE) & WS_CHILD) ? nullptr : GetMenu(w);
    if (!menu) return;
    bool inPlugin = (GetWindowLongPtrA(w, GWL_STYLE) & WS_CAPTION) != WS_CAPTION;
    int count = GetMenuItemCount(menu);
    MENUINFO info = {sizeof info, MIM_BACKGROUND};
    if (!inPlugin) {
        auto it = g_open.find(menu);
        if (it == g_open.end()) return;
        for (int n = 0; n < count; n++) {
            Item* i = OursAt(menu, n);
            if (!i) continue;
            MENUITEMINFOW set = {sizeof set, MIIM_STATE | MIIM_ID | MIIM_SUBMENU};
            if (!GetMenuItemInfoW(menu, n, TRUE, &set)) continue;
            set.fMask |= MIIM_FTYPE | MIIM_DATA | MIIM_STRING;
            set.fType = i->type;
            set.dwItemData = i->data;
            set.dwTypeData = (LPWSTR)i->text.c_str();
            RemoveMenu(menu, n, MF_BYPOSITION);        // Windows only measures new items again
            InsertMenuItemW(menu, n, TRUE, &set);
        }
        for (Item* i : it->second) delete i;
        g_open.erase(it);
        SetMenuInfo(menu, &info);
        return;
    }
    for (int n = 0; n < count; n++) {
        wchar_t text[256] = L"";
        GetMenuStringW(menu, n, text, 256, MF_BYPOSITION);
        if (Item* i = OursAt(menu, n)) {
            if (text[0]) i->text = text;
            continue;
        }
        MENUITEMINFOW set = {sizeof set, MIIM_FTYPE | MIIM_DATA};
        if (!GetMenuItemInfoW(menu, n, TRUE, &set) || (set.fType & (MFT_OWNERDRAW | MFT_BITMAP | MFT_SEPARATOR))) continue;
        auto i = new Item;
        i->text = text;
        i->type = set.fType;
        i->data = set.dwItemData;
        i->bar = true;
        g_open[menu].push_back(i);
        set.fType |= MFT_OWNERDRAW;
        set.dwItemData = (ULONG_PTR)i;
        SetMenuItemInfoW(menu, n, TRUE, &set);
    }
    static HBRUSH brush = nullptr;
    static COLORREF color = 0;
    MenuColors c;
    COLORREF now = ThemeColors(&c) ? c.bar : GetSysColor(COLOR_MENUBAR);
    MENUINFO has = {sizeof has, MIM_BACKGROUND};
    if (brush && color == now && GetMenuInfo(menu, &has) && has.hbrBack == brush) return;
    HBRUSH old = brush;
    info.hbrBack = brush = CreateSolidBrush(color = now);
    SetMenuInfo(menu, &info);
    if (old) DeleteObject(old);
}
static void DrawInPlugin(HWND w, DRAWITEMSTRUCT* d, const Item& i) {
    MenuColors c;
    bool themed = ThemeColors(&c), lit = (d->itemState & (ODS_HOTLIGHT | ODS_SELECTED)) != 0;
    RECT r = d->rcItem;
    HGDIOBJ old = SelectObject(d->hDC, MenuFont());
    HTHEME t = themed ? nullptr : ThemeOf(w, L"Menu");
    Fill(d->hDC, r, themed ? lit ? c.lit : c.bar : GetSysColor(lit && !t ? COLOR_MENUHILIGHT : COLOR_MENUBAR));
    if (t) {
        if (lit) DrawThemeBackground(t, d->hDC, MENU_BARITEM, d->itemState & ODS_SELECTED ? 3 : 2, &r, nullptr);
        CloseThemeData(t);
    }
    SetBkMode(d->hDC, TRANSPARENT);
    bool grey = (d->itemState & (ODS_GRAYED | ODS_DISABLED)) != 0;
    SetTextColor(d->hDC, themed ? grey ? c.grey : c.text : GetSysColor(grey ? COLOR_GRAYTEXT : COLOR_MENUTEXT));
    DrawTextW(d->hDC, i.text.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | (d->itemState & ODS_NOACCEL ? DT_HIDEPREFIX : 0));
    SelectObject(d->hDC, old);
}

static LRESULT LetterInMenu(wchar_t letter, HMENU menu) {   // the underlined letter of an item
    if (g_open.find(menu) == g_open.end()) return 0;
    std::vector<Item*> items;
    for (int n = 0; n < GetMenuItemCount(menu); n++) items.push_back(OursAt(menu, n));
    int found = -1, count = 0, now = -1;
    letter = (wchar_t)(ULONG_PTR)CharLowerW((LPWSTR)(ULONG_PTR)letter);
    for (int n = 0; n < (int)items.size(); n++) if (GetMenuState(menu, n, MF_BYPOSITION) & MF_HILITE) now = n;
    for (int k = 1; k <= (int)items.size(); k++) {
        int n = (now + k + (int)items.size()) % (int)items.size();
        if (!items[n]) continue;
        const std::wstring& s = items[n]->text;
        for (size_t p = 0; p + 1 < s.size(); p++) {
            if (s[p] != L'&') continue;
            if (s[p + 1] == L'&') { p++; continue; }
            if ((wchar_t)(ULONG_PTR)CharLowerW((LPWSTR)(ULONG_PTR)s[p + 1]) == letter && !count++) found = n;
            break;
        }
    }
    return count ? MAKELRESULT(found, count == 1 ? MNC_EXECUTE : MNC_SELECT) : 0;
}

static bool MenuMessage(const Window& win, HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT* done) {
    switch (msg) {
        case WM_NCCALCSIZE: case WM_STYLECHANGED:
            CheckBar(w);
            return false;
        case WM_INITMENUPOPUP:
            *done = Pass(win, w, msg, wp, lp);         // Domino sets its items up first
            if (!HIWORD(lp)) MenuOpens((HMENU)wp);
            return true;
        case WM_UNINITMENUPOPUP:
            MenuCloses((HMENU)wp);
            return false;
        case WM_MEASUREITEM: {
            auto m = (MEASUREITEMSTRUCT*)lp;
            Item* i = m->CtlType == ODT_MENU ? Known(m->itemData) : nullptr;
            if (!i && m->CtlType == ODT_MENU) return *done = MeasureDominos(win, w, wp, lp), true;
            if (!i) return false;
            MeasureItem(m, *i);
            return *done = TRUE, true;
        }
        case WM_DRAWITEM: {
            auto d = (DRAWITEMSTRUCT*)lp;
            Item* i = d->CtlType == ODT_MENU ? Known(d->itemData) : nullptr;
            if (!i && d->CtlType == ODT_MENU) return *done = DrawDominos(win, w, wp, lp), true;
            if (!i) return false;
            i->bar ? DrawInPlugin(w, d, *i) : DrawItem(d, *i);
            return *done = TRUE, true;
        }
        case WM_MENUCHAR:
            *done = LetterInMenu((wchar_t)LOWORD(wp), (HMENU)lp);
            return *done != 0;
        case kMeasureBarItem: case kDrawBarItem:
            return MenuBar(win, w, msg, wp, lp, done);
    }
    return false;
}

static bool MenuBar(const Window& win, HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT* done) {
    wchar_t text[256] = L"";
    if (msg == kMeasureBarItem) {
        *done = Pass(win, w, msg, wp, lp);
        auto s = (BarSize*)lp;
        GetMenuStringW(s->bar.menu, s->position, text, 256, MF_BYPOSITION);
        s->size.itemWidth = TextSize(text).cx + Real(14);
        s->size.itemHeight = Real(max(19, GetSystemMetrics(SM_CYMENU) - 1));
        return true;
    }
    auto item = (BarItem*)lp;
    HDC dc = item->bar.dc;
    HGDIOBJ old = SelectObject(dc, MenuFont());
    MenuColors c;
    if (ThemeColors(&c)) *done = Pass(win, w, msg, wp, lp);   // the theme draws it with this font
    else {
        GetMenuStringW(item->bar.menu, item->position, text, 256, MF_BYPOSITION);
        UINT state = item->draw.itemState;
        bool lit = (state & (ODS_HOTLIGHT | ODS_SELECTED)) != 0, grey = (state & (ODS_GRAYED | ODS_DISABLED | ODS_INACTIVE)) != 0;
        RECT r = item->draw.rcItem;
        HTHEME t = ThemeOf(w, L"Menu");
        if (t) {
            DrawThemeBackground(t, dc, MENU_BARBACKGROUND, 1, &r, nullptr);
            DrawThemeBackground(t, dc, MENU_BARITEM, state & ODS_SELECTED ? 3 : lit ? 2 : 1, &r, nullptr);
            CloseThemeData(t);
        } else FillRect(dc, &r, GetSysColorBrush(lit ? COLOR_MENUHILIGHT : COLOR_MENUBAR));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(grey ? COLOR_GRAYTEXT : COLOR_MENUTEXT));
        DrawTextW(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | (state & ODS_NOACCEL ? DT_HIDEPREFIX : 0));
        *done = 0;
    }
    SelectObject(dc, old);
    return true;
}
