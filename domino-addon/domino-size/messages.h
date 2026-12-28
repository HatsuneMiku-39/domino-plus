// What Windows tells the larger windows, turned into Domino's sizes, and back when Domino passes it on to Windows.
#pragma once

struct Message {
    HWND w;
    UINT msg;
    LPARAM real, normal;
    RECT area;                                         // WM_NCCALCSIZE
    Message* before;
};
static thread_local Message* t_message = nullptr;
static thread_local HWND t_window = nullptr;           // the larger window that is at work

static bool MouseInside(UINT msg) {
    return (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL) || msg == WM_MOUSEHOVER;
}
static bool MouseOnScreen(UINT msg) {
    return msg == WM_NCHITTEST || msg == WM_CONTEXTMENU || (msg >= WM_NCMOUSEMOVE && msg <= WM_NCXBUTTONDBLCLK) ||
           msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL || msg == WM_NCMOUSEHOVER;
}
static LPARAM MouseToNormal(HWND w, UINT msg, LPARAM lp) {
    POINT p = Unpack(lp);
    if (MouseInside(msg)) return Pack({Normal(p.x), Normal(p.y)});
    if (MouseOnScreen(msg) && !(msg == WM_CONTEXTMENU && lp == -1)) return Pack(PointFor(w, p));
    return lp;
}
static LPARAM MouseToReal(HWND, UINT msg, LPARAM lp) {
    POINT p = Unpack(lp);
    if (MouseInside(msg)) return Pack({Real(p.x), Real(p.y)});
    if (MouseOnScreen(msg) && !(msg == WM_CONTEXTMENU && lp == -1)) return Pack(RealPoint(p));
    return lp;
}

static void Swap(HWND w, WINDOWPOS* p, bool toReal) {
    Place a = {p->x, p->y, p->cx, p->cy}, b = toReal ? ToReal(w, a) : ToNormal(w, a);
    if (!(p->flags & SWP_NOMOVE)) p->x = b.x, p->y = b.y;
    if (!(p->flags & SWP_NOSIZE)) p->cx = b.w, p->cy = b.h;
}
static void Keep(WINDOWPOS* now, const WINDOWPOS& given, const WINDOWPOS& was) {   // what nobody changed stays exactly as it was
    WINDOWPOS n = *now;
    (void)n;
    if (now->x == given.x) now->x = was.x;
    if (now->y == given.y) now->y = was.y;
    if (now->cx == given.cx) now->cx = was.cx;
    if (now->cy == given.cy) now->cy = was.cy;
}

// Windows' own code for dialogs works with real sizes. If nothing is in between, it gets them.
static bool WindowsOwn(HWND w, WNDPROC proc) {
    char cls[32];
    if (!GetClassNameA(w, cls, sizeof cls) || (strcmp(cls, "#32770") && _stricmp(cls, "ScrollBar") && _stricmp(cls, "MDIClient"))) return false;
    if (!_stricmp(cls, "ScrollBar") && GetModuleHandleA("comctl32.dll") == (HMODULE)GetClassLongPtrA(w, GCLP_HMODULE)) return false;
    return proc == (WNDPROC)GetClassLongPtrA(w, GCLP_WNDPROC) || proc == (WNDPROC)GetClassLongPtrW(w, GCLP_WNDPROC);
}

static bool ThemeColors(MenuColors* c) {
    static HMODULE m = GetModuleHandleA("Domino Themes.dll");
    static auto get = m ? (bool (*)(MenuColors*))GetProcAddress(m, "DominoThemesMenus") : nullptr;
    return get && get(c);
}

static void DrawBorder(HWND w) {                       // Windows drew it one dot wide
    LONG_PTR ex = GetWindowLongPtrA(w, GWL_EXSTYLE), style = GetWindowLongPtrA(w, GWL_STYLE);
    if (!(ex & (WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)) && !(style & WS_BORDER)) return;
    HDC dc = Lend(w, kFrame);
    if (!dc) return;
    RECT n = NormalWindow(w), in = Inside(w), r = {0, 0, n.right - n.left, n.bottom - n.top};
    ExcludeClipRect(dc, in.left - n.left, in.top - n.top, in.right - n.left, in.bottom - n.top);
    MenuColors c;                                      // at sizes in between, a line of dots next to the border can be left over
    HBRUSH theme = ThemeColors(&c) ? CreateSolidBrush(c.bar) : nullptr;
    FillRect(dc, &r, theme ? theme : GetSysColorBrush(ex & WS_EX_CLIENTEDGE ? COLOR_WINDOW : COLOR_BTNFACE));
    if (theme) DeleteObject(theme);
    if (ex & WS_EX_CLIENTEDGE) DrawEdge(dc, &r, EDGE_SUNKEN, BF_RECT);
    else if (ex & WS_EX_STATICEDGE) DrawEdge(dc, &r, BDR_SUNKENOUTER, BF_RECT);
    else FrameRect(dc, &r, GetSysColorBrush(COLOR_WINDOWFRAME));
    Return(dc);
}

static LRESULT Pass(const Window& win, HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    return win.unicode ? CallWindowProcW(win.proc, w, msg, wp, lp) : CallWindowProcA(win.proc, w, msg, wp, lp);
}

// Domino passes a message on to Windows.
template <class F> static LRESULT ToWindows(HWND w, UINT msg, WPARAM wp, LPARAM lp, F windows) {
    if (!Larger(w)) return windows(lp);
    Message* m = t_message;
    while (m && !(m->w == w && m->msg == msg && m->normal == lp)) m = m->before;
    if (MouseInside(msg) || MouseOnScreen(msg)) return windows(m ? m->real : MouseToReal(w, msg, lp));
    switch (msg) {
        case WM_SIZE: case WM_MOVE:
            return windows(m ? m->real : lp);
        case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED: {
            auto p = (WINDOWPOS*)lp;
            WINDOWPOS given = *p;
            Swap(w, p, true);
            WINDOWPOS real = *p;
            LRESULT done = windows(lp);
            WINDOWPOS now = *p;
            Swap(w, p, false);
            if (now.x == real.x) p->x = given.x;
            if (now.y == real.y) p->y = given.y;
            if (now.cx == real.cx) p->cx = given.cx;
            if (now.cy == real.cy) p->cy = given.cy;
            return done;
        }
        case WM_NCCALCSIZE: {
            if (!m || !IsPart(w)) break;
            auto r = (RECT*)lp;                        // the first one, also in NCCALCSIZE_PARAMS
            RECT now = *r, real = m->area;
            *r = real;
            LRESULT done = windows(lp);
            RECT in = {r->left - real.left, r->top - real.top, real.right - r->right, real.bottom - r->bottom};
            *r = {now.left + in.left, now.top + in.top, now.right - in.right, now.bottom - in.bottom};
            return done;
        }
        case WM_NCPAINT: {
            RECT r;
            GetWindowRect(w, &r);                      // a control that draws its border itself leaves it out here
            bool border = IsPart(w) && (wp == 1 || PtInRegion((HRGN)wp, r.left, r.top) || PtInRegion((HRGN)wp, r.right - 1, r.bottom - 1));
            LRESULT done = windows(lp);
            if (border) DrawBorder(w);
            DrawBars(w);
            return done;
        }
    }
    return windows(lp);
}

#include "menus.h"

static void PaintBox(HWND w) {                         // a message box: white, and grey behind the buttons
    PAINTSTRUCT ps;
    RECT all, grey, r;
    HDC dc = BeginPaint(w, &ps);
    GetClientRect(w, &all);
    grey = all;
    grey.top = all.bottom;
    for (HWND b = GetWindow(w, GW_CHILD); b; b = GetWindow(b, GW_HWNDNEXT)) {
        char cls[32] = "";
        GetClassNameA(b, cls, sizeof cls);
        if (_stricmp(cls, "Button")) continue;
        GetWindowRect(b, &r);
        MapWindowPoints(nullptr, w, (POINT*)&r, 2);
        grey.top = min(grey.top, r.top - Real(11));
    }
    all.bottom = grey.top;
    FillRect(dc, &all, GetSysColorBrush(COLOR_WINDOW));
    FillRect(dc, &grey, GetSysColorBrush(COLOR_BTNFACE));
    EndPaint(w, &ps);
}

static LRESULT Told(Window* known, HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    const Window win = {known->proc, known->unicode};  // the message may close the window
    if (msg == WM_ERASEBKGND && GetObjectType((HDC)wp) == OBJ_DC) {
        if (known->box) return 1;
        HDC dc = Lend(w, kClient);
        if (!dc) return 1;
        HRGN part = CreateRectRgn(0, 0, 0, 0);         // only what Windows wants to have erased
        if (GetRandomRgn((HDC)wp, part, 4) == 1) {
            POINT o = RealOrigin(w);
            HRGN here = Convert(part, NormalArea, -o.x, -o.y);
            ExtSelectClipRgn(dc, here, RGN_AND);
            DeleteObject(here);
        }
        DeleteObject(part);
        LRESULT done = Pass(win, w, msg, (WPARAM)dc, lp);
        Return(dc, !known->painting);
        return done;
    }
    LRESULT ours = 0;
    if (BarMessage(w, msg, wp, lp, &ours) || MenuMessage(win, w, msg, wp, lp, &ours)) return ours;
    if (msg == WM_PAINT && known->box) return PaintBox(w), 0;
    if (WindowsOwn(w, win.proc)) return Pass(win, w, msg, wp, lp);
    Message m = {w, msg, lp, lp, {}, t_message};
    struct Now {
        Message* before;
        ~Now() { t_message = before; }
    } now = {t_message};
    t_message = &m;
    if (MouseInside(msg) || MouseOnScreen(msg)) {
        m.normal = MouseToNormal(w, msg, lp);
        return Pass(win, w, msg, wp, m.normal);
    }
    switch (msg) {
        case WM_SIZE:
            m.normal = MAKELPARAM(Normal(LOWORD(lp)), Normal(HIWORD(lp)));
            return Pass(win, w, msg, wp, m.normal);
        case WM_MOVE: {
            POINT p = IsPart(w) ? POINT{Normal((short)LOWORD(lp)), Normal((short)HIWORD(lp))} : Origin(w);
            m.normal = Pack(p);
            return Pass(win, w, msg, wp, m.normal);
        }
        case WM_NCCREATE: case WM_CREATE: {
            auto c = (CREATESTRUCTA*)lp;
            CREATESTRUCTA was = *c;
            Place p = ToNormal(w, {c->x, c->y, c->cx, c->cy});
            c->x = p.x, c->y = p.y, c->cx = p.w, c->cy = p.h;
            LRESULT done = Pass(win, w, msg, wp, lp);
            c->x = was.x, c->y = was.y, c->cx = was.cx, c->cy = was.cy;
            return done;
        }
        case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED: {
            auto p = (WINDOWPOS*)lp;
            WINDOWPOS was = *p;
            if (msg == WM_WINDOWPOSCHANGING && IsPart(w)) p->flags |= SWP_NOCOPYBITS;   // Windows would only move it on the screen
            Swap(w, p, false);
            WINDOWPOS given = *p;
            LRESULT done = Pass(win, w, msg, wp, lp);
            WINDOWPOS after = *p;
            Swap(w, p, true);
            WINDOWPOS mixed = *p;
            *p = after;
            Keep(p, given, was);
            if (after.x != given.x) p->x = mixed.x;
            if (after.y != given.y) p->y = mixed.y;
            if (after.cx != given.cx) p->cx = mixed.cx;
            if (after.cy != given.cy) p->cy = mixed.cy;
            return done;
        }
        case WM_GETMINMAXINFO: {
            auto i = (MINMAXINFO*)lp;
            POINT was[5], given[5];
            memcpy(was, i, sizeof was);
            RECT f = Frame(w);
            for (int n = 0; n < 5; n++) {
                Place p = n == 2 ? ToNormal({i->ptMaxPosition.x, i->ptMaxPosition.y, 0, 0}, false, f) : ToNormal({0, 0, ((POINT*)i)[n].x, ((POINT*)i)[n].y}, false, f);
                given[n] = n == 2 ? POINT{p.x, p.y} : POINT{p.w, p.h};
            }
            memcpy(i, given, sizeof given);
            LRESULT done = Pass(win, w, msg, wp, lp);
            for (int n = 0; n < 5; n++) {
                POINT& q = ((POINT*)i)[n];
                Place p = n == 2 ? ToReal({q.x, q.y, 0, 0}, false, f) : ToReal({0, 0, q.x, q.y}, false, f);
                q = {q.x == given[n].x ? was[n].x : n == 2 ? p.x : p.w, q.y == given[n].y ? was[n].y : n == 2 ? p.y : p.h};
            }
            return done;
        }
        case WM_SIZING: case WM_MOVING: {
            auto r = (RECT*)lp;
            RECT was = *r;
            Place p = ToNormal(w, {r->left, r->top, r->right - r->left, r->bottom - r->top});
            RECT given = {p.x, p.y, p.x + p.w, p.y + p.h};
            *r = given;
            LRESULT done = Pass(win, w, msg, wp, lp);
            if (EqualRect(r, &given)) *r = was;
            else {
                p = ToReal(w, {r->left, r->top, r->right - r->left, r->bottom - r->top});
                *r = {p.x, p.y, p.x + p.w, p.y + p.h};
            }
            return done;
        }
        case WM_NCPAINT: {                             // an open list draws its border itself
            char cls[32] = "";
            if (IsPart(w) || !GetClassNameA(w, cls, sizeof cls) || _stricmp(cls, "ComboLBox")) break;
            t_asWindows = w;
            LRESULT done = Pass(win, w, msg, wp, lp);
            t_asWindows = nullptr;
            DrawBars(w);
            return done;
        }
        case WM_NCCALCSIZE: {
            if (!IsPart(w)) break;
            auto r = (RECT*)lp;
            m.area = *r;
            RECT given = {Normal(r->left), Normal(r->top), Normal(r->left) + Normal(r->right - r->left), Normal(r->top) + Normal(r->bottom - r->top)};
            *r = given;
            LRESULT done = Pass(win, w, msg, wp, lp);
            *r = {m.area.left + Real(r->left - given.left), m.area.top + Real(r->top - given.top),
                  m.area.right - Real(given.right - r->right), m.area.bottom - Real(given.bottom - r->bottom)};
            r->right = max(r->left, r->right);
            r->bottom = max(r->top, r->bottom);
            return done;
        }
    }
    return Pass(win, w, msg, wp, lp);
}

static LRESULT CALLBACK LargerProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    Window* win = Find(w);
    if (!win) return DefWindowProcA(w, msg, wp, lp);
    HWND before = t_window;
    t_window = w;
    LRESULT done = Told(win, w, msg, wp, lp);
    t_window = before;
    if (msg == WM_NCDESTROY) {
        Lock l;
        for (size_t i = 0; i < g_unused.size();) {
            if (!win->picture.memory || g_unused[i].memory != win->picture.memory) i++;
            else FreeDC(g_unused[i]), g_unused.erase(g_unused.begin() + i);
        }
        FreePicture(&win->picture);
        g_all.erase(w);
        delete win;
    }
    return done;
}

// ------------------------------------------------------------------------------ which windows --
static HHOOK g_hook;
static thread_local bool t_box = false;                // Windows builds a message box
static thread_local bool t_dialog = false;             // Windows builds a dialog of Domino's: its place on the screen is a real one
static HMODULE g_controls = nullptr;                   // comctl32.dll

static bool Ours(HWND w, const CREATESTRUCTA* c) {
    char cls[100];
    if (!GetClassNameA(w, cls, sizeof cls)) return false;
    static const char* const kNot[] = {"#32768", "IME", "MSCTFIME UI", "OleMainThreadWndClass", "GDI+ Hook Window Class", "CicMarshalWndClass"};
    for (auto n : kNot) if (!strcmp(cls, n)) return false;
    if ((c->style & WS_CHILD) && _stricmp(cls, "ComboLBox")) return Larger(c->hwndParent);
    if (!_stricmp(cls, "ComboLBox") || !_stricmp(cls, "tooltips_class32")) return Larger(t_window) || Larger(c->hwndParent);
    if (t_box && !strcmp(cls, "#32770")) return true;
    return c->hInstance == GetModuleHandleA(nullptr) || c->hInstance == GetModuleHandleA("Domino Link.dll") || c->hInstance == GetModuleHandleA("Domino Themes.dll");
}

static void PutProc(HWND w, Window* win) {             // ours is always the outermost one
    win->unicode = IsWindowUnicode(w) != 0;
    win->proc = (WNDPROC)(win->unicode ? SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)&LargerProc) : SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)&LargerProc));
}

static LRESULT CALLBACK WindowMade(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_CREATEWND) {
        auto w = (HWND)wp;
        CREATESTRUCTA* c = ((CBT_CREATEWNDA*)lp)->lpcs;
        if (Ours(w, c) && !Larger(w)) {
            auto win = new Window;
            {
                Lock l;
                g_all[w] = win;
            }
            bool part = (c->style & WS_CHILD) && Larger(c->hwndParent), known = c->x != CW_USEDEFAULT && c->cx != CW_USEDEFAULT;
            if (known) {
                RECT f = part ? RECT{} : FrameFor(c->style, c->dwExStyle, !(c->style & WS_CHILD) && c->hMenu);
                Place p = ToReal({c->x, c->y, c->cx, c->cy}, part, f);
                if (t_box && !part) {
                    c->x -= (p.w - c->cx) / 2, c->y -= (p.h - c->cy) / 2;   // stays in the middle
                    Lock l;
                    win->box = true;
                    t_box = false;
                } else if (!t_dialog || part) c->x = p.x, c->y = p.y;
                c->cx = p.w, c->cy = p.h;
            }
            PutProc(w, win);
        }
    }
    return CallNextHookEx(g_hook, code, wp, lp);
}
