// Dragging Domino's window. It is made of about 80 parts, and Windows' picture of the desktop takes all of them in again
// for every step. A mouse reports up to 1000 steps a second: Windows falls behind, and the whole screen, the pointer
// included, only follows seconds later. So after each step Domino waits until the screen has shown it. The steps the
// mouse makes meanwhile become one.
#pragma once
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")

static HWND g_dragged = nullptr;

static void WhileMoving(HWND w, UINT msg) {            // after Domino has handled the message
    if (msg == WM_ENTERSIZEMOVE) g_dragged = w;
    else if (msg == WM_EXITSIZEMOVE || (msg == WM_NCDESTROY && w == g_dragged)) g_dragged = nullptr;
    else if (msg == WM_WINDOWPOSCHANGED && w == g_dragged && FAILED(DwmFlush())) Sleep(8);
}
