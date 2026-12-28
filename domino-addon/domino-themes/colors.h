// A theme: which colours the parts of Domino get. Domino itself keeps drawing in its normal colours.
//
// Only what has no colour of its own changes: white, grey and black become the theme's Background, Panel and Text.
// Colours (notes, bars, marks) stay as they are, and so do Domino's icons and piano keys.
// "Normal" is a theme too: with it nothing is recoloured, and a theme made from it starts with Domino's own colours.
#pragma once
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef DWORD Pixel;                                   // 0x00RRGGBB, as in a bitmap

struct Theme {
    Pixel text, background, panel, field, panelLine, rows, rowLine, grid, barLine, ruler, rulerText, playLine, notes, selectedNote,
        selection, whiteKeys, blackKeys, menu, menuText;
    bool colorMenus;                                   // false: both menu colours are the normal ones, menus look like Windows' own
    bool dark;
    Pixel grey[256];                                   // what a grey becomes
};

// The names in a theme file and in the theme window.
struct Part { const char* key; const char* label; Pixel Theme::*color; };
static const Part kParts[] = {
    {"Text", "Text", &Theme::text},
    {"Panel", "Toolbars and windows", &Theme::panel},
    {"PanelLine", "Lines on them", &Theme::panelLine},
    {"Field", "Fields and lists", &Theme::field},
    {"Selection", "Selection", &Theme::selection},
    {"Background", "Piano roll", &Theme::background},
    {"Rows", "Black key rows", &Theme::rows},
    {"RowLine", "Lines between keys", &Theme::rowLine},
    {"Grid", "Grid", &Theme::grid},
    {"BarLine", "Bar lines", &Theme::barLine},
    {"Ruler", "Bar numbers: background", &Theme::ruler},
    {"RulerText", "Bar numbers and markers", &Theme::rulerText},
    {"PlayLine", "Play line", &Theme::playLine},
    {"Notes", "Notes", &Theme::notes},
    {"SelectedNote", "Selected notes", &Theme::selectedNote},
    {"WhiteKeys", "White keys", &Theme::whiteKeys},
    {"BlackKeys", "Black keys", &Theme::blackKeys},
    {"Menu", "Menus", &Theme::menu},
    {"MenuText", "Text in menus", &Theme::menuText}};

static const Pixel kNoteBlue = 0x3D80DF;               // Domino's loudest note
static const Pixel kPanelGrey = 0xF0, kLineGrey = 0xA0;   // Domino's toolbars, and lines and greyed-out text on them

static COLORREF ToColor(Pixel p) { return RGB(p >> 16 & 255, p >> 8 & 255, p & 255); }
static int Brightness(Pixel p) { return (int)((p >> 16 & 255) * 77 + (p >> 8 & 255) * 150 + (p & 255) * 29) >> 8; }

static Pixel Mix(Pixel a, Pixel b, int part, int all) {   // part = 0: a, part = all: b
    Pixel out = 0;
    for (int s = 0; s < 24; s += 8) {
        int x = a >> s & 255, y = b >> s & 255;
        out |= (Pixel)(x + (y - x) * part / all) << s;
    }
    return out;
}

static bool ReadColor(const char* file, const char* key, Pixel* color) {   // "1E1E1E" or "#1E1E1E"
    char s[32], *end;
    GetPrivateProfileStringA("Theme", key, "", s, sizeof s, file);
    const char* p = s[0] == '#' ? s + 1 : s;
    unsigned long v = strtoul(p, &end, 16);
    if (end - p != 6 || *end) return false;
    *color = v;
    return true;
}

static Theme NormalTheme() {
    Theme t = {};
    t.panel = t.ruler = t.menu = 0xF0F0F0;
    t.panelLine = 0xA0A0A0;
    t.field = t.background = t.whiteKeys = 0xFFFFFF;
    t.rows = 0xEDF3FE;
    t.rowLine = 0xBAD2F2;
    t.grid = 0xAFAFAF;
    t.barLine = 0x000080;
    t.playLine = 0xC80000;
    t.selection = t.notes = kNoteBlue;                 // the rest is black
    return t;
}

static void CheckMenus(Theme& t) {                     // after a change of its menu colours
    Theme n = NormalTheme();
    t.colorMenus = t.menu != n.menu || t.menuText != n.menuText;
}

static void Greys(Theme& t, Pixel white) {             // white: what Domino's white becomes
    for (int y = 0; y < 256; y++)
        t.grey[y] = y >= (int)kPanelGrey ? Mix(t.panel, white, y - kPanelGrey, 255 - kPanelGrey) : Mix(t.text, t.panel, y, kPanelGrey);
}

static bool ReadTheme(const char* file, Theme* theme) {   // only Text and Background are needed
    Theme t = {};
    if (!ReadColor(file, "Text", &t.text) || !ReadColor(file, "Background", &t.background)) return false;
    auto read = [&](const char* key, Pixel* color, Pixel otherwise) { if (!ReadColor(file, key, color)) *color = otherwise; };
    read("Panel", &t.panel, Mix(t.background, t.text, 1, 8));
    read("Field", &t.field, Mix(t.panel, t.text, 1, 8));
    read("PanelLine", &t.panelLine, Mix(t.panel, t.background, 1, 2));
    read("Rows", &t.rows, Mix(t.background, t.text, 1, 24));
    read("RowLine", &t.rowLine, Mix(t.background, t.text, 1, 14));
    read("Grid", &t.grid, Mix(t.background, t.text, 1, 7));
    read("BarLine", &t.barLine, Mix(t.background, t.text, 1, 2));
    read("Ruler", &t.ruler, t.panel);
    read("RulerText", &t.rulerText, t.text);
    read("PlayLine", &t.playLine, 0xFF4D4D);
    read("Notes", &t.notes, kNoteBlue);
    read("WhiteKeys", &t.whiteKeys, 0xFFFFFF);
    read("BlackKeys", &t.blackKeys, 0x000000);
    read("Selection", &t.selection, 0x2F6DB5);
    read("SelectedNote", &t.selectedNote, 0xFFA940);
    read("Menu", &t.menu, t.panel);
    read("MenuText", &t.menuText, t.text);
    CheckMenus(t);
    t.dark = Brightness(t.background) < Brightness(t.text);
    Greys(t, t.background);
    *theme = t;
    return true;
}

static int Colorfulness(Pixel p) {
    int r = p >> 16 & 255, g = p >> 8 & 255, b = p & 255;
    return max(r, max(g, b)) - min(r, min(g, b));
}

static Pixel MapPixel(const Theme& t, Pixel p) {
    const int kGrey = 80, kColor = 150;                // below: a tinted grey, above: a real colour
    p &= 0xFFFFFF;
    int y = Brightness(p), c = Colorfulness(p);
    Pixel tinted = 0;
    for (int s = 0; s < 24; s += 8) {
        int v = (int)(t.grey[y] >> s & 255) + ((int)(p >> s & 255) - y) * (c > 0);
        tinted |= (Pixel)(v < 0 ? 0 : v > 255 ? 255 : v) << s;
    }
    return c <= kGrey ? tinted : c >= kColor ? p : Mix(tinted, p, c - kGrey, kColor - kGrey);
}

static COLORREF MapColor(const Theme& t, COLORREF c) { return ToColor(MapPixel(t, ToColor(c))); }   // swapping red and blue twice
