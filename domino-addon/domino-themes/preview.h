// The small Domino in the theme window. It knows which colour of the theme each pixel has.
#pragma once
#include "colors.h"
#include <vector>

class Preview {
public:
    Preview(int w, int h, HFONT font) : w_(w), h_(h), font_(font), dots_((size_t)w * h) { Draw(); }

    std::vector<Pixel> Colors(const Theme& t) const {
        std::vector<Pixel> out;
        out.reserve(dots_.size());
        for (const Dot& d : dots_) {
            Pixel under = t.*d.under;
            if (d.letters) {                           // smooth text: each colour channel has its own edge
                Pixel over = d.over ? t.*d.over : 0xFFFFFF, p = 0;
                for (int s = 0; s < 24; s += 8) p |= Mix(under >> s & 255, over >> s & 255, d.letters >> s & 255, 255) << s;
                under = p;
            }
            out.push_back(under);
        }
        return out;
    }

private:
    typedef Pixel Theme::*Color;
    struct Dot { Color under = &Theme::panel, over = nullptr; Pixel letters = 0; };   // over: null is white

    int X(int x) const { return x * w_ / 240; }        // the picture is 240 x 237 at 100 %
    int Y(int y) const { return y * h_ / 237; }

    void Fill(Color c, int x, int y, int w, int h) {
        for (int b = max(0, Y(y)); b < min(h_, max(Y(y) + 1, Y(y + h))); b++)
            for (int a = max(0, X(x)); a < min(w_, max(X(x) + 1, X(x + w))); a++) dots_[(size_t)b * w_ + a] = {c, nullptr, 0};
    }
    void Frame(Color c, int x, int y, int w, int h) {
        Across(c, x, y, w), Across(c, x, y + h - 1, w), Down(c, x, y, h), Down(c, x + w - 1, y, h);
    }
    void Across(Color c, int x, int y, int w) {        // lines stay thin
        if (Y(y) < h_) for (int a = X(x); a < min(w_, X(x + w)); a++) dots_[(size_t)Y(y) * w_ + a] = {c, nullptr, 0};
    }
    void Down(Color c, int x, int y, int h) {
        if (X(x) < w_) for (int b = Y(y); b < min(h_, Y(y + h)); b++) dots_[(size_t)b * w_ + X(x)] = {c, nullptr, 0};
    }

    void Text(Color c, const char* text, int x, int y, int w, int h) {   // in the middle of h
        RECT r = {0, 0, X(x + w) - X(x), Y(y + h) - Y(y)};
        BITMAPINFO bi = {};
        bi.bmiHeader = {sizeof bi.bmiHeader, r.right, -r.bottom, 1, 32};
        Pixel* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
        if (dc && b) {
            HGDIOBJ oldBitmap = SelectObject(dc, b), oldFont = SelectObject(dc, font_);
            SetTextColor(dc, 0xFFFFFF);
            SetBkMode(dc, TRANSPARENT);
            DrawTextA(dc, text, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            GdiFlush();
            for (int j = 0; j < r.bottom && Y(y) + j < h_; j++)
                for (int i = 0; i < r.right && X(x) + i < w_; i++)
                    if (Pixel p = bits[(size_t)j * r.right + i] & 0xFFFFFF) {
                        Dot& d = dots_[(size_t)(Y(y) + j) * w_ + X(x) + i];
                        d.over = c;
                        d.letters = p;
                    }
            SelectObject(dc, oldFont);
            SelectObject(dc, oldBitmap);
        }
        if (b) DeleteObject(b);
        if (dc) DeleteDC(dc);
    }

    void Draw() {
        const int left = 40, top = 58, row = 8, rows = 14, beat = 25, bottom = top + row * rows;
        // Menu bar and toolbar
        Text(&Theme::text, "File", 8, 1, 30, 16);
        Text(&Theme::text, "Edit", 38, 1, 30, 16);
        Text(&Theme::text, "View", 68, 1, 34, 16);
        Across(&Theme::panelLine, 0, 18, 240);
        Text(&Theme::text, "Tempo", 8, 22, 40, 18);
        Fill(&Theme::field, 48, 23, 50, 16);
        Frame(&Theme::panelLine, 48, 23, 50, 16);
        Text(&Theme::text, "120.00", 53, 23, 44, 16);
        Across(&Theme::panelLine, 0, 43, 240);
        // Bar numbers
        Fill(&Theme::ruler, 0, 44, 240, top - 44);
        // Piano roll, from B down
        auto black = [](int i) { int k = i % 12; return k == 1 || k == 3 || k == 5 || k == 8 || k == 10; };
        Fill(&Theme::background, left, top, 240 - left, rows * row);
        Fill(&Theme::whiteKeys, 0, top, left, rows * row);
        for (int i = 0; i < rows; i++) {
            if (black(i)) Fill(&Theme::rows, left, top + i * row, 240 - left, row);
            if (black(i)) Fill(&Theme::blackKeys, 0, top + i * row, 25, row);
            else if (i && !black(i - 1)) Across(&Theme::panelLine, 0, top + i * row, left);
            Across(&Theme::rowLine, left, top + i * row, 240 - left);
        }
        for (int i = 0; i * beat < 240 - left; i++) Down(i % 4 ? &Theme::grid : &Theme::barLine, left + i * beat, top, rows * row);
        Text(&Theme::rulerText, "1", left + 3, 44, 20, top - 44);
        Text(&Theme::rulerText, "2", left + 4 * beat + 3, 44, 20, top - 44);
        const struct { int row, at, length; bool selected; } notes[] = {
            {9, 0, 24, false}, {7, 25, 24, false}, {6, 50, 48, false}, {11, 0, 98, false}, {8, 100, 24, true}, {9, 125, 48, true}, {12, 100, 90, false}};
        for (auto& n : notes) Fill(n.selected ? &Theme::selectedNote : &Theme::notes, left + n.at + 1, top + n.row * row + 1, n.length, row - 1);
        Fill(&Theme::playLine, left + 87, 44, 2, bottom - 44);
        // A list
        Across(&Theme::panelLine, 0, bottom, 240);
        Fill(&Theme::field, 8, bottom + 7, 224, 54);
        Frame(&Theme::panelLine, 8, bottom + 7, 224, 54);
        Text(&Theme::text, "Lead", 14, bottom + 8, 100, 17);
        Fill(&Theme::selection, 9, bottom + 25, 222, 17);
        Text(nullptr, "Chords", 14, bottom + 25, 100, 17);
        Text(&Theme::text, "Bass", 14, bottom + 42, 100, 17);
        // An open menu
        Fill(&Theme::menu, 150, 19, 84, 58);
        Frame(&Theme::panelLine, 150, 19, 84, 58);
        Text(&Theme::menuText, "New...", 160, 21, 70, 18);
        Text(&Theme::menuText, "Open...", 160, 39, 70, 18);
        Text(&Theme::menuText, "Exit", 160, 57, 70, 18);
        Frame(&Theme::panelLine, 0, 0, 240, 237);
    }

    int w_, h_;
    HFONT font_;
    std::vector<Dot> dots_;
};
