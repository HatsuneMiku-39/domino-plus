// Menus. Windows draws them in its own size. The bar gets a larger font; the items of an open menu are drawn here,
// and are Windows' again when the menu closes.
#pragma once
#include "../common/menu_items.h"

// -------------------------------------------------------------------------------- the menu bar --
static bool MenuBar(const Window& win, HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT* done);

// Most of Domino's menus are drawn by Domino itself.
static LRESULT MeasureDominos(const Window& win, HWND w, WPARAM wp, LPARAM lp) {
    auto m = (MEASUREITEMSTRUCT*)lp;
    LRESULT done = Pass(win, w, WM_MEASUREITEM, wp, lp);
    int mark = GetSystemMetrics(SM_CXMENUCHECK);       // Windows adds that
    m->itemWidth = Real(m->itemWidth + mark + 6) - mark;   // large letters can be a little wider than the enlarged small ones
    m->itemHeight = Real(m->itemHeight);
    return done;
}
// Its text was left out of the small picture.
static void WriteEntry(const DRAWITEMSTRUCT* d, const ItemPicture& p, const EntryLine& l) {
    HGDIOBJ old = SelectObject(d->hDC, MenuFont());
    SIZE size = TextSize(l.text);
    RECT r = {Real(l.r.left), Real(l.r.top), Real(l.r.right), Real(l.r.bottom)};
    if (l.format & DT_RIGHT) r.left = max(r.left, r.right - size.cx);
    else if (l.format & DT_CENTER) r.left = max(r.left, (r.left + r.right - size.cx) / 2), r.right = min(r.right, r.left + size.cx);
    else r.right = min(r.right, r.left + size.cx);
    if (l.format & DT_VCENTER) r.top = (r.top + r.bottom - size.cy) / 2;
    else if (l.format & DT_BOTTOM) r.top = r.bottom - size.cy;
    r.bottom = r.top + size.cy;
    OffsetRect(&r, d->rcItem.left, d->rcItem.top);
    // What is behind it, in the small picture.
    int x = max(0, min(p.w - 1, (int)l.r.left)), y = max(0, min(p.h - 1, (int)(l.r.top + l.r.bottom) / 2));
    COLORREF color = l.color, back = GetPixel(p.dc, x, y);
    MenuColors c;
    if (ThemeColors(&c)) color = d->itemState & (ODS_GRAYED | ODS_DISABLED) ? c.grey : c.text;
    MenuText(d->hDC, l.text.c_str(), r, (l.format & ~(DT_RIGHT | DT_CENTER | DT_BOTTOM | DT_VCENTER)) | DT_SINGLELINE, color, back == CLR_INVALID ? RGB(255, 255, 255) : back);
    SelectObject(d->hDC, old);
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
    std::vector<EntryLine> lines;
    t_entry = &lines;
    LRESULT done = Pass(win, w, WM_DRAWITEM, wp, (LPARAM)&normal);
    t_entry = nullptr;
    p.ShowAt(d->hDC, all);
    for (auto& l : lines) WriteEntry(d, p, l);
    FinishItem(d);
    return done;
}

// Inside of the plugin's window Domino has no title, and then Windows draws the menu bar the old way, without the
// messages for it. There its items are ours too: only pictures make the bar higher, and only owner-drawn ones are
// given something to draw on, so they are both.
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
        Item* i = OursAt(menu, n);                     // still ours when it was renamed
        if (i && text[0]) i->text = text;
        MENUITEMINFOW set = {sizeof set, MIIM_FTYPE | MIIM_DATA | MIIM_BITMAP};
        if (!GetMenuItemInfoW(menu, n, TRUE, &set) || (set.fType & (MFT_OWNERDRAW | MFT_BITMAP | MFT_SEPARATOR))) continue;
        if (!i) {
            g_open[menu].push_back(i = new Item);
            i->text = text;
            i->type = set.fType;
            i->data = set.dwItemData;
            i->bar = true;
        }
        set.fType |= MFT_OWNERDRAW;
        set.hbmpItem = HBMMENU_CALLBACK;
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
    Fill(d->hDC, r, themed ? lit ? c.barLit : c.bar : GetSysColor(lit && !t ? COLOR_MENUHILIGHT : COLOR_MENUBAR));
    if (t) {
        if (lit) DrawThemeBackground(t, d->hDC, MENU_BARITEM, d->itemState & ODS_SELECTED ? 3 : 2, &r, nullptr);
        CloseThemeData(t);
    }
    bool grey = (d->itemState & (ODS_GRAYED | ODS_DISABLED)) != 0;
    COLORREF dot, back = themed ? lit ? c.barLit : c.bar : RGB(255, 255, 255);
    if (DotOf(i.data, &dot)) r = DrawDot(d->hDC, r, i.text.c_str(), dot, themed ? back : GetPixel(d->hDC, r.left + 1, (r.top + r.bottom) / 2));
    MenuText(d->hDC, i.text.c_str(), r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | (d->itemState & ODS_NOACCEL ? DT_HIDEPREFIX : 0),
             themed ? grey ? c.barGrey : c.barText : GetSysColor(grey ? COLOR_GRAYTEXT : COLOR_MENUTEXT), back);
    SelectObject(d->hDC, old);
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

static bool DotAt(HMENU menu, int n, COLORREF* c) {
    MENUITEMINFOW i = {sizeof i, MIIM_DATA};
    return GetMenuItemInfoW(menu, n, TRUE, &i) && DotOf(i.dwItemData, c);
}

static bool MenuBar(const Window& win, HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT* done) {
    wchar_t text[256] = L"";
    COLORREF dot;
    if (msg == kMeasureBarItem) {
        *done = Pass(win, w, msg, wp, lp);
        auto s = (BarSize*)lp;
        GetMenuStringW(s->bar.menu, s->position, text, 256, MF_BYPOSITION);
        SIZE size = TextSize(text);
        s->size.itemWidth = size.cx + (DotAt(s->bar.menu, s->position, &dot) ? DotRoom(size.cy) : 0) + Real(14);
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
        if (DotAt(item->bar.menu, item->position, &dot)) r = DrawDot(dc, r, text, dot, GetPixel(dc, r.left + 1, (r.top + r.bottom) / 2));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(grey ? COLOR_GRAYTEXT : COLOR_MENUTEXT));
        DrawTextW(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | (state & ODS_NOACCEL ? DT_HIDEPREFIX : 0));
        *done = 0;
    }
    SelectObject(dc, old);
    return true;
}
