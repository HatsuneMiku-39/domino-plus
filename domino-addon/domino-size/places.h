// Positions. Everybody in Domino gets and gives them as if nothing was larger:
//   * inside of a window: a dot n of Domino's is at Real(n).
//   * on the screen: the same, so the screen looks smaller to Domino.
//   * title bars, menu bars and the borders of windows with a title keep Windows' size.
#pragma once

static bool IsPart(HWND w) {                           // inside of another larger window
    return (GetWindowLongPtrA(w, GWL_STYLE) & WS_CHILD) && Larger(GetAncestor(w, GA_PARENT));
}

static POINT RealOrigin(HWND w) {
    POINT p = {0, 0};
    ClientToScreen(w, &p);
    return p;
}

static POINT Origin(HWND w) {                          // of its inside, on Domino's screen
    POINT o = RealOrigin(w);
    if (!IsPart(w)) return {Normal(o.x), Normal(o.y)};
    HWND parent = GetAncestor(w, GA_PARENT);
    POINT p = Origin(parent), at = RealOrigin(parent);
    RECT r;
    GetWindowRect(w, &r);
    return {p.x + Normal(r.left - at.x) + Normal(o.x - r.left), p.y + Normal(r.top - at.y) + Normal(o.y - r.top)};
}

static RECT FrameFor(DWORD style, DWORD ex, bool menu) {   // how much is around the inside
    RECT r = {0, 0, 0, 0};
    AdjustWindowRectEx(&r, style, menu, ex);
    return {-r.left, -r.top, r.right, r.bottom};
}
static RECT Frame(HWND w) {
    RECT r, c;
    if (!IsIconic(w) && GetWindowRect(w, &r) && GetClientRect(w, &c) && c.right > 0 && c.bottom > 0) {
        POINT o = RealOrigin(w);
        return {o.x - r.left, o.y - r.top, r.right - o.x - c.right, r.bottom - o.y - c.bottom};
    }
    auto style = (DWORD)GetWindowLongPtrA(w, GWL_STYLE);
    return FrameFor(style, (DWORD)GetWindowLongPtrA(w, GWL_EXSTYLE), !(style & WS_CHILD) && GetMenu(w));
}

struct Place { int x, y, w, h; };
static Place ToReal(const Place& p, bool part, const RECT& f) {
    if (part) return {Real(p.x), Real(p.y), Real(p.w), Real(p.h)};
    return {Real(p.x + f.left) - f.left, Real(p.y + f.top) - f.top, Real(max(0L, p.w - f.left - f.right)) + f.left + f.right, Real(max(0L, p.h - f.top - f.bottom)) + f.top + f.bottom};
}
static Place ToNormal(const Place& p, bool part, const RECT& f) {
    if (part) return {Normal(p.x), Normal(p.y), Normal(p.w), Normal(p.h)};
    return {Normal(p.x + f.left) - f.left, Normal(p.y + f.top) - f.top, Normal(max(0L, p.w - f.left - f.right)) + f.left + f.right, Normal(max(0L, p.h - f.top - f.bottom)) + f.top + f.bottom};
}
static Place ToReal(HWND w, const Place& p) { return ToReal(p, IsPart(w), Frame(w)); }
static Place ToNormal(HWND w, const Place& p) { return ToNormal(p, IsPart(w), Frame(w)); }

static RECT NormalWindow(HWND w) {                     // GetWindowRect for Domino
    RECT r;
    GetWindowRect(w, &r);
    if (!IsPart(w)) {
        Place p = ToNormal({r.left, r.top, r.right - r.left, r.bottom - r.top}, false, Frame(w));
        return {p.x, p.y, p.x + p.w, p.y + p.h};
    }
    HWND parent = GetAncestor(w, GA_PARENT);
    POINT p = Origin(parent), at = RealOrigin(parent);
    int x = p.x + Normal(r.left - at.x), y = p.y + Normal(r.top - at.y);
    return {x, y, x + Normal(r.right - r.left), y + Normal(r.bottom - r.top)};
}

// Points on the screen. The last one is remembered, so that a point comes back as exactly the same one.
static thread_local POINT t_real, t_normal;

static POINT PointFor(HWND w, POINT real) {
    POINT p = {Normal(real.x), Normal(real.y)};
    if (Larger(w)) {
        POINT o = Origin(w), at = RealOrigin(w);
        p = {o.x + Normal(real.x - at.x), o.y + Normal(real.y - at.y)};
    }
    t_real = real;
    t_normal = p;
    return p;
}
static POINT NormalPoint(POINT real) {
    HWND w = GetCapture();
    return PointFor(Larger(w) ? w : WindowFromPoint(real), real);
}
static POINT RealPoint(POINT p) {
    if (p.x == t_normal.x && p.y == t_normal.y && (t_real.x || t_real.y)) return t_real;
    HWND w = GetCapture();
    if (!Larger(w)) w = WindowFromPoint({Real(p.x), Real(p.y)});
    if (!Larger(w)) return {Real(p.x), Real(p.y)};
    POINT o = Origin(w), at = RealOrigin(w);
    return {at.x + Real(p.x - o.x), at.y + Real(p.y - o.y)};
}
static LPARAM Pack(POINT p) { return MAKELPARAM((WORD)(short)p.x, (WORD)(short)p.y); }
static POINT Unpack(LPARAM lp) { return {(short)LOWORD(lp), (short)HIWORD(lp)}; }
