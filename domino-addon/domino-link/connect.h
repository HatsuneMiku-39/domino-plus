// "Connect Domino Live" in the Domino+ menu, under FL Studio. Live sync with FL Studio needs it, Domino Link doesn't. Until someone clicks it,
// or opens Domino inside of FL Studio's Domino Live, nothing of live sync runs: this then loads "Domino Live.dll", and
// an entry with a dot shows up right of Domino+: grey = waiting for FL Studio, green = connected, red = not in sync.
#pragma once
#include "../common/bar_dot.h"
#include "../../live-sync/src/connect_share.h"
#include "../../live-sync/src/live_share.h"
#include "hint.h"

namespace loopstatus { static const wchar_t* BarEntry(); }   // loop_status.h
namespace startfl { static void AppendProjects(HMENU m); static bool Running(); }   // start_fl.h

namespace connect {
static ConnectShare* g_share = nullptr;                // null: this Domino has no "Domino Live.dll"
static volatile LONG* g_connected = nullptr;           // the process id of the connected Domino
static HMENU g_menu = nullptr;
static UINT_PTR g_timer = 0;
static int g_shown = -1;                               // the state that the bar shows, -1 = no entry
static bool g_short = false;                           // only the dot, no text: the window is too narrow for it
static int g_wide[3] = {};                             // how wide the entry is with its text, 0 = not known yet
static LONG g_asked = 0;
static UINT g_message = 0;
static bool g_newPlugin = false;                       // the plugin in FL tells its state
static bool g_waiting = false;                         // no plugin is there

static void* SharedMemory(const wchar_t* name, DWORD size) {
    HANDLE m = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, name);   // stays until Domino ends
    return m ? MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, size) : nullptr;
}

static void Begin(HINSTANCE self) {                    // before there is a window: the plugin may look for it then
    wchar_t path[MAX_PATH], name[64];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    wchar_t* slash = n && n < MAX_PATH ? wcsrchr(path, L'\\') : nullptr;
    if (!slash || slash - path + 20 >= MAX_PATH) return;
    wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - path), L"Domino Live.dll");
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;
    ConnectName(name, GetCurrentProcessId());
    g_share = (ConnectShare*)SharedMemory(name, sizeof(ConnectShare));
    if (g_share) g_share->magic = kConnectMagic;
}

static bool On() { return g_connected && *g_connected == (LONG)GetCurrentProcessId(); }

static bool OldPluginSyncs() {                         // one from before there was Connect: it only shows that it is there
    static LiveShare* live = nullptr;
    if (!live) {
        wchar_t name[64];
        LiveName(name, GetCurrentProcessId());
        HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
        if (!m) return false;
        live = (LiveShare*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, offsetof(LiveShare, edits));
        CloseHandle(m);
    }
    return live && live->alive && (LONGLONG)GetTickCount64() - live->alive < kLiveTimeout;
}

static int State(std::wstring* text, LONG* choices) {   // and g_waiting
    *choices = 0;
    g_newPlugin = g_share->alive && (LONGLONG)GetTickCount64() - g_share->alive < kConnectTimeout;
    if (!g_newPlugin) {
        bool old = OldPluginSyncs();
        *text = old ? L"FL Studio has an older Domino Live plugin." : L"Open a Domino Live project in FL Studio.";
        g_waiting = !old;
        return old ? CONNECT_OK : CONNECT_WAIT;
    }
    g_waiting = false;
    wchar_t t[400];
    LONG state = 0;
    for (int i = 0; i < 1000; i++) {
        LONG lock = g_share->lock;
        MemoryBarrier();
        memcpy(t, g_share->text, sizeof t);
        state = g_share->state;
        *choices = g_share->choices;
        MemoryBarrier();
        if (!(lock & 1) && g_share->lock == lock) break;
        YieldProcessor();
    }
    t[399] = 0;
    *text = t[0] == 0x26A0 ? t + 2 : t;                // without the warning sign, the dot is red
    return state;
}

static HBITMAP DotPicture(COLORREF c) {
    NONCLIENTMETRICSW n = {sizeof n};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof n, &n, 0);
    HDC dc = CreateCompatibleDC(nullptr);
    HFONT font = CreateFontIndirectW(&n.lfMenuFont);
    HGDIOBJ old = SelectObject(dc, font);
    TEXTMETRICW m;
    GetTextMetricsW(dc, &m);
    int size = DotSize(m.tmHeight);
    BITMAPINFO bi = {};
    bi.bmiHeader = {sizeof bi.bmiHeader, size, -size, 1, 32};
    DWORD* dots = nullptr;
    HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&dots, nullptr, 0);
    for (int i = 0; b && i < size * size; i++) {
        DWORD part = DotPart(size, i % size, i / size);
        dots[i] = part << 24 | GetRValue(c) * part / 255 << 16 | GetGValue(c) * part / 255 << 8 | GetBValue(c) * part / 255;
    }
    SelectObject(dc, old);
    DeleteObject(font);
    DeleteDC(dc);
    return b;
}

// Inside of a plugin window Domino has no title. Windows then draws the menu bar the old way: without the picture, but with
// a gap for it. The theme or the size add-on may draw the whole bar there, else the entry with the dot is drawn here.
static int BarMode() {                                 // 0 = Windows, 1 = we draw the dot's entry, 2 = another add-on draws them all
    MENUITEMINFOW i = {sizeof i, MIIM_FTYPE};
    if ((GetWindowLongPtrA(g_main, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return 0;
    return GetMenuItemInfoW(GetMenu(g_main), 0, TRUE, &i) && i.fType & MFT_OWNERDRAW ? 2 : 1;
}
static int g_mode = 0;

static HFONT BarFont() {
    static HFONT font = [] {
        NONCLIENTMETRICSW n = {sizeof n};
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof n, &n, 0);
        return CreateFontIndirectW(&n.lfMenuFont);
    }();
    return font;
}
static const wchar_t* DotText(UINT id);
static bool MeasureDot(MEASUREITEMSTRUCT* m) {
    COLORREF c;
    if (m->CtlType != ODT_MENU || !DotOf(m->itemData, &c)) return false;
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, BarFont());
    RECT r = {};
    DrawTextW(dc, DotText(m->itemID), -1, &r, DT_CALCRECT | DT_SINGLELINE);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    m->itemWidth = max(0, r.right + DotRoom(r.bottom) + 14 - GetSystemMetrics(SM_CXMENUCHECK));   // Windows adds that
    m->itemHeight = max(19, GetSystemMetrics(SM_CYMENU) - 1);
    return true;
}
static bool DrawDotEntry(DRAWITEMSTRUCT* d) {
    COLORREF c;
    if (d->CtlType != ODT_MENU || !DotOf(d->itemData, &c)) return false;
    BarSurface surface(d);
    bool lit = (d->itemState & (ODS_HOTLIGHT | ODS_SELECTED)) != 0, grey = (d->itemState & (ODS_GRAYED | ODS_DISABLED | ODS_INACTIVE)) != 0;
    int back = lit ? COLOR_MENUHILIGHT : COLOR_MENUBAR;
    HGDIOBJ old = SelectObject(d->hDC, BarFont());
    FillRect(d->hDC, &d->rcItem, GetSysColorBrush(back));
    RECT r = DrawDot(d->hDC, d->rcItem, DotText(d->itemID), c, GetSysColor(back));
    SetBkMode(d->hDC, TRANSPARENT);
    SetTextColor(d->hDC, GetSysColor(lit ? COLOR_HIGHLIGHTTEXT : grey ? COLOR_3DSHADOW : COLOR_MENUTEXT));
    DrawTextW(d->hDC, DotText(d->itemID), -1, &r, DT_VCENTER | DT_SINGLELINE);
    SelectObject(d->hDC, old);
    ExcludeClipRect(d->hDC, d->rcItem.left, d->rcItem.top, d->rcItem.right, d->rcItem.bottom);
    return true;
}

static bool MenuIsOpen() {
    GUITHREADINFO t = {sizeof t};
    return GetGUIThreadInfo(GetCurrentThreadId(), &t) && t.flags & GUI_INMENUMODE;
}

static const struct { COLORREF color; const wchar_t* text; } kDots[] = {
    {RGB(140, 140, 140), L"Waiting for FL Studio"}, {RGB(38, 178, 74), L"Connected"}, {RGB(224, 52, 52), L"Not in sync"}};
static const wchar_t* DotText(UINT id) {               // of our entry, or loopMIDI's
    return id == linkmenu::ID_LOOP ? loopstatus::BarEntry() : g_shown < 0 || g_short ? L" " : kDots[g_shown].text;
}

static int DotPlace(HMENU bar) {                       // where it is or would be: right of Domino+
    int n = GetMenuItemCount(bar);
    for (int i = 0; i < n; i++)
        if (GetSubMenu(bar, i) == g_menu) return i;
    for (int i = 0; i < n; i++)
        if (GetSubMenu(bar, i) == g_linkMenu) return i + 1;
    return n;
}

static void PutDot(int state, bool text) {             // -1 = none
    static HBITMAP pictures[3] = {};
    HMENU bar = g_main ? GetMenu(g_main) : nullptr;
    if (!bar) return;
    for (int i = GetMenuItemCount(bar) - 1; i >= 0; i--)
        if (GetSubMenu(bar, i) == g_menu) RemoveMenu(bar, i, MF_BYPOSITION);
    g_shown = state;
    g_short = !text;
    if (state >= 0) {
        auto& d = kDots[state];
        if (!pictures[state]) pictures[state] = DotPicture(d.color);
        MENUITEMINFOW i = {sizeof i, MIIM_STRING | MIIM_SUBMENU | MIIM_DATA | MIIM_BITMAP};
        i.dwTypeData = (LPWSTR)(text ? d.text : L" ");
        i.hSubMenu = g_menu;
        i.dwItemData = kDotMark | d.color;
        i.hbmpItem = pictures[state];
        if (g_mode == 1) i.fMask ^= MIIM_BITMAP | MIIM_FTYPE, i.fType = MFT_OWNERDRAW;
        InsertMenuItemW(bar, DotPlace(bar), TRUE, &i);
    }
    DrawMenuBar(g_main);
}

static void ShowDot(int state) {                       // always right of Domino+, never in a second line below
    if (!g_main || !GetMenu(g_main) || MenuIsOpen()) return;
    if (state < 0) {
        if (g_shown >= 0) PutDot(-1, true);
        return;
    }
    HMENU bar = GetMenu(g_main);
    bool again = g_mode != BarMode();                  // Domino went into a plugin window or came out of it
    if (again) g_mode = BarMode(), g_wide[0] = g_wide[1] = g_wide[2] = 0;
    RECT before, dot;
    MENUBARINFO all = {sizeof all};
    int last = DotPlace(bar) - 1;
    bool known = GetMenuItemRect(g_main, bar, last, &before) && GetMenuBarInfo(g_main, OBJID_MENU, 0, &all);
    bool fits = !known || !g_wide[state] || before.right + g_wide[state] <= all.rcBar.right;
    if (again || state != g_shown || g_short == fits) PutDot(state, fits);
    if (g_short || !GetMenuItemRect(g_main, bar, last, &before) || !GetMenuItemRect(g_main, bar, last + 1, &dot)) return;
    g_wide[state] = dot.right - dot.left;
    if (dot.top > before.top + 2) PutDot(state, false);
}

static std::wstring NextStep() {                       // or what is wrong
    std::wstring text;
    LONG choices;
    State(&text, &choices);
    if (g_waiting && startfl::Running()) text = L"Open a Domino Live project in FL Studio, or add Domino Live to a mixer track.";
    return text;
}

static void Refresh() {
    std::wstring text;
    LONG choices;
    if (!On() && g_timer) KillTimer(nullptr, g_timer), g_timer = 0;   // disconnected, or another Domino is connected now
    if (On() && !g_timer) return;
    int state = On() ? State(&text, &choices) : -1;
    ShowDot(state);
    RECT dot;
    HMENU bar = g_main ? GetMenu(g_main) : nullptr;
    bool seen = state >= 0 && g_shown >= 0 && bar && IsWindowVisible(g_main) && !IsIconic(g_main) && GetMenuItemRect(g_main, bar, DotPlace(bar), &dot);
    hint::Look(seen ? &dot : nullptr, state == CONNECT_OK, MenuIsOpen(), NextStep);
}
static VOID CALLBACK Timer(HWND, UINT, UINT_PTR, DWORD) { Refresh(); }

static void Connect(bool clicked) {
    if (!g_share || On()) return;
    if (!g_connected) g_connected = (volatile LONG*)SharedMemory(ConnectedName(), sizeof(LONG));
    if (!g_connected) return;
    g_share->clicked = clicked;
    if (clicked) hint::Clicked();
    InterlockedExchange(g_connected, (LONG)GetCurrentProcessId());
    wchar_t name[64];
    LiveStartName(name, GetCurrentProcessId());
    if (HANDLE start = OpenEventW(EVENT_MODIFY_STATE, FALSE, name)) {   // version.dll loads "Domino Live.dll"
        SetEvent(start);
        CloseHandle(start);
    }
    if (!g_timer) g_timer = SetTimer(nullptr, 0, 250, Timer);
    Refresh();
}
static void Disconnect() {
    if (g_connected) InterlockedCompareExchange(g_connected, 0, (LONG)GetCurrentProcessId());
    Refresh();
}

static void Asked() {                                  // opened inside of FL's Domino Live
    if (!g_share || g_share->ask == g_asked) return;
    g_asked = g_share->ask;
    Connect(false);
}

static void Start() {                                  // Domino's window and menus are there
    g_menu = CreatePopupMenu();
    g_message = RegisterWindowMessageW(kConnectMessage);
    char again[8] = "";
    GetEnvironmentVariableA("DominoPlusConnect", again, sizeof again);   // it was connected before it started again
    SetEnvironmentVariableA("DominoPlusConnect", nullptr);
    Asked();
    if (again[0]) Connect(false);
}
static void End(bool again) {                          // the window is going away
    if (again && On()) SetEnvironmentVariableA("DominoPlusConnect", "1");
    if (g_timer) KillTimer(nullptr, g_timer), g_timer = 0;
    if (hint::g_window) DestroyWindow(hint::g_window), hint::g_window = nullptr;
    if (g_connected) InterlockedCompareExchange(g_connected, 0, (LONG)GetCurrentProcessId());
}

static void Fill() {
    while (DeleteMenu(g_menu, 0, MF_BYPOSITION)) {}
    std::wstring text = NextStep();
    LONG choices = g_newPlugin ? g_share->choices : 0;
    for (size_t i = 0; (i = text.find(L'&', i)) != std::wstring::npos; i += 2) text.insert(i, L"&");
    AppendMenuW(g_menu, MF_STRING | MF_GRAYED, 0, text.c_str());
    AppendMenuW(g_menu, MF_SEPARATOR, 0, nullptr);
    if (choices & CONNECT_BOTH) {
        AppendMenuW(g_menu, MF_STRING, linkmenu::ID_LIVE_DOMINO, L"Use &Domino's");
        AppendMenuW(g_menu, MF_STRING, linkmenu::ID_LIVE_FL, L"Use &FL's");
        AppendMenuW(g_menu, MF_SEPARATOR, 0, nullptr);
    }
    if (g_newPlugin) AppendMenuW(g_menu, MF_STRING, linkmenu::ID_LIVE_SEND, choices & CONNECT_USE_SONG ? L"&Use this song" : L"&Send everything again");
    if (g_waiting) startfl::AppendProjects(g_menu);
    AppendMenuW(g_menu, MF_STRING, linkmenu::ID_DISCONNECT, L"Dis&connect");
}

static bool OnMenu(UINT id) {
    if (id == linkmenu::ID_CONNECT) Connect(true);
    else if (id == linkmenu::ID_DISCONNECT) Disconnect();
    else if (id >= linkmenu::ID_LIVE_SEND && id <= linkmenu::ID_LIVE_FL && g_share) {
        g_share->commandId = id - linkmenu::ID_LIVE_SEND + CONNECT_SEND;
        InterlockedIncrement(&g_share->command);
    } else return false;
    return true;
}
}  // namespace connect
