// When a plugin in FL Studio opens Domino, Domino would show up as a window of its own first, take the focus and
// only then move into the plugin window. The plugin names its window in %DOMINO_LINK_HOST%; Domino's main window
// then stays transparent and inactive until the plugin has taken it in (it notes itself on it as DominoWindowHost).
#pragma once

namespace pluginstart {

static const char* const kVariable = "DOMINO_LINK_HOST";
static const ULONGLONG kGiveUp = 10000;            // ms: show it anyway
static HWND g_host = nullptr, g_wnd = nullptr;     // the plugin's window; Domino's, once it is there
static HHOOK g_calls = nullptr, g_cbt = nullptr;
static UINT_PTR g_timer = 0;
static ULONGLONG g_since = 0;

static bool IsMainWindow(HWND w) {
    char name[8] = "";
    LONG_PTR style = GetWindowLongPtrA(w, GWL_STYLE);
    return !(style & WS_CHILD) && (style & WS_THICKFRAME) && !GetWindow(w, GW_OWNER) && GetClassNameA(w, name, sizeof name) &&
           !strncmp(name, "Afx:", 4);
}

static void End() {
    HWND w = g_wnd;
    g_host = g_wnd = nullptr;
    if (g_calls) UnhookWindowsHookEx(g_calls);
    if (g_cbt) UnhookWindowsHookEx(g_cbt);
    if (g_timer) KillTimer(nullptr, g_timer);
    g_calls = g_cbt = nullptr;
    g_timer = 0;
    if (!w || !IsWindow(w)) return;
    SetWindowLongPtrA(w, GWL_EXSTYLE, GetWindowLongPtrA(w, GWL_EXSTYLE) & ~(LONG_PTR)WS_EX_LAYERED);
    RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

static VOID CALLBACK Timer(HWND, UINT, UINT_PTR, DWORD) {
    HWND w = g_wnd;
    if (!w || GetPropW(w, L"DominoWindowHost")) return End();
    if (!IsWindow(g_host)) {                       // the plugin window was closed meanwhile: as if Domino had been in it
        End();
        ShowWindow(w, SW_SHOWMINNOACTIVE);
    } else if (!IsWindowEnabled(w)) {
        g_since = GetTickCount64();                // Domino asks something; the plugin waits for that too
    } else if (GetTickCount64() - g_since > kGiveUp) {
        End();
    }
}

static LRESULT CALLBACK Calls(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_host) {
        auto c = (CWPSTRUCT*)lp;
        if (g_wnd && c->hwnd == g_wnd) {
            if (GetPropW(g_wnd, L"DominoWindowHost")) End();
        } else if (!g_wnd && ((c->message == WM_SHOWWINDOW && c->wParam) ||
                              (c->message == WM_WINDOWPOSCHANGING && (((WINDOWPOS*)c->lParam)->flags & SWP_SHOWWINDOW))) && IsMainWindow(c->hwnd)) {
            g_wnd = c->hwnd;
            g_since = GetTickCount64();
            SetWindowLongPtrA(g_wnd, GWL_EXSTYLE, GetWindowLongPtrA(g_wnd, GWL_EXSTYLE) | WS_EX_LAYERED);
            SetLayeredWindowAttributes(g_wnd, 0, 0, LWA_ALPHA);
            g_timer = SetTimer(nullptr, 0, 100, Timer);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

static LRESULT CALLBACK Cbt(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_ACTIVATE && g_host && ((HWND)wp == g_wnd || (!g_wnd && IsMainWindow((HWND)wp))) && !GetPropW((HWND)wp, L"DominoWindowHost")) return 1;
    return CallNextHookEx(nullptr, code, wp, lp);
}

static void Begin() {                              // when the add-on is loaded, on Domino's main thread
    char text[32] = "";
    DWORD n = GetEnvironmentVariableA(kVariable, text, sizeof text);
    if (!n || n >= sizeof text) return;
    SetEnvironmentVariableA(kVariable, nullptr);   // not for the programs Domino starts
    HWND host = (HWND)(UINT_PTR)_strtoui64(text, nullptr, 10);
    if (!IsWindow(host)) return;
    g_host = host;
    g_calls = SetWindowsHookExA(WH_CALLWNDPROC, Calls, nullptr, GetCurrentThreadId());
    g_cbt = SetWindowsHookExA(WH_CBT, Cbt, nullptr, GetCurrentThreadId());
    if (!g_calls || !g_cbt) End();
}

}  // namespace pluginstart
