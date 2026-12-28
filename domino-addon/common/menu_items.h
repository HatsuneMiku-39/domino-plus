// The entries of an open menu, drawn by us: for a theme's colours and for a larger Domino. They are Windows' again when
// the menu closes. Before this file: Real(n), RealDown(n) and g_percent for the size, ThemeColors(&c) for the colours.
#pragma once
#include <map>
#include <string>
#include <vector>

// What Windows sends while it draws a menu bar. Not documented, but the same since Windows Vista.
struct BarMenu { HMENU menu; HDC dc; DWORD flags; };
struct BarItem { DRAWITEMSTRUCT draw; BarMenu bar; int position; };
struct BarSize { MEASUREITEMSTRUCT size; BarMenu bar; int position; };
static const UINT kDrawBar = 0x91, kDrawBarItem = 0x92, kMeasureBarItem = 0x94;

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

static MenuColors NormalMenus() {                      // like Windows' own
    COLORREF text = GetSysColor(COLOR_MENUTEXT), grey = GetSysColor(COLOR_GRAYTEXT), bar = GetSysColor(COLOR_MENUBAR);
    return {RGB(242, 242, 242), text, RGB(145, 201, 247), grey, RGB(215, 215, 215), bar, text, RGB(145, 201, 247), grey};
}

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
    MenuColors c = NormalMenus();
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

// After Domino drew one: Windows would draw a small black arrow over it.
static void FinishItem(const DRAWITEMSTRUCT* d) {
    RECT all = d->rcItem;
    auto menu = (HMENU)d->hwndItem;
    bool sub = false;
    for (int n = GetMenuItemCount(menu) - 1; n >= 0 && !sub; n--) {
        HMENU s = GetSubMenu(menu, n);
        sub = s && (UINT)(UINT_PTR)s == d->itemID;
    }
    if (sub) {
        MenuColors c = NormalMenus();
        ThemeColors(&c);
        DrawArrow(d->hDC, all.right, (all.top + all.bottom) / 2, c.text);
    }
    ExcludeClipRect(d->hDC, all.left, all.top, all.right, all.bottom);
}

static Item* OursAt(HMENU menu, int n) {
    MENUITEMINFOW i = {sizeof i, MIIM_DATA};
    return GetMenuItemInfoW(menu, n, TRUE, &i) && i.dwItemData ? Known(i.dwItemData) : nullptr;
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
