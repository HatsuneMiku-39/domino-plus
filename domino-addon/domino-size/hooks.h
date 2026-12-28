// Windows' functions as Domino, its controls (comctl32.dll) and our other add-ons see them.
#pragma once
#include <intrin.h>
#pragma intrinsic(_ReturnAddress)

static BYTE* g_controlsEnd = nullptr;
// A message box or Windows' "Open" window uses the same controls in their normal size.
static bool ForWindows(void* caller) {
    if ((BYTE*)caller < (BYTE*)g_controls || (BYTE*)caller >= g_controlsEnd) return false;
    HWND active = GetActiveWindow();
    return active && !Larger(active);
}
#define FOR_WINDOWS ForWindows(_ReturnAddress())

// ------------------------------------------------------------------------------------ drawing --
static HDC WINAPI MyBeginPaint(HWND w, PAINTSTRUCT* ps) {
    Window* win = Find(w);
    if (!win) return BeginPaint(w, ps);
    HRGN part = CreateRectRgn(0, 0, 0, 0);
    GetUpdateRgn(w, part, FALSE);
    PAINTSTRUCT real;
    win->painting = true;
    HDC realDC = BeginPaint(w, &real);
    if (win = Find(w); win) win->painting = false;
    HDC dc = realDC && win ? Lend(w, kPaint) : nullptr;
    *ps = real;
    if (!dc) {
        DeleteObject(part);
        return realDC;
    }
    Loan* loan = LoanOf(dc);
    loan->ps = real;
    RECT area = NormalArea(real.rcPaint), all;
    GetClipBox(dc, &all);
    IntersectRect(&loan->area, &area, &all);
    HRGN here = Convert(part, NormalArea);
    if (GetRgnBox(here, &area) != NULLREGION) CombineRgn(loan->visible, loan->visible, here, RGN_AND);
    if (IsRectEmpty(&loan->area)) SetRectRgn(loan->visible, 0, 0, 0, 0);   // nothing to draw: it wouldn't be shown either
    SelectClipRgn(dc, loan->visible);
    SaveDC(dc);
    DeleteObject(here);
    loan->region = Convert(part, OneMore);             // a dot on the screen can belong to two of Domino's
    if (GetRgnBox(loan->region, &area) == NULLREGION) {
        DeleteObject(loan->region);
        loan->region = nullptr;
    }
    DeleteObject(part);
    ps->hdc = dc;
    ps->rcPaint = loan->area;
    return dc;
}

static BOOL WINAPI MyEndPaint(HWND w, const PAINTSTRUCT* ps) {
    Loan* loan = LoanOf(ps->hdc);
    if (!loan || loan->what != kPaint) return EndPaint(w, ps);
    PAINTSTRUCT real = loan->ps;
    Return(ps->hdc);
    return EndPaint(w, &real);
}

static HDC WINAPI MyGetDC(HWND w) { return Larger(w) ? Lend(w, kClient) : GetDC(w); }
static HDC WINAPI MyGetWindowDC(HWND w) { return Larger(w) && IsPart(w) ? Lend(w, kFrame) : GetWindowDC(w); }
static HDC WINAPI MyGetDCEx(HWND w, HRGN r, DWORD flags) {
    if (!Larger(w)) return GetDCEx(w, r, flags);
    if (flags & DCX_WINDOW) return IsPart(w) ? Lend(w, kFrame) : GetDCEx(w, r, flags);
    return Lend(w, kClient, flags);
}
static int WINAPI MyReleaseDC(HWND w, HDC dc) {
    if (!LoanOf(dc)) return ReleaseDC(w, dc);
    Return(dc);
    return 1;
}
static BOOL WINAPI MyScrollDC(HDC dc, int dx, int dy, const RECT* scroll, const RECT* clip, HRGN rgn, RECT* update) {
    if (!LoanOf(dc)) return ScrollDC(dc, dx, dy, scroll, clip, rgn, update);
    RECT all, from, to;
    GetClipBox(dc, &all);
    if (clip) IntersectRect(&all, &all, clip);
    from = scroll ? *scroll : all;
    IntersectRect(&from, &from, &all);
    to = from;
    OffsetRect(&to, dx, dy);
    IntersectRect(&to, &to, &all);
    MyBitBlt(dc, to.left, to.top, to.right - to.left, to.bottom - to.top, dc, to.left - dx, to.top - dy, SRCCOPY);
    HRGN open = CreateRectRgnIndirect(&from), done = CreateRectRgnIndirect(&to);
    CombineRgn(open, open, done, RGN_DIFF);
    if (rgn) CombineRgn(rgn, open, nullptr, RGN_COPY);
    if (update) GetRgnBox(open, update);
    DeleteObject(open);
    DeleteObject(done);
    return TRUE;
}

// "No clipping" means: the whole window, but nothing outside of it.
static int WINAPI MyExtSelectClipRgn(HDC dc, HRGN r, int mode) {
    Loan* loan = LoanOf(dc);
    if (!loan) return ExtSelectClipRgn(dc, r, mode);
    if (!r || mode == RGN_COPY) {
        int kind = SelectClipRgn(dc, loan->visible);
        return r ? ExtSelectClipRgn(dc, r, RGN_AND) : kind;
    }
    int kind = ExtSelectClipRgn(dc, r, mode);
    return mode == RGN_AND || mode == RGN_DIFF ? kind : ExtSelectClipRgn(dc, loan->visible, RGN_AND);
}
static int WINAPI MySelectClipRgn(HDC dc, HRGN r) { return MyExtSelectClipRgn(dc, r, RGN_COPY); }

static BOOL WINAPI MyInvalidateRect(HWND w, const RECT* r, BOOL erase) {
    if (!r || !Larger(w)) return InvalidateRect(w, r, erase);
    RECT real = RealArea(*r);
    return InvalidateRect(w, &real, erase);
}
static BOOL WINAPI MyValidateRect(HWND w, const RECT* r) {
    if (!r || !Larger(w)) return ValidateRect(w, r);
    RECT real = RealArea(*r);
    return ValidateRect(w, &real);
}
static BOOL WINAPI MyInvalidateRgn(HWND w, HRGN r, BOOL erase) {
    if (!r || !Larger(w)) return InvalidateRgn(w, r, erase);
    HRGN real = Convert(r, RealArea);
    BOOL ok = InvalidateRgn(w, real, erase);
    DeleteObject(real);
    return ok;
}
static BOOL WINAPI MyRedrawWindow(HWND w, const RECT* r, HRGN rgn, UINT flags) {
    if (!Larger(w) || (!r && !rgn)) return RedrawWindow(w, r, rgn, flags);
    RECT real = r ? RealArea(*r) : RECT{};
    HRGN realRgn = rgn ? Convert(rgn, RealArea) : nullptr;
    BOOL ok = RedrawWindow(w, r ? &real : nullptr, realRgn, flags);
    if (realRgn) DeleteObject(realRgn);
    return ok;
}
static BOOL WINAPI MyGetUpdateRect(HWND w, RECT* r, BOOL erase) {
    BOOL any = GetUpdateRect(w, r, erase);
    if (r && Larger(w)) *r = NormalArea(*r);
    return any;
}
static int WINAPI MyGetUpdateRgn(HWND w, HRGN r, BOOL erase) {
    int kind = GetUpdateRgn(w, r, erase);
    if (!Larger(w) || kind == NULLREGION || kind == ERROR) return kind;
    HRGN n = Convert(r, NormalArea);
    kind = CombineRgn(r, n, nullptr, RGN_COPY);
    DeleteObject(n);
    return kind;
}
static int WINAPI MySetWindowRgn(HWND w, HRGN r, BOOL draw) {
    if (!r || !Larger(w)) return SetWindowRgn(w, r, draw);
    HRGN real = Convert(r, RealArea);
    DeleteObject(r);
    return SetWindowRgn(w, real, draw);
}
static int WINAPI MyGetWindowRgn(HWND w, HRGN r) {
    int kind = GetWindowRgn(w, r);
    if (!Larger(w) || kind == ERROR || kind == NULLREGION) return kind;
    HRGN n = Convert(r, NormalArea);
    kind = CombineRgn(r, n, nullptr, RGN_COPY);
    DeleteObject(n);
    return kind;
}

static int Scroll(HWND w, int dx, int dy, const RECT* scroll, const RECT* clip, HRGN rgn, RECT* update, UINT flags) {
    RECT all, area, waiting;
    GetClientRect(w, &all);
    all = {0, 0, Normal(all.right), Normal(all.bottom)};
    area = all;
    if (scroll) IntersectRect(&area, &area, scroll);
    if (clip) IntersectRect(&area, &area, clip);
    HRGN old = CreateRectRgn(0, 0, 0, 0), open = CreateRectRgn(0, 0, 0, 0);
    bool dirty = MyGetUpdateRgn(w, old, FALSE) > NULLREGION && GetRgnBox(old, &waiting) != NULLREGION;
    HDC dc = Lend(w, kClient, flags & SW_SCROLLCHILDREN ? 0 : DCX_CLIPCHILDREN);
    if (!dc) return ERROR;
    MyScrollDC(dc, dx, dy, scroll, clip, open, nullptr);
    if (flags & SW_SCROLLCHILDREN)
        for (HWND c = GetWindow(w, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
            RECT r;
            GetWindowRect(c, &r);
            MapWindowPoints(nullptr, w, (POINT*)&r, 2);
            RECT n = {Normal(r.left), Normal(r.top), NormalUp(r.right), NormalUp(r.bottom)}, both;
            if (scroll && !IntersectRect(&both, &n, scroll)) continue;
            SetWindowPos(c, nullptr, Real(n.left + dx), Real(n.top + dy), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    SetBoundsRect(dc, &area, DCB_ACCUMULATE);
    Return(dc);
    if (dirty) {                                       // what still had to be drawn has moved, too
        OffsetRgn(old, dx, dy);
        CombineRgn(open, open, old, RGN_OR);
    }
    if (rgn) CombineRgn(rgn, open, nullptr, RGN_COPY);
    if (update) GetRgnBox(open, update);
    if (flags & SW_INVALIDATE) MyInvalidateRgn(w, open, (flags & SW_ERASE) != 0);
    int kind = GetRgnBox(open, &waiting);
    DeleteObject(old);
    DeleteObject(open);
    return kind;
}
static BOOL WINAPI MyScrollWindow(HWND w, int dx, int dy, const RECT* scroll, const RECT* clip) {
    if (!Larger(w)) return ScrollWindow(w, dx, dy, scroll, clip);
    return Scroll(w, dx, dy, scroll, clip, nullptr, nullptr, SW_INVALIDATE | SW_ERASE | (scroll ? 0 : SW_SCROLLCHILDREN)) != ERROR;
}
static int WINAPI MyScrollWindowEx(HWND w, int dx, int dy, const RECT* scroll, const RECT* clip, HRGN rgn, RECT* update, UINT flags) {
    if (!Larger(w)) return ScrollWindowEx(w, dx, dy, scroll, clip, rgn, update, flags);
    return Scroll(w, dx, dy, scroll, clip, rgn, update, flags);
}

// ---------------------------------------------------------------------------------- positions --
static BOOL WINAPI MyGetClientRect(HWND w, RECT* r) {
    if (!GetClientRect(w, r)) return FALSE;
    if (Larger(w)) r->right = Normal(r->right), r->bottom = Normal(r->bottom);
    return TRUE;
}
static BOOL WINAPI MyGetWindowRect(HWND w, RECT* r) {
    if (!GetWindowRect(w, r)) return FALSE;
    if (Larger(w)) *r = NormalWindow(w);
    else if (InImage(_ReturnAddress())) *r = {Normal(r->left), Normal(r->top), Normal(r->right), Normal(r->bottom)};
    return TRUE;
}
static BOOL WINAPI MyGetWindowInfo(HWND w, WINDOWINFO* i) {
    if (!GetWindowInfo(w, i)) return FALSE;
    if (!Larger(w)) return TRUE;
    POINT o = Origin(w);
    i->rcWindow = NormalWindow(w);
    i->rcClient = {o.x, o.y, o.x + Normal(i->rcClient.right - i->rcClient.left), o.y + Normal(i->rcClient.bottom - i->rcClient.top)};
    return TRUE;
}
static BOOL WINAPI MyClientToScreen(HWND w, POINT* p) {
    if (!Larger(w)) return ClientToScreen(w, p);
    POINT o = Origin(w);
    p->x += o.x, p->y += o.y;
    return TRUE;
}
static BOOL WINAPI MyScreenToClient(HWND w, POINT* p) {
    if (!Larger(w)) return ScreenToClient(w, p);
    POINT o = Origin(w);
    p->x -= o.x, p->y -= o.y;
    return TRUE;
}
static int WINAPI MyMapWindowPoints(HWND from, HWND to, POINT* p, UINT n) {
    if (!Larger(from) && !Larger(to)) return MapWindowPoints(from, to, p, n);
    HWND screen = GetDesktopWindow();
    auto origin = [&](HWND w) {
        if (!w || w == screen) return POINT{0, 0};
        if (Larger(w)) return Origin(w);
        POINT o = RealOrigin(w);
        return POINT{Normal(o.x), Normal(o.y)};
    };
    POINT a = origin(from), b = origin(to);
    for (UINT i = 0; i < n; i++) p[i].x += a.x - b.x, p[i].y += a.y - b.y;
    return MAKELONG(a.x - b.x, a.y - b.y);
}
// The open list of a field has to touch it exactly, also at sizes in between.
static Place AtField(HWND list, const Place& n, Place p) {
    char cls[32] = "";
    HWND field = t_window;
    if (IsPart(list) || !Larger(field) || !GetClassNameA(list, cls, sizeof cls) || _stricmp(cls, "ComboLBox")) return p;
    if (!GetClassNameA(field, cls, sizeof cls) || !StrStrIA(cls, "ComboBox")) return p;
    RECT f = NormalWindow(field), r;
    GetWindowRect(field, &r);
    p.x = r.left + Real(n.x - f.left);
    if (n.y >= f.bottom - 1) p.y = r.bottom + Real(n.y - f.bottom);
    else if (n.y + n.h <= f.top + 1) p.y = r.top - p.h;
    return p;
}
static BOOL WINAPI MySetWindowPos(HWND w, HWND after, int x, int y, int cx, int cy, UINT flags) {
    if (!Larger(w)) return SetWindowPos(w, after, x, y, cx, cy, flags);
    Place p = ToReal(w, {x, y, cx, cy});
    if (!(flags & (SWP_NOMOVE | SWP_NOSIZE))) p = AtField(w, {x, y, cx, cy}, p);
    return SetWindowPos(w, after, p.x, p.y, p.w, p.h, flags);
}
static BOOL WINAPI MyMoveWindow(HWND w, int x, int y, int cx, int cy, BOOL draw) {
    if (!Larger(w)) return MoveWindow(w, x, y, cx, cy, draw);
    Place p = ToReal(w, {x, y, cx, cy});
    return MoveWindow(w, p.x, p.y, p.w, p.h, draw);
}
static HDWP WINAPI MyDeferWindowPos(HDWP d, HWND w, HWND after, int x, int y, int cx, int cy, UINT flags) {
    if (!Larger(w)) return DeferWindowPos(d, w, after, x, y, cx, cy, flags);
    Place p = ToReal(w, {x, y, cx, cy});
    return DeferWindowPos(d, w, after, p.x, p.y, p.w, p.h, flags);
}
static RECT NormalFrame(HWND w) {                      // also while the window is minimized
    auto style = (DWORD)GetWindowLongPtrA(w, GWL_STYLE);
    return FrameFor(style, (DWORD)GetWindowLongPtrA(w, GWL_EXSTYLE), !(style & WS_CHILD) && GetMenu(w));
}
static BOOL WINAPI MyGetWindowPlacement(HWND w, WINDOWPLACEMENT* p) {
    if (!GetWindowPlacement(w, p)) return FALSE;
    RECT& r = p->rcNormalPosition;
    if (Larger(w)) {
        Place n = ToNormal({r.left, r.top, r.right - r.left, r.bottom - r.top}, IsPart(w), NormalFrame(w));
        r = {n.x, n.y, n.x + n.w, n.y + n.h};
    }
    return TRUE;
}
static BOOL WINAPI MySetWindowPlacement(HWND w, const WINDOWPLACEMENT* given) {
    if (!Larger(w)) return SetWindowPlacement(w, given);
    WINDOWPLACEMENT p = *given;
    RECT& r = p.rcNormalPosition;
    Place n = ToReal({r.left, r.top, r.right - r.left, r.bottom - r.top}, IsPart(w), NormalFrame(w));
    r = {n.x, n.y, n.x + n.w, n.y + n.h};
    MONITORINFO m = {sizeof m};
    if (!IsPart(w) && GetMonitorInfoA(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &m)) {   // the larger window has to fit
        RECT a = m.rcWork;
        int cx = min(r.right - r.left, a.right - a.left), cy = min(r.bottom - r.top, a.bottom - a.top);
        int x = max(a.left, min(r.left, a.right - cx)), y = max(a.top, min(r.top, a.bottom - cy));
        r = {x, y, x + cx, y + cy};
    }
    return SetWindowPlacement(w, &p);
}
static BOOL WINAPI MyAnimateWindow(HWND w, DWORD time, DWORD flags) {
    if (!Larger(w)) return AnimateWindow(w, time, flags);
    ShowWindow(w, flags & AW_HIDE ? SW_HIDE : SW_SHOWNA);
    return TRUE;
}
static BOOL WINAPI MyGetMenuBarInfo(HWND w, LONG object, LONG item, MENUBARINFO* i) {
    if (!GetMenuBarInfo(w, object, item, i)) return FALSE;
    if (Larger(w)) {
        RECT real, normal = NormalWindow(w);
        GetWindowRect(w, &real);
        OffsetRect(&i->rcBar, normal.left - real.left, normal.top - real.top);
    }
    return TRUE;
}

static int Drawn(HWND w, int bar, int done) {
    if (bar != SB_CTL && Larger(w) && IsPart(w)) DrawBars(w);
    return done;
}
static bool OurBar(HWND w, int bar) { return bar != SB_CTL && Larger(w) && IsPart(w); }
static int WINAPI MySetScrollInfo(HWND w, int bar, const SCROLLINFO* i, BOOL draw) { return Drawn(w, bar, SetScrollInfo(w, bar, i, draw && !OurBar(w, bar))); }
static int WINAPI MySetScrollPos(HWND w, int bar, int pos, BOOL draw) { return Drawn(w, bar, SetScrollPos(w, bar, pos, draw && !OurBar(w, bar))); }
static BOOL WINAPI MySetScrollRange(HWND w, int bar, int a, int b, BOOL draw) { return Drawn(w, bar, SetScrollRange(w, bar, a, b, draw && !OurBar(w, bar))); }
static BOOL WINAPI MyEnableScrollBar(HWND w, UINT bar, UINT arrows) { return Drawn(w, (int)bar, EnableScrollBar(w, bar, arrows)); }
static BOOL WINAPI MyGetScrollInfo(HWND w, int bar, SCROLLINFO* i) {
    BOOL ok = GetScrollInfo(w, bar, i);
    if (ok && (i->fMask & SIF_TRACKPOS) && t_drag.w == w && t_drag.part == 3 && bar == (t_drag.up ? SB_VERT : SB_HORZ)) i->nTrackPos = t_drag.pos;
    return ok;
}

// ------------------------------------------------------------------------------ mouse, screen --
static BOOL WINAPI MyGetCursorPos(POINT* p) {
    if (!GetCursorPos(p)) return FALSE;
    if (!FOR_WINDOWS) *p = NormalPoint(*p);
    return TRUE;
}
static BOOL WINAPI MySetCursorPos(int x, int y) {
    if (FOR_WINDOWS) return SetCursorPos(x, y);
    POINT p = RealPoint({x, y});
    return SetCursorPos(p.x, p.y);
}
static DWORD WINAPI MyGetMessagePos() {
    DWORD p = GetMessagePos();
    return FOR_WINDOWS ? p : (DWORD)Pack(NormalPoint(Unpack(p)));
}
static HWND WINAPI MyWindowFromPoint(POINT p) { return WindowFromPoint(FOR_WINDOWS ? p : RealPoint(p)); }
static HWND WINAPI MyChildWindowFromPoint(HWND w, POINT p) {
    return ChildWindowFromPoint(w, Larger(w) ? POINT{Real(p.x), Real(p.y)} : p);
}
static HWND WINAPI MyRealChildWindowFromPoint(HWND w, POINT p) {
    return RealChildWindowFromPoint(w, Larger(w) ? POINT{Real(p.x), Real(p.y)} : p);
}
static BOOL WINAPI MyDragDetect(HWND w, POINT p) { return DragDetect(w, Larger(w) ? RealPoint(p) : p); }
static HMONITOR WINAPI MyMonitorFromPoint(POINT p, DWORD flags) { return MonitorFromPoint(FOR_WINDOWS ? p : RealPoint(p), flags); }
static HMONITOR WINAPI MyMonitorFromRect(const RECT* r, DWORD flags) {
    RECT real = FOR_WINDOWS ? *r : RealArea(*r);
    return MonitorFromRect(&real, flags);
}
static void NormalMonitor(MONITORINFO* i) {
    for (RECT* r : {&i->rcMonitor, &i->rcWork}) *r = {Normal(r->left), Normal(r->top), Normal(r->right), Normal(r->bottom)};
}
static BOOL WINAPI MyGetMonitorInfoA(HMONITOR m, MONITORINFO* i) {
    if (!GetMonitorInfoA(m, i)) return FALSE;
    if (!FOR_WINDOWS) NormalMonitor(i);
    return TRUE;
}
static BOOL WINAPI MyGetMonitorInfoW(HMONITOR m, MONITORINFO* i) {
    if (!GetMonitorInfoW(m, i)) return FALSE;
    if (!FOR_WINDOWS) NormalMonitor(i);
    return TRUE;
}
static int NormalMetric(int which, int n) {
    static const int kScreen[] = {SM_CXSCREEN, SM_CYSCREEN, SM_CXFULLSCREEN, SM_CYFULLSCREEN, SM_CXMAXIMIZED, SM_CYMAXIMIZED, SM_CXMAXTRACK, SM_CYMAXTRACK,
                                  SM_XVIRTUALSCREEN, SM_YVIRTUALSCREEN, SM_CXVIRTUALSCREEN, SM_CYVIRTUALSCREEN};
    for (int k : kScreen) if (k == which) return Normal(n);
    return n;
}
static int WINAPI MyGetSystemMetrics(int which) {
    int n = GetSystemMetrics(which);
    return FOR_WINDOWS ? n : NormalMetric(which, n);
}
static BOOL WINAPI MySystemParametersInfoA(UINT what, UINT n, void* p, UINT flags) {
    BOOL ok = SystemParametersInfoA(what, n, p, flags);
    if (ok && what == SPI_GETWORKAREA && !FOR_WINDOWS) *(RECT*)p = {Normal(((RECT*)p)->left), Normal(((RECT*)p)->top), Normal(((RECT*)p)->right), Normal(((RECT*)p)->bottom)};
    return ok;
}
static BOOL WINAPI MySystemParametersInfoW(UINT what, UINT n, void* p, UINT flags) {
    BOOL ok = SystemParametersInfoW(what, n, p, flags);
    if (ok && what == SPI_GETWORKAREA && !FOR_WINDOWS) *(RECT*)p = {Normal(((RECT*)p)->left), Normal(((RECT*)p)->top), Normal(((RECT*)p)->right), Normal(((RECT*)p)->bottom)};
    return ok;
}
static BOOL WINAPI MyTrackPopupMenu(HMENU m, UINT flags, int x, int y, int zero, HWND w, const RECT* r) {
    if (!Larger(w)) return TrackPopupMenu(m, flags, x, y, zero, w, r);
    POINT p = RealPoint({x, y});
    return TrackPopupMenu(m, flags, p.x, p.y, zero, w, r);
}
static BOOL WINAPI MyTrackPopupMenuEx(HMENU m, UINT flags, int x, int y, HWND w, TPMPARAMS* t) {
    if (!Larger(w)) return TrackPopupMenuEx(m, flags, x, y, w, t);
    POINT p = RealPoint({x, y});
    TPMPARAMS real = {sizeof real};
    if (t) real.rcExclude = RealArea(t->rcExclude);
    return TrackPopupMenuEx(m, flags, p.x, p.y, w, t ? &real : nullptr);
}

static bool g_largerCaret = false;
static BOOL WINAPI MyCreateCaret(HWND w, HBITMAP b, int cx, int cy) {
    g_largerCaret = Larger(w);
    return g_largerCaret ? CreateCaret(w, b, Real(max(1, cx)), Real(cy)) : CreateCaret(w, b, cx, cy);
}
static BOOL WINAPI MySetCaretPos(int x, int y) { return g_largerCaret ? SetCaretPos(Real(x), Real(y)) : SetCaretPos(x, y); }
static BOOL WINAPI MyGetCaretPos(POINT* p) {
    BOOL ok = GetCaretPos(p);
    if (ok && g_largerCaret) *p = {Normal(p->x), Normal(p->y)};
    return ok;
}

// ----------------------------------------------------------------------------------- messages --
static thread_local MSG t_got;                         // the last one Domino got, with its real position
static thread_local LPARAM t_gotReal = 0;

static BOOL Got(MSG* m, BOOL result) {
    if (result <= 0 || !m || !Larger(m->hwnd) || !(MouseInside(m->message) || MouseOnScreen(m->message))) return result;
    t_gotReal = m->lParam;
    m->lParam = MouseToNormal(m->hwnd, m->message, m->lParam);
    m->pt = NormalPoint(m->pt);
    t_got = *m;
    return result;
}
static MSG Given(const MSG* m) {
    MSG r = *m;
    if (!Larger(m->hwnd) || !(MouseInside(m->message) || MouseOnScreen(m->message))) return r;
    bool same = m->hwnd == t_got.hwnd && m->message == t_got.message && m->time == t_got.time && m->lParam == t_got.lParam;
    r.lParam = same ? t_gotReal : MouseToReal(m->hwnd, m->message, m->lParam);
    return r;
}
static BOOL WINAPI MyGetMessageA(MSG* m, HWND w, UINT a, UINT b) { ShowPending(); return Got(m, GetMessageA(m, w, a, b)); }
static BOOL WINAPI MyGetMessageW(MSG* m, HWND w, UINT a, UINT b) { ShowPending(); return Got(m, GetMessageW(m, w, a, b)); }
static BOOL WINAPI MyPeekMessageA(MSG* m, HWND w, UINT a, UINT b, UINT r) { ShowPending(); return Got(m, PeekMessageA(m, w, a, b, r)); }
static BOOL WINAPI MyPeekMessageW(MSG* m, HWND w, UINT a, UINT b, UINT r) { ShowPending(); return Got(m, PeekMessageW(m, w, a, b, r)); }
static LRESULT WINAPI MyDispatchMessageA(const MSG* m) { MSG r = Given(m); return DispatchMessageA(&r); }
static LRESULT WINAPI MyDispatchMessageW(const MSG* m) { MSG r = Given(m); return DispatchMessageW(&r); }

static BOOL WINAPI MyIsDialogMessageA(HWND w, MSG* m) { MSG r = Given(m); return IsDialogMessageA(w, &r); }   // passes it on itself
static BOOL WINAPI MyIsDialogMessageW(HWND w, MSG* m) { MSG r = Given(m); return IsDialogMessageW(w, &r); }

static LPARAM Sent(HWND w, UINT msg, LPARAM lp) { return (MouseInside(msg) || MouseOnScreen(msg)) && Larger(w) ? MouseToReal(w, msg, lp) : lp; }
static LRESULT WINAPI MySendMessageA(HWND w, UINT m, WPARAM wp, LPARAM lp) { return SendMessageA(w, m, wp, Sent(w, m, lp)); }
static LRESULT WINAPI MySendMessageW(HWND w, UINT m, WPARAM wp, LPARAM lp) { return SendMessageW(w, m, wp, Sent(w, m, lp)); }
static BOOL WINAPI MyPostMessageA(HWND w, UINT m, WPARAM wp, LPARAM lp) { return PostMessageA(w, m, wp, Sent(w, m, lp)); }
static BOOL WINAPI MyPostMessageW(HWND w, UINT m, WPARAM wp, LPARAM lp) { return PostMessageW(w, m, wp, Sent(w, m, lp)); }

static LRESULT WINAPI MyDefWindowProcA(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    return ToWindows(w, m, wp, lp, [&](LPARAM l) { return DefWindowProcA(w, m, wp, l); });
}
static LRESULT WINAPI MyDefWindowProcW(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    return ToWindows(w, m, wp, lp, [&](LPARAM l) { return DefWindowProcW(w, m, wp, l); });
}
static LRESULT WINAPI MyCallWindowProcA(WNDPROC p, HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (!Larger(w) || !WindowsOwn(w, p)) return CallWindowProcA(p, w, m, wp, lp);
    return ToWindows(w, m, wp, lp, [&](LPARAM l) { return CallWindowProcA(p, w, m, wp, l); });
}
static LRESULT WINAPI MyCallWindowProcW(WNDPROC p, HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (!Larger(w) || !WindowsOwn(w, p)) return CallWindowProcW(p, w, m, wp, lp);
    return ToWindows(w, m, wp, lp, [&](LPARAM l) { return CallWindowProcW(p, w, m, wp, l); });
}

// Somebody puts a window procedure in front: it goes behind ours.
template <class F> static LONG_PTR Behind(HWND w, F change) {
    Window* win = Find(w);
    if (win->unicode) SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)win->proc);
    else SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)win->proc);
    LONG_PTR done = change();
    PutProc(w, win);
    return done;
}
static LONG_PTR WINAPI MySetWindowLongPtrA(HWND w, int i, LONG_PTR v) {
    return i == GWLP_WNDPROC && Larger(w) ? Behind(w, [&] { return SetWindowLongPtrA(w, i, v); }) : SetWindowLongPtrA(w, i, v);
}
static LONG_PTR WINAPI MySetWindowLongPtrW(HWND w, int i, LONG_PTR v) {
    return i == GWLP_WNDPROC && Larger(w) ? Behind(w, [&] { return SetWindowLongPtrW(w, i, v); }) : SetWindowLongPtrW(w, i, v);
}
static LONG_PTR WINAPI MyGetWindowLongPtrA(HWND w, int i) {
    return i == GWLP_WNDPROC && Larger(w) ? Behind(w, [&] { return GetWindowLongPtrA(w, i); }) : GetWindowLongPtrA(w, i);
}
static LONG_PTR WINAPI MyGetWindowLongPtrW(HWND w, int i) {
    return i == GWLP_WNDPROC && Larger(w) ? Behind(w, [&] { return GetWindowLongPtrW(w, i); }) : GetWindowLongPtrW(w, i);
}

static int WINAPI MyMessageBoxA(HWND w, LPCSTR text, LPCSTR title, UINT type) {
    t_box = true;
    int done = MessageBoxA(w, text, title, type);
    t_box = false;
    return done;
}
static int WINAPI MyMessageBoxW(HWND w, LPCWSTR text, LPCWSTR title, UINT type) {
    t_box = true;
    int done = MessageBoxW(w, text, title, type);
    t_box = false;
    return done;
}

struct Building {
    bool before = t_dialog;
    Building() { t_dialog = true; }
    ~Building() { t_dialog = before; }
};
static HWND WINAPI MyCreateDialogIndirectParamA(HINSTANCE i, LPCDLGTEMPLATEA t, HWND w, DLGPROC p, LPARAM lp) {
    Building b;
    return CreateDialogIndirectParamA(i, t, w, p, lp);
}
static HWND WINAPI MyCreateDialogIndirectParamW(HINSTANCE i, LPCDLGTEMPLATEW t, HWND w, DLGPROC p, LPARAM lp) {
    Building b;
    return CreateDialogIndirectParamW(i, t, w, p, lp);
}
static HWND WINAPI MyCreateWindowExA(DWORD ex, LPCSTR c, LPCSTR t, DWORD s, int x, int y, int cx, int cy, HWND p, HMENU m, HINSTANCE i, void* v) {
    bool before = t_dialog;
    t_dialog = false;
    HWND w = CreateWindowExA(ex, c, t, s, x, y, cx, cy, p, m, i, v);
    t_dialog = before;
    return w;
}
static HWND WINAPI MyCreateWindowExW(DWORD ex, LPCWSTR c, LPCWSTR t, DWORD s, int x, int y, int cx, int cy, HWND p, HMENU m, HINSTANCE i, void* v) {
    bool before = t_dialog;
    t_dialog = false;
    HWND w = CreateWindowExW(ex, c, t, s, x, y, cx, cy, p, m, i, v);
    t_dialog = before;
    return w;
}
static void* WINAPI MyBeginBufferedAnimation() { return nullptr; }   // these draw past us

static FARPROC WINAPI MyGetProcAddress(HMODULE m, LPCSTR name);   // Domino asks for the screens and the text of its menus this way

#define MINE(name) {#name, (void*)&My##name}
static const struct { const char* name; void* ours; } kHooks[] = {
    MINE(BeginPaint), MINE(EndPaint), MINE(GetDC), MINE(GetWindowDC), MINE(GetDCEx), MINE(ReleaseDC), MINE(ScrollDC), MINE(SelectClipRgn), MINE(ExtSelectClipRgn), MINE(InvalidateRect),
    MINE(ValidateRect), MINE(InvalidateRgn), MINE(RedrawWindow), MINE(GetUpdateRect), MINE(GetUpdateRgn), MINE(SetWindowRgn), MINE(GetWindowRgn),
    MINE(ScrollWindow), MINE(ScrollWindowEx), MINE(GetClientRect), MINE(GetWindowRect), MINE(GetWindowInfo), MINE(ClientToScreen), MINE(ScreenToClient),
    MINE(MapWindowPoints), MINE(SetWindowPos), MINE(MoveWindow), MINE(DeferWindowPos), MINE(GetWindowPlacement), MINE(SetWindowPlacement),
    MINE(AnimateWindow), MINE(GetMenuBarInfo), MINE(GetCursorPos), MINE(SetCursorPos), MINE(GetMessagePos), MINE(WindowFromPoint),
    MINE(ChildWindowFromPoint), MINE(RealChildWindowFromPoint), MINE(DragDetect), MINE(MonitorFromPoint), MINE(MonitorFromRect), MINE(GetMonitorInfoA),
    MINE(GetMonitorInfoW), MINE(GetSystemMetrics), MINE(SystemParametersInfoA), MINE(SystemParametersInfoW), MINE(TrackPopupMenu), MINE(TrackPopupMenuEx),
    MINE(SetScrollInfo), MINE(SetScrollPos), MINE(SetScrollRange), MINE(EnableScrollBar), MINE(GetScrollInfo), MINE(CreateCaret), MINE(MessageBoxA), MINE(MessageBoxW), MINE(SetCaretPos), MINE(GetCaretPos), MINE(GetMessageA), MINE(GetMessageW), MINE(PeekMessageA), MINE(PeekMessageW),
    MINE(DispatchMessageA), MINE(DispatchMessageW), MINE(IsDialogMessageA), MINE(IsDialogMessageW), MINE(SendMessageA), MINE(SendMessageW), MINE(PostMessageA), MINE(PostMessageW),
    MINE(DefWindowProcA), MINE(DefWindowProcW), MINE(CallWindowProcA), MINE(CallWindowProcW), MINE(SetWindowLongPtrA), MINE(SetWindowLongPtrW),
    MINE(GetWindowLongPtrA), MINE(GetWindowLongPtrW), MINE(CreateDialogIndirectParamA), MINE(CreateDialogIndirectParamW), MINE(CreateWindowExA),
    MINE(ExtTextOutA), MINE(ExtTextOutW), MINE(TextOutA), MINE(TextOutW), MINE(DrawTextA), MINE(DrawTextW), MINE(DrawTextExA), MINE(DrawTextExW), MINE(TabbedTextOutA),
    MINE(TabbedTextOutW), MINE(DrawThemeText), MINE(DrawThemeTextEx), MINE(DrawStateW), MINE(BitBlt), MINE(EndBufferedPaint),
    MINE(CreateWindowExW), MINE(BeginBufferedAnimation), MINE(GetProcAddress)};

static FARPROC WINAPI MyGetProcAddress(HMODULE m, LPCSTR name) {
    FARPROC f = GetProcAddress(m, name);
    if (!f || !((ULONG_PTR)name >> 16) || !InImage(_ReturnAddress())) return f;
    if (m == GetModuleHandleA("uxtheme.dll") && !strcmp(name, "DrawThemeText")) return (FARPROC)&MyDrawThemeText;   // for its menus
    if (m == GetModuleHandleA("user32.dll"))
        for (auto& h : kHooks) if (!strcmp(h.name, name)) return (FARPROC)h.ours;
    return f;
}

// A module gets our functions instead of Windows', only in memory.
static int Adopt(HMODULE module) {
    auto base = (BYTE*)module;
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    int n = 0;
    auto table = [&](DWORD names, DWORD slots) {
        auto name = (IMAGE_THUNK_DATA*)(base + names);
        auto slot = (void**)(base + slots);
        for (; name->u1.AddressOfData; name++, slot++) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal)) continue;
            auto s = (const char*)((IMAGE_IMPORT_BY_NAME*)(base + name->u1.AddressOfData))->Name;
            for (auto& h : kHooks) {
                DWORD old;
                if (strcmp(s, h.name) || !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) continue;
                *slot = h.ours;
                VirtualProtect(slot, sizeof(void*), old, &old);
                n++;
            }
        }
    };
    auto& in = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (in.VirtualAddress)
        for (auto d = (IMAGE_IMPORT_DESCRIPTOR*)(base + in.VirtualAddress); d->Name; d++)
            if (d->OriginalFirstThunk) table(d->OriginalFirstThunk, d->FirstThunk);
    auto& late = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
    if (late.VirtualAddress)
        for (auto d = (IMAGE_DELAYLOAD_DESCRIPTOR*)(base + late.VirtualAddress); d->DllNameRVA; d++) table(d->ImportNameTableRVA, d->ImportAddressTableRVA);
    return n;
}
