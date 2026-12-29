// The entry on the right of Domino's menu bar: which instrument in FL Studio plays the selected track, and which channel is
// selected in FL. The FL script writes the names into shared memory (class Names there), one part for each MIDI port.
// The selected track comes from the track list in Domino's toolbar: "A10 Drums", or "Conductor".
#pragma once

namespace playing {
static const int kPart = 2048, kText = 64;             // of each port: LONG lock, LONG beat, the selected channel, 16 instruments
static BYTE* g_names = nullptr;
static HMENU g_menu = nullptr;
static std::wstring g_shown, g_wanted;                 // the entry's text, "" = no entry; what it was chosen for
static int g_smaller = 0;                              // 1 = shorter names, 2 = no entry: the window is too narrow

static bool Open() {
    static ULONGLONG tried = 0;
    if (g_names || GetTickCount64() - tried < 1000) return g_names != nullptr;
    tried = GetTickCount64();
    wchar_t name[80] = L"Local\\DominoLinkNames1";
#ifdef DOMINO_LINK_TEST
    GetEnvironmentVariableW(L"DOMINO_LINK_NAMES", name, 80);
#endif
    if (HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, name)) {
        g_names = (BYTE*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 16 * kPart);
        CloseHandle(m);
    }
    return g_names != nullptr;
}

static bool Alive(int port) {                          // the script writes at least every half second
    static LONG beats[16];
    static ULONGLONG since[16];
    LONG beat = ((volatile LONG*)(g_names + port * kPart))[1];
    ULONGLONG now = GetTickCount64();
    if (beat != beats[port]) beats[port] = beat, since[port] = now;
    return beat && since[port] && now - since[port] < 5000;
}

static std::wstring Name(int port, int n, char* kind) {   // n: 0 = the selected channel, 1..16 = the MIDI channel's instrument
    BYTE* part = g_names + port * kPart;
    char t[kText + 1] = "";
    for (int i = 0; i < 1000; i++) {
        LONG lock = *(volatile LONG*)part;
        MemoryBarrier();
        memcpy(t, part + 8 + n * kText, kText);
        MemoryBarrier();
        if (!(lock & 1) && *(volatile LONG*)part == lock) break;
        YieldProcessor();
    }
    *kind = t[0];
    wchar_t w[kText + 1] = L"";
    if (t[0]) MultiByteToWideChar(CP_UTF8, 0, t + 1, -1, w, kText);
    return w;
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
    *port = t[0] - 'A';
    *channel = n;
    return t[0] >= 'A' && t[0] <= 'P' && n >= 1 && n <= 16 && (!t[i] || t[i] == ' ');
}

static std::wstring Short(std::wstring t, size_t most) {
    if (t.size() > most) t = t.substr(0, most - 1) + L"\u2026";
    for (size_t i = 0; (i = t.find(L'&', i)) != std::wstring::npos; i += 2) t.insert(i, L"&");
    return t;
}

static std::wstring Text(size_t most) {                // "" = FL's script isn't there
    int port = 0, channel = 0, any = -1;
    char kind;
    if (!Open()) return L"";
    for (int i = 15; i >= 0; i--)
        if (Alive(i)) any = i;
    if (any < 0) return L"";
    std::wstring text;
    if (Track(&port, &channel)) {
        wchar_t track[8];
        swprintf_s(track, L"%c%d: ", L'A' + port, channel);
        if (!Alive(port)) text = L"port is off in FL";
        else text = Short(Name(port, channel, &kind), most), text = kind == '=' ? text : kind == '-' ? L"no instrument" : L"not heard yet";
        text = track + text + L"  |  ";
    }
    std::wstring selected = Short(Name(any, 0, &kind), most);
    return text + L"FL: " + (kind == '=' ? selected : L"nothing selected");
}

static int Place(HMENU bar) {
    for (int i = GetMenuItemCount(bar) - 1; i >= 0; i--)
        if (GetSubMenu(bar, i) == g_menu) return i;
    return -1;
}

static void Put(const std::wstring& text) {
    HMENU bar = GetMenu(g_main);
    int at = Place(bar);
    if (at >= 0) RemoveMenu(bar, at, MF_BYPOSITION);
    if (!text.empty()) AppendMenuW(bar, MF_POPUP | MF_STRING, (UINT_PTR)g_menu, text.c_str());
    g_shown = text;
    DrawMenuBar(g_main);
}

static bool Fits() {                                   // Windows puts what is too much into a second line
    RECT first, ours;
    HMENU bar = GetMenu(g_main);
    int at = Place(bar);
    return at < 0 || !GetMenuItemRect(g_main, bar, 0, &first) || !GetMenuItemRect(g_main, bar, at, &ours) || ours.top <= first.top + 2;
}

static void Refresh() {                                // every 200 ms
    static int width = 0, items = 0;
    if (!g_menu || !g_main || !GetMenu(g_main) || IsIconic(g_main) || !IsWindowVisible(g_main) || connect::MenuIsOpen()) return;
    HMENU bar = GetMenu(g_main);
    std::wstring wanted = g_set.showPlaying ? Text(28) : L"";
    RECT r;
    GetWindowRect(g_main, &r);
    int others = connect::g_shown * 2 + connect::g_short;
    if (r.right - r.left != width || others != items || wanted.size() < g_wanted.size()) g_smaller = 0;   // more room
    else if (wanted == g_wanted && (g_shown.empty() || Place(bar) >= 0) && Fits()) return;
    width = r.right - r.left;
    items = others;
    g_wanted = wanted;
    for (;; g_smaller++) {
        std::wstring text = wanted.empty() || g_smaller > 1 ? L"" : g_smaller ? Text(10) : wanted;
        if (text != g_shown || (!text.empty() && Place(bar) < 0)) Put(text);
        if (g_shown.empty() || Fits()) return;
    }
}

static void Fill() {
    while (DeleteMenu(g_menu, 0, MF_BYPOSITION)) {}
    AppendMenuW(g_menu, MF_STRING | MF_CHECKED, linkmenu::ID_PLAYING, linkmenu::kPlaying);
}
}  // namespace playing
