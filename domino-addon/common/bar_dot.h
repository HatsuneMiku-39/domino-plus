// The dot in Domino's menu bar that shows how the connection to FL Studio is. Domino Link puts its colour into the
// entry's data, for the add-ons that draw the menu bar themselves. Else Windows draws it, as the entry's picture.
#pragma once

static const ULONG_PTR kDotMark = 0xD07ull << 32;
static bool DotOf(ULONG_PTR data, COLORREF* c) {
    *c = (COLORREF)(data & 0xFFFFFF);
    return data >> 32 == kDotMark >> 32;
}
static int DotSize(int textHeight) { return max(5, textHeight / 2) | 1; }
static int DotRoom(int textHeight) { return DotSize(textHeight) * 3 / 2 + 1; }   // with the gap to the text

// In a window without a title bar, Windows hands over the wrong surface for lighting up an entry: the one below the
// menu bar. This puts the window's own into "d" while it lives.
struct BarSurface {
    DRAWITEMSTRUCT* d;
    HDC given, own = nullptr;
    HWND w;
    explicit BarSurface(DRAWITEMSTRUCT* item) : d(item), given(item->hDC), w(WindowFromDC(item->hDC)) {
        POINT p;
        RECT r;
        if (w && GetDCOrgEx(given, &p) && GetWindowRect(w, &r) && (p.x != r.left || p.y != r.top)) own = GetWindowDC(w);
        if (own) d->hDC = own;
    }
    ~BarSurface() {
        d->hDC = given;
        if (own) ReleaseDC(w, own);
    }
};

static int DotPart(int size, int x, int y) {           // how much of this pixel it covers, 0 to 255
    int in = 0;
    for (int i = 0; i < 64; i++) {
        double dx = x + (i % 8 + 0.5) / 8 - size / 2.0, dy = y + (i / 8 + 0.5) / 8 - size / 2.0;
        in += dx * dx + dy * dy <= size * size / 4.0;
    }
    return in * 255 / 64;
}

// Draws it in the entry's area and returns where the text goes. The DC has the text's font.
static RECT DrawDot(HDC dc, const RECT& r, const wchar_t* text, COLORREF c, COLORREF back) {
    RECT t = {};
    DrawTextW(dc, text, -1, &t, DT_CALCRECT | DT_SINGLELINE);
    int size = DotSize(t.bottom), room = DotRoom(t.bottom), left = (r.left + r.right - room - t.right) / 2, top = (r.top + r.bottom - size + 1) / 2;
    auto mix = [](int a, int b, int part) { return a + (b - a) * part / 255; };
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            if (int part = DotPart(size, x, y))
                SetPixelV(dc, left + x, top + y, RGB(mix(GetRValue(back), GetRValue(c), part), mix(GetGValue(back), GetGValue(c), part), mix(GetBValue(back), GetBValue(c), part)));
    return {left + room, r.top, left + room + t.right, r.bottom};
}
