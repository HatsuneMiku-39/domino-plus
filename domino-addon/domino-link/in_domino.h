// Whether the user works in Domino, seen by the mouse: a click on some of FL's windows, like the channel rack, leaves the
// keyboard focus in Domino. So a click elsewhere counts as leaving, and the next click or key in Domino as coming back.
#pragma once

static bool MouseInDomino() {
    POINT p;
    DWORD process = 0;
#ifdef DOMINO_LINK_TEST
    if (g_main && GetPropW(g_main, L"TestMouse")) return GetPropW(g_main, L"TestMouse") == (HANDLE)1;
#endif
    if (!GetCursorPos(&p)) return true;
    if (HWND w = WindowFromPoint(p)) GetWindowThreadProcessId(w, &process);
    return process == GetCurrentProcessId();
}

static bool ButtonUsed() {   // held down, or pressed since the last call
    bool used = false;
    for (int key : {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON}) used = (GetAsyncKeyState(key) & 0x8001) || used;
#ifdef DOMINO_LINK_TEST
    if (g_main && GetPropW(g_main, L"TestButton")) RemovePropW(g_main, L"TestButton"), used = true;
#endif
    return used;
}

static void WatchMouse() {   // every 200 ms
    bool out = !MouseInDomino(), used = ButtonUsed();
    if (out && g_mouseWasOut && used) g_clickedAway = true;
    if (out) g_mouseWasOut = true;
    NoteFront();
}

static void NoteInput(const MSG* m) {   // a click or key gets to Domino, before Domino makes a note of it
    UINT n = m->message;
    bool click = (n >= WM_LBUTTONDOWN && n <= WM_MBUTTONDBLCLK && n != WM_LBUTTONUP && n != WM_RBUTTONUP && n != WM_MBUTTONUP) ||
                 n == WM_NCLBUTTONDOWN || n == WM_NCRBUTTONDOWN;
    if (!click && n != WM_KEYDOWN && n != WM_SYSKEYDOWN) return;
    if (!g_clickedAway && !g_mouseWasOut) return;
    bool told = g_front;
    g_clickedAway = g_mouseWasOut = false;
    NoteFront();
    if (told && g_front && g_set.catcherFront) TellCatcherAll();   // another channel may have been clicked meanwhile
}
