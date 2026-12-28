// What to do next, below the dot: under the mouse, and for a while after Connect was clicked and something is missing.
// It is the first line of the dot's menu. "Domino Size.dll" doesn't draw it larger, it asks how large Domino is.
#pragma once

namespace hint {
static HWND g_window = nullptr;
static std::wstring g_text;
static HFONT g_font = nullptr;
static int g_height = 0;                               // the font's
static ULONGLONG g_connected = 0, g_until = 0;         // Connect was clicked, and how long the hint stays without the mouse
static int g_over = 0;                                 // how many looks in a row the mouse was on the dot

template <typename F> static F Real(const char* name, F) { return (F)GetProcAddress(GetModuleHandleW(L"user32.dll"), name); }   // not the size add-on's
#define REAL(name) Real(#name, &name)

static MenuColors Colors() {
    MenuColors c = {RGB(242, 242, 242), GetSysColor(COLOR_MENUTEXT), 0, GetSysColor(COLOR_GRAYTEXT)};
    HMODULE m = GetModuleHandleA("Domino Themes.dll");
    auto theme = m ? (bool (*)(MenuColors*))GetProcAddress(m, "DominoThemesMenus") : nullptr;
    if (theme) theme(&c);
    return c;
}

static void Hide() {
    if (g_window) ShowWindow(g_window, SW_HIDE);
    g_until = 0;
}

static LRESULT CALLBACK Proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) Hide();
    if (msg == WM_ERASEBKGND) return 1;
    if (msg != WM_PAINT) return DefWindowProcW(w, msg, wp, lp);
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(w, &ps);
    RECT r;
    GetClientRect(w, &r);
    MenuColors c = Colors();
    HBRUSH line = CreateSolidBrush(c.grey), back = CreateSolidBrush(c.back);
    FillRect(dc, &r, line);
    InflateRect(&r, -1, -1);
    FillRect(dc, &r, back);
    DeleteObject(line);
    DeleteObject(back);
    HGDIOBJ old = SelectObject(dc, g_font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c.text);
    InflateRect(&r, -g_height / 2, -g_height / 3);
    DrawTextW(dc, g_text.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    EndPaint(w, &ps);
    return 0;
}

static void Show(const RECT& dot, const std::wstring& text) {
    if (g_window && IsWindowVisible(g_window) && text == g_text) return;
    HINSTANCE other = GetModuleHandleW(L"gdi32.dll");  // the size add-on enlarges only windows of ours
    if (!g_window) {
        WNDCLASSW c = {CS_DROPSHADOW, Proc, 0, 0, other, nullptr, LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW), nullptr, nullptr, L"DominoLinkHint"};
        RegisterClassW(&c);
        g_window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, c.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, other, nullptr);
        if (!g_window) return;
    }
    RECT real, normal;
    REAL(GetClientRect)(g_main, &real);
    GetClientRect(g_main, &normal);
    double scale = normal.right > 0 ? (double)real.right / normal.right : 1;
    NONCLIENTMETRICSW n = {sizeof n};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof n, &n, 0);
    n.lfMenuFont.lfHeight = lround(n.lfMenuFont.lfHeight * scale);
    if (g_font) DeleteObject(g_font);
    g_font = CreateFontIndirectW(&n.lfMenuFont);
    g_text = text;
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, g_font);
    TEXTMETRICW m;
    GetTextMetricsW(dc, &m);
    g_height = m.tmHeight;
    RECT r = {0, 0, lround(340 * scale), 0};
    DrawTextW(dc, text.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    int w = r.right + 2 + g_height / 2 * 2, h = r.bottom + 2 + g_height / 3 * 2;
    MONITORINFO screen = {sizeof screen};
    REAL(GetMonitorInfoW)(REAL(MonitorFromRect)(&dot, MONITOR_DEFAULTTONEAREST), &screen);
    int x = max(screen.rcWork.left, min(dot.left, screen.rcWork.right - w)), y = dot.bottom + 2;
    if (y + h > screen.rcWork.bottom) y = dot.top - 2 - h;
    SetWindowTextW(g_window, text.c_str());
    REAL(SetWindowPos)(g_window, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_window, nullptr, TRUE);
}

static bool MouseOn(const RECT& dot) {
    POINT p;
#ifdef DOMINO_LINK_TEST
    if (HANDLE at = GetPropW(g_main, L"TestMouse")) return p = {LOWORD(at), HIWORD(at)}, PtInRect(&dot, p) != 0;
#endif
    return REAL(GetCursorPos)(&p) && PtInRect(&dot, p) && REAL(WindowFromPoint)(p) == g_main;
}

static bool InFront() {                                // Domino, or the plugin window around it
    HWND front = GetForegroundWindow();
#ifdef DOMINO_LINK_TEST
    if (GetPropW(g_main, L"TestMouse")) return true;
#endif
    return front && GetAncestor(front, GA_ROOT) == GetAncestor(g_main, GA_ROOT);
}

static void Clicked() { g_connected = GetTickCount64(); }

// Four times a second while Domino is connected. dot: its entry in the menu bar, null if it can't be seen.
static void Look(const RECT* dot, bool fine, bool menu, std::wstring (*text)()) {
    ULONGLONG now = GetTickCount64();
    if (!dot || menu) {
        g_connected = 0;
        g_over = 0;
        return Hide();
    }
    if (g_connected && now - g_connected > 2000) {     // FL needs a moment to answer
        if (!fine && InFront()) g_until = now + 10000;
        g_connected = 0;
    }
    if (g_until && (fine || now > g_until || !InFront())) g_until = 0;
    g_over = MouseOn(*dot) ? g_over + 1 : 0;
    if (g_over > 1 || g_until) Show(*dot, text());
    else Hide();
}
#undef REAL
}  // namespace hint
