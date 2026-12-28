// What Domino.exe itself draws on the screen.
#pragma once

static decltype(&BeginPaint) g_beginPaint;
static decltype(&EndPaint) g_endPaint;
static decltype(&BitBlt) g_bitBlt;
static decltype(&CreateDIBSection) g_createDIBSection;
static decltype(&StretchBlt) g_stretchBlt;
static decltype(&PatBlt) g_patBlt;
static decltype(&FillRect) g_fillRect;
static decltype(&DrawEdge) g_drawEdge;
static decltype(&DrawIconEx) g_drawIconEx;
static decltype(&ImageList_Draw) g_imageListDraw;
static decltype(&ImageList_GetIcon) g_imageListGetIcon;
static decltype(&DrawStateA) g_drawState;
static decltype(&DrawThemeBackground) g_drawThemeBackground;
static decltype(&SetBkColor) g_setBkColor;
static decltype(&SetTextColor) g_setTextColor;

static std::string ClassOf(HWND w);
struct Painting {
    const PAINTSTRUCT* ps;
    Buffer buffer;
    Painting* before;
};
static thread_local Painting* t_painting = nullptr;

static HDC WINAPI OurBeginPaint(HWND w, LPPAINTSTRUCT ps) {
    HDC dc = g_beginPaint(w, ps);
    if (!dc || !Recolored(dc)) return dc;
    auto p = new Painting{ps, {}, t_painting};
    if (!p->buffer.Begin(dc, ps->rcPaint)) {
        delete p;
        return dc;
    }
    t_painting = p;
    return p->buffer.dc;
}

static BOOL WINAPI OurEndPaint(HWND w, const PAINTSTRUCT* ps) {
    for (Painting** p = &t_painting; *p; p = &(*p)->before) {
        if ((*p)->ps != ps) continue;
        Painting* done = *p;
        *p = done->before;
        done->buffer.End();
        delete done;
        break;
    }
    return g_endPaint(w, ps);
}

// The piano keys. Domino makes a picture of all keys from System\Piano_<size>.png, 100 wide and one octave high.
static SRWLOCK g_keysLock = SRWLOCK_INIT;
static std::set<HGDIOBJ> g_keys;
static std::map<HGDIOBJ, bool> g_grids;                // Domino's pictures, true: seen with a grid (g_keysLock)

static HBITMAP WINAPI OurCreateDIBSection(HDC dc, const BITMAPINFO* bi, UINT usage, void** bits, HANDLE section, DWORD offset) {
    HBITMAP b = g_createDIBSection(dc, bi, usage, bits, section, offset);
    AcquireSRWLockExclusive(&g_keysLock);
    g_grids.erase(b);
    g_keys.erase(b);                                   // the number of a deleted picture is used again
    ReleaseSRWLockExclusive(&g_keysLock);
    return b;
}

static void FindKeys(HDC to, HDC from) {
    BITMAP m = {}, t = {};
    if (!GetObjectA(GetCurrentObject(from, OBJ_BITMAP), sizeof m, &m) || m.bmWidth != 100 || m.bmHeight % 12) return;
    if (!GetObjectA(GetCurrentObject(to, OBJ_BITMAP), sizeof t, &t) || t.bmWidth != 100) return;
    int size = m.bmHeight / 12;
    if (size != 4 && size != 6 && size != 8 && size != 10 && size != 12 && size != 16) return;
    AcquireSRWLockExclusive(&g_keysLock);
    g_keys.insert(GetCurrentObject(to, OBJ_BITMAP));
    ReleaseSRWLockExclusive(&g_keysLock);
}

static bool IsKeys(HDC from) {
    AcquireSRWLockShared(&g_keysLock);
    bool yes = g_keys.count(GetCurrentObject(from, OBJ_BITMAP)) != 0;
    ReleaseSRWLockShared(&g_keysLock);
    return yes;
}

static void Special(Buffer& b, HDC from, RECT r) {
    BITMAP m = {};
    HGDIOBJ picture = GetCurrentObject(from, OBJ_BITMAP);
    if (!GetObjectA(picture, sizeof m, &m) || m.bmBitsPixel != 8) return;
    if (IsKeys(from)) return b.Area(r, RecolorKeys);
    if (m.bmHeight == 24 && m.bmWidth >= 100) return b.Area(r, RecolorMonitor);
    if (m.bmHeight == 23) return b.Area(r, RecolorTitle);
    if (m.bmHeight < 40) return;                       // the time, the function keys
    b.Area(r, [&](Pixel* p, int stride, int w, int h) {
        AcquireSRWLockExclusive(&g_keysLock);
        bool& known = g_grids[picture];
        int lines = 0;
        for (int y = 0; y < h && !known; y++)
            for (int x = 0; x < w && !known; x++) known = (p[(size_t)y * stride + x] & 0xFFFFFF) == 0xAFAFAF && ++lines > 40;
        bool grid = known;
        ReleaseSRWLockExclusive(&g_keysLock);
        RecolorView(p, stride, w, h, grid);
    });
}

static bool KeepsMarks(HDC dc) {                       // a picture that is recoloured later
    BITMAP m = {};
    return Coloring() && !OnScreen(dc) && GetObjectA(GetCurrentObject(dc, OBJ_BITMAP), sizeof m, &m) && m.bmBitsPixel == 32;
}

// Windows drops the marks when it leaves out the transparent pixels, so that is done here.
static bool DrawMarked(HIMAGELIST list, int i, HDC dc, int x, int y) {
    int w, h;
    if (!list || !Lists() || !Lists()->size(list, &w, &h)) return false;
    BITMAPINFO bi = {};
    bi.bmiHeader = {sizeof bi.bmiHeader, w, -h, 1, 32};
    Pixel* p = nullptr;
    HDC from = CreateCompatibleDC(dc);
    HBITMAP picture = g_createDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&p, nullptr, 0);
    bool ok = from && picture;
    if (ok) {
        HGDIOBJ old = SelectObject(from, picture);
        ok = g_imageListDraw(list, i, from, 0, 0, ILD_NORMAL) != FALSE;
        GdiFlush();
        for (int n = 0; n < w * h && ok;) {
            int first = n, end = (n / w + 1) * w;
            bool icon = Done(p[n]);
            while (n < end && Done(p[n]) == icon) n++;
            if (icon) g_bitBlt(dc, x + first % w, y + first / w, n - first, 1, from, first % w, first / w, SRCCOPY);
        }
        SelectObject(from, old);
    }
    if (picture) DeleteObject(picture);
    if (from) DeleteDC(from);
    return ok;
}

static BOOL WINAPI OurImageListDraw(HIMAGELIST list, int i, HDC dc, int x, int y, UINT style) {
    if (KeepsMarks(dc) && DrawMarked(MarkedList(list), i, dc, x, y)) return TRUE;
    return g_imageListDraw(list, i, dc, x, y, style);
}

// In menus and on some buttons Domino takes an icon out of its list and draws it with DrawState.
static thread_local struct { HICON icon; HIMAGELIST list; int i; } t_taken;

static HICON WINAPI OurImageListGetIcon(HIMAGELIST list, int i, UINT flags) {
    HICON icon = g_imageListGetIcon(list, i, flags);
    t_taken = {icon, list, i};
    return icon;
}

static BOOL WINAPI OurDrawState(HDC dc, HBRUSH brush, DRAWSTATEPROC f, LPARAM what, WPARAM wp, int x, int y, int w, int h, UINT flags) {
    if ((flags & 15) == DST_ICON && what && (HICON)what == t_taken.icon && KeepsMarks(dc)) {
        HIMAGELIST list = MarkedList(t_taken.list);
        if (flags & DSS_DISABLED) list = GreyedList(t_taken.list);
        if (DrawMarked(list, t_taken.i, dc, x, y)) return TRUE;
    }
    return g_drawState(dc, brush, f, what, wp, x, y, w, h, flags);
}

static BOOL WINAPI OurDrawIconEx(HDC dc, int x, int y, HICON icon, int w, int h, UINT step, HBRUSH brush, UINT flags) {
    return g_drawIconEx(dc, x, y, !Coloring() || OnScreen(dc) ? icon : MarkedIcon(icon), w, h, step, brush, flags);
}

// Drawn outside of WM_PAINT, straight to the window.
static BOOL WINAPI OurBitBlt(HDC to, int x, int y, int w, int h, HDC from, int fx, int fy, DWORD rop) {
    if (rop == SRCCOPY && Recolored(to) && from && !OnScreen(from)) {
        RECT r = {x, y, x + w, y + h}, clip;
        if (GetClipBox(to, &clip) == NULLREGION || !IntersectRect(&r, &r, &clip)) return TRUE;
        Buffer b;
        if (b.Begin(to, r)) {
            BOOL ok = g_bitBlt(b.dc, x, y, w, h, from, fx, fy, rop);
            Special(b, from, r);
            b.End();
            return ok;
        }
    } else if (rop == SRCCOPY && from) {
        Painting* p = t_painting;
        while (p && p->buffer.dc != to) p = p->before;
        BOOL ok = g_bitBlt(to, x, y, w, h, from, fx, fy, rop);
        if (p) Special(p->buffer, from, {x, y, x + w, y + h});
        else FindKeys(to, from);
        return ok;
    }
    return g_bitBlt(to, x, y, w, h, from, fx, fy, rop);
}

static BOOL WINAPI OurStretchBlt(HDC to, int x, int y, int w, int h, HDC from, int fx, int fy, int fw, int fh, DWORD rop) {
    if (rop == SRCCOPY && w > 0 && h > 0 && Recolored(to) && from && !OnScreen(from)) {
        Buffer b;
        if (b.Begin(to, {x, y, x + w, y + h})) {
            SetStretchBltMode(b.dc, GetStretchBltMode(to));
            BOOL ok = g_stretchBlt(b.dc, x, y, w, h, from, fx, fy, fw, fh, rop);
            b.End();
            return ok;
        }
    }
    return g_stretchBlt(to, x, y, w, h, from, fx, fy, fw, fh, rop);
}

static BOOL WINAPI OurPatBlt(HDC dc, int x, int y, int w, int h, DWORD rop) {
    if (rop == PATCOPY && w > 0 && h > 0 && Recolored(dc)) {
        Buffer b;
        if (b.Begin(dc, {x, y, x + w, y + h})) {
            HGDIOBJ old = SelectObject(b.dc, GetCurrentObject(dc, OBJ_BRUSH));
            BOOL ok = g_patBlt(b.dc, x, y, w, h, rop);
            SelectObject(b.dc, old);
            b.End();
            return ok;
        }
    }
    return g_patBlt(dc, x, y, w, h, rop);
}

static int WINAPI OurFillRect(HDC dc, const RECT* r, HBRUSH brush) {
    if (r && Recolored(dc)) {
        Buffer b;
        if (b.Begin(dc, *r)) {
            int ok = g_fillRect(b.dc, r, brush);
            b.End();
            return ok;
        }
    }
    return g_fillRect(dc, r, brush);
}

static COLORREF WINAPI OurSetBkColor(HDC dc, COLORREF c) {
    return g_setBkColor(dc, c != CLR_INVALID && !(c >> 24) && Recolored(dc) ? MapColor(g_theme, c) : c);
}
static COLORREF WINAPI OurSetTextColor(HDC dc, COLORREF c) {
    return g_setTextColor(dc, c != CLR_INVALID && !(c >> 24) && Recolored(dc) ? MapColor(g_theme, c) : c);
}

static HRESULT WINAPI OurDrawThemeBackground(HTHEME t, HDC dc, int part, int state, const RECT* r, const RECT* clip) {
    if (r && Recolored(dc)) {
        Buffer b;
        if (b.Begin(dc, *r)) {
            HRESULT ok = g_drawThemeBackground(t, b.dc, part, state, r, clip);
            b.End();
            return ok;
        }
    }
    return g_drawThemeBackground(t, dc, part, state, r, clip);
}

static BOOL WINAPI OurDrawEdge(HDC dc, RECT* r, UINT edge, UINT flags) {
    if (r && Recolored(dc)) {
        Buffer b;
        if (b.Begin(dc, *r)) {
            BOOL ok = g_drawEdge(b.dc, r, edge, flags);
            b.End();
            return ok;
        }
    }
    return g_drawEdge(dc, r, edge, flags);
}

template <class F> static void Hook(const char* dll, const char* name, F& real, F ours) {
    void** slot = ImportSlot(dll, name);
    if (!slot) {
        Log("themes: Domino.exe doesn't use %s", name);
        return;
    }
    real = (F)*slot;
    PatchImport(dll, name, (void*)ours);
}

static void HookPainting() {
    Hook("USER32.dll", "BeginPaint", g_beginPaint, &OurBeginPaint);
    Hook("USER32.dll", "EndPaint", g_endPaint, &OurEndPaint);
    Hook("USER32.dll", "FillRect", g_fillRect, &OurFillRect);
    Hook("USER32.dll", "DrawEdge", g_drawEdge, &OurDrawEdge);
    Hook("USER32.dll", "DrawIconEx", g_drawIconEx, &OurDrawIconEx);
    Hook("COMCTL32.dll", "ImageList_Draw", g_imageListDraw, &OurImageListDraw);
    Hook("COMCTL32.dll", "ImageList_GetIcon", g_imageListGetIcon, &OurImageListGetIcon);
    Hook("USER32.dll", "DrawStateA", g_drawState, &OurDrawState);
    Hook("UxTheme.dll", "DrawThemeBackground", g_drawThemeBackground, &OurDrawThemeBackground);
    Hook("GDI32.dll", "CreateDIBSection", g_createDIBSection, &OurCreateDIBSection);
    Hook("GDI32.dll", "BitBlt", g_bitBlt, &OurBitBlt);
    Hook("GDI32.dll", "StretchBlt", g_stretchBlt, &OurStretchBlt);
    Hook("GDI32.dll", "PatBlt", g_patBlt, &OurPatBlt);
    Hook("GDI32.dll", "SetBkColor", g_setBkColor, &OurSetBkColor);
    Hook("GDI32.dll", "SetTextColor", g_setTextColor, &OurSetTextColor);
}
