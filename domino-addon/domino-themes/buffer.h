// Draw in Domino's normal colours into a picture in memory, then show it in the theme's colours.
#pragma once
#include "colors.h"
#include <vector>

static int g_themeNumber = 0;                          // +1 for every change of these:
static Theme g_theme;                                  // Domino's own views
static bool g_normal = true;                           // no theme chosen: Domino draws as always
static Theme g_controls;                               // the same for controls: white is Field
static Theme g_titles;                                 // and for titles: white letters on grey
static Theme g_tabs;                                   // and for tabs, where Domino mixes white and grey dots
static Theme g_menus, g_menuLit;                       // for the entries of an open menu, g_menuLit: under the mouse
static thread_local bool t_asAlways = false;           // Domino draws something that no theme changes
static bool Coloring() { return !g_normal && !t_asAlways; }

static const Pixel kUntouched = 0x7B31C5E9;            // nothing was drawn on this pixel
static const Pixel kDone = 0xFE000000;                 // this pixel has its final colour. Icons get this mark too: icons.h

static bool Done(Pixel p) { return p >> 24 == 0xFE || p >> 24 == 0xFD; }

static void MapPixels(const Theme& theme, Pixel* p, size_t n) {
    struct Entry { Pixel from, to; };
    static thread_local const Theme* before = nullptr;
    static thread_local int number = -1;
    static thread_local Entry cache[4096];
    if (before != &theme || number != g_themeNumber) {
        for (auto& e : cache) e = {0xFFFFFFFF, 0};
        before = &theme;
        number = g_themeNumber;
    }
    Pixel last = 0xFFFFFFFF, lastTo = 0;
    for (size_t i = 0; i < n; i++) {
        if (Done(p[i])) continue;
        Pixel c = p[i] & 0xFFFFFF;
        if (c != last) {
            Entry& e = cache[(c * 2654435761u) >> 20];
            if (e.from != c) e = {c, MapPixel(theme, c)};
            last = c;
            lastTo = e.to;
        }
        p[i] = lastTo;
    }
}

// The parts that are filled with a colour. Letters and lines are never 3 x 3.
static std::vector<char> Filled(const Pixel* p, int stride, int w, int h, bool (*is)(Pixel)) {
    std::vector<char> filled((size_t)w * h);
    for (int y = 0; y + 3 <= h; y++)
        for (int x = 0; x + 3 <= w; x++) {
            if (!is(p[(size_t)y * stride + x]) || !is(p[(size_t)(y + 2) * stride + x + 2])) continue;
            bool all = true;
            for (int i = 0; i < 9 && all; i++) all = is(p[(size_t)(y + i / 3) * stride + x + i % 3]);
            for (int i = 0; i < 9 && all; i++) filled[(size_t)(y + i / 3) * w + x + i % 3] = 1;
        }
    return filled;
}

static bool Highlight(Pixel p) { return (p & 0xFFFFFF) == ToColor(GetSysColor(COLOR_HIGHLIGHT)); }

static bool OnScreen(HDC dc) {                         // not a picture in memory
    static HMODULE size = GetModuleHandleA("Domino Size.dll");   // it uses pictures for windows
    static auto window = size ? (bool (*)(HDC))GetProcAddress(size, "DominoSizeWindowDC") : nullptr;
    return GetObjectType(dc) == OBJ_DC || (window && window(dc));
}
static bool Recolored(HDC dc) { return Coloring() && OnScreen(dc); }

class Buffer {
public:
    HDC dc = nullptr;
    const Theme* theme = &g_theme;
    bool onlyText = false;                             // no colours in it: smooth text gets exact edges

    bool Begin(HDC target, const RECT& area) {
        r_ = area;
        w_ = area.right - area.left;
        h_ = area.bottom - area.top;
        if (w_ <= 0 || h_ <= 0) return false;
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = w_;
        bi.bmiHeader.biHeight = -h_;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(target);
        bitmap_ = CreateDIBSection(target, &bi, DIB_RGB_COLORS, (void**)&bits_, nullptr, 0);
        if (!dc || !bitmap_) {
            Free();
            return false;
        }
        target_ = target;
        old_ = SelectObject(dc, bitmap_);
        SelectObject(dc, GetCurrentObject(target, OBJ_FONT));
        SetWindowOrgEx(dc, r_.left, r_.top, nullptr);
        SetBrushOrgEx(dc, -r_.left, -r_.top, nullptr);
        for (size_t i = 0, n = (size_t)w_ * h_; i < n; i++) bits_[i] = kUntouched;
        return true;
    }

    // Pixels of an area, to give them their final colours (| kDone).
    template <class F> void Area(RECT r, F change) {
        if (!IntersectRect(&r, &r, &r_)) return;
        GdiFlush();
        change(bits_ + (size_t)(r.top - r_.top) * w_ + (r.left - r_.left), w_, r.right - r.left, r.bottom - r.top);
    }

    void End() {
        if (!dc) return;
        GdiFlush();
        size_t n = (size_t)w_ * h_, untouched = 0;
        if (theme != &g_titles) Lines();
        if (theme == &g_controls) HighlightText();
        if (onlyText)
            for (size_t i = 0; i < n; i++) {
                Pixel p = bits_[i];
                if (p == kUntouched || Done(p)) continue;
                bits_[i] = (g_theme.grey[p & 255] & 0xFF) | (g_theme.grey[p >> 8 & 255] & 0xFF00) | (g_theme.grey[p >> 16 & 255] & 0xFF0000) | kDone;
            }
        for (size_t i = 0; i < n; i++) untouched += bits_[i] == kUntouched;
        SetWindowOrgEx(dc, 0, 0, nullptr);
        if (!untouched) {
            MapPixels(*theme, bits_, n);
            BitBlt(target_, r_.left, r_.top, w_, h_, dc, 0, 0, SRCCOPY);
        } else if (untouched < n) {                    // keep what the window shows there
            for (int y = 0; y < h_; y++) {
                Pixel* row = bits_ + (size_t)y * w_;
                for (int x = 0; x < w_;) {
                    int from = x;
                    bool skip = row[x] == kUntouched;
                    while (x < w_ && (row[x] == kUntouched) == skip) x++;
                    if (skip) continue;
                    MapPixels(*theme, row + from, x - from);
                    GdiFlush();
                    BitBlt(target_, r_.left + from, r_.top + y, x - from, 1, dc, from, y, SRCCOPY);
                }
            }
        }
        Free();
    }

    ~Buffer() { Free(); }

private:
    // White letters on Windows' highlight stay white.
    void HighlightText() {
        std::vector<char> filled = Filled(bits_, w_, w_, h_, Highlight);
        RECT all = {w_, h_, 0, 0};
        for (int y = 0; y < h_; y++)
            for (int x = 0; x < w_; x++)
                if (filled[(size_t)y * w_ + x]) all = {min(all.left, (LONG)x), min(all.top, (LONG)y), max(all.right, (LONG)x + 1), max(all.bottom, (LONG)y + 1)};
        for (int y = all.top; y < all.bottom; y++)
            for (int x = all.left; x < all.right; x++) {
                Pixel& p = bits_[(size_t)y * w_ + x];
                if ((p & 0xFFFFFF) == 0xFFFFFF) p = 0xFFFFFF | kDone;
            }
    }
    // Domino's grey is used for lines on the toolbars and for greyed-out text. Lines get PanelLine.
    void Lines() {
        const Pixel line = g_theme.panelLine | kDone;
        auto grey = [&](int x, int y) { return (bits_[(size_t)y * w_ + x] & 0xFFFFFF) == kLineGrey * 0x10101 || bits_[(size_t)y * w_ + x] == line; };
        for (int y = 0; y < h_; y++)
            for (int x = 0; x < w_; x++) {
                if (!grey(x, y)) continue;
                int a = x, b = y;
                while (a < w_ && grey(a, y)) a++;
                while (b < h_ && b < y + 12 && grey(x, b)) b++;
                if (a - x >= 8) for (int i = x; i < a; i++) bits_[(size_t)y * w_ + i] = line;
                if (b - y >= 12) for (int i = y; i < b; i++) bits_[(size_t)i * w_ + x] = line;
            }
    }
    void Free() {
        if (dc) {
            if (old_) SelectObject(dc, old_);
            DeleteDC(dc);
        }
        if (bitmap_) DeleteObject(bitmap_);
        dc = nullptr;
        bitmap_ = nullptr;
    }
    HDC target_ = nullptr;
    HGDIOBJ old_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    Pixel* bits_ = nullptr;
    RECT r_ = {};
    int w_ = 0, h_ = 0;
};
