// Domino's big views (piano roll, graphs, event list, track list, track monitor) are pictures with few, fixed colours.
// So each part can get exactly the theme's colour for it.
#pragma once

static bool Selected(Pixel p) { return !(p & 0xE0E0E0) || (p & 0xFFFFFF) == kNoteBlue; }   // Domino's selection: black or blue

static Pixel KeyColor(Pixel c) {                       // black to white, with Domino's shading; a pressed key keeps its colour
    c &= 0xFFFFFF;
    return Colorfulness(c) >= 40 ? c : Mix(g_theme.blackKeys, g_theme.whiteKeys, Brightness(c), 255);
}

static void RecolorKeys(Pixel* p, int stride, int w, int h) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) p[(size_t)y * stride + x] = KeyColor(p[(size_t)y * stride + x]) | kDone;
}

// The title of a Preferences page: white letters on a grey that only changes from left to right.
static void RecolorTitle(Pixel* p, int stride, int w, int h) {
    for (int x = 0; x < w; x++) {
        Pixel back = p[x] & 0xFFFFFF, to = Mix(g_theme.background, g_theme.panel, x, w);
        for (int y = 0; y < h; y++) {
            Pixel& q = p[(size_t)y * stride + x];
            q = ((q & 0xFFFFFF) == back ? to : g_theme.text) | kDone;
        }
    }
}

// A quiet note is Domino's note blue mixed with white.
static bool NoteColor(Pixel c, Pixel* out) {
    int part = (255 - (int)(c >> 16)) * 255 / (255 - (kNoteBlue >> 16));
    if (part < 70 || part > 255) return false;
    Pixel same = Mix(0xFFFFFF, kNoteBlue, part, 255);
    if (abs((int)(same >> 8 & 255) - (int)(c >> 8 & 255)) > 4 || abs((int)(same & 255) - (int)(c & 255)) > 4) return false;
    *out = Mix(0xFFFFFF, g_theme.notes, part, 255);
    return true;
}

static Pixel Chosen(Pixel Theme::*part, Pixel c) {     // Domino's own shades, unless the theme has another colour there
    static const Theme normal = NormalTheme();
    return g_theme.*part == normal.*part ? c : g_theme.*part;
}

static Pixel Fixed(Pixel c, bool grid) {
    switch (c) {
        case 0xFFFFFF: return g_theme.background;
        case 0xEDF3FE: return g_theme.rows;
        case 0xBAD2F2: return g_theme.rowLine;
        case 0xAFAFAF: case 0xC3C3C3: case 0xCDCDCD: case 0xCCCCCC: return Chosen(&Theme::grid, c);
        case 0x000080: return g_theme.barLine;
        case 0xC80000: case 0xFFFF7F: return grid ? Chosen(&Theme::playLine, c) : c;   // stopped; on a bar line
        case 0x000000: return grid ? Chosen(&Theme::barLine, c) : g_theme.text;
    }
    Pixel note;
    if (grid && NoteColor(c, &note)) return note;
    return Colorfulness(c) >= 40 ? c : MapPixel(g_theme, c);
}

// While playing, Domino inverts the colours under the play line. In the graphs there is mostly white: a black line.
static std::vector<char> PlayLines(const Pixel* p, int stride, int w, int h) {
    std::vector<char> line(w), black(w);
    for (int x = 0; x < w; x++) {
        int rows = 0, blacks = 0;
        for (int y = 0; y < h; y++) {
            Pixel c = p[(size_t)y * stride + x] & 0xFFFFFF;
            rows += c == (0xEDF3FE ^ 0xFFFFFF) || c == (0xBAD2F2 ^ 0xFFFFFF) || c == (0x000080 ^ 0xFFFFFF);
            blacks += Brightness(c) <= 0x50 && Colorfulness(c) < 0x20;             // also on a grid line
        }
        line[x] = rows >= 2;
        black[x] = h >= 24 && blacks > h * 3 / 4;
    }
    for (int x = 0, end; x < w; x = end) {
        for (end = x + 1; end < w && black[end] == black[x]; end++) {}
        if (black[x] && end - x <= 3) std::fill(line.begin() + x, line.begin() + end, (char)1);   // wider: a selection
    }
    return line;
}

static void RecolorView(Pixel* p, int stride, int w, int h, bool grid) {
    std::vector<char> filled = Filled(p, stride, w, h, Selected);
    std::vector<char> play = grid ? PlayLines(p, stride, w, h) : std::vector<char>(w);
    Pixel from = kUntouched, to = 0;
    for (int y = 0; y < h; y++) {
        Pixel* row = p + (size_t)y * stride;
        const char* fill = &filled[(size_t)y * w];
        bool ruler = false;                            // the row with the bar numbers
        for (int x = 0; x < w && !ruler && grid; x++) ruler = (row[x] & 0xFFFFFF) == 0xF0F0F0 || (row[x] & 0xFFFFFF) == 0x0F0F0F;
        bool blue = false;                             // a selected track; its name may begin at the very left
        for (int x = 0; x < w && !blue && !grid; x++) blue = fill[x] && (row[x] & 0xFFFFFF) == kNoteBlue;
        Pixel back = blue ? kNoteBlue : kUntouched;     // the selection this row is in: white text on it stays white
        for (int x = 0; x < w;) {
            Pixel c = row[x] & 0xFFFFFF;
            int end = x + 1;
            if (play[x]) {
                row[x++] = g_theme.playLine | kDone;
                continue;
            }
            while (end < w && (row[end] & 0xFFFFFF) == c && fill[end] == fill[x] && !play[end]) end++;
            Pixel out;
            if (fill[x]) {
                back = grid && c == kNoteBlue ? kUntouched : grid ? c : c | 0x1000000;   // (black, but not 0)
                out = grid && c == kNoteBlue ? g_theme.notes : grid && !c ? g_theme.selectedNote : Chosen(&Theme::selection, c);   // on the ruler it isn't quite black
            } else if (back != kUntouched && back && c == (back & 0xFFFFFF)) {
                out = Chosen(&Theme::selection, c);    // between the letters
            } else if (back != kUntouched && back && end - x < 16 && end < w && (row[end] & 0xFFFFFF) == (back & 0xFFFFFF)) {
                out = c == 0xFFFFFF ? 0xFFFFFF : c;
            } else if (ruler && (c == 0xF0F0F0 || c == 0)) {
                back = kUntouched;
                out = c ? g_theme.ruler : g_theme.rulerText;
            } else {
                back = kUntouched;
                if (c != from) {
                    from = c;
                    to = Fixed(c, grid);
                }
                out = to;
            }
            for (; x < end; x++) row[x] = out | kDone;
        }
    }
}

// One track in Domino's track monitors: black fields with bars, and a keyboard. Both stay as they are.
static void RecolorMonitor(Pixel* p, int stride, int w, int h) {
    int from = w, to = 0;                              // the keyboard: white, at least 8 high and 2 wide
    for (int x = 0, before = 0; x < w; x++) {
        int run = 0, best = 0;
        for (int y = 0; y < h; y++) {
            run = (p[(size_t)y * stride + x] & 0xFFFFFF) == 0xFFFFFF ? run + 1 : 0;
            best = max(best, run);
        }
        if (best >= 8 && before >= 8) {
            from = min(from, x - 1);
            to = max(to, x + 1);
        }
        before = best;
    }
    std::vector<char> filled = Filled(p, stride, w, h, Selected);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            Pixel &q = p[(size_t)y * stride + x], c = q & 0xFFFFFF;
            if (x >= from && x < to) {
                q = KeyColor(c) | kDone;
                continue;
            }
            bool keep = filled[(size_t)y * w + x] || Colorfulness(c) >= 40;
            q = (keep ? c : c == 0xFFFFFF ? g_theme.panelLine : MapPixel(g_theme, c)) | kDone;
        }
}
