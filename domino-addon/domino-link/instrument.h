// On the right of Domino's menu bar: which instrument in FL Studio plays the selected track, which channel is selected in
// FL, and a button that selects the catcher there. The selected track comes from the track list in Domino's toolbar: "A10 Drums",
// or "Conductor". The FL script is asked for the rest on the sync port, F0 7D 17 port channel n F7, and answers on Domino's
// MMC input: F0 7D 15 port channel state copies, instrument, 0, selected channel F7 (class Link there).
#pragma once

namespace playing {
static const UINT kAnswer = WM_APP + 0x3D4;            // an answer has come
struct Answer { int port, channel, state, copies; std::wstring instrument, selected; };
static CRITICAL_SECTION g_lock;
static Answer g_answer = {};
static ULONGLONG g_answered = 0;                       // when; 0 = the script isn't there
static HMENU g_menu = nullptr;
static std::wstring g_shown, g_wanted;                 // the entry's text, "" = no entry; what it was chosen for
static int g_smaller = 0;                              // 1 = shorter names, 2 = only the button, 3 = nothing: the window is too narrow
static bool g_button = false;

static void Heard(const MIDIHDR* h) {                  // Domino's window for MIDI input gets it, after this
    const BYTE* d = h ? (const BYTE*)h->lpData : nullptr;
    DWORD size = d ? h->dwBytesRecorded : 0;
    if (!g_menu || size < 9 || d[0] != 0xF0 || d[1] != 0x7D || d[2] != 0x15) return;
    Answer a = {d[3], d[4], d[5], d[6]};
    std::wstring* to = &a.instrument;
    for (DWORD i = 7; i < size && d[i] != 0xF7; i++) {
        if (!d[i]) to = &a.selected;
        else if (d[i] != 1) *to += (wchar_t)d[i];
        else if (i + 3 < size) *to += (wchar_t)(d[i + 1] << 14 | d[i + 2] << 7 | d[i + 3]), i += 3;
    }
    EnterCriticalSection(&g_lock);
    bool same = a.port == g_answer.port && a.channel == g_answer.channel && a.state == g_answer.state &&
                a.instrument == g_answer.instrument && a.selected == g_answer.selected && g_answered;
    g_answer = a;
    g_answered = GetTickCount64();
    LeaveCriticalSection(&g_lock);
    if (!same && g_main) PostMessageA(g_main, kAnswer, 0, 0);
}

static bool Track(int* port, int* channel) {           // false: the conductor, or not known
    static HWND box = nullptr;
    if (!box || !IsWindow(box)) {
        box = nullptr;
        auto look = [](HWND w, LPARAM) -> BOOL {
            wchar_t name[32] = L"";
            if (GetDlgCtrlID(w) == 1001 && GetClassNameW(w, name, 32) && !wcscmp(name, L"ComboBox") && GetDlgCtrlID(GetParent(w)) == 124)
                box = w;
            return !box;
        };
        EnumChildWindows(g_main, look, 0);
        if (!box)                                      // a toolbar that was pulled out of the window
            EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM look) -> BOOL { EnumChildWindows(w, (WNDENUMPROC)look, 0); return !box; },
                              (LPARAM)(WNDENUMPROC)look);
    }
    char t[64] = "";
    if (!box || GetWindowTextA(box, t, sizeof t) < 2) return false;
    int n = 0, i = 1;
    for (; t[i] >= '0' && t[i] <= '9' && i < 4; i++) n = n * 10 + t[i] - '0';
    *port = t[0] - 'A' + 1;
    *channel = n;
    return t[0] >= 'A' && t[0] <= 'P' && n >= 1 && n <= 16 && (!t[i] || t[i] == ' ');
}

static std::wstring Short(std::wstring t, size_t most) {
    if (t.size() > most) t = t.substr(0, most - 1) + L"\u2026";
    for (size_t i = 0; (i = t.find(L'&', i)) != std::wstring::npos; i += 2) t.insert(i, L"&");
    return t;
}

static void Ask(bool catcher) {                        // when another track is selected, and every 2 seconds
    static int last = -1;
    static ULONGLONG at = 0, clicked = 0;
    static bool on = false;
    int port = 0, channel = 0;
    ULONGLONG now = GetTickCount64();
    if (!g_set.showPlaying && !on) return;
    if (!Track(&port, &channel)) port = channel = 0;
    if (catcher) clicked = now;
    int track = port << 8 | channel;
    if (!catcher && track == last && now - at < 2000 && on == (g_set.showPlaying != 0)) return;
    on = g_set.showPlaying != 0;
    last = track;
    at = now;
    BYTE data[] = {0xF0, 0x7D, 0x17, (BYTE)port, (BYTE)channel, (BYTE)((on ? 1 : 0) | (now - clicked < 200 ? 2 : 0)), 0xF7};
    Send(data, sizeof data);
}

static void SelectCatcher() { Ask(true); }

static std::wstring Text(size_t most) {                // "" = FL's script isn't there
    EnterCriticalSection(&g_lock);
    Answer a = g_answer;
    bool there = g_answered && GetTickCount64() - g_answered < 7000;
    LeaveCriticalSection(&g_lock);
    if (!there) return L"";
    static int copies = -1;
    if (copies != a.copies) copies = a.copies, Log("FL script: answers, %d more copies of it", copies);
    std::wstring text;
    if (a.port) {
        wchar_t track[8];
        swprintf_s(track, L"%c%d: ", L'A' + (a.port - 1 & 15), a.channel & 31);
        text = a.state == 1 ? Short(a.instrument, most) : a.state == 2 ? L"no instrument" : a.state == 3 ? L"port is off in FL" : L"not heard yet";
        text = track + text + L"  |  ";
    }
    return text + L"FL: " + (a.selected.empty() ? L"nothing selected" : Short(a.selected, most));
}

static int Place(HMENU bar) {
    for (int i = GetMenuItemCount(bar) - 1; i >= 0; i--)
        if (GetSubMenu(bar, i) == g_menu) return i;
    return -1;
}

static void Put(const std::wstring& text, bool button) {
    HMENU bar = GetMenu(g_main);
    for (int at; (at = Place(bar)) >= 0;) RemoveMenu(bar, at, MF_BYPOSITION);
    RemoveMenu(bar, linkmenu::ID_CATCHER_NOW, MF_BYCOMMAND);
    if (!text.empty()) AppendMenuW(bar, MF_POPUP | MF_STRING, (UINT_PTR)g_menu, text.c_str());
    if (button) AppendMenuW(bar, MF_STRING, linkmenu::ID_CATCHER_NOW, L"[Select catcher]");
    g_shown = text;
    g_button = button;
    DrawMenuBar(g_main);
}

static bool There(HMENU bar) {                         // both, as they were put
    int n = GetMenuItemCount(bar);
    return (g_shown.empty() || Place(bar) >= 0) && (!g_button || GetMenuItemID(bar, n - 1) == linkmenu::ID_CATCHER_NOW);
}

static bool Fits() {                                   // Windows puts what is too much into a second line
    RECT first, ours;
    HMENU bar = GetMenu(g_main);
    return (g_shown.empty() && !g_button) || !GetMenuItemRect(g_main, bar, 0, &first) ||
           !GetMenuItemRect(g_main, bar, GetMenuItemCount(bar) - 1, &ours) || ours.top <= first.top + 2;
}

static void Refresh() {                                // every 200 ms, and when an answer comes
    static int width = 0, items = 0;
    if (!g_menu || !g_main) return;
    Ask(false);
    if (!GetMenu(g_main) || IsIconic(g_main) || !IsWindowVisible(g_main) || connect::MenuIsOpen()) return;
    HMENU bar = GetMenu(g_main);
    std::wstring wanted = g_set.showPlaying ? Text(28) : L"";
    RECT r;
    GetWindowRect(g_main, &r);
    int others = connect::g_shown * 2 + connect::g_short + loopstatus::BarRoom() * 16;
    if (r.right - r.left != width || others != items || wanted.size() < g_wanted.size()) g_smaller = 0;   // more room
    else if (wanted == g_wanted && There(bar) && Fits()) return;
    width = r.right - r.left;
    items = others;
    g_wanted = wanted;
    for (;; g_smaller++) {
        std::wstring text = wanted.empty() || g_smaller > 1 ? L"" : g_smaller ? Text(10) : wanted;
        bool button = !wanted.empty() && g_smaller < 3;
        if (text != g_shown || button != g_button || !There(bar)) Put(text, button);
        if ((g_shown.empty() && !g_button) || Fits()) return;
    }
}

static void Start() {
    InitializeCriticalSection(&g_lock);
    g_menu = CreatePopupMenu();
}

static void Fill() {
    while (DeleteMenu(g_menu, 0, MF_BYPOSITION)) {}
    AppendMenuW(g_menu, MF_STRING | MF_CHECKED, linkmenu::ID_PLAYING, linkmenu::kPlaying);
}
}  // namespace playing
