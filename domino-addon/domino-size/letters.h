// Letters. Enlarged ones would be blurry, so the add-on remembers which letters Domino draws and where. When a picture
// is shown larger, every letter that is still in it, dot by dot, is taken out and drawn again with a larger font.
// Letters made of whole dots stay like that: at 200 % each dot becomes 2 x 2, in between a real pixel size is used.
#pragma once
#include <string>
#include <unordered_set>

struct Shape {                                         // how much of each dot a letter covers, for red, green and blue
    int x = 0, y = 0, w = 0, h = 0;                    // from the letter's upper left corner
    std::vector<Pixel> dots;
};
struct Glyph {
    Shape low, high;
    int width = 0, lowWidth = 0;                       // of the larger one, and of Domino's, to the next letter
};
struct Font {
    LOGFONTW is;
    bool plain;                                        // Domino's pictures with 256 colours don't have smooth letters
    HFONT low, high;
    int base, highBase, height;                        // from the top to the line the letters stand on
    int tall = 0, highTall = 0;                        // a zero, above that line
    bool dots = false;                                 // letters of whole dots
    bool even = false;                                 // all letters are equally wide
    int times = 1;                                     // each dot of the larger one is shown this often
    std::unordered_map<int, Glyph> glyphs;
    std::unordered_map<unsigned, int> pairs;           // see PairOf
};
struct Letter {
    int x, y;                                          // in the picture
    int word, after;                                   // where its text starts, and how far it is from there on the screen
    const Font* font;
    const Glyph* glyph;
    RECT clip;
    Pixel color;                                       // as Domino wrote it, a theme may change it
};
typedef std::map<unsigned, Letter> Letters;            // by y and x
struct Page { Letters letters; };
static std::unordered_map<void*, Page> g_pages;        // a window's picture or one of Domino's own
static std::vector<Font*> g_fonts;

static HDC ScratchDC() {
    static thread_local HDC dc = CreateCompatibleDC(nullptr);
    return dc;
}

static Shape DrawShape(HFONT font, int code, int width, int height) {
    Shape s;
    int side = height, w = width + 2 * side, h = height + 2;
    BITMAPINFO bi = {};
    bi.bmiHeader = {sizeof bi.bmiHeader, w, -h, 1, 32};
    Pixel* bits = nullptr;
    HDC dc = ScratchDC();
    HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
    if (!b) return s;
    HGDIOBJ old = SelectObject(dc, b), oldFont = SelectObject(dc, font);
    memset(bits, 0xFF, (size_t)w * h * 4);
    SetTextColor(dc, 0);
    SetBkMode(dc, TRANSPARENT);
    SetTextAlign(dc, TA_LEFT | TA_TOP);
    wchar_t c = (wchar_t)code;
    ExtTextOutW(dc, side, 1, code >> 16 ? ETO_GLYPH_INDEX : 0, nullptr, &c, 1, nullptr);
    GdiFlush();
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            Pixel& p = bits[(size_t)y * w + x];
            p = ~p & 0xFFFFFF;
            if (p) x0 = min(x0, x), y0 = min(y0, y), x1 = max(x1, x + 1), y1 = max(y1, y + 1);
        }
    if (x0 < x1) {
        s.x = x0 - side, s.y = y0 - 1, s.w = x1 - x0, s.h = y1 - y0;
        for (int y = y0; y < y1; y++) s.dots.insert(s.dots.end(), bits + (size_t)y * w + x0, bits + (size_t)y * w + x1);
    }
    SelectObject(dc, oldFont);
    SelectObject(dc, old);
    DeleteObject(b);
    return s;
}

static const wchar_t kSample[] = L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
struct Size { int height, base, width; bool scalable, even; };
static Size SizeOf(HFONT font) {
    HDC dc = ScratchDC();
    HGDIOBJ old = SelectObject(dc, font);
    TEXTMETRICW m;
    SIZE s;
    GetTextMetricsW(dc, &m);
    GetTextExtentPoint32W(dc, kSample, _countof(kSample) - 1, &s);
    SelectObject(dc, old);
    return {m.tmHeight, m.tmAscent, s.cx, (m.tmPitchAndFamily & (TMPF_TRUETYPE | TMPF_VECTOR)) != 0, !(m.tmPitchAndFamily & TMPF_FIXED_PITCH)};   // that flag means the opposite
}
static bool WholeDots(HFONT font) {                    // no smooth edges
    for (wchar_t c : {L'a', L'e', L'S', L'8'})
        for (Pixel p : DrawShape(font, c, 60, 60).dots) if (p && p != 0xFFFFFF) return false;
    return true;
}

static int InkOf(HFONT font) {
    int n = 0;
    for (wchar_t c = L'0'; c <= L'9'; c++)
        for (Pixel p : DrawShape(font, c, 60, 60).dots) n += p != 0;
    return n;
}
// How a full stop looks: flat ones in the larger size stand out.
static POINT StopOf(HFONT font) {
    Shape s = DrawShape(font, L'.', 60, 60);
    return {max(1, s.w), max(1, s.h)};
}

// The best font of whole dots for the larger letters. Many old fonts have some sizes that were drawn dot by dot; Windows
// uses those even if it is asked for smooth letters.
static HFONT PixelFont(const LOGFONTW& is, const Size& low, int* times) {
    if (g_percent % 100 == 0) {
        *times = g_percent / 100;
        return CreateFontIndirectW(&is);
    }
    LOGFONTW lf = is;
    HFONT f = CreateFontIndirectW(&lf), best = nullptr;
    POINT stop = StopOf(f);
    int ink = InkOf(f);
    DeleteObject(f);
    lf.lfQuality = CLEARTYPE_QUALITY;
    f = CreateFontIndirectW(&lf);
    int least = 160, want = low.height * g_percent;    // in 1/10 %: another size would look wrong
    BYTE quality = !low.scalable ? PROOF_QUALITY : WholeDots(f) ? CLEARTYPE_QUALITY : NONANTIALIASED_QUALITY;   // PROOF: isn't stretched
    DeleteObject(f);
    for (const wchar_t* face : {is.lfFaceName, low.scalable ? nullptr : L"MS Sans Serif"})
        for (int k = 1; face && k <= 2; k++)
            for (int h = max(8, want / 100 / k - 5); h <= want / 100 / k + 3; h++) {
                lf.lfHeight = h;                       // of the whole line
                lf.lfWidth = 0;
                lf.lfQuality = quality;
                wcscpy_s(lf.lfFaceName, face);
                f = CreateFontIndirectW(&lf);
                Size s = SizeOf(f);
                int wide = MulDiv(s.width * k, 100000, low.width * g_percent), off = abs(MulDiv(s.height * k, 100000, want) - 1000) + (wide < 1000 ? (1000 - wide) / 2 : wide - 1000) + (k - 1) * 10;
                POINT now = StopOf(f);
                off += min(60L, 60 * abs(now.x * stop.y - now.y * stop.x) / (stop.x * now.y));
                if (quality == CLEARTYPE_QUALITY && is.lfWeight >= FW_SEMIBOLD) off += max(0, 300 - MulDiv(InkOf(f) * k * k, 3000000, ink * g_percent * g_percent));   // bold stays bold
                if (off < least && wide <= 1045 && WholeDots(f)) {
                    if (best) DeleteObject(best);
                    best = f, least = off, *times = k;
                } else DeleteObject(f);
            }
    return best;
}

static int g_tallest = 0;
static Font* FontFor(const LOGFONTW& is, bool plain) {
    for (Font* f : g_fonts) if (f->plain == plain && !memcmp(&f->is, &is, offsetof(LOGFONTW, lfFaceName)) && !wcscmp(f->is.lfFaceName, is.lfFaceName)) return f->low ? f : nullptr;
    auto f = new Font{is, plain};
    g_fonts.push_back(f);
    if (is.lfEscapement || is.lfOrientation || g_fonts.size() > 200) return nullptr;
    LOGFONTW lf = is;
    if (plain) lf.lfQuality = NONANTIALIASED_QUALITY;
    HFONT low = CreateFontIndirectW(&lf);
    Size s = SizeOf(low);
    f->base = s.base;
    f->height = s.height;
    f->even = s.even;
    g_tallest = max(g_tallest, f->height + 2);
    f->dots = plain || WholeDots(low);
    if (f->dots) f->high = PixelFont(lf, s, &f->times);
    if (!f->high) {
        HDC dc = ScratchDC();
        HGDIOBJ old = SelectObject(dc, low);
        TEXTMETRICW m;
        GetTextMetricsW(dc, &m);
        SelectObject(dc, old);
        lf.lfHeight = -MulDiv(m.tmHeight - m.tmInternalLeading, g_percent, 100);
        lf.lfWidth = is.lfWidth ? MulDiv(is.lfWidth, g_percent, 100) : 0;
        if (f->dots) lf.lfQuality = NONANTIALIASED_QUALITY;
        if (!s.scalable) wcscpy_s(lf.lfFaceName, L"Microsoft Sans Serif");   // the old one only has a few sizes
        f->high = CreateFontIndirectW(&lf);
        for (int i = 0; i < 2 && SizeOf(f->high).width * 100 > s.width * (g_percent + 3); i++) {
            lf.lfHeight++;                             // too wide: a little smaller
            DeleteObject(f->high);
            f->high = CreateFontIndirectW(&lf);
        }
    }
    int base = SizeOf(f->high).base;
    f->highBase = base * f->times;
    f->tall = s.base - DrawShape(low, L'0', 60, s.height).y;
    f->highTall = (base - DrawShape(f->high, L'0', 60, base).y) * f->times;
    f->low = low;
    return f;
}

// Each dot of a letter n x n times.
static Shape Larger(const Shape& s, int n) {
    if (n == 1) return s;
    Shape o;
    o.x = s.x * n, o.y = s.y * n, o.w = s.w * n, o.h = s.h * n;
    o.dots.resize((size_t)o.w * o.h);
    for (int y = 0; y < o.h; y++)
        for (int x = 0; x < o.w; x++) o.dots[(size_t)y * o.w + x] = s.dots[(size_t)(y / n) * s.w + x / n];
    return o;
}

static const Glyph* GlyphFor(Font* f, int code) {
    auto it = f->glyphs.find(code);
    if (it != f->glyphs.end()) return &it->second;
    Glyph g;
    HDC dc = ScratchDC();
    wchar_t c = (wchar_t)code;
    SIZE low = {}, high = {};
    HGDIOBJ old = SelectObject(dc, f->low);
    if (code >> 16) GetTextExtentPointI(dc, (WORD*)&c, 1, &low);
    else GetTextExtentPoint32W(dc, &c, 1, &low);
    SelectObject(dc, f->high);
    if (code >> 16) GetTextExtentPointI(dc, (WORD*)&c, 1, &high);
    else GetTextExtentPoint32W(dc, &c, 1, &high);
    SelectObject(dc, old);
    g.low = DrawShape(f->low, code, low.cx, low.cy);
    g.high = Larger(DrawShape(f->high, code, high.cx, high.cy), f->times);
    g.width = high.cx * f->times;
    g.lowWidth = low.cx;
    return &(f->glyphs[code] = std::move(g));
}

// DrawText moves some letters of smooth fonts closer together, like "Te". A recording doesn't tell.
static int PairOf(Font* f, wchar_t a, wchar_t b) {
    auto added = f->pairs.emplace((unsigned)a << 16 | b, 0);
    if (!added.second) return added.first->second;
    HDC dc = ScratchDC();
    HGDIOBJ old = SelectObject(dc, f->low);
    wchar_t both[] = {a, b};
    auto wide = [&](const wchar_t* s, int n) {
        RECT r = {};
        DrawTextW(dc, s, n, &r, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        return (int)r.right;
    };
    int is = wide(both, 2) - wide(both, 1) - wide(both + 1, 1);
    SelectObject(dc, old);
    return added.first->second = is;
}

// Which picture a DC draws in, and where its first dot is there.
static void ForgetPage(void* page) { g_pages.erase(page); }
static bool PageOf(HDC dc, void** page, POINT* at, bool* plain) {
    *at = {0, 0};
    *plain = false;
    if (Loan* l = LoanOf(dc)) {
        *page = l->d.memory;
        *at = {l->d.x, l->d.y};
        return true;
    }
    if (GetObjectType(dc) != OBJ_MEMDC) return false;
    HGDIOBJ b = GetCurrentObject(dc, OBJ_BITMAP);
    BITMAP m;
    if (!b || !GetObjectA(b, sizeof m, &m)) return false;
    *plain = m.bmBitsPixel <= 8;
    *page = b;
    return true;
}
static Letters& LettersOf(void* page) {
    static size_t many = 80;
    if (g_pages.size() > many && !g_pages.count(page)) {   // forget the pictures Domino has deleted. It keeps some for long
        std::unordered_set<void*> ours;
        for (auto& w : g_all) ours.insert(w.second->picture.memory);
        for (auto it = g_pages.begin(); it != g_pages.end();) it = ours.count(it->first) || GetObjectType(it->first) == OBJ_BITMAP ? ++it : g_pages.erase(it);
        many = max((size_t)80, g_pages.size() * 2);
    }
    Page& p = g_pages[page];
    if (p.letters.size() > 12000) p.letters.clear();
    return p.letters;
}
static unsigned Key(int x, int y) { return (unsigned)(max(-32768, min(32767, y)) + 32768) << 16 | (x & 0xFFFF); }
static Letters::iterator From(Letters& all, int top) { return all.lower_bound(Key(0, top - g_tallest - 4)); }   // the first ones that can reach there
static Letters::iterator To(Letters& all, int bottom) { return all.upper_bound(Key(0xFFFF, bottom + 4)); }
static void Remember(Letters& all, const Letter& l) {
    auto r = all.emplace(Key(l.x, l.y), l);
    if (r.second) return;
    Letter& was = r.first->second;
    RECT both;
    if (was.glyph == l.glyph && was.word == l.word) UnionRect(&both, &was.clip, &l.clip);   // it comes in several pieces
    else both = l.clip;
    was = l;
    was.clip = both;
}

// n characters from x, y in Domino's coordinates. dx: how wide each of them is.
static void Wrote(HDC dc, int x, int y, UINT options, const RECT* clip, const wchar_t* s, int n, const int* dx, UINT align, const LOGFONTW* font, bool pairs = false) {
    if (n <= 0 || n > 4000 || GetGraphicsMode(dc) != GM_COMPATIBLE || GetMapMode(dc) != MM_TEXT || (options & ETO_PDY)) return;
    Lock lock;
    void* page;
    POINT at, start;
    bool plain;
    LOGFONTW lf = {};
    if (!PageOf(dc, &page, &at, &plain) || (!font && !GetObjectW(GetCurrentObject(dc, OBJ_FONT), sizeof lf, &lf))) return;
    Font* f = FontFor(font ? *font : lf, plain);
    if (!f) return;
    RECT visible;
    if (GetClipBox(dc, &visible) == NULLREGION) return;
    if ((options & ETO_CLIPPED) && clip && !IntersectRect(&visible, &visible, clip)) return;
    LPtoDP(dc, (POINT*)&visible, 2);
    OffsetRect(&visible, at.x, at.y);
    std::vector<int> own;
    int all = 0, extra = GetTextCharacterExtra(dc);
    if (!dx) {
        own.resize(n);
        SIZE size;
        HDC d = ScratchDC();
        HGDIOBJ old = SelectObject(d, f->low);
        if (options & ETO_GLYPH_INDEX) GetTextExtentExPointI(d, (WORD*)s, n, 0, nullptr, own.data(), &size);
        else GetTextExtentExPointW(d, s, n, 0, nullptr, own.data(), &size);
        SelectObject(d, old);
        for (int i = n - 1; i > 0; i--) own[i] -= own[i - 1];
        for (int& w : own) w += extra;
        dx = own.data();
    }
    if (pairs && !f->dots && !(options & ETO_GLYPH_INDEX)) {
        if (own.empty()) own.assign(dx, dx + n);
        for (int i = 0; i + 1 < n; i++) own[i] += PairOf(f, s[i], s[i + 1]);
        dx = own.data();
    }
    for (int i = 0; i < n; i++) all += dx[i];
    if ((align & TA_CENTER) == TA_CENTER) x -= all / 2;
    else if (align & TA_RIGHT) x -= all;
    if ((align & TA_BASELINE) == TA_BASELINE) y -= f->base;
    else if (align & TA_BOTTOM) y -= f->height;
    start = {x, y};
    LPtoDP(dc, &start, 1);
    x = start.x + at.x, y = start.y + at.y;
    COLORREF c = GetTextColor(dc);
    Pixel color = GetRValue(c) << 16 | GetGValue(c) << 8 | GetBValue(c);
    Letters& letters = LettersOf(page);
    auto glyph = [&](int i) { return GlyphFor(f, s[i] | (options & ETO_GLYPH_INDEX ? 1 << 16 : 0)); };
    for (auto i = letters.lower_bound(Key(max(0, x), y)), end = letters.lower_bound(Key(max(0, x + all), y)); i != end;) {   // what was there before
        const Letter& l = i->second;
        const Shape& was = l.glyph->low;
        bool gone = l.x + was.x >= visible.left && l.y + was.y >= visible.top && l.x + was.x + was.w <= visible.right && l.y + was.y + was.h <= visible.bottom;
        i = gone ? letters.erase(i) : ++i;
    }
    auto real = [](int v) { return MulDiv(v, g_percent, 100); };
    auto blank = [&](int i) { return glyph(i)->low.dots.empty(); };
    int slack = f->height * g_percent / 500;
    for (int i = 0; i < n;) {                          // up to a wide gap: the larger letters share the room of the small ones
        int end = i, low = 0, width = 0, gaps = 0, word = x;
        std::vector<int> wide;
        for (; end < n && dx[end] <= 3 * f->height; end++) {
            const Glyph* g = glyph(end);
            int w = max(0, g->width + real(dx[end] - g->lowWidth));
            wide.push_back(w);
            low += dx[end], width += w;
            if (blank(end)) gaps += w;
        }
        int room = real(low), before = 0;
        if (f->dots && width > room) {                 // a little wider is better than touching letters, but not beyond the window
            int more = min(width - room, slack), left = 0;
            RECT edge = {-100000, 0, 100000, 0};
            if (Loan* loan = LoanOf(dc); loan && loan->what != kFrame) {
                edge.left = Inside(loan->window).left - Origin(loan->root).x + kMargin;
                edge.right = edge.left + loan->w;
            }
            if ((options & ETO_CLIPPED) && clip) {
                RECT c2 = *clip;
                LPtoDP(dc, (POINT*)&c2, 2);
                edge.left = max(edge.left, c2.left + at.x), edge.right = min(edge.right, c2.right + at.x);
            }
            int after = real(edge.right - x) - room;
            if (after >= 0 && after < more) left = min(more - after, max(0, real(x - edge.left))), more = after + left;
            room += more, before = -left;
        }
        // In normal text the gaps between the words give or take a part first. Columns of equally wide letters stay as they are.
        int give = f->even || !gaps ? 0 : max(-gaps / 4, min(gaps / 4, room - width)), gone = 0, at0 = 0, lowAt = 0;
        for (int k = i; k < end; k++) {
            const Glyph* g = glyph(k);
            int after = before + (width + give > 0 ? MulDiv(at0, room, width + give) : 0), ideal = real(lowAt), most = real(2);
            after = max(ideal - most, min(ideal + most, after));   // Show only looks a few dots further
            Letter l = {x, y, word, after, f, g, visible, color};
            RECT r = {x + g->low.x, y + g->low.y, x + g->low.x + g->low.w, y + g->low.y + g->low.h}, seen;
            if (IntersectRect(&seen, &r, &visible)) Remember(letters, l);
            x += dx[k], lowAt += dx[k], at0 += wide[k - i];
            if (give && blank(k)) at0 -= MulDiv(gone, give, gaps), gone += wide[k - i], at0 += MulDiv(gone, give, gaps);
        }
        i = end;
        if (i < n) x += dx[i++];
    }
}

// Something was copied from one picture to another, or inside of one.
static void Copied(HDC to, int x, int y, int w, int h, HDC from, int fx, int fy) {
    if (w <= 0 || h <= 0 || GetMapMode(to) != MM_TEXT || GetMapMode(from) != MM_TEXT) return;
    Lock lock;
    void *a, *b;
    POINT atA, atB, p = {fx, fy}, q = {x, y};
    bool plain;
    if (!PageOf(from, &a, &atA, &plain) || !PageOf(to, &b, &atB, &plain)) return;
    LPtoDP(from, &p, 1);
    LPtoDP(to, &q, 1);
    p.x += atA.x, p.y += atA.y, q.x += atB.x, q.y += atB.y;
    RECT clip, area = {q.x, q.y, q.x + w, q.y + h}, source = {p.x, p.y, p.x + w, p.y + h}, both;
    if (GetClipBox(to, &clip) == NULLREGION) return;
    LPtoDP(to, (POINT*)&clip, 2);
    OffsetRect(&clip, atB.x, atB.y);
    if (!IntersectRect(&area, &area, &clip)) return;
    std::vector<Letter> moved;
    auto it = g_pages.find(a);
    if (it != g_pages.end()) {
        for (auto i = From(it->second.letters, source.top), end = To(it->second.letters, source.bottom); i != end; ++i) {
            Letter l = i->second;
            RECT r = {l.x + l.glyph->low.x, l.y + l.glyph->low.y, l.x + l.glyph->low.x + l.glyph->low.w, l.y + l.glyph->low.y + l.glyph->low.h};
            if (!IntersectRect(&both, &r, &l.clip) || !IntersectRect(&both, &both, &source)) continue;
            int dx = q.x - p.x, dy = q.y - p.y;
            l.x += dx, l.y += dy, l.word += dx;
            OffsetRect(&l.clip, dx, dy);
            OffsetRect(&both, dx, dy);
            if (IntersectRect(&l.clip, &l.clip, &area) && IntersectRect(&both, &both, &area)) moved.push_back(l);
        }
    }
    if (moved.empty() && !g_pages.count(b)) return;
    Letters& letters = LettersOf(b);
    for (auto i = From(letters, area.top), end = To(letters, area.bottom); i != end;) {
        const Letter& l = i->second;
        const Shape& s = l.glyph->low;
        bool gone = l.x + s.x >= area.left && l.y + s.y >= area.top && l.x + s.x + s.w <= area.right && l.y + s.y + s.h <= area.bottom;
        i = gone ? letters.erase(i) : ++i;
    }
    for (auto& l : moved) Remember(letters, l);
}

// ------------------------------------------------------------------------- what is still there --
static bool Near(Pixel a, Pixel b, int by) {
    for (int s = 0; s < 24; s += 8) if (abs((int)(a >> s & 255) - (int)(b >> s & 255)) > by) return false;
    return true;
}
static Pixel Cover(Pixel under, Pixel color, Pixel part) {
    Pixel o = 0;
    for (int s = 0; s < 24; s += 8) {
        int u = under >> s & 255, c = color >> s & 255, p = part >> s & 255;
        o |= (Pixel)(u + (c - u) * p / 255) << s;
    }
    return o;
}
// covered: whether another letter is on a dot of the picture.
template <class F> static bool StillThere(const Picture& p, const Letter& l, Pixel* color, F covered) {
    const Shape& s = l.glyph->low;
    int seen = 0, right = 0, open = 0, most = 0, hidden = 0;
    Pixel ink = 0, inkPart = 0, back = 0;
    bool haveBack = false;
    auto each = [&](auto what) {
        int x0 = max(0L, max(0L, l.clip.left) - l.x - s.x), x1 = min((LONG)s.w, min((LONG)p.w, l.clip.right) - l.x - s.x);
        int y0 = max(0L, max(0L, l.clip.top) - l.y - s.y), y1 = min((LONG)s.h, min((LONG)p.h, l.clip.bottom) - l.y - s.y);
        for (int y = y0; y < y1; y++) {
            const Pixel *now = p.bits + (ptrdiff_t)(l.y + s.y + y) * p.w + l.x + s.x, *part = &s.dots[(size_t)y * s.w];
            for (int x = x0; x < x1; x++) {
                if (covered(l.x + s.x + x, l.y + s.y + y)) hidden += part[x] != 0;
                else what(now[x] & 0xFFFFFF, part[x]);
            }
        }
    };
    each([&](Pixel now, Pixel part) {
        int least = min(part & 255, min(part >> 8 & 255, part >> 16));
        if (least > most) most = least, ink = now, inkPart = part;
        if (!part && !haveBack) back = now, haveBack = true;
    });
    if (most < 80) return false;
    if (!haveBack) {                                   // like "l" or "-": what is beside it
        int px = l.x + s.x - 1, py = l.y + s.y;
        for (int k = 1; k < 4 && covered(px, py); k++) px = k & 1 ? l.x + s.x + s.w + k / 2 : l.x + s.x - 1 - k / 2;
        if (px < 0 || py < 0 || px >= p.w || py >= p.h) return false;
        back = p.bits[(size_t)py * p.w + px] & 0xFFFFFF;
    }
    if (most < 255) {                                  // smooth letters often have no dot in the full colour
        Pixel full = 0;
        for (int i = 0; i < 24; i += 8) {
            int u = back >> i & 255, c = ink >> i & 255, part = inkPart >> i & 255;
            full |= (Pixel)min(255, max(0, u + (c - u) * 255 / part)) << i;
        }
        ink = Near(full, l.color, 70) ? l.color : full;
    }
    each([&](Pixel now, Pixel part) {
        if (part == 0xFFFFFF) seen++, right += Near(now, ink, most < 255 ? 60 : 8);
        else if (part) seen++, right += Near(now, Cover(back, ink, part), 70);
        else open += now == ink;
    });
    *color = ink;
    if (hidden / 2 > seen * 3) return false;           // counted twice. Too little to see
    return !Near(ink, back, 12) && (most == 255 ? right == seen : right * 20 >= seen * 19) && open * 4 <= seen + 4;
}

struct Found { const Letter* l; Pixel color; };
static thread_local std::vector<Found> t_found;

// The letters in an area of a picture. The ones that are gone are forgotten.
static void FindLetters(const Picture& p, const RECT& area) {
    static thread_local std::vector<char> ink;
    static thread_local std::vector<Letters::iterator> maybe;
    t_found.clear();
    maybe.clear();
    auto it = g_pages.find(p.memory);
    if (it == g_pages.end()) return;
    Letters& all = it->second.letters;
    for (auto i = From(all, area.top), end = To(all, area.bottom); i != end; ++i) {
        const Letter& l = i->second;
        int side = l.font->height / 2;                 // the larger one can be a little wider
        RECT r = {l.x + l.glyph->low.x - side, l.y + l.glyph->low.y - 2, l.x + l.glyph->low.x + l.glyph->low.w + side, l.y + l.glyph->low.y + l.glyph->low.h + 2}, both;
        Pixel color;
        if (!IntersectRect(&both, &r, &area)) continue;
        if (StillThere(p, l, &color, [](int, int) { return false; })) t_found.push_back({&l, color});
        else maybe.push_back(i);
    }
    if (maybe.empty()) return;
    // Greyed-out text has a light one behind it, which is partly covered. In smooth fonts letters like "rt" share dots.
    int w = area.right - area.left + 40, h = area.bottom - area.top + 40, x0 = area.left - 20, y0 = area.top - 20;
    ink.assign((size_t)w * h, 0);
    for (auto& f : t_found) {
        const Shape& s = f.l->glyph->low;
        for (int y = 0; y < s.h; y++)
            for (int x = 0; x < s.w; x++) {
                int px = f.l->x + s.x + x - x0, py = f.l->y + s.y + y - y0;
                if (s.dots[(size_t)y * s.w + x] && px >= 0 && py >= 0 && px < w && py < h) ink[(size_t)py * w + px] = 1;
            }
    }
    std::vector<Found> behind;
    for (auto i : maybe) {
        const Letter& l = i->second;
        Pixel color;
        bool twin = false;                             // is there one it can be behind?
        for (int dy = -1; dy <= 1 && !twin; dy++)
            for (int dx = -1; dx <= 1 && !twin; dx++) {
                auto o = (dx || dy) ? all.find(Key(l.x + dx, l.y + dy)) : all.end();
                twin = o != all.end() && o->second.glyph == l.glyph;
            }
        if (!twin && !l.font->dots) {
            static thread_local std::vector<const Letter*> beside;
            int reach = l.font->height * 2;
            beside.clear();
            for (auto o = all.lower_bound(Key(max(0, l.x - reach), l.y)), end = all.upper_bound(Key(l.x + reach, l.y)); o != end; ++o)
                if (&o->second != &l && o->second.font == l.font && o->second.word == l.word) beside.push_back(&o->second);
            auto shared = [&](int x, int y) {
                for (auto o : beside) {
                    const Shape& s = o->glyph->low;
                    int px = x - o->x - s.x, py = y - o->y - s.y;
                    if (px >= 0 && py >= 0 && px < s.w && py < s.h && s.dots[(size_t)py * s.w + px]) return true;
                }
                return false;
            };
            if (StillThere(p, l, &color, shared)) {
                behind.push_back({&l, color});
                continue;
            }
        }
        if (twin && StillThere(p, l, &color, [&](int x, int y) { return x >= x0 && y >= y0 && x < x0 + w && y < y0 + h && ink[(size_t)(y - y0) * w + x - x0]; })) behind.push_back({&l, color});
        else if (!twin || (l.x > area.left + 2 && l.y > area.top + 2 && l.x + l.font->height * 2 < area.right && l.y + l.font->height + 2 < area.bottom)) all.erase(i);
    }
    t_found.insert(t_found.begin(), behind.begin(), behind.end());   // drawn first
}

// Takes them out of a copy of the picture: each dot gets the colour beside the letter.
static void TakeOut(Pixel* bits, int w, int h, int left, int top) {   // left, top: of the copy in the picture
    static thread_local std::vector<char> ink;
    if (t_found.empty()) return;
    ink.assign((size_t)w * h, 0);
    auto each = [&](const Letter& l, auto what) {
        const Shape& s = l.glyph->low;
        for (int y = 0; y < s.h; y++) {
            int py = l.y + s.y + y;
            if (py < l.clip.top || py >= l.clip.bottom || py < top || py >= top + h) continue;
            for (int x = 0; x < s.w; x++) {
                int px = l.x + s.x + x;
                if (s.dots[(size_t)y * s.w + x] && px >= l.clip.left && px < l.clip.right && px >= left && px < left + w) what((size_t)(py - top) * w + px - left, px - left);
            }
        }
    };
    for (auto& f : t_found) each(*f.l, [&](size_t i, int) { ink[i] = 1; });
    for (auto& f : t_found)
        each(*f.l, [&](size_t i, int x) {
            if (ink[i] != 1) return;
            int a = 1, b = 1;
            while (x - a >= 0 && ink[i - a]) a++;
            while (x + b < w && ink[i + b]) b++;
            bool okA = x - a >= 0, okB = x + b < w;
            if (okA || okB) bits[i] = okA && (a <= b || !okB) ? bits[i - a] : bits[i + b];
        });
}

// Draws them into the enlarged area. ox, oy: the window in the picture. x0, y0: the area on the screen, in the window.
static void PutIn(Pixel* out, int n, int m, int x0, int y0, int ox, int oy) {
    auto round = [](int v) { return DivDown((long long)v * g_percent + 50, 100); };
    for (auto& f : t_found) {
        const Letter& l = *f.l;
        const Shape& s = l.glyph->high;
        RECT c = {l.clip.left - ox, l.clip.top - oy, l.clip.right - ox, l.clip.bottom - oy};
        if (c.left >= t_inner.left && c.top >= t_inner.top && c.right <= t_inner.right && c.bottom <= t_inner.bottom) continue;
        int stand = l.y + l.font->base - oy, line = round(stand), top = c.top;
        c = RealArea(c);
        if (l.font->dots) {                            // not into what is below, but whole if it was whole
            line = RealDown(stand);
            if (stand - l.font->tall >= top) line += max(0, min((int)c.top - (line - l.font->highTall), (int)c.bottom - line));
        }
        int x = round(l.word - ox) + l.after + s.x - x0, y = line - l.font->highBase + s.y - y0;
        int left = max(0L, c.left - x0), first = max(0L, c.top - y0), right = min((LONG)n, c.right - x0), bottom = min((LONG)m, c.bottom - y0);
        for (int j = max(0, first - y); j < s.h && y + j < bottom; j++)
            for (int i = max(0, left - x); i < s.w && x + i < right; i++)
                if (Pixel part = s.dots[(size_t)j * s.w + i]) {
                    Pixel& o = out[(size_t)(y + j) * n + x + i];
                    o = Cover(o & 0xFFFFFF, f.color, part);
                }
    }
}
