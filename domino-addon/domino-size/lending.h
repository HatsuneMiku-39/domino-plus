// The DCs Domino gets to draw in its windows. They are parts of the picture, and cut off where Windows would do it.
#pragma once

struct PictureDC {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;
    HANDLE memory = nullptr;
    int x = 0, y = 0;                                  // where in the picture
};
static std::vector<PictureDC> g_unused;

enum What { kClient, kPaint, kFrame, kMenuItem };
struct Loan {
    HWND window, root;
    What what;
    DWORD flags;                                       // of GetDCEx
    PictureDC d;
    int w, h;
    HRGN visible;                                      // the part Domino can draw on
    HRGN region;                                       // kPaint: the same on the screen, and only what Windows wants to have drawn
    PAINTSTRUCT ps;                                    // kPaint: Windows' own
    RECT area;                                         // kPaint
    DWORD thread;
};
static std::unordered_map<HDC, Loan*> g_loans;

static Loan* LoanOf(HDC dc) {
    Lock l;
    auto it = g_loans.find(dc);
    return it == g_loans.end() ? nullptr : it->second;
}

static void FreeDC(PictureDC& d) {
    SelectObject(d.dc, d.old);
    DeleteDC(d.dc);
    DeleteObject(d.bitmap);
    d = {};
}

// Several DCs share one picture. A window inside of another one has its first dot in the middle of the picture, so its
// bitmap starts there, with lines as long as the whole picture.
static PictureDC MakeDC(const Picture& p, int x, int y) {
    x += kMargin;
    y += kMargin;
    int dx = 0, dy = 0;
    if (x < 0 || x >= p.w) dx = x, x = 0;
    if (y < 0 || y >= p.h - 1) dy = y, y = 0;
    PictureDC d;
    for (auto it = g_unused.begin(); it != g_unused.end(); ++it)
        if (it->memory == p.memory && it->x == x && it->y == y) {
            d = *it;
            g_unused.erase(it);
            break;
        }
    if (!d.dc) {
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = p.w;
        bi.bmiHeader.biHeight = -(p.h - y - (x > 0));
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        void* bits;
        d.dc = CreateCompatibleDC(nullptr);
        d.bitmap = CreateDIBSection(d.dc, &bi, DIB_RGB_COLORS, &bits, p.memory, (DWORD)((y * p.w + x) * 4));
        d.old = SelectObject(d.dc, d.bitmap);
        d.memory = p.memory;
        d.x = x;
        d.y = y;
    }
    SetViewportOrgEx(d.dc, dx, dy, nullptr);
    return d;
}

static HWND Root(HWND w) {
    while (IsPart(w)) w = GetAncestor(w, GA_PARENT);
    return w;
}

static void Cut(HRGN from, const RECT& r, int how) {
    HRGN one = CreateRectRgnIndirect(&r);
    CombineRgn(from, from, one, how);
    DeleteObject(one);
}
static RECT Inside(HWND w) {                           // its inside on Domino's screen
    RECT c;
    GetClientRect(w, &c);
    POINT o = Origin(w);
    return {o.x, o.y, o.x + Normal(c.right), o.y + Normal(c.bottom)};
}

// The part of a window that isn't covered by others inside of the same outermost window. Relative to the window.
static HRGN Visible(HWND w, bool frame, bool children, bool siblings) {
    RECT r = frame ? NormalWindow(w) : Inside(w);
    int left = r.left, top = r.top;
    HRGN all = CreateRectRgnIndirect(&r);
    if (!IsWindowVisible(w)) SetRectRgn(all, 0, 0, 0, 0);
    if (children)
        for (HWND c = GetWindow(w, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
            if ((GetWindowLongPtrA(c, GWL_STYLE) & WS_VISIBLE) && !(GetWindowLongPtrA(c, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) Cut(all, NormalWindow(c), RGN_DIFF);
    for (HWND p = w; IsPart(p); p = GetAncestor(p, GA_PARENT)) {
        if (p == w ? siblings : (GetWindowLongPtrA(p, GWL_STYLE) & WS_CLIPSIBLINGS) != 0)
            for (HWND s = GetWindow(p, GW_HWNDPREV); s; s = GetWindow(s, GW_HWNDPREV))
                if ((GetWindowLongPtrA(s, GWL_STYLE) & WS_VISIBLE) && !(GetWindowLongPtrA(s, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) Cut(all, NormalWindow(s), RGN_DIFF);
        Cut(all, Inside(GetAncestor(p, GA_PARENT)), RGN_AND);
    }
    OffsetRgn(all, -left, -top);
    return all;
}

static bool FitPicture(Window* win, HWND root) {
    RECT c;
    GetClientRect(root, &c);
    Picture& p = win->picture;
    int w = Normal(c.right) + 2 * kMargin, h = Normal(c.bottom) + 2 * kMargin;
    if (p.bits && w <= p.w && h <= p.h) return true;
    Picture larger;
    if (!MakePicture(&larger, (max(w, p.w) + 63) & ~63, (max(h, p.h) + 63) & ~63)) return false;
    GdiFlush();
    for (int y = 0; y < p.h; y++) memcpy(larger.bits + (size_t)y * larger.w, p.bits + (size_t)y * p.w, (size_t)p.w * 4);
    for (size_t i = 0; i < g_unused.size();) {
        if (g_unused[i].memory != p.memory) i++;
        else FreeDC(g_unused[i]), g_unused.erase(g_unused.begin() + i);
    }
    FreePicture(&p);
    p = larger;
    return true;
}

static HDC Lend(HWND w, What what, DWORD flags = 0) {
    Lock l;
    HWND root = Root(w);
    Window* win = Find(root);
    if (!win || !FitPicture(win, root)) return nullptr;
    LONG_PTR style = GetWindowLongPtrA(w, GWL_STYLE);
    RECT r = what == kFrame ? NormalWindow(w) : Inside(w);
    POINT o = Origin(root);
    auto loan = new Loan{};
    loan->window = w;
    loan->root = root;
    loan->what = what;
    loan->flags = flags;
    loan->thread = GetCurrentThreadId();
    loan->w = max(1L, r.right - r.left);
    loan->h = max(1L, r.bottom - r.top);
    loan->d = MakeDC(win->picture, r.left - o.x, r.top - o.y);
    loan->visible = Visible(w, what == kFrame, flags ? (flags & DCX_CLIPCHILDREN) != 0 : what != kFrame && (style & WS_CLIPCHILDREN),
                            flags ? (flags & DCX_CLIPSIBLINGS) != 0 : (style & WS_CLIPSIBLINGS) != 0);
    HDC dc = loan->d.dc;
    POINT shift;
    GetViewportOrgEx(dc, &shift);
    OffsetRgn(loan->visible, shift.x, shift.y);
    SelectClipRgn(dc, loan->visible);
    SaveDC(dc);
    SetBoundsRect(dc, nullptr, DCB_RESET | DCB_ENABLE);
    g_loans[dc] = loan;
    return dc;
}

// At sizes like 150 % a dot of the screen at the left or upper edge of a window can be half its own and half of the
// window around it. It is that window's, so it has to be shown there too. The same goes for a dot at the right or lower
// edge that the window doesn't reach.
static void ShowEdges(HWND w, const RECT& changed, HWND root, const Picture& picture) {   // changed: inside of w
    if (g_percent % 100 == 0) return;
    RECT n = NormalWindow(w), in = Inside(w), r = changed, a, c;
    bool right = changed.right >= in.right - in.left, bottom = changed.bottom >= in.bottom - in.top;
    if (changed.left > 0 && changed.top > 0 && !right && !bottom) return;
    if (Window* win = Find(root); !win || win->box) return;   // Windows draws around the parts of a message box
    POINT o = Origin(root);
    auto strips = [&](HDC dc, const RECT& n, const RECT& r, int realW, int realH, RECT inner) {
        int x = n.left - o.x, y = n.top - o.y, width = max(1L, n.right - n.left), height = max(1L, n.bottom - n.top);
        OffsetRect(&inner, -n.left, -n.top);
        t_inner = inner;
        if (r.top > 0 && r.top * g_percent % 100) Show(dc, picture, x, y, width, height, {r.left - 1, r.top - 1, r.right, r.top}, realW, realH);
        if (r.left > 0 && r.left * g_percent % 100) Show(dc, picture, x, y, width, height, {r.left - 1, r.top - 1, r.left, r.bottom}, realW, realH);
        t_inner = {};
    };
    OffsetRect(&r, in.left - n.left, in.top - n.top);
    GetWindowRect(w, &a);
    GetClientRect(w, &c);
    MapWindowPoints(w, nullptr, (POINT*)&c, 2);
    if (IsPart(w) && (in.left != n.left || in.top != n.top)) {   // its border
        HDC dc = GetWindowDC(w);
        ExcludeClipRect(dc, c.left - a.left, c.top - a.top, c.right - a.left, c.bottom - a.top);
        strips(dc, n, r, a.right - a.left, a.bottom - a.top, in);
        ReleaseDC(w, dc);
    }
    if (!IsPart(w)) return;
    bool before = r.left <= 0 || r.top <= 0;
    HWND parent = GetAncestor(w, GA_PARENT);
    RECT around = Inside(parent), all = {0, 0, around.right - around.left, around.bottom - around.top};
    OffsetRect(&r, n.left - around.left, n.top - around.top);
    OffsetRect(&n, -around.left, -around.top);
    GetClientRect(parent, &c);
    MapWindowPoints(nullptr, parent, (POINT*)&a, 2);
    right = right && a.right < (n.right >= all.right ? c.right : Real(n.right));
    bottom = bottom && a.bottom < (n.bottom >= all.bottom ? c.bottom : Real(n.bottom));
    if (before || right || bottom) {
        HDC dc = GetDCEx(parent, nullptr, DCX_CACHE | DCX_CLIPCHILDREN | DCX_CLIPSIBLINGS);
        RECT inner = n;
        OffsetRect(&inner, around.left, around.top);
        if (before) strips(dc, around, r, c.right, c.bottom, inner);
        t_inner = n;
        int x = around.left - o.x, y = around.top - o.y, width = max(1L, all.right), height = max(1L, all.bottom);
        if (bottom) Show(dc, picture, x, y, width, height, {r.left - 1, n.bottom - 1, n.right, n.bottom}, c.right, c.bottom);
        if (right) Show(dc, picture, x, y, width, height, {n.right - 1, r.top - 1, n.right, n.bottom}, c.right, c.bottom);
        t_inner = {};
        ReleaseDC(parent, dc);
    }
    // Toolbars start above the inside of the bar they are in: then they are at its edge and not at their own.
    if (!IntersectRect(&r, &r, &all)) return;
    ShowEdges(parent, r, root, picture);
}

static void ShowLoan(Loan* loan, const RECT& changed) {
    HWND w = loan->window;
    Window* win = Find(loan->root);
    RECT r, c;
    if (!win || !win->picture.bits || !IsWindow(w)) return;
    GetWindowRect(w, &r);
    GetClientRect(w, &c);
    POINT o = Origin(loan->root);
    GdiFlush();
    if (loan->what == kFrame) {
        MapWindowPoints(w, nullptr, (POINT*)&c, 2);
        RECT n = NormalWindow(w);
        HDC dc = GetWindowDC(w);
        ExcludeClipRect(dc, c.left - r.left, c.top - r.top, c.right - r.left, c.bottom - r.top);
        Show(dc, win->picture, n.left - o.x, n.top - o.y, loan->w, loan->h, changed, r.right - r.left, r.bottom - r.top);
        ReleaseDC(w, dc);
        RECT in = Inside(w), inside = changed;
        OffsetRect(&inside, n.left - in.left, n.top - in.top);
        ShowEdges(w, inside, loan->root, win->picture);
        return;
    }
    RECT n = Inside(w);
    HDC dc = loan->flags ? GetDCEx(w, nullptr, (loan->flags & (DCX_CLIPCHILDREN | DCX_CLIPSIBLINGS | DCX_PARENTCLIP)) | DCX_CACHE) : GetDC(w);
    if (!dc) return;
    if (loan->region) SelectClipRgn(dc, loan->region);
    Show(dc, win->picture, n.left - o.x, n.top - o.y, max(1L, n.right - n.left), max(1L, n.bottom - n.top), changed, c.right, c.bottom);
    if (loan->region) SelectClipRgn(dc, nullptr);
    ReleaseDC(w, dc);
    ShowEdges(w, changed, loan->root, win->picture);
}

static bool Changed(HDC dc, RECT* r) {
    return (GetBoundsRect(dc, r, 0) & DCB_SET) == DCB_SET && r->left < r->right && r->top < r->bottom;
}

static void Return(HDC dc, bool show = true) {
    Lock l;
    auto it = g_loans.find(dc);
    if (it == g_loans.end()) return;
    Loan* loan = it->second;
    g_loans.erase(it);
    RestoreDC(dc, 1);
    RECT r;
    bool changed = Changed(dc, &r);
    if (loan->what == kPaint) {
        r = loan->area;
        changed = r.left < r.right && r.top < r.bottom;
    }
    if (changed && show) ShowLoan(loan, r);
    Window* win = Find(loan->root);
    if (win && win->picture.memory == loan->d.memory) {
        g_unused.push_back(loan->d);
        if (g_unused.size() > 24) FreeDC(g_unused.front()), g_unused.erase(g_unused.begin());
    } else FreeDC(loan->d);
    if (loan->region) DeleteObject(loan->region);
    DeleteObject(loan->visible);
    delete loan;
}

// For an item of a menu, which isn't in any of our windows.
struct ItemPicture {
    Picture picture;
    HDC dc = nullptr;
    int w, h;
    ItemPicture(HWND owner, int width, int height) : w(max(1, width)), h(max(1, height)) {
        if (!MakePicture(&picture, w + 2 * kMargin, h + 2 * kMargin)) return;
        Lock l;
        auto loan = new Loan{};
        loan->window = owner;
        loan->what = kMenuItem;
        loan->d = MakeDC(picture, 0, 0);
        loan->visible = CreateRectRgn(0, 0, w, h);
        dc = loan->d.dc;
        SelectClipRgn(dc, loan->visible);
        SaveDC(dc);
        g_loans[dc] = loan;
    }
    void ShowAt(HDC to, const RECT& r) {
        GdiFlush();
        POINT before;
        OffsetViewportOrgEx(to, r.left, r.top, &before);
        Show(to, picture, 0, 0, w, h, {0, 0, w, h}, r.right - r.left, r.bottom - r.top);
        SetViewportOrgEx(to, before.x, before.y, nullptr);
    }
    ~ItemPicture() {
        if (dc) {
            Lock l;
            Loan* loan = g_loans[dc];
            g_loans.erase(dc);
            FreeDC(loan->d);
            DeleteObject(loan->visible);
            delete loan;
        }
        FreePicture(&picture);
    }
};

// Domino may keep a DC and draw without giving it back.
static void ShowPending() {
    Lock l;
    for (auto& it : g_loans) {
        Loan* loan = it.second;
        if (loan->what != kClient || loan->thread != GetCurrentThreadId()) continue;
        int saved = SaveDC(it.first);
        SetMapMode(it.first, MM_TEXT);
        SetWindowOrgEx(it.first, 0, 0, nullptr);
        SetViewportOrgEx(it.first, 0, 0, nullptr);
        RECT r;
        if (Changed(it.first, &r)) {
            SetBoundsRect(it.first, nullptr, DCB_RESET | DCB_ENABLE);
            ShowLoan(loan, r);
        }
        RestoreDC(it.first, saved);
    }
}
