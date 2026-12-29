// Does loopMIDI work? Domino can't tell: without the ports it is silent, and no function fails. This looks every two
// seconds whether the ports are there, and every 30 seconds whether they let something through (loopMIDI can mute a port,
// also by itself when too much comes at once). It shows that in two places:
//   * a line on our page in the Preferences, above the version: a green, grey or red dot and what to do
//   * the menu bar: a red dot, only when something is wrong. A click on it opens the page.
//
// Ports that don't come from loopMIDI are left alone: with other ports set in Domino, or ports of the same names made by
// something else (another program, or Windows' own loopback), there is never a red dot.
//
// All of it is in this file. To take it out, delete it and the lines with "loopstatus" in domino_link.cpp, controller.h,
// connect.h, instrument.h and prefs_page.h. The loopMIDI buttons on the page are loopmidi.h and don't need this.
#pragma once

namespace loopstatus {
enum State { UNKNOWN, WORKS, NOT_USED, NOT_INSTALLED, NOT_RUNNING, NO_PORTS, RESTART, BLOCKED };
static const COLORREF kGrey = RGB(140, 140, 140), kGreen = RGB(38, 178, 74), kRed = RGB(224, 52, 52);
static wchar_t g_blocked[80] = L"";                    // "Port SysEx is blocked. ..."
static const struct { COLORREF color; const wchar_t *bar, *page; } kStates[] = {   // by State; bar "" = no entry
    {kGrey, L"", L"Looking for loopMIDI..."},
    {kGreen, L"", L"loopMIDI is running."},
    {kGrey, L"", L"Domino doesn't use loopMIDI."},
    {kRed, L"loopMIDI is missing", L"loopMIDI wasn't found. Click Download, then Set up."},
    {kRed, L"loopMIDI isn't running", L"loopMIDI isn't running. Start it, then restart Domino."},
    {kRed, L"loopMIDI ports are missing", L"loopMIDI's ports are missing. Click Set up."},
    {kRed, L"Restart Domino for loopMIDI", L"loopMIDI was started after Domino. Restart Domino."},
    {kRed, L"loopMIDI port is blocked", g_blocked}};
static volatile LONG g_state = UNKNOWN, g_opened = 0;
struct Output { HMIDIOUT h; std::string name; };
struct Input { HMIDIIN h; std::string name; };
static std::vector<Output> g_outputs;                  // the ports Domino plays into, with g_portsLock
static std::vector<Input> g_inputs;                    // and those it listens to

static void Opened(HMIDIOUT h, UINT device) {          // Domino has opened a port
    MIDIOUTCAPSA caps;
    g_opened = 1;
    if (midiOutGetDevCapsA(device, &caps, sizeof caps) != MMSYSERR_NOERROR) return;
    EnterCriticalSection(&g_portsLock);
    g_outputs.push_back({h, caps.szPname});
    LeaveCriticalSection(&g_portsLock);
}
static void Closed(HMIDIOUT h) {
    EnterCriticalSection(&g_portsLock);
    for (size_t i = g_outputs.size(); i-- > 0;)
        if (g_outputs[i].h == h) g_outputs.erase(g_outputs.begin() + i);
    LeaveCriticalSection(&g_portsLock);
}

static void Listens(HMIDIIN h, const std::string& name) {
    EnterCriticalSection(&g_portsLock);
    g_inputs.push_back({h, name});
    LeaveCriticalSection(&g_portsLock);
}
static void ListensNoMore(HMIDIIN h) {
    EnterCriticalSection(&g_portsLock);
    for (size_t i = g_inputs.size(); i-- > 0;)
        if (g_inputs[i].h == h) g_inputs.erase(g_inputs.begin() + i);
    LeaveCriticalSection(&g_portsLock);
}

// ------------------------------------------------------------------------------------------ looking --
static bool In(const loop::Names& all, const std::string& name) { return std::find(all.begin(), all.end(), name) != all.end(); }

static loop::Names Used() {                            // the ports that are set in Domino and have the names of loopMIDI's
    char file[MAX_PATH], device[128], section[] = "PortA";
    loop::Names all = loop::Ports(), used;
    strcpy_s(file, g_syncIni);
    char* slash = strrchr(file, '\\');
    if (!slash) return used;
    strcpy_s(slash + 1, MAX_PATH - (slash + 1 - file), "MidiOut.ini");
    for (; section[4] <= 'P'; section[4]++) {
        GetPrivateProfileStringA(section, "DevName", "", device, sizeof device, file);
        if (In(all, device)) used.push_back(device);
    }
    GetPrivateProfileStringA("MTCMaster", "MidiDeviceName", "", device, sizeof device, g_syncIni);
    if (!used.empty() && In(all, device) && GetPrivateProfileIntA("MTCMaster", "Enable", 0, g_syncIni)) used.push_back(device);
    return used;
}

static State Look() {
    static loop::Names seen;                           // ports that loopMIDI has had since Domino started
    static int gone = 0;                               // how many looks in a row a port wasn't there
    static bool lost = false;                          // Domino had to do without one. An open port stays dead until Domino opens it again
    loop::Names present = loop::Present(), used = Used();
    for (auto& p : present)
        if (!In(seen, p)) seen.push_back(p);
    bool any = false, all = true;
    for (auto& p : used) {
        if (!In(present, p) && !In(seen, p) && loop::Find(p, false) >= 0) continue;   // there, but not from loopMIDI
        any = true;
        all = all && In(present, p);
    }
    if (!any) return gone = 0, NOT_USED;
    if (all) {
        gone = 0;
        if (g_opened) lost = false;
        return lost ? RESTART : WORKS;
    }
    g_opened = 0;
    if (++gone < 2) return (State)g_state;             // Windows can be busy with its devices
    lost = true;
    return loop::IsRunning() ? NO_PORTS : loop::FindExe().empty() ? NOT_INSTALLED : NOT_RUNNING;
}

// ---------------------------------------------------------------------------------- blocked ports --
// Active sensing (FE) goes into each port that Domino has open and has to come out again. It means nothing to FL Studio.
// Never while Domino plays. A port counts as blocked when nothing came out in two rounds.
static const UINT kPing = WM_APP + 0x3D6;
#ifdef DOMINO_LINK_TEST_LOOP
static const DWORD kEvery = 3000;
#else
static const DWORD kEvery = 30000;
#endif
static HANDLE g_echo = nullptr, g_pinged = nullptr;
static HMIDIIN volatile g_listen = nullptr;            // Domino's own input, if the answer comes to its window

static void CALLBACK Echo(HMIDIIN, UINT msg, DWORD_PTR, DWORD_PTR data, DWORD_PTR) {
    if (msg == MIM_DATA && (data & 0xFF) == 0xFE) SetEvent(g_echo);
}
static void Message(const MSG* m) {                    // Domino's message loop has got one
    if (m->message == kPing && m->hwnd == g_main) SetEvent(g_pinged);
    if (m->message == MM_MIM_DATA && (m->lParam & 0xFF) == 0xFE && g_listen && (HMIDIIN)m->wParam == g_listen) SetEvent(g_echo);
}
static bool Playing() {
    BYTE* self = g_dom.self ? (BYTE*)*g_dom.self : nullptr;
    return !self || self[g_dom.offPlaying];
}

enum Answer { COMES, NOTHING, NOT_KNOWN };
static Answer Ask(const std::string& name, bool log) {
    int device = loop::Find(name, true);
    HMIDIIN in = nullptr;
    if (device < 0) return NOT_KNOWN;
    ResetEvent(g_echo);
    ResetEvent(g_pinged);
    MMRESULT r = midiInOpen(&in, device, (DWORD_PTR)Echo, 0, CALLBACK_FUNCTION);
    if (r != MMSYSERR_NOERROR && r != MMSYSERR_ALLOCATED) return NOT_KNOWN;
    if (!in) {                                         // Domino listens there itself (SysEx)
        EnterCriticalSection(&g_portsLock);
        for (auto& i : g_inputs)
            if (i.name == name) g_listen = i.h;
        LeaveCriticalSection(&g_portsLock);
        if (!g_listen) return NOT_KNOWN;
    }
    if (in) midiInStart(in);
    bool sent = false;
    EnterCriticalSection(&g_portsLock);                // Domino can't close it meanwhile
    for (auto& o : g_outputs)
        if (o.name == name && !sent && !Playing()) sent = g_realShortMsg(o.h, 0xFE) == MMSYSERR_NOERROR;
    LeaveCriticalSection(&g_portsLock);
    bool back = sent && WaitForSingleObject(g_echo, 300) == WAIT_OBJECT_0;
    if (sent && !back && !in)                          // a menu or window can keep Domino from its messages
        sent = PostMessageA(g_main, kPing, 0, 0) && WaitForSingleObject(g_pinged, 500) == WAIT_OBJECT_0;
    g_listen = nullptr;
    if (in) midiInReset(in), midiInClose(in);
    if (sent && !back && log) Log("loopMIDI: nothing comes out of %s (%s input)", name.c_str(), in ? "own" : "Domino's");
    return back ? COMES : sent ? NOTHING : NOT_KNOWN;
}

static bool SomeBlocked() {                            // asks when it is time to, else what it was
    static loop::Names blocked, silent;                // silent: in the last round
    static ULONGLONG next = 0;
#ifndef DOMINO_LINK_TEST                               // there nothing goes into the real ports
    if (GetTickCount64() < next || Playing()) return !blocked.empty();
    loop::Names names, present = loop::Present();
    EnterCriticalSection(&g_portsLock);
    for (auto& o : g_outputs)
        if (In(present, o.name) && !In(names, o.name)) names.push_back(o.name);
    LeaveCriticalSection(&g_portsLock);
    loop::Names now, quiet;
    for (auto& n : names) {
        Answer a = Ask(n, !In(blocked, n));
        if (a == NOTHING) quiet.push_back(n);
        if (a == NOTHING ? In(silent, n) || In(blocked, n) : a == NOT_KNOWN && In(blocked, n)) now.push_back(n);
    }
    if (now != blocked) Log("loopMIDI: blocked: %s", now.empty() ? "none" : loop::Join(now).c_str());
    blocked = now;
    silent = quiet;
    if (blocked.size() == 1) swprintf_s(g_blocked, L"Port %hs is blocked. Restart loopMIDI, then Domino.", blocked[0].c_str());
    else if (!blocked.empty()) swprintf_s(g_blocked, L"%d ports are blocked. Restart loopMIDI, then Domino.", (int)blocked.size());
    next = GetTickCount64() + (names.empty() || !silent.empty() || !blocked.empty() ? 1000 : kEvery);
#endif
    return !blocked.empty();
}

static DWORD WINAPI Watch(LPVOID) {                    // not on Domino's own thread, so nothing ever waits for it
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;; Sleep(2000)) {
        State s = Look();
        if (s == WORKS && SomeBlocked()) s = BLOCKED;
        if (s != g_state) Log("loopMIDI: state %d", (int)s), g_state = s;
    }
}

static void Start() {
    g_echo = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_pinged = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (HANDLE t = CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr)) CloseHandle(t);
}

// ------------------------------------------------------------------------------------------ the page --
enum { ID_DOT = 0x7D60, ID_TEXT };

static void AddLine(int y) {
    AddControl(L"STATIC", L"", SS_OWNERDRAW, 2, y, 8, 10, ID_DOT);
    AddControl(L"STATIC", L"", SS_CENTERIMAGE, 12, y, 243, 10, ID_TEXT);
}

static void RefreshLine(HWND page) {
    static LONG shown = -1;
    wchar_t now[100] = L"";
    LONG s = g_state;
    GetDlgItemTextW(page, ID_TEXT, now, _countof(now));
    if (s == shown && !wcscmp(now, kStates[s].page)) return;
    shown = s;
    SetDlgItemTextW(page, ID_TEXT, kStates[s].page);
    InvalidateRect(GetDlgItem(page, ID_DOT), nullptr, FALSE);
}

static bool DrawLineDot(DRAWITEMSTRUCT* d) {
    if (d->CtlID != ID_DOT) return false;
    int w = d->rcItem.right, h = d->rcItem.bottom, size = (min(w, h) * 3 / 4) | 1, left = (w - size) / 2, top = (h - size) / 2;
    COLORREF c = kStates[g_state].color, back = GetSysColor(COLOR_BTNFACE);
    DWORD done = ThemePanel(&back) ? 0xFE000000 : 0;   // kDone: a theme doesn't recolour it
    std::vector<DWORD> dots((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            bool in = x >= left && x < left + size && y >= top && y < top + size;
            int part = in ? DotPart(size, x - left, y - top) : 0;
            auto mix = [&](int a, int b) { return (DWORD)(a + (b - a) * part / 255); };
            dots[(size_t)y * w + x] = mix(GetRValue(back), GetRValue(c)) << 16 | mix(GetGValue(back), GetGValue(c)) << 8 | mix(GetBValue(back), GetBValue(c)) | done;
        }
    BITMAPINFO bi = {};
    bi.bmiHeader = {sizeof bi.bmiHeader, w, -h, 1, 32};
    SetDIBitsToDevice(d->hDC, 0, 0, w, h, 0, 0, 0, h, dots.data(), &bi, DIB_RGB_COLORS);
    return true;
}

// -------------------------------------------------------------------------------------- the menu bar --
static std::wstring g_shown;                           // the entry's text, "" = no entry
static int g_mode = 0;
static const wchar_t* BarEntry() { return g_shown.c_str(); }
static int BarRoom() { return (int)g_shown.size(); }   // changes when the entry does

static int Place(HMENU bar) {
    for (int i = GetMenuItemCount(bar) - 1; i >= 0; i--)
        if (GetMenuItemID(bar, i) == linkmenu::ID_LOOP) return i;
    return -1;
}

static void Put(const std::wstring& text) {            // right of Domino+ and of Domino Live's dot
    static HBITMAP picture = nullptr;
    HMENU bar = GetMenu(g_main);
    RemoveMenu(bar, linkmenu::ID_LOOP, MF_BYCOMMAND);
    g_shown = text;
    if (!text.empty()) {
        if (!picture) picture = connect::DotPicture(kRed);
        MENUITEMINFOW i = {sizeof i, MIIM_STRING | MIIM_ID | MIIM_DATA | MIIM_BITMAP};
        i.dwTypeData = (LPWSTR)text.c_str();
        i.wID = linkmenu::ID_LOOP;
        i.dwItemData = kDotMark | kRed;
        i.hbmpItem = picture;
        if (g_mode == 1) i.fMask ^= MIIM_BITMAP | MIIM_FTYPE, i.fType = MFT_OWNERDRAW;
        int at = connect::DotPlace(bar);
        InsertMenuItemW(bar, connect::g_shown < 0 ? at : at + 1, TRUE, &i);
    }
    DrawMenuBar(g_main);
}

static void Refresh() {                                // every 200 ms
    static std::wstring wanted;
    static int width = 0, others = 0;
    if (!g_main || !GetMenu(g_main) || IsIconic(g_main) || !IsWindowVisible(g_main) || connect::MenuIsOpen()) return;
    std::wstring text = kStates[g_state].bar;
    if (text.empty() && g_shown.empty()) {
        wanted.clear();
        return;
    }
    HMENU bar = GetMenu(g_main);
    int mode = connect::BarMode(), now = connect::g_shown * 2 + connect::g_short;
    RECT r, first, ours;
    GetWindowRect(g_main, &r);
    if (text == wanted && mode == g_mode && r.right - r.left == width && now == others && Place(bar) >= 0) return;
    wanted = text;
    g_mode = mode;
    width = r.right - r.left;
    others = now;
    Put(text);
    if (!text.empty() && GetMenuItemRect(g_main, bar, 0, &first) && GetMenuItemRect(g_main, bar, Place(bar), &ours) && ours.top > first.top + 2)
        Put(L" ");                                     // only the dot: the window is too narrow
}
}  // namespace loopstatus
