// Scroll bars. Windows always draws them in its own size, so the ones inside of Domino's windows are ours.
// Windows keeps their values and gets no mouse for them.
#pragma once

static HTHEME ThemeOf(HWND w, const wchar_t* part) { return IsAppThemed() ? OpenThemeData(w, part) : nullptr; }

struct Bar {
    RECT r;                                            // in the window, in Domino's dots
    int button, track, thumb, at;                      // sizes along the bar; at: where the thumb starts on the track
    SCROLLINFO i;
    bool off;
};
static thread_local struct { HWND w = nullptr; bool up = false; int part = 0, pos = 0; } t_drag;   // part: 1 2 the buttons, 3 the thumb, 4 5 the track
static thread_local struct { HWND w = nullptr; bool up = false; int part = 0; } t_hot;

static bool HasBar(HWND w, bool up) { return Larger(w) && IsPart(w) && (GetWindowLongPtrA(w, GWL_STYLE) & (up ? WS_VSCROLL : WS_HSCROLL)); }

static bool GetBar(HWND w, bool up, Bar* b) {
    if (!HasBar(w, up)) return false;
    RECT n = NormalWindow(w), in = Inside(w);
    OffsetRect(&in, -n.left, -n.top);
    int size = GetSystemMetrics(up ? SM_CXVSCROLL : SM_CYHSCROLL);
    b->r = up ? RECT{in.right, in.top, in.right + size, in.bottom} : RECT{in.left, in.bottom, in.right, in.bottom + size};
    int length = up ? b->r.bottom - b->r.top : b->r.right - b->r.left;
    if (length <= 0 || (up ? b->r.right > n.right - n.left : b->r.bottom > n.bottom - n.top)) return false;   // no room for it
    b->i = {sizeof b->i, SIF_ALL};
    GetScrollInfo(w, up ? SB_VERT : SB_HORZ, &b->i);
    SCROLLBARINFO s = {sizeof s};
    int range = b->i.nMax - b->i.nMin + 1, page = (int)b->i.nPage;
    b->off = range <= max(1, page) || (GetScrollBarInfo(w, up ? OBJID_VSCROLL : OBJID_HSCROLL, &s) && (s.rgstate[0] & STATE_SYSTEM_UNAVAILABLE));
    b->button = min(size, length / 2);
    b->track = length - 2 * b->button;
    b->thumb = b->off ? 0 : page ? max(min(size, b->track), MulDiv(b->track, page, range)) : min(size, b->track);
    int pos = t_drag.w == w && t_drag.up == up && t_drag.part == 3 ? t_drag.pos : b->i.nPos, most = range - max(1, page);
    b->at = b->off || most <= 0 ? 0 : MulDiv(b->track - b->thumb, max(0, min(most, pos - b->i.nMin)), most);
    if (b->thumb >= b->track) b->thumb = 0;
    return true;
}

static void DrawBar(HWND w, bool up) {
    Bar b;
    if (!GetBar(w, up, &b)) return;
    HDC dc = Lend(w, kFrame);
    if (!dc) return;
    HTHEME t = ThemeOf(w, L"ScrollBar");
    int from = up ? b.r.top : b.r.left;
    auto state = [&](int part) {
        if (b.off) return 4;
        if (t_drag.w == w && t_drag.up == up && t_drag.part == part) return 3;
        return t_hot.w == w && t_hot.up == up && t_hot.part == part && !t_drag.w ? 2 : 1;
    };
    auto piece = [&](int at, int size, int part, int how) {
        RECT r = up ? RECT{b.r.left, from + at, b.r.right, from + at + size} : RECT{from + at, b.r.top, from + at + size, b.r.bottom};
        if (size <= 0) return;
        if (t) DrawThemeBackground(t, dc, part, how, &r, nullptr);
        else if (part == SBP_ARROWBTN)
            DrawFrameControl(dc, &r, DFC_SCROLL, (up ? (how <= 4 ? DFCS_SCROLLUP : DFCS_SCROLLDOWN) : how <= 12 ? DFCS_SCROLLLEFT : DFCS_SCROLLRIGHT) | ((how - 1) % 4 == 3 ? DFCS_INACTIVE : (how - 1) % 4 == 2 ? DFCS_PUSHED : 0));
        else if (part == SBP_THUMBBTNHORZ || part == SBP_THUMBBTNVERT) DrawFrameControl(dc, &r, DFC_BUTTON, DFCS_BUTTONPUSH);
        else FillRect(dc, &r, GetSysColorBrush(COLOR_SCROLLBAR));
    };
    int track = b.button, after = b.at + b.thumb;
    piece(track, b.at, up ? SBP_UPPERTRACKVERT : SBP_UPPERTRACKHORZ, state(4));
    piece(track + after, b.track - after, up ? SBP_LOWERTRACKVERT : SBP_LOWERTRACKHORZ, state(5));
    piece(track + b.at, b.thumb, up ? SBP_THUMBBTNVERT : SBP_THUMBBTNHORZ, state(3));
    piece(0, b.button, SBP_ARROWBTN, (up ? 0 : 8) + state(1));
    piece(b.button + b.track, b.button, SBP_ARROWBTN, (up ? 4 : 12) + state(2));
    if (up && HasBar(w, false)) {                      // the corner between two bars
        RECT r = {b.r.left, b.r.bottom, b.r.right, b.r.bottom + GetSystemMetrics(SM_CYHSCROLL)};
        if (t) DrawThemeBackground(t, dc, SBP_LOWERTRACKVERT, 1, &r, nullptr);
        else FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
    }
    if (t) CloseThemeData(t);
    Return(dc);
}
static void DrawBars(HWND w) {
    DrawBar(w, true);
    DrawBar(w, false);
}

static int PartAt(const Bar& b, bool up, POINT p) {    // p: in the window
    if (!PtInRect(&b.r, p)) return 0;
    if (b.off) return -1;
    int at = up ? p.y - b.r.top : p.x - b.r.left;
    if (at < b.button) return 1;
    if (at >= b.button + b.track) return 2;
    at -= b.button;
    return at < b.at ? 4 : at < b.at + b.thumb ? 3 : 5;
}
static POINT InWindow(HWND w, POINT real) {
    POINT at = RealOrigin(w);
    RECT n = NormalWindow(w), in = Inside(w);
    return {Normal(real.x - at.x) + in.left - n.left, Normal(real.y - at.y) + in.top - n.top};
}

static void Hot(HWND w, bool up, int part) {
    if (t_hot.w == w && t_hot.up == up && t_hot.part == part) return;
    HWND before = t_hot.w;
    bool beforeUp = t_hot.up;
    t_hot.w = part ? w : nullptr, t_hot.up = up, t_hot.part = part;
    if (before) DrawBar(before, beforeUp);
    if (part) DrawBar(w, up);
}

static void Drag(HWND w, bool up, POINT start) {       // the mouse button is down on a bar
    Bar b;
    if (!GetBar(w, up, &b)) return;
    POINT p = InWindow(w, start);
    int part = PartAt(b, up, p), first = b.i.nPos, from = up ? p.y : p.x;
    if (part <= 0) return;
    static const int kCode[] = {0, SB_LINEUP, SB_LINEDOWN, SB_THUMBTRACK, SB_PAGEUP, SB_PAGEDOWN};
    auto send = [&](int code, int pos) { SendMessageW(w, up ? WM_VSCROLL : WM_HSCROLL, MAKEWPARAM(code, code == SB_THUMBTRACK || code == SB_THUMBPOSITION ? pos : 0), 0); };
    SetCapture(w);
    t_drag.w = w, t_drag.up = up, t_drag.part = part, t_drag.pos = first;
    DrawBar(w, up);
    if (part != 3) send(kCode[part], 0);
    UINT_PTR timer = part != 3 ? SetTimer(nullptr, 0, 300, nullptr) : 0;
    bool unicode = IsWindowUnicode(w) != 0;
    MSG m;
    while (GetCapture() == w && (unicode ? GetMessageW(&m, nullptr, 0, 0) : GetMessageA(&m, nullptr, 0, 0)) > 0) {
        if (m.message == WM_LBUTTONUP) break;
        if (m.message == WM_MOUSEMOVE && m.hwnd == w && part == 3) {
            POINT to = Unpack(m.lParam), at = RealOrigin(w);
            p = InWindow(w, {at.x + to.x, at.y + to.y});
            int room = b.track - b.thumb, most = b.i.nMax - b.i.nMin + 1 - max(1, (int)b.i.nPage);
            int pos = room > 0 ? b.i.nMin + MulDiv(max(0, min(room, b.at + (up ? p.y : p.x) - from)), most, room) : first;
            if (pos == t_drag.pos) continue;
            t_drag.pos = pos;
            send(SB_THUMBTRACK, pos);
            DrawBar(w, up);
        } else if (m.message == WM_TIMER && !m.hwnd && m.wParam == timer) {
            KillTimer(nullptr, timer);
            timer = SetTimer(nullptr, 0, 50, nullptr);
            Bar now;
            POINT real;
            GetCursorPos(&real);
            if (GetBar(w, up, &now) && PartAt(now, up, InWindow(w, real)) == part) send(kCode[part], 0);
        } else if (m.message < WM_MOUSEFIRST || m.message > WM_MOUSELAST) {
            TranslateMessage(&m);
            unicode ? DispatchMessageW(&m) : DispatchMessageA(&m);
        }
    }
    if (timer) KillTimer(nullptr, timer);
    if (part == 3) send(SB_THUMBPOSITION, t_drag.pos);
    t_drag.w = nullptr;
    send(SB_ENDSCROLL, 0);
    if (GetCapture() == w) ReleaseCapture();
    if (IsWindow(w)) DrawBar(w, up);
}

// true: it was for a bar.
static bool BarMessage(HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT* done) {
    if (msg == WM_NCMOUSELEAVE) Hot(nullptr, false, 0);
    if (msg < WM_NCHITTEST || msg > WM_NCMBUTTONDBLCLK || (!HasBar(w, true) && !HasBar(w, false))) return false;
    if (msg == WM_NCHITTEST) {
        POINT p = InWindow(w, Unpack(lp));
        Bar b;
        for (bool up : {true, false})
            if (GetBar(w, up, &b) && PtInRect(&b.r, p)) return *done = up ? HTVSCROLL : HTHSCROLL, true;
        return false;
    }
    if (wp != HTVSCROLL && wp != HTHSCROLL) return false;
    bool up = wp == HTVSCROLL;
    *done = 0;
    if (msg == WM_NCMOUSEMOVE) {
        Bar b;
        if (GetBar(w, up, &b)) Hot(w, up, max(0, PartAt(b, up, InWindow(w, Unpack(lp)))));
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE | TME_NONCLIENT, w, 0};
        TrackMouseEvent(&t);
        return true;
    }
    if (msg != WM_NCLBUTTONDOWN && msg != WM_NCLBUTTONDBLCLK) return msg == WM_NCLBUTTONUP;
    SetWindowPos(GetAncestor(w, GA_ROOT), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Drag(w, up, Unpack(lp));
    return true;
}
