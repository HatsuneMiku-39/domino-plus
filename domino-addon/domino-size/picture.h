// Every window of Domino's has a picture in Domino's normal size, for itself and everything inside of it. Domino
// draws into it, and the screen shows it larger.
#pragma once
#include <map>
#include <unordered_map>
#include <vector>

typedef unsigned int Pixel;
static int g_percent = 100;

// Domino's sizes <-> sizes on the screen. A dot n of Domino's covers the screen's dots Real(n) to Real(n + 1).
static int DivDown(long long a, int b) { return (int)(a >= 0 ? a / b : -((-a + b - 1) / b)); }
static int DivUp(long long a, int b) { return -DivDown(-a, b); }
static int Real(int n) { return DivUp((long long)n * g_percent, 100); }
static int RealDown(int n) { return DivDown((long long)n * g_percent, 100); }
static int Normal(int n) { return DivDown((long long)n * 100, g_percent); }
static int NormalUp(int n) { return DivUp((long long)n * 100, g_percent); }

static RECT RealArea(const RECT& r) { return {RealDown(r.left), RealDown(r.top), Real(r.right), Real(r.bottom)}; }
static RECT NormalArea(const RECT& r) { return {Normal(r.left), Normal(r.top), NormalUp(r.right), NormalUp(r.bottom)}; }

struct Picture {
    HANDLE memory = nullptr;
    Pixel* bits = nullptr;
    int w = 0, h = 0;                                  // with a margin of kMargin on each side
};
static const int kMargin = 64;                         // toolbars start a little outside of their window
struct Window {
    WNDPROC proc = nullptr;                            // the one everybody else knows, ours calls it
    bool unicode = false;
    bool painting = false;                             // in BeginPaint: EndPaint shows it all
    bool box = false;                                  // a message box: Windows draws its background
    Picture picture;                                   // only the outermost windows have one
};

static CRITICAL_SECTION g_lock;
struct Lock {
    Lock() { EnterCriticalSection(&g_lock); }
    ~Lock() { LeaveCriticalSection(&g_lock); }
};
static std::unordered_map<HWND, Window*> g_all;

static Window* Find(HWND w) {
    if (!w) return nullptr;
    Lock l;
    auto it = g_all.find(w);
    return it == g_all.end() ? nullptr : it->second;
}
static thread_local HWND t_asWindows = nullptr;        // for now this one gets everything in Windows' size
static bool Larger(HWND w) { return w != t_asWindows && Find(w) != nullptr; }

static bool MakePicture(Picture* p, int w, int h) {
    p->memory = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)(w * h * 4), nullptr);
    p->bits = p->memory ? (Pixel*)MapViewOfFile(p->memory, FILE_MAP_WRITE, 0, 0, 0) : nullptr;
    p->w = w;
    p->h = h;
    if (!p->bits && p->memory) CloseHandle(p->memory);
    if (!p->bits) *p = {};
    return p->bits != nullptr;
}
static void ForgetPage(void* page);                    // letters.h
static void FindLetters(const Picture& p, const RECT& area);
static void TakeOut(Pixel* bits, int w, int h, int left, int top);
static void PutIn(Pixel* out, int n, int m, int x0, int y0, int ox, int oy);
static thread_local RECT t_inner;                      // letters of the window in there aren't for the one around it

static void FreePicture(Picture* p) {
    ForgetPage(p->memory);
    if (p->bits) UnmapViewOfFile(p->bits);
    if (p->memory) CloseHandle(p->memory);
    *p = {};
}
// ------------------------------------------------------------------------------------ showing it --
// At sizes like 125 % a dot of the screen can belong to two of Domino's. Mixing them looks blurry, so straight lines,
// and edges get one of them. A line that is one dot wide always gets the same width.
struct Share { int from, next, part; bool one, two; };  // part/256 of one dot and the rest of the next; is it theirs if they are thin?
static int Covered(int n, int dot) { return max(0, min((n + 1) * g_percent, (dot + 1) * 100) - max(n * g_percent, dot * 100)); }
static bool Theirs(int n, int dot) {
    int mine = Covered(n, dot), better = 0;
    for (int d = RealDown(n); d <= RealDown(n + 1); d++) better += Covered(n, d) > mine || (Covered(n, d) == mine && d < dot);
    return mine && better < (g_percent + 49) / 100;
}
static Share ShareAt(int dot, int count) {
    int at = dot * 100, i = at / g_percent, part = min(100, (i + 1) * g_percent - at) * 256 / 100;
    return {min(i, count - 1), min(i + 1, count - 1), part, part < 256 && Theirs(i, dot), part < 256 && Theirs(i + 1, dot)};
}
static Pixel Blend(Pixel a, Pixel b, int part) {
    unsigned rb = ((a & 0xFF00FF) * part + (b & 0xFF00FF) * (256 - part)) >> 8, g = ((a & 0xFF00) * part + (b & 0xFF00) * (256 - part)) >> 8;
    return (rb & 0xFF00FF) | (g & 0xFF00);
}
// Which colour a shared dot gets. at(i, k): the dot i of the line k lines further. Only for long straight lines and edges.
static const int kLong = 7;
static Pixel Decide(const Share& s, Pixel a, Pixel b, bool thinA, bool thinB) {
    if (thinA != thinB) return (thinA ? s.one : !s.two) ? a : b;
    if (thinA && s.one != s.two) return s.one ? a : b;
    return s.part >= 128 ? a : b;
}
template <class F> static Pixel Pick(const Share& s, int count, F at) {
    Pixel a = at(s.from, 0), b = at(s.next, 0);
    if (a == b) return a;
    int length = 0, votesA = 0, votesB = 0;            // in a corner a line looks thicker than it is: all of it decides
    auto same = [&](int k) {
        if (at(s.from, k) != a || at(s.next, k) != b) return false;
        length++;
        votesA += at(max(0, s.from - 1), k) != a;
        votesB += at(min(count - 1, s.next + 1), k) != b;
        return true;
    };
    for (int k = 0; k < kLong && same(k); k++) {}
    for (int k = 1; k < kLong && same(-k); k++) {}
    if (length < kLong) return Blend(a, b, s.part);
    return Decide(s, a, b, votesA * 2 > length, votesB * 2 > length);
}
// The same for a whole piece of a line, from here on. at(i, k) as above, most: how far it can go.
struct Piece { int end = 0; bool same = false; Pixel is = 0; };   // same: all of it gets the colour "is"
template <class F> static Piece PieceAt(const Share& s, int count, int from, int most, F at) {
    Pixel a = at(s.from, 0), b = at(s.next, 0);
    int before = max(0, s.from - 1), after = min(count - 1, s.next + 1), k = 1;
    bool thinA = at(before, 0) != a, thinB = at(after, 0) != b, same = true;
    for (; from + k < most && at(s.from, k) == a && at(s.next, k) == b; k++) same = same && (at(before, k) != a) == thinA && (at(after, k) != b) == thinB;
    if (k < kLong) return {from + k, true, Blend(a, b, s.part)};
    return {from + k, same, Decide(s, a, b, thinA, thinB)};
}

// r: the changed part, in Domino's dots. w x h dots from x, y on fill realW x realH.
static void Show(HDC to, const Picture& p, int left, int top, int w, int h, RECT r, int realW, int realH) {
    left += kMargin;
    top += kMargin;
    if (left < 0) r.left = max(r.left, -left);         // outside of the picture
    if (top < 0) r.top = max(r.top, -top);
    w = min(w, p.w - left);
    h = min(h, p.h - top);
    r = {max(0, r.left), max(0, r.top), min((LONG)w, r.right), min((LONG)h, r.bottom)};
    if (r.left >= r.right || r.top >= r.bottom) return;
    r = {max(0L, r.left - 3), max(0L, r.top - 3), min((LONG)w, r.right + 3), min((LONG)h, r.bottom + 3)};   // Pick looks at them, and larger letters can be wider
    int x0 = RealDown(r.left), y0 = RealDown(r.top), x1 = r.right == w ? realW : min(realW, Real(r.right)), y1 = r.bottom == h ? realH : min(realH, Real(r.bottom));
    int n = x1 - x0, m = y1 - y0;
    if (n <= 0 || m <= 0) return;
    static thread_local std::vector<Pixel> out, rows, copy;
    static thread_local std::vector<Share> cols;
    // A copy of what is needed, with some more around it, without the letters.
    const int more = kLong + 5;
    int edge = min(kLong, x0), wide = n + edge + min(kLong, realW - x1);
    int first = max(0, y0 * 100 / g_percent - more), last = min(h - 1, y1 * 100 / g_percent + more);
    int c0 = max(0, (x0 - edge) * 100 / g_percent - more), c1 = min(w, (x0 - edge + wide) * 100 / g_percent + more), cw = c1 - c0, ch = last - first + 1;
    copy.resize((size_t)cw * ch);
    for (int y = 0; y < ch; y++) memcpy(&copy[(size_t)y * cw], p.bits + (ptrdiff_t)(top + first + y) * p.w + left + c0, (size_t)cw * 4);
    FindLetters(p, {left + c0, top + first, left + c1, top + last + 1});
    TakeOut(copy.data(), cw, ch, left + c0, top + first);
    out.resize((size_t)n * m);
    rows.resize((size_t)wide * ch);
    cols.resize(wide);
    for (int x = 0; x < wide; x++) cols[x] = ShareAt(x0 - edge + x, w);
    static thread_local std::vector<Piece> pieces;
    pieces.assign(wide, {});
    for (int y = 0; y < ch; y++) {                     // the lines in the new width
        auto at = [&](int i, int k) { return copy[(size_t)min(ch - 1, max(0, y + k)) * cw + min(cw - 1, max(0, i - c0))] & 0xFFFFFF; };
        Pixel* o = &rows[(size_t)y * wide];
        const Pixel* line = &copy[(size_t)y * cw];
        for (int x = 0; x < wide; x++) {
            const Share& s = cols[x];
            o[x] = line[s.from - c0] & 0xFFFFFF;
            if (s.part == 256 || o[x] == (line[s.next - c0] & 0xFFFFFF)) continue;
            Piece& piece = pieces[x];
            if (y >= piece.end) piece = PieceAt(s, w, y, ch, at);
            o[x] = piece.same ? piece.is : Pick(s, w, at);
        }
    }
    for (int y = 0; y < m; y++) {
        Share s = ShareAt(y0 + y, h);
        Pixel* o = &out[(size_t)y * n];
        const Pixel *a = &rows[(size_t)(s.from - first) * wide], *b = &rows[(size_t)(s.next - first) * wide];
        memcpy(o, a + edge, (size_t)n * 4);
        if (s.part == 256) continue;
        Piece piece;
        for (int x = 0; x < edge + n; x++) {
            if (a[x] == b[x]) continue;
            auto at = [&](int i, int k) { return rows[(size_t)(min(last, max(first, i)) - first) * wide + min(wide - 1, max(0, x + k))]; };
            if (x >= piece.end) piece = PieceAt(s, h, x, wide, at);
            if (x >= edge) o[x - edge] = piece.same ? piece.is : Pick(s, h, at);
        }
    }
    PutIn(out.data(), n, m, x0, y0, left, top);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = n;
    bi.bmiHeader.biHeight = -m;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    SetDIBitsToDevice(to, x0, y0, n, m, 0, 0, 0, m, out.data(), &bi, DIB_RGB_COLORS);
}

static HRGN Convert(HRGN from, RECT (*how)(const RECT&), int dx = 0, int dy = 0) {   // first moved by dx, dy
    HRGN to = CreateRectRgn(0, 0, 0, 0);
    DWORD size = GetRegionData(from, 0, nullptr);
    std::vector<BYTE> data(size);
    if (!size || !GetRegionData(from, size, (RGNDATA*)data.data())) return to;
    auto d = (RGNDATA*)data.data();
    auto rects = (const RECT*)d->Buffer;
    bool all = d->rdh.nCount > 200;
    for (DWORD i = 0; i < (all ? 1 : d->rdh.nCount); i++) {
        RECT r = all ? d->rdh.rcBound : rects[i];
        OffsetRect(&r, dx, dy);
        r = how(r);
        HRGN one = CreateRectRgnIndirect(&r);
        CombineRgn(to, to, one, RGN_OR);
        DeleteObject(one);
    }
    return to;
}
static RECT OneMore(const RECT& r) {
    int n = Real(3) + 1;                               // as many as in Show
    return {r.left - n, r.top - n, r.right + n, r.bottom + n};
}
