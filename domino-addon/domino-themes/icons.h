// Icons keep their colours: they are drawn from a copy whose pixels carry the mark kDone in their transparency.
#pragma once

struct ImageLists {                                    // of the comctl32.dll that Domino uses
    decltype(&ImageList_Create) create;
    decltype(&ImageList_Add) add;
    decltype(&ImageList_DrawEx) draw;
    decltype(&ImageList_GetImageCount) count;
    decltype(&ImageList_GetIconSize) size;
    decltype(&ImageList_GetImageInfo) info;
    decltype(&ImageList_Remove) remove;
};

static const ImageLists* Lists() {
    static ImageLists l;
    static bool ok = [] {
        void** slot = ImportSlot("COMCTL32.dll", "ImageList_GetImageCount");
        HMODULE m = nullptr;
        if (!slot || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)*slot, &m)) return false;
        l.create = (decltype(l.create))GetProcAddress(m, "ImageList_Create");
        l.add = (decltype(l.add))GetProcAddress(m, "ImageList_Add");
        l.draw = (decltype(l.draw))GetProcAddress(m, "ImageList_DrawEx");
        l.count = (decltype(l.count))GetProcAddress(m, "ImageList_GetImageCount");
        l.size = (decltype(l.size))GetProcAddress(m, "ImageList_GetIconSize");
        l.info = (decltype(l.info))GetProcAddress(m, "ImageList_GetImageInfo");
        l.remove = (decltype(l.remove))GetProcAddress(m, "ImageList_Remove");
        return l.info && l.remove && l.create && l.add && l.draw && l.count && l.size;
    }();
    return ok ? &l : nullptr;
}

// Draws something of w x h on black and on white; the difference tells how transparent each pixel is.
template <class F> static HBITMAP Marked(int w, int h, F draw) {
    BITMAPINFO bi = {};
    bi.bmiHeader = {sizeof bi.bmiHeader, w, -h, 1, 32};
    Pixel *black, *white;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP a = CreateDIBSection(dc, &bi, 0, (void**)&black, nullptr, 0), b = CreateDIBSection(dc, &bi, 0, (void**)&white, nullptr, 0);
    if (a && b) {
        for (int i = 0; i < w * h; i++) black[i] = 0, white[i] = 0xFFFFFF;
        HGDIOBJ old = SelectObject(dc, a);
        draw(dc);
        SelectObject(dc, b);
        draw(dc);
        SelectObject(dc, old);
        GdiFlush();
        for (int i = 0; i < w * h; i++) {
            int through = (int)(white[i] >> 8 & 255) - (int)(black[i] >> 8 & 255);   // 255: nothing drawn
            black[i] = through >= 128 ? 0 : (black[i] & 0xFFFFFF) | kDone;
        }
    }
    if (b) DeleteObject(b);
    DeleteDC(dc);
    return a;
}

// Like Windows does it: one grey, and nothing where the icon is light.
static void GreyOut(HBITMAP picture) {
    DIBSECTION d;
    if (!GetObjectA(picture, sizeof d, &d)) return;
    auto p = (Pixel*)d.dsBm.bmBits;
    for (int i = 0; i < d.dsBm.bmWidth * d.dsBm.bmHeight; i++)
        if (p[i]) p[i] = Brightness(p[i] & 0xFFFFFF) >= 200 ? 0 : Mix(g_theme.panel, g_theme.text, 2, 5) | kDone;
}

struct Copy { HIMAGELIST list, greyed; int count; HBITMAP picture; };   // greyed: for buttons that are off
static std::map<HIMAGELIST, Copy> g_lists;

static HIMAGELIST MarkedList(HIMAGELIST from) {        // Domino may add icons to its list later: then call this again
    const ImageLists* l = Lists();
    if (!from || !l) return from;
    for (auto& c : g_lists)
        if (c.second.list == from) return from;
    int n = l->count(from), w, h;
    IMAGEINFO info = {};
    if (n > 0) l->info(from, 0, &info);
    if (!l->size(from, &w, &h)) return from;
    Copy& copy = g_lists[from];
    if (!copy.list) copy.list = l->create(w, h, ILC_COLOR32, n, 1);
    if (!copy.greyed) copy.greyed = l->create(w, h, ILC_COLOR32, n, 1);
    if (!copy.list || !copy.greyed) return from;
    if (copy.count == n && copy.picture == info.hbmImage) return copy.list;
    l->remove(copy.list, -1);
    l->remove(copy.greyed, -1);
    for (int i = 0; i < n; i++) {
        HBITMAP b = Marked(w, h, [&](HDC dc) { l->draw(from, i, dc, 0, 0, 0, 0, CLR_NONE, CLR_NONE, ILD_TRANSPARENT); });
        l->add(copy.list, b, nullptr);
        GreyOut(b);
        l->add(copy.greyed, b, nullptr);
        DeleteObject(b);
    }
    copy.count = n;
    copy.picture = info.hbmImage;
    return copy.list;
}

static HIMAGELIST GreyedList(HIMAGELIST from) {        // after MarkedList
    auto it = g_lists.find(from);
    return it == g_lists.end() ? nullptr : it->second.greyed;
}

static HIMAGELIST OriginalList(HIMAGELIST copy) {
    for (auto& c : g_lists)
        if (c.second.list == copy) return c.first;
    return copy;
}

static HICON MarkedIcon(HICON from) {
    static std::map<HICON, HICON> icons;
    ICONINFO info;
    BITMAP m;
    if (!from || !GetIconInfo(from, &info)) return from;
    GetObjectA(info.hbmMask, sizeof m, &m);
    int w = m.bmWidth, h = info.hbmColor ? m.bmHeight : m.bmHeight / 2;
    if (info.hbmColor) DeleteObject(info.hbmColor);
    info.hbmColor = Marked(w, h, [&](HDC dc) { DrawIconEx(dc, 0, 0, from, w, h, 0, nullptr, DI_NORMAL); });
    HICON& icon = icons[from];
    if (icon) DestroyIcon(icon);
    icon = CreateIconIndirect(&info);
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    return icon ? icon : from;
}
