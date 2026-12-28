// Domino's window inside a plugin window: finding, starting, taking in and giving back. Used by the Domino Window
// plugin (VST2, domino_window.cpp) and by the Domino Live plugin for FL Studio (live-sync).
#pragma once
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commdlg.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../domino-addon/domino-link/link_menu.h"

static HINSTANCE g_module = nullptr;
static const wchar_t* const kViewClass = L"DominoWindowPluginView";
static const wchar_t* const kRegKey = L"Software\\Domino Link";
static const wchar_t* const g_exeValue = L"DominoExe";   // which Domino to open: the same for both plugins
static const wchar_t* const kHostProp = L"DominoWindowHost";   // note on Domino's window for the add-on: where it is
static const int kBar = 28;                        // height of the row at the top
static const int kMinW = 800, kMinH = 480;
enum { ID_MAIN = 100, ID_SMALLER, ID_LARGER, ID_CHOOSE, ID_STATUS, ID_MENU };
enum { TIMER_WATCH = 1 };

struct Plugin {
    void* owner = nullptr;                         // the plugin this belongs to, and what it adds:
    bool (*sizeWindow)(Plugin*, int w, int h) = nullptr;   // asks the host for another window size
    void (*addControls)(Plugin*) = nullptr;        // a button and a status text in the bar
    void (*addItems)(Plugin*, HMENU) = nullptr;    // first in the Domino+ menu that old Dominos get here
    void (*command)(Plugin*, int id) = nullptr;    // what they do
    LRESULT (*color)(Plugin*, HDC, HWND) = nullptr;   // their text colors
    int w = 1280, h = 760;                         // size of the plugin window, saved in the project
    HWND view = nullptr, btnMain = nullptr, status = nullptr;
    HWND extraButton = nullptr, extraButton2 = nullptr, extraStatus = nullptr;   // from addControls
    bool showExtra = false, showExtra2 = false;    // the buttons are needed now
    bool oldDomino = false;                        // up to 1.00: its settings are in a menu here
    ULONGLONG clearAt = 0;                         // when a short message goes away again
    HFONT font = nullptr;
    HWND domino = nullptr;                         // Domino's main window while it is in the plugin window
    LONG_PTR style = 0;                            // its own style and place, to give back
    WINDOWPLACEMENT place = {sizeof(WINDOWPLACEMENT)};
    HANDLE starting = nullptr;                     // the Domino we started, until its window is there
    DWORD startingPid = 0;
    ULONGLONG startedAt = 0;
    bool poppedOut = false;                        // the user wants Domino in its own window for now
};
static Plugin* g_holder = nullptr;                 // the plugin instance that has Domino's window

static HWND AddControl(Plugin* p, const wchar_t* cls, const wchar_t* text, int id) {   // LayoutBar puts it in place
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD, 0, 0, 0, 0, p->view, (HMENU)(INT_PTR)id, g_module, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)p->font, TRUE);
    return c;
}

static int TextWidth(Plugin* p, HWND c) {
    wchar_t text[512] = L"";
    SIZE s = {};
    int n = GetWindowTextW(c, text, 512);
    HDC dc = GetDC(p->view);
    HGDIOBJ old = SelectObject(dc, p->font);
    GetTextExtentPoint32W(dc, text, n, &s);
    SelectObject(dc, old);
    ReleaseDC(p->view, dc);
    return s.cx;
}

// Domino+ menu, only for old Dominos | the four buttons | more buttons and texts, when there is something to say
static void LayoutBar(Plugin* p) {
    int x = 4;
    auto place = [&](HWND c, bool show, int w, bool text) {
        if (!c) return;
        if (show) {
            MoveWindow(c, x, text ? 6 : 2, w, kBar - (text ? 8 : 4), TRUE);
            x += w + (text ? 14 : 6);
        }
        ShowWindow(c, show ? SW_SHOWNA : SW_HIDE);
    };
    int w = TextWidth(p, p->status);
    place(GetDlgItem(p->view, ID_MENU), p->oldDomino, 90, false);
    const int buttons[] = {ID_MAIN, ID_LARGER, ID_SMALLER, ID_CHOOSE};
    for (int id : buttons) {
        HWND b = GetDlgItem(p->view, id);
        place(b, true, TextWidth(p, b) + 20, false);
    }
    place(p->extraButton, p->showExtra, 124, false);
    place(p->extraButton2, p->showExtra2, 124, false);
    x += 4;
    place(p->status, w > 0, w + 2, true);
    place(p->extraStatus, p->w > x + 10, p->w - x - 10, true);
    RECT bar = {0, 0, p->w, kBar};
    RedrawWindow(p->view, &bar, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static void SetStatus(Plugin* p, const wchar_t* text, bool brief = false) {
    p->clearAt = brief ? GetTickCount64() + 8000 : 0;
    wchar_t now[256] = L"";
    GetWindowTextW(p->status, now, 256);
    if (!wcscmp(now, text)) return;
    SetWindowTextW(p->status, text);
    LayoutBar(p);
}

static void SetMainButton(Plugin* p, const wchar_t* text) {
    wchar_t now[64] = L"";
    GetWindowTextW(p->btnMain, now, 64);
    if (!wcscmp(now, text)) return;
    SetWindowTextW(p->btnMain, text);
    LayoutBar(p);
}

// ---------------------------------------------------------------------------- finding Domino --
static bool ExeOf(DWORD pid, wchar_t* path, DWORD size) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    bool ok = QueryFullProcessImageNameW(h, 0, path, &size) != 0;
    CloseHandle(h);
    return ok;
}

struct Search { DWORD pid; const wchar_t* exe; HWND found; };

static BOOL CALLBACK FindDomino(HWND w, LPARAM lp) {
    Search* s = (Search*)lp;
    wchar_t title[512], exe[MAX_PATH];
    if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (s->pid && pid != s->pid) return TRUE;
    // InternalGetWindowText never waits for the other program, unlike GetWindowText's WM_GETTEXT
    int n = InternalGetWindowText(w, title, 512);
    if (n < 6 || wcscmp(title + n - 6, L"Domino")) return TRUE;   // "Untitled [noname.dms] - Domino"
    if (!ExeOf(pid, exe, MAX_PATH)) return TRUE;
    const wchar_t* name = wcsrchr(exe, L'\\');
    if (_wcsicmp(name ? name + 1 : exe, L"Domino.exe")) return TRUE;
    if (s->exe && _wcsicmp(exe, s->exe)) return TRUE;
    s->found = w;
    return FALSE;
}

static bool SavedExe(wchar_t* path);

static HWND RunningDomino(DWORD pid = 0) {   // the chosen Domino if it runs, else any
    wchar_t exe[MAX_PATH];
    Search s = {pid, !pid && SavedExe(exe) ? exe : nullptr, nullptr};
    EnumWindows(FindDomino, (LPARAM)&s);
    if (!s.found && s.exe) {
        s.exe = nullptr;
        EnumWindows(FindDomino, (LPARAM)&s);
    }
    return s.found;
}

// Is this Domino.exe running, even if its window isn't on the desktop (just starting, or in a plugin of
// another program)?
static bool IsRunning(const wchar_t* exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e = {sizeof e};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e)) {
        wchar_t path[MAX_PATH];
        if (!_wcsicmp(e.szExeFile, L"Domino.exe") && ExeOf(e.th32ProcessID, path, MAX_PATH)) found = !_wcsicmp(path, exe);
    }
    CloseHandle(snap);
    return found;
}

// Will this Domino save a backup when FL Studio crashes?
static bool HasCrashGuard(DWORD pid) {
    wchar_t name[64];
    swprintf_s(name, L"Local\\DominoLinkGuard-%lu", pid);
    HANDLE h = OpenEventW(SYNCHRONIZE, FALSE, name);
    if (h) CloseHandle(h);
    return h != nullptr;
}

static bool SavedExe(wchar_t* path) {
    DWORD n = GetEnvironmentVariableW(L"DOMINO_LINK_EXE", path, MAX_PATH);
    if (n && n < MAX_PATH) return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
    DWORD size = MAX_PATH * sizeof(wchar_t);
    return RegGetValueW(HKEY_CURRENT_USER, kRegKey, g_exeValue, RRF_RT_REG_SZ, nullptr, path, &size) == ERROR_SUCCESS &&
           GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static void SaveExe(const wchar_t* path) {
    if (GetEnvironmentVariableW(L"DOMINO_LINK_EXE", nullptr, 0)) return;   // a test: leave the setting alone
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, g_exeValue, REG_SZ, path, (DWORD)((wcslen(path) + 1) * sizeof(wchar_t)));
}

// The Domino this plugin came with: in the download, vst-plugin\ is next to domino\. Also right beside the plugin.
static bool ExeNearby(wchar_t* exe) {
    HMODULE self = nullptr;
    wchar_t dir[MAX_PATH];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&ExeNearby, &self))
        return false;
    DWORD n = GetModuleFileNameW(self, dir, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    const wchar_t* places[] = {L"\\Domino.exe", L"\\domino\\Domino.exe"};
    for (const wchar_t* place : places) {   // in its folder, then beside its folder
        wchar_t* slash = wcsrchr(dir, L'\\');
        if (!slash) return false;
        *slash = 0;
        if (wcslen(dir) + wcslen(place) >= MAX_PATH) continue;
        wcscpy_s(exe, MAX_PATH, dir);
        wcscat_s(exe, MAX_PATH, place);
        if (GetFileAttributesW(exe) != INVALID_FILE_ATTRIBUTES) return true;
    }
    return false;
}

// -------------------------------------------------------------- Domino's window in and out --
static void Layout(Plugin* p) {
    if (!p->view) return;
    LayoutBar(p);
    if (p->domino)   // don't wait for Domino: a busy Domino must not stop FL Studio
        SetWindowPos(p->domino, nullptr, 0, kBar, p->w, p->h - kBar, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

static bool TakeIn(Plugin* p, HWND domino) {
    if (IsHungAppWindow(domino)) {
        SetStatus(p, L"Domino is busy...");
        return false;
    }
    if (!IsWindowEnabled(domino)) {                // one of its own dialogs is open
        SetStatus(p, L"Domino has a dialog open.");
        return false;
    }
    p->place.length = sizeof p->place;
    GetWindowPlacement(domino, &p->place);
    if (IsIconic(domino) || IsZoomed(domino)) ShowWindow(domino, SW_SHOWNOACTIVATE);
    p->style = GetWindowLongPtrW(domino, GWL_STYLE);
    // Not WS_CHILD: Windows gives child windows no menu bar, and Domino needs its menus.
    SetWindowLongPtrW(domino, GWL_STYLE,
                      p->style & ~(LONG_PTR)(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_MAXIMIZE | WS_MINIMIZE));
    if (!SetParent(domino, p->view)) {
        SetWindowLongPtrW(domino, GWL_STYLE, p->style);
        SetStatus(p, L"Windows blocked taking Domino's window.");
        return false;
    }
    p->domino = domino;
    g_holder = p;
    SetPropW(domino, kHostProp, p->view);
    SetPropW(domino, linkmenu::kShownProp, (HANDLE)1);   // Dominos up to 1.00 hide their Domino+ menu, it is in ours then
    SetWindowPos(domino, nullptr, 0, kBar, p->w, p->h - kBar, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    DWORD pid = 0;
    wchar_t exe[MAX_PATH];
    GetWindowThreadProcessId(domino, &pid);
    wchar_t saved[MAX_PATH];
    if (!SavedExe(saved) && ExeOf(pid, exe, MAX_PATH)) SaveExe(exe);
    SetMainButton(p, L"Pop Domino out");
    SetStatus(p, HasCrashGuard(pid) ? L"" : L"Save often: no backup after a crash.");
    return true;
}

static void GiveBack(Plugin* p, int show) {
    HWND d = p->domino;
    p->domino = nullptr;
    if (g_holder == p) g_holder = nullptr;
    if (!d || !IsWindow(d)) return;
    SetParent(d, nullptr);
    RemovePropW(d, kHostProp);
    RemovePropW(d, linkmenu::kShownProp);
    LONG_PTR locked = GetWindowLongPtrW(d, GWL_STYLE) & WS_DISABLED;   // set while a Domino dialog is open
    SetWindowLongPtrW(d, GWL_STYLE, ((p->style | WS_VISIBLE) & ~(LONG_PTR)(WS_MINIMIZE | WS_MAXIMIZE | WS_DISABLED)) | locked);
    RECT r = p->place.rcNormalPosition;
    SetWindowPos(d, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    p->place.showCmd = show;
    p->place.flags = 0;
    SetWindowPlacement(d, &p->place);
}

static void PopOut(Plugin* p) {
    p->poppedOut = true;
    GiveBack(p, SW_SHOWNORMAL);
    SetMainButton(p, L"Put Domino in here");
    SetStatus(p, L"Domino is in its own window.");
}

static bool AskForExe(Plugin* p, wchar_t* exe) {
    if (!SavedExe(exe) && !ExeNearby(exe)) exe[0] = 0;   // the dialog starts at the current one
    OPENFILENAMEW o = {sizeof o};
    o.hwndOwner = GetAncestor(p->view, GA_ROOT);
    o.lpstrFilter = L"Domino.exe\0Domino.exe\0";
    o.lpstrFile = exe;
    o.nMaxFile = MAX_PATH;
    o.lpstrTitle = L"Where is Domino.exe?";
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&o) || !p->view) return false;
    const wchar_t* name = wcsrchr(exe, L'\\');
    if (_wcsicmp(name ? name + 1 : exe, L"Domino.exe")) {
        SetStatus(p, L"That isn't a Domino.exe.", true);
        return false;
    }
    SaveExe(exe);
    return true;
}

static void StartDomino(Plugin* p, bool ask) {
    wchar_t exe[MAX_PATH] = L"";
    if (!SavedExe(exe) && !ExeNearby(exe)) {
        if (!ask) {
            SetMainButton(p, L"Open Domino...");
            SetStatus(p, L"Choose your Domino.exe.");
            return;
        }
        if (!AskForExe(p, exe)) return;
    }
    if (IsRunning(exe)) {
        SetStatus(p, L"Domino is starting, or in another plugin.");
        return;
    }
    wchar_t dir[MAX_PATH], cmd[MAX_PATH + 4];
    wcscpy_s(dir, exe);
    if (wchar_t* slash = wcsrchr(dir, L'\\')) *slash = 0;
    swprintf_s(cmd, L"\"%s\"", exe);
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi;
    wchar_t host[32];
    swprintf_s(host, L"%llu", (unsigned long long)(UINT_PTR)p->view);
    SetEnvironmentVariableW(L"DOMINO_LINK_HOST", host);   // the add-on keeps Domino out of sight until it is in here
    BOOL started = CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, 0, nullptr, dir, &si, &pi);
    SetEnvironmentVariableW(L"DOMINO_LINK_HOST", nullptr);
    if (!started) {
        SetStatus(p, L"Domino couldn't be started.");
        return;
    }
    CloseHandle(pi.hThread);
    if (p->starting) CloseHandle(p->starting);
    p->starting = pi.hProcess;
    p->startingPid = pi.dwProcessId;
    p->startedAt = GetTickCount64();
    SetStatus(p, L"Starting Domino...");
}

static void ChooseDomino(Plugin* p) {
    wchar_t exe[MAX_PATH], open[MAX_PATH] = L"";
    if (!AskForExe(p, exe)) return;
    HWND d = g_holder ? g_holder->domino : RunningDomino();
    if (!d && !p->starting) {
        p->poppedOut = false;
        StartDomino(p, false);
        return;
    }
    DWORD pid = p->startingPid;                    // don't start a second one: they would share the MIDI ports
    if (d) GetWindowThreadProcessId(d, &pid);
    ExeOf(pid, open, MAX_PATH);
    SetStatus(p, _wcsicmp(open, exe) ? L"Saved. Close the open Domino first." : L"Saved.", true);
}

static void LookForOldDomino(Plugin* p) {          // it hides its Domino+ menu while it is in a plugin
    HWND d = p->domino ? p->domino : g_holder ? g_holder->domino : p->addItems ? RunningDomino() : nullptr;
    bool old = d && GetPropW(d, linkmenu::kProp) && !GetPropW(d, linkmenu::kOwnProp);
    if (old == p->oldDomino) return;
    p->oldDomino = old;
    LayoutBar(p);
}

static void Watch(Plugin* p) {                     // four times a second while the plugin window is open
    LookForOldDomino(p);
    if (p->clearAt && GetTickCount64() > p->clearAt) SetStatus(p, L"");
    if (p->domino) {
        if (IsWindow(p->domino)) return;
        p->domino = nullptr;                       // Domino was closed (File > Exit)
        if (g_holder == p) g_holder = nullptr;
        SetMainButton(p, L"Open Domino");
        SetStatus(p, L"Domino is closed.");
        return;
    }
    if (p->starting) {
        HWND d = RunningDomino(p->startingPid);
        bool gone = WaitForSingleObject(p->starting, 0) == WAIT_OBJECT_0;
        if (d) TakeIn(p, d);                       // tried again next time if Domino isn't ready
        if (p->domino || gone) {
            CloseHandle(p->starting);
            p->starting = nullptr;
            if (gone && !p->domino) {
                SetMainButton(p, L"Open Domino");
                SetStatus(p, L"Domino closed while starting.");
            }
        }
        return;
    }
    SetMainButton(p, g_holder || RunningDomino() ? L"Put Domino in here" : L"Open Domino");
}

static void Resize(Plugin* p, int step) {
    RECT work = {0, 0, 1920, 1080};
    MONITORINFO mi = {sizeof mi};
    if (GetMonitorInfoW(MonitorFromWindow(p->view, MONITOR_DEFAULTTONEAREST), &mi)) work = mi.rcWork;
    int w = p->w + step * 160, h = p->h + step * 90;
    if (w < kMinW || h < kMinH || w > work.right - work.left || h > work.bottom - work.top - 60) return;
    if (!p->sizeWindow(p, w, h)) {
        SetStatus(p, L"Window size can't be changed here.", true);
        return;
    }
    p->w = w;
    p->h = h;
    SetWindowPos(p->view, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Layout(p);
}

static void ShowLinkMenu(Plugin* p) {              // of an old Domino
    HMENU m = CreatePopupMenu();
    linkmenu::Values v;
    HWND domino = p->domino ? p->domino : g_holder ? g_holder->domino : RunningDomino();
    if (p->addItems) p->addItems(p, m);
    if (domino && linkmenu::Unpack((UINT_PTR)GetPropW(domino, linkmenu::kProp), &v)) {
        linkmenu::AppendPreroll(m, v);
        linkmenu::AppendFlSettings(m, v);
    }
    RECT r;
    GetWindowRect(GetDlgItem(p->view, ID_MENU), &r);
    HWND view = p->view;
    int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTBUTTON, r.left, r.bottom, 0, view, nullptr);
    DestroyMenu(m);
    if (!id || !IsWindow(view)) return;            // the plugin window can be closed meanwhile
    if (id < linkmenu::ID_FIRST || id > linkmenu::ID_LAST) {
        SendMessageW(view, WM_COMMAND, id, 0);
    } else if (!IsWindowEnabled(domino)) {
        SetStatus(p, L"Domino has a dialog open.", true);
    } else if (id == linkmenu::ID_VALUES) {
        PostMessageW(domino, WM_COMMAND, linkmenu::ID_VALUES, 0);   // Domino opens them on the right page
    } else if (linkmenu::Unpack((UINT_PTR)GetPropW(domino, linkmenu::kProp), &v) && linkmenu::Change(id, &v)) {
        PostMessageW(domino, RegisterWindowMessageW(linkmenu::kMessage), linkmenu::Pack(v), 0);
    }
}

static LRESULT CALLBACK ViewProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    Plugin* p = (Plugin*)GetWindowLongPtrW(w, GWLP_USERDATA);
    switch (msg) {
    case WM_TIMER:
        if (p && wp == TIMER_WATCH) Watch(p);
        return 0;
    case WM_COMMAND:
        if (!p) return 0;
        switch (LOWORD(wp)) {
        case ID_MAIN:
            if (p->domino) {
                PopOut(p);
                return 0;
            }
            if (g_holder) PopOut(g_holder);        // from the other plugin into this one
            if (HWND d = RunningDomino()) {
                p->poppedOut = false;
                TakeIn(p, d);
            } else if (!p->starting) {
                p->poppedOut = false;
                StartDomino(p, true);
            }
            return 0;
        case ID_SMALLER: Resize(p, -1); return 0;
        case ID_LARGER: Resize(p, 1); return 0;
        case ID_CHOOSE: ChooseDomino(p); return 0;
        case ID_MENU: ShowLinkMenu(p); return 0;
        }
        if (p->command) p->command(p, LOWORD(wp));
        return 0;
    case WM_CTLCOLORSTATIC:
        if (p && p->color)
            if (LRESULT r = p->color(p, (HDC)wp, (HWND)lp)) return r;
        break;
    case WM_DESTROY:   // also when FL destroys its window without telling the plugin first
        if (p) {
            KillTimer(w, TIMER_WATCH);
            GiveBack(p, SW_SHOWMINNOACTIVE);
            p->view = p->btnMain = p->status = p->extraButton = p->extraButton2 = p->extraStatus = nullptr;
        }
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static bool OpenView(Plugin* p, HWND parent) {
    if (p->view) return true;
    WNDCLASSW c = {};
    c.lpfnWndProc = ViewProc;
    c.hInstance = g_module;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    c.lpszClassName = kViewClass;
    RegisterClassW(&c);   // fails harmlessly when it exists
    p->view = CreateWindowExW(0, kViewClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, p->w, p->h, parent, nullptr,
                              g_module, nullptr);
    if (!p->view) return false;
    SetWindowLongPtrW(p->view, GWLP_USERDATA, (LONG_PTR)p);
    if (!p->font) {
        NONCLIENTMETRICSW m = {sizeof m};
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0);
        p->font = CreateFontIndirectW(&m.lfMessageFont);
    }
    p->oldDomino = false;
    AddControl(p, L"BUTTON", L"Domino+ \u25BE", ID_MENU);
    p->btnMain = AddControl(p, L"BUTTON", L"Open Domino", ID_MAIN);
    AddControl(p, L"BUTTON", L"Larger window", ID_LARGER);
    AddControl(p, L"BUTTON", L"Smaller window", ID_SMALLER);
    AddControl(p, L"BUTTON", L"Choose Domino...", ID_CHOOSE);
    p->status = AddControl(p, L"STATIC", L"", ID_STATUS);
    if (p->addControls) p->addControls(p);
    Layout(p);
    SetTimer(p->view, TIMER_WATCH, 250, nullptr);
    if (p->poppedOut) return true;
    if (g_holder) SetStatus(p, L"Domino is in another plugin.");
    else if (HWND d = RunningDomino()) TakeIn(p, d);
    else if (!p->starting) StartDomino(p, false);
    return true;
}

static void CloseView(Plugin* p) {
    if (p->view) DestroyWindow(p->view);   // WM_DESTROY gives Domino back first
}

static void FreeView(Plugin* p) {          // the plugin is removed
    CloseView(p);
    if (p->starting) CloseHandle(p->starting);
    if (p->font) DeleteObject(p->font);
    p->starting = nullptr;
    p->font = nullptr;
}
