// Domino+ smooth: "addons\Domino Smooth.dll", loaded by version.dll when Domino starts.
//
// Dragging Domino's window. It is made of about 80 parts, and Windows' picture of the desktop takes all of them in again
// for every step. A mouse reports up to 1000 steps a second: Windows falls behind, and the whole screen, the pointer
// included, only follows seconds later. So after each step Domino waits until the screen has shown it. The steps the
// mouse makes meanwhile become one.
//
// It stands alone: no settings, and nothing in the other add-ons depends on it.
#include "../common/domino.h"
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")

static HWND g_dragged = nullptr;

static LRESULT CALLBACK AfterMessage(int code, WPARAM wp, LPARAM lp) {   // after Domino has handled it
    if (code == HC_ACTION) {
        auto c = (CWPRETSTRUCT*)lp;
        if (c->message == WM_ENTERSIZEMOVE) g_dragged = c->hwnd;
        else if (c->message == WM_EXITSIZEMOVE || (c->message == WM_NCDESTROY && c->hwnd == g_dragged)) g_dragged = nullptr;
        else if (c->message == WM_WINDOWPOSCHANGED && c->hwnd == g_dragged && FAILED(DwmFlush())) Sleep(8);
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(instance);
    if (!SetWindowsHookExA(WH_CALLWNDPROCRET, AfterMessage, nullptr, GetCurrentThreadId()))
        Log("smooth: no hook (error %lu)", GetLastError());
    return TRUE;
}
