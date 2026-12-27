// Domino+ smooth: "addons\Domino Smooth.dll", loaded by version.dll when Domino starts.
//
// Dragging Domino's window. It is made of about 80 parts, and Windows' picture of the desktop takes all of them in again
// for every step, hidden ones too. A mouse reports up to 1000 steps a second: Windows falls behind, and the whole screen,
// the pointer included, only follows seconds later.
// So while a window with many parts is dragged, a stand-in without parts moves instead and shows a live picture of it.
// Domino's window waits, invisible, and moves once at the end. When a window changes its size, or where the stand-in
// can't be used, Domino waits after each step until the screen has shown it.
//
// It stands alone: no settings, and nothing in the other add-ons depends on it.
#include "../common/domino.h"
#include <dwmapi.h>
#include <initializer_list>
#pragma comment(lib, "dwmapi.lib")

static const int kManyParts = 20;                       // up to here, Windows keeps up by itself
static const char kClass[] = "DominoSmoothStandIn";
static const char kProc[] = "DominoSmoothProc";         // on a dragged window: what handled its messages before us
static HINSTANCE g_self = nullptr;

static struct {
    HWND window;                                       // being dragged or sized
    bool many, failed;
    HWND standIn;
    HTHUMBNAIL picture;
    POINT to;                                          // where the window belongs
    RECT edge;                                         // the invisible border of the window: Windows 10 has one for the mouse
} g_drag;

static void Cloak(HWND w, BOOL on) { DwmSetWindowAttribute(w, DWMWA_CLOAK, &on, sizeof on); }

static BOOL CALLBACK CountPart(HWND, LPARAM n) { return ++*(int*)n <= kManyParts; }

static LRESULT CALLBACK StandInProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCALCSIZE && wp) return 0;          // no title and frame of its own, only the shadow
    if (msg == WM_NCACTIVATE) return TRUE;
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcA(w, msg, wp, lp);
}

// Where the window's visible edge is. False where Windows enlarges Domino: the picture wouldn't fit there.
static bool Edge(HWND w, RECT* edge) {
    RECT r, seen;
    if (!GetWindowRect(w, &r) || FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &seen, sizeof seen))) return false;
    *edge = {seen.left - r.left, seen.top - r.top, r.right - seen.right, r.bottom - seen.bottom};
    for (LONG n : {edge->left, edge->top, edge->right, edge->bottom}) if (n < 0 || n > 40) return false;
    return true;
}

static void RemoveStandIn() {
    if (g_drag.picture) DwmUnregisterThumbnail(g_drag.picture);
    if (g_drag.standIn) DestroyWindow(g_drag.standIn);
    g_drag.picture = nullptr;
    g_drag.standIn = nullptr;
}

static bool ShowPicture(int width, int height) {       // of the window without its invisible border
    DWM_THUMBNAIL_PROPERTIES p = {};
    p.dwFlags = DWM_TNP_RECTSOURCE | DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
    p.rcSource = {g_drag.edge.left, g_drag.edge.top, g_drag.edge.left + width, g_drag.edge.top + height};
    p.rcDestination = {0, 0, width, height};
    p.opacity = 255;
    p.fVisible = TRUE;
    return SUCCEEDED(DwmUpdateThumbnailProperties(g_drag.picture, &p));
}

static bool MakeStandIn(HWND w) {
    RECT r;
    if (!Edge(w, &g_drag.edge) || !GetWindowRect(w, &r)) return false;
    int x = r.left + g_drag.edge.left, y = r.top + g_drag.edge.top;
    int width = r.right - g_drag.edge.right - x, height = r.bottom - g_drag.edge.bottom - y;
    static ATOM made = 0;
    if (!made) {
        WNDCLASSA c = {};
        c.lpfnWndProc = StandInProc;
        c.hInstance = g_self;
        c.lpszClassName = kClass;
        c.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        made = RegisterClassA(&c);
    }
    DWORD top = GetWindowLongA(w, GWL_EXSTYLE) & WS_EX_TOPMOST;
    g_drag.standIn = CreateWindowExA(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | top, kClass, "", WS_POPUP | WS_CAPTION | WS_THICKFRAME,
                                     x, y, width, height, nullptr, nullptr, g_self, nullptr);
    if (!g_drag.standIn) return false;
    MARGINS shadow = {0, 0, 0, 1};
    DwmExtendFrameIntoClientArea(g_drag.standIn, &shadow);
    if (FAILED(DwmRegisterThumbnail(g_drag.standIn, w, &g_drag.picture)) || !ShowPicture(width, height)) {
        RemoveStandIn();
        return false;
    }
    BOOL still = TRUE;                                 // no fading in and out
    DwmSetWindowAttribute(g_drag.standIn, DWMWA_TRANSITIONS_FORCEDISABLED, &still, sizeof still);
    HWND above = GetWindow(w, GW_HWNDPREV);
    SetWindowPos(g_drag.standIn, above ? above : HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    DwmFlush();                                        // the stand-in is on the screen before the window goes
    Cloak(w, TRUE);
    return true;
}

static LRESULT CALLBACK DragProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto proc = (WNDPROC)GetPropA(w, kProc);
    LRESULT result = IsWindowUnicode(w) ? CallWindowProcW(proc, w, msg, wp, lp) : CallWindowProcA(proc, w, msg, wp, lp);
    if (msg == WM_NCDESTROY) RemovePropA(w, kProc);
    if (msg != WM_WINDOWPOSCHANGING || w != g_drag.window || g_drag.failed) return result;
    auto p = (WINDOWPOS*)lp;
    RECT r;
    if (p->flags & SWP_NOMOVE || !GetWindowRect(w, &r)) return result;
    bool sized = !(p->flags & SWP_NOSIZE) && (p->cx != r.right - r.left || p->cy != r.bottom - r.top);
    g_drag.to = {p->x, p->y};
    if (sized) {                                       // from or to a maximized or docked window: that goes to the window itself
        if (g_drag.standIn) { Cloak(w, FALSE); RemoveStandIn(); }
        return result;
    }
    if (!g_drag.standIn && (p->x == r.left && p->y == r.top)) return result;
    if (!g_drag.standIn && !MakeStandIn(w)) {
        g_drag.failed = true;
        return result;
    }
    SetWindowPos(g_drag.standIn, nullptr, p->x + g_drag.edge.left, p->y + g_drag.edge.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    p->flags |= SWP_NOMOVE;
    return result;
}

static void Begin(HWND w) {
    int parts = 0;
    EnumChildWindows(w, CountPart, (LPARAM)&parts);
    g_drag = {};
    g_drag.window = w;
    g_drag.many = parts > kManyParts;
    if (!g_drag.many || GetPropA(w, kProc)) return;
    bool unicode = IsWindowUnicode(w) != FALSE;
    LONG_PTR proc = unicode ? GetWindowLongPtrW(w, GWLP_WNDPROC) : GetWindowLongPtrA(w, GWLP_WNDPROC);
    if (!proc || !SetPropA(w, kProc, (HANDLE)proc)) return;
    if (unicode) SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)DragProc);
    else SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)DragProc);
}

static void End() {
    HWND w = g_drag.window;
    g_drag.window = nullptr;                           // from here on, moves go to the window itself
    if (g_drag.standIn) {
        SetWindowPos(w, nullptr, g_drag.to.x, g_drag.to.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Cloak(w, FALSE);
        DwmFlush();                                    // the window is back before the stand-in goes
        RemoveStandIn();
    }
}

static LRESULT CALLBACK AfterMessage(int code, WPARAM wp, LPARAM lp) {   // after Domino has handled it
    if (code == HC_ACTION) {
        auto c = (CWPRETSTRUCT*)lp;
        if (c->message == WM_ENTERSIZEMOVE && !g_drag.window) Begin(c->hwnd);
        else if (c->hwnd == g_drag.window && g_drag.window) {
            if (c->message == WM_EXITSIZEMOVE) End();
            else if (c->message == WM_NCDESTROY) { RemoveStandIn(); g_drag = {}; }
            else if (c->message == WM_WINDOWPOSCHANGED && g_drag.many && !g_drag.standIn && FAILED(DwmFlush())) Sleep(8);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(instance);
    g_self = instance;
    if (!SetWindowsHookExA(WH_CALLWNDPROCRET, AfterMessage, nullptr, GetCurrentThreadId()))
        Log("smooth: no hook (error %lu)", GetLastError());
    return TRUE;
}
