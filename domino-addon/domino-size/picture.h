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
static bool Larger(HWND w) { return Find(w) != nullptr; }

static bool MakePicture(Picture* p, int w, int h) {
    p->memory = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)(w * h * 4), nullptr);
    p->bits = p->memory ? (Pixel*)MapViewOfFile(p->memory, FILE_MAP_WRITE, 0, 0, 0) : nullptr;
    p->w = w;
    p->h = h;
    if (!p->bits && p->memory) CloseHandle(p->memory);
    if (!p->bits) *p = {};
    return p->bits != nullptr;
}
static void FreePicture(Picture* p) {
    if (p->bits) UnmapViewOfFile(p->bits);
    if (p->memory) CloseHandle(p->memory);
    *p = {};
}
// ------------------------------------------------------------------------------------ showing it --
struct Share { int from, next, part; };                // a dot on the screen: part/256 of one dot and the rest of the next
static Share ShareAt(int dot, int count) {
    int at = dot * 100, i = at / g_percent, part = min(100, (i + 1) * g_percent - at) * 256 / 100;
    return {min(i, count - 1), min(i + 1, count - 1), part};
}
static Pixel Blend(Pixel a, Pixel b, int part) {
    unsigned rb = ((a & 0xFF00FF) * part + (b & 0xFF00FF) * (256 - part)) >> 8, g = ((a & 0xFF00) * part + (b & 0xFF00) * (256 - part)) >> 8;
    return (rb & 0xFF00FF) | (g & 0xFF00);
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
    int x0 = RealDown(r.left), y0 = RealDown(r.top), x1 = r.right == w ? realW : min(realW, Real(r.right)), y1 = r.bottom == h ? realH : min(realH, Real(r.bottom));
    int n = x1 - x0, m = y1 - y0;
    if (n <= 0 || m <= 0) return;
    static thread_local std::vector<Pixel> out, rows[2];
    static thread_local std::vector<Share> cols;
    out.resize((size_t)n * m);
    cols.resize(n);
    for (auto& row : rows) row.resize(n);
    for (int x = 0; x < n; x++) cols[x] = ShareAt(x0 + x, w);
    int have[2] = {-1, -1};
    auto wide = [&](int y, int keep) {                 // one line in the new width
        for (int i = 0; i < 2; i++) if (have[i] == y) return i;
        int i = have[0] == keep ? 1 : 0;
        have[i] = y;
        const Pixel* s = p.bits + (ptrdiff_t)(top + y) * p.w + left;
        for (int x = 0; x < n; x++) rows[i][x] = cols[x].part == 256 ? s[cols[x].from] & 0xFFFFFF : Blend(s[cols[x].from], s[cols[x].next], cols[x].part);
        return i;
    };
    for (int y = 0; y < m; y++) {
        Share s = ShareAt(y0 + y, h);
        Pixel* o = &out[(size_t)y * n];
        int a = wide(s.from, s.next);
        if (s.part == 256) {
            memcpy(o, rows[a].data(), (size_t)n * 4);
            continue;
        }
        int b = wide(s.next, s.from);
        for (int x = 0; x < n; x++) o[x] = Blend(rows[a][x], rows[b][x], s.part);
    }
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
static RECT OneMore(const RECT& r) { return {r.left - 1, r.top - 1, r.right + 1, r.bottom + 1}; }
