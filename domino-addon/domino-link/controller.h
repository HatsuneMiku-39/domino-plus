// The "MIDI Controller" menu in Domino's menu bar: gives a MIDI controller to Domino or back to FL Studio
// while both run. Part of addon.cpp.
//
// Windows lets only one program at a time have a MIDI input, and FL Studio takes all that are enabled in its
// settings when it starts.
//   * FL Studio lets go of an input when its Enable switch (Options > MIDI settings) goes off. That window
//     always exists, mostly hidden, so the add-on can press the switch from here. Once Domino has the input,
//     it presses the switch again: FL Studio can't open the input now and says so (the add-on closes that
//     message and the settings window behind it), but the input stays enabled in its settings, for the next
//     time it runs without Domino.
//   * Domino opens and closes its inputs in the function that loads and saves its MIDI-IN settings. The
//     Preferences call it to save, the start of Domino to load. The add-on finds it by its code.
//   * An input that Domino has let go of stays chosen in its Preferences: Domino gets a stand-in for it.
#pragma once
#include <map>
#include <set>
#include <string>

static HWND g_main = nullptr;   // Domino's main window
typedef std::vector<std::string> Names;

// --------------------------------------------------------------------------------- MIDI inputs --
static std::string InputName(UINT dev) {
    MIDIINCAPSA c = {};
    return midiInGetDevCapsA(dev, &c, sizeof c) ? "" : c.szPname;
}

static bool IsLinkPort(const std::string& n) {   // Domino Link's own ports: "1", "2"... and "SysEx"
    return n == "SysEx" || n.find_first_not_of("0123456789") == std::string::npos;
}

static int InputIndex(const std::string& name) {
    for (UINT i = 0, n = midiInGetNumDevs(); i < n; i++)
        if (InputName(i) == name) return (int)i;
    return -1;
}

static bool IsFree(const std::string& name) {
    int i = InputIndex(name);
    HMIDIIN h;
    if (i < 0 || midiInOpen(&h, i, 0, 0, CALLBACK_NULL)) return false;
    midiInClose(h);
    return true;
}

// A controller can have several inputs. Windows calls them "Name", "MIDIIN2 (Name)", "MIDIIN3 (Name)"...,
// cut off after 31 characters.
static bool IsExtraInput(const std::string& n) { return !n.compare(0, 6, "MIDIIN") && n.find(" (") != std::string::npos; }

static std::string ControllerOf(const std::string& input) {
    if (!IsExtraInput(input)) return input;
    std::string n = input.substr(input.find(" (") + 2);
    if (!n.empty() && n.back() == ')') n.pop_back();
    return n;
}

static bool SameController(const std::string& a, const std::string& b) {
    std::string x = ControllerOf(a), y = ControllerOf(b);
    size_t n = min(x.size(), y.size());
    return x == y || (n >= 20 && !x.compare(0, n, y, 0, n));
}

static Names Inputs(const std::string& controller = "") {   // all connected ones, or those of one controller
    Names main, extra;
    for (UINT i = 0, n = midiInGetNumDevs(); i < n; i++) {
        std::string s = InputName(i);
        if (s.empty() || IsLinkPort(s) || (!controller.empty() && !SameController(s, controller))) continue;
        (IsExtraInput(s) ? extra : main).push_back(s);
    }
    main.insert(main.end(), extra.begin(), extra.end());
    return main;
}

static Names Controllers() {
    Names all;
    for (auto& s : Inputs()) {
        bool known = false;
        for (auto& c : all) known = known || SameController(c, s);
        if (!known) all.push_back(ControllerOf(s));
    }
    return all;
}

// Waits without blocking FL Studio, which may be waiting for Domino's window while that is in its plugin.
template <class F> static bool WaitFor(DWORD ms, DWORD step, F done) {
    for (ULONGLONG end = GetTickCount64() + ms; !done();) {
        if (GetTickCount64() >= end) return false;
        ULONGLONG next = GetTickCount64() + step;
        for (ULONGLONG t = GetTickCount64(); t < next; t = GetTickCount64()) {
            MSG m;
            MsgWaitForMultipleObjects(0, nullptr, FALSE, (DWORD)(next - t), QS_SENDMESSAGE);
            PeekMessageA(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);   // answers sent messages
        }
    }
    return true;
}

// ------------------------------------------------------------------------------- FL Studio's side --
struct FlStudio {
    DWORD pid = 0;
    HWND main = nullptr, settings = nullptr, panel = nullptr, grid = nullptr;   // the panel "Input" and its list
};
struct FlSearch { const wchar_t *cls, *text; DWORD pid; std::vector<HWND> found; };

static BOOL CALLBACK FlMatch(HWND w, LPARAM lp) {
    FlSearch* s = (FlSearch*)lp;
    wchar_t t[64] = L"";
    DWORD pid;
    GetWindowThreadProcessId(w, &pid);
    if ((s->pid && pid != s->pid) || !GetClassNameW(w, t, 64) || wcscmp(t, s->cls)) return TRUE;
    if (s->text && (InternalGetWindowText(w, t, 64), wcscmp(t, s->text))) return TRUE;
    s->found.push_back(w);
    return TRUE;
}

static std::vector<HWND> FlWindows(HWND parent, const wchar_t* cls, const wchar_t* text = nullptr, DWORD pid = 0) {
    FlSearch s = {cls, text, pid};
    if (parent) EnumChildWindows(parent, FlMatch, (LPARAM)&s);
    else EnumWindows(FlMatch, (LPARAM)&s);
    return s.found;
}

static std::vector<FlStudio> FindFlStudio(DWORD pid = 0) {
    std::vector<FlStudio> all;
    for (HWND w : FlWindows(nullptr, L"TFruityLoopsMainForm", nullptr, pid)) {
        FlStudio f;
        f.main = w;
        GetWindowThreadProcessId(w, &f.pid);
        for (HWND form : FlWindows(nullptr, L"TMIDIForm", nullptr, f.pid))
            for (HWND panel : FlWindows(form, L"TVectorPanel", L"Input"))
                for (HWND grid : FlWindows(panel, L"TQuickStringGrid")) f.settings = form, f.panel = panel, f.grid = grid;
        all.push_back(f);
    }
    return all;
}

static bool Tell(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    DWORD_PTR r;
    return SendMessageTimeoutW(w, msg, wp, lp, SMTO_ABORTIFHUNG, 2000, &r) != 0;
}

// Its list has the inputs in Windows' order.
static bool FlSelect(const FlStudio& f, const std::string& input) {
    int row = InputIndex(input);
    if (!f.grid || row < 0) return false;
    bool ok = Tell(f.grid, WM_KEYDOWN, VK_HOME, 0x1470001) && Tell(f.grid, WM_KEYUP, VK_HOME, 0xC1470001);
    while (ok && row--) ok = Tell(f.grid, WM_KEYDOWN, VK_DOWN, 0x1500001) && Tell(f.grid, WM_KEYUP, VK_DOWN, 0xC1500001);
    return ok;
}

static void FlPressEnable(const FlStudio& f) {   // the switch is drawn below the list, at its left
    typedef HANDLE(WINAPI * SetDpiFn)(HANDLE);
    static auto setDpi = (SetDpiFn)GetProcAddress(GetModuleHandleA("user32.dll"), "SetThreadDpiAwarenessContext");
    HANDLE before = setDpi ? setDpi((HANDLE)-4) : nullptr;   // real pixels, whatever scaling Domino runs with
    RECT p, g;
    GetWindowRect(f.panel, &p);
    GetWindowRect(f.grid, &g);
    if (before) setDpi(before);
    double scale = (p.right - p.left) / 608.0;
    LPARAM at = MAKELPARAM((int)(22 * scale), (int)(g.bottom - p.top + 17 * scale));
    PostMessageW(f.panel, WM_LBUTTONDOWN, MK_LBUTTON, at);   // not sent: a message box would hold that up
    PostMessageW(f.panel, WM_LBUTTONUP, 0, at);
}

static void FlShow(HWND w, bool on) {   // transparent, so that nothing flashes while the add-on closes it
    LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    SetWindowLongPtrW(w, GWL_EXSTYLE, on ? ex & ~(LONG_PTR)WS_EX_LAYERED : ex | WS_EX_LAYERED);
    if (!on) SetLayeredWindowAttributes(w, 0, 0, LWA_ALPHA);
}

static bool FlCloseMessage(const FlStudio& f, DWORD ms) {   // "can't open the input", if it comes within ms
    HWND box = nullptr;
    auto shown = [&] {
        for (HWND w : FlWindows(nullptr, L"TMsgForm", nullptr, f.pid))
            if (IsWindowVisible(w)) box = w;
        return box != nullptr;
    };
    if (!WaitFor(ms, 2, shown)) return false;
    FlShow(box, false);
    bool closed = WaitFor(3000, 20, [&] {   // it misses a WM_CLOSE that comes before it is ready
        if (!IsWindow(box) || !IsWindowVisible(box)) return true;
        PostMessageW(box, WM_CLOSE, 0, 0);
        return false;
    });
    if (IsWindow(box)) FlShow(box, true);
    return closed;
}

static bool FlReady(const FlStudio& f) { return IsWindowEnabled(f.main) && !IsHungAppWindow(f.main); }

static void FlCloseMessages(const FlStudio& f, int expected, DWORD after) {   // and any others that follow
    for (int n = 0; n < 40 && FlCloseMessage(f, n < expected ? 1500 : after);) n++;
    WaitFor(500, 10, [&] { return FlReady(f); });
}

// While the add-on works in FL Studio's MIDI settings. FL Studio shows that window along with its messages.
struct FlSession {
    const FlStudio& f;
    bool shown;
    explicit FlSession(const FlStudio& fl) : f(fl), shown(fl.settings && IsWindowVisible(fl.settings)) {
        if (f.settings && !shown) FlShow(f.settings, false);
    }
    ~FlSession() {
        if (!f.settings || shown) return;
        if (IsWindowVisible(f.settings)) {
            PostMessageW(f.settings, WM_CLOSE, 0, 0);
            FlCloseMessages(f, 0, 200);   // it tries its inputs again then
        }
        FlShow(f.settings, true);
    }
    FlSession(const FlSession&) = delete;
};

// Presses the switch of an input and closes what FL Studio says about any inputs it can't open.
template <class F> static bool FlSwitch(const FlStudio& f, const std::string& input, DWORD ms, F done) {
    if (!FlSelect(f, input)) return false;
    FlPressEnable(f);
    for (ULONGLONG end = GetTickCount64() + ms;;) {
        FlCloseMessages(f, 0, 40);
        if (done()) return true;
        if (GetTickCount64() >= end) return false;
    }
}

enum FlAnswer { FL_DONE, FL_NOT_RUNNING, FL_NOT_READY, FL_REFUSED };

static FlAnswer FlLetGo(const std::string& input, DWORD* pid) {
    auto all = FindFlStudio();
    FlAnswer answer = all.empty() ? FL_NOT_RUNNING : FL_REFUSED;
    for (auto& f : all) {
        if (!FlReady(f)) {
            answer = FL_NOT_READY;
            continue;
        }
        FlSession session(f);
        *pid = f.pid;
        if (FlSwitch(f, input, 1000, [&] { return IsFree(input); })) return FL_DONE;
        FlSwitch(f, input, 200, [] { return false; });   // it isn't the one that has the input: put its switch back
    }
    return answer;
}

// After FlLetGo, once Domino has the inputs. With each switch that goes on, FL Studio tries all its inputs
// again, so there is one more message each time. A message left open would swallow the next press.
static void FlKeepEnabled(const std::map<std::string, DWORD>& inputs) {
    std::set<DWORD> pids;
    for (auto& i : inputs) pids.insert(i.second);
    for (DWORD pid : pids)
        for (auto& f : FindFlStudio(pid)) {
            FlSession session(f);
            int pressed = 0;
            for (auto& i : inputs) {
                if (i.second != pid) continue;
                if (FlReady(f) && FlSelect(f, i.first)) {
                    FlPressEnable(f);
                    FlCloseMessages(f, ++pressed, 40);
                } else {
                    Log("MIDI controller: '%s' is now off in the other program's MIDI settings", i.first.c_str());
                }
            }
        }
}

static bool FlTakeBack(const std::string& input, DWORD pid = 0) {   // pid: the one it came from, if that still runs
    auto taken = [&] { return !IsFree(input); };
    if (taken()) return true;   // FL Studio tries all its inputs when one is switched
    auto all = FindFlStudio(pid);
    for (auto& f : all.empty() ? FindFlStudio() : all) {
        if (!FlReady(f)) continue;
        FlSession session(f);
        if (FlSwitch(f, input, 100, taken) || FlSwitch(f, input, 800, taken)) return true;   // off, on
    }
    return false;
}

static bool FlHasEnabled(const std::string& input) {   // in the settings of the newest FL Studio that knows it
    HKEY k;
    int newest = 0;
    bool on = false;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Image-Line", 0, KEY_READ, &k)) return false;
    char sub[128];
    for (DWORD i = 0, n = sizeof sub; !RegEnumKeyExA(k, i, sub, &n, nullptr, nullptr, nullptr, nullptr); i++, n = sizeof sub) {
        int version = 0;
        char v[8] = "";
        DWORD size = sizeof v;
        if (sscanf_s(sub, "FL Studio %d", &version) != 1 || version <= newest) continue;
        std::string path = std::string(sub) + "\\Devices\\MIDI input\\" + input;
        if (RegGetValueA(k, path.c_str(), "Enabled", RRF_RT_REG_SZ, nullptr, v, &size)) continue;
        newest = version;
        on = atoi(v) != 0;
    }
    RegCloseKey(k);
    return on;
}

// ---------------------------------------------------------------------------------- Domino's side --
//   LoadOrSave(song, save): ... lea rdx,"MidiIn.ini" ... for each of the 4 ports: DevName from/to the file, open it
//   OK in the Preferences:  ... mov r15,[song] ... mov dl,1 / mov rcx,r15 / call LoadOrSave
typedef void (*MidiInSettingsFn)(void* song, bool save);
static MidiInSettingsFn g_midiInSettings = nullptr;
static void** g_song = nullptr;                          // where Domino keeps the pointer to its song object
static char g_midiInIni[MAX_PATH] = "";                  // as Domino names it when it reads it
static const char* const kPortKeys[4] = {"General", "PortB", "PortC", "PortD"};   // sections in it

struct OpenInput { HMIDIIN h; std::string name; };
static std::vector<OpenInput> g_open;                    // the controllers' inputs that Domino has open
static std::set<std::string> g_letGo;                    // what it was told to leave to others
static std::map<std::string, DWORD> g_fromFl;            // what it got from FL Studio, and from which process
static bool g_onlyStandIns = false, g_noNames = false;
static char g_standIns[256];                             // their addresses are the stand-ins' handles
static const UINT kRefreshTitle = WM_APP + 0x3D1, kUseKeyboard = WM_APP + 0x3D3;

static bool IsStandIn(HMIDIIN h) { return (char*)h >= g_standIns && (char*)h < g_standIns + sizeof g_standIns; }

static bool DominoHas(const std::string& input) {
    for (auto& o : g_open)
        if (o.name == input) return true;
    return false;
}

static MMRESULT WINAPI HookMidiInOpen(LPHMIDIIN out, UINT dev, DWORD_PTR cb, DWORD_PTR inst, DWORD flags) {
    std::string name = InputName(dev);
    if (g_onlyStandIns || g_letGo.count(name)) {
        static UINT next = 0;
        *out = (HMIDIIN)&g_standIns[next++ % sizeof g_standIns];
        return MMSYSERR_NOERROR;
    }
    MMRESULT r = midiInOpen(out, dev, cb, inst, flags);
    if (!r) loopstatus::Listens(*out, name);
    if (!r && !IsLinkPort(name)) g_open.push_back({*out, name});   // "SysEx" is for the sync, not a controller
    if (g_main) PostMessageA(g_main, kRefreshTitle, 0, 0);
    return r;
}

static MMRESULT WINAPI HookMidiInClose(HMIDIIN h) {
    if (IsStandIn(h)) return MMSYSERR_NOERROR;
    loopstatus::ListensNoMore(h);
    MMRESULT r = midiInClose(h);
    for (size_t i = 0; !r && i < g_open.size(); i++)
        if (g_open[i].h == h) g_open.erase(g_open.begin() + i--);
    if (g_main) PostMessageA(g_main, kRefreshTitle, 0, 0);
    return r;
}

static MMRESULT WINAPI HookMidiInStart(HMIDIIN h) { return IsStandIn(h) ? MMSYSERR_NOERROR : midiInStart(h); }
static MMRESULT WINAPI HookMidiInReset(HMIDIIN h) { return IsStandIn(h) ? MMSYSERR_NOERROR : midiInReset(h); }
static MMRESULT WINAPI HookMidiInPrepare(HMIDIIN h, LPMIDIHDR d, UINT n) {
    return IsStandIn(h) ? MMSYSERR_NOERROR : midiInPrepareHeader(h, d, n);
}
static MMRESULT WINAPI HookMidiInUnprepare(HMIDIIN h, LPMIDIHDR d, UINT n) {
    return IsStandIn(h) ? MMSYSERR_NOERROR : midiInUnprepareHeader(h, d, n);
}
static MMRESULT WINAPI HookMidiInAddBuffer(HMIDIIN h, LPMIDIHDR d, UINT n) {
    return IsStandIn(h) ? MMSYSERR_NOERROR : midiInAddBuffer(h, d, n);
}

static DWORD WINAPI HookGetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR out, DWORD size, LPCSTR file) {
    const char* name = file ? strrchr(file, '\\') : nullptr;
    if (name && key && !_stricmp(name, "\\MidiIn.ini") && !_stricmp(key, "DevName")) {
        strcpy_s(g_midiInIni, file);
        if (g_noNames && out && size) return out[0] = 0;
    }
    return GetPrivateProfileStringA(sec, key, def, out, size, file);
}

static bool HookMidiIn(void* (*patch)(const char*, const char*, void*)) {
    const struct { const char *dll, *name; void* to; } all[] = {
        {"WINMM.dll", "midiInOpen", (void*)HookMidiInOpen}, {"WINMM.dll", "midiInClose", (void*)HookMidiInClose},
        {"WINMM.dll", "midiInStart", (void*)HookMidiInStart}, {"WINMM.dll", "midiInReset", (void*)HookMidiInReset},
        {"WINMM.dll", "midiInPrepareHeader", (void*)HookMidiInPrepare},
        {"WINMM.dll", "midiInUnprepareHeader", (void*)HookMidiInUnprepare},
        {"WINMM.dll", "midiInAddBuffer", (void*)HookMidiInAddBuffer},
        {"KERNEL32.dll", "GetPrivateProfileStringA", (void*)HookGetProfileString}};
    bool ok = true;
    for (auto& a : all) ok = patch(a.dll, a.name, a.to) && ok;
    return ok;
}
static bool g_midiInHooked = false;

static void FindMidiInSettings() {
    BYTE *text, *fn = nullptr;
    size_t size;
    if (!g_midiInHooked || !FindSection((BYTE*)GetModuleHandleA(nullptr), ".text", &text, &size)) {
        Log("MIDI controller menu off: Domino's MIDI-IN calls not found");
        return;
    }
    for (BYTE* p = text; p < text + size - 64 && !fn; p++) {
        if (!Bytes(p, "48 89 5C 24 18 48 89 74 24 20 55 57 41 54 41 56 41 57 48 8B EC 48 81 EC 80 00 00 00 44 0F B6 E2 "
                      "4C 8B F9 0F 57 C0 0F 11 45 B8 48 8D 15"))
            continue;
        const char* name = (const char*)p + 49 + *(int*)(p + 45);
        if (InImage(name) && !strcmp(name, "MidiIn.ini")) fn = p;
    }
    for (BYTE* p = text; fn && p < text + size - 64 && !g_song; p++) {
        if (!Bytes(p, "B2 01 49 8B CF E8") || p + 10 + *(int*)(p + 6) != fn) continue;
        for (BYTE* q = p; q > p - 0x400 && q > text && !g_song; q--)
            if (Bytes(q, "4C 8B 3D") && InImage(q + 7 + *(int*)(q + 3))) g_song = (void**)(q + 7 + *(int*)(q + 3));
    }
    if (g_song) g_midiInSettings = (MidiInSettingsFn)fn;
    Log("MIDI controller menu %s", g_midiInSettings ? "on" : "off: Domino's MIDI-IN settings not found");
}

static bool CanReopen() { return g_midiInSettings && *g_song && InImage(**(void***)g_song); }   // a C++ object of Domino's

static void ReopenMidiIn(const Names* ports = nullptr) {   // with other inputs for the 4 ports, or the same
    g_onlyStandIns = true;                                 // saving also opens what isn't open yet
    g_midiInSettings(*g_song, true);
    g_onlyStandIns = false;
    for (int i = 0; ports && i < 4; i++)
        WritePrivateProfileStringA(kPortKeys[i], "DevName", ("\"" + (*ports)[i] + "\"").c_str(), g_midiInIni);
    g_noNames = true;                                      // closes everything
    g_midiInSettings(*g_song, false);
    g_noNames = false;
    g_midiInSettings(*g_song, false);
}

static Names DominoPorts() {
    Names p;
    for (auto k : kPortKeys) {
        char name[128] = "";
        GetPrivateProfileStringA(k, "DevName", "", name, sizeof name, g_midiInIni);
        p.push_back(name);
    }
    return p;
}

// ------------------------------------------------------------------------------------ the two moves --
struct Busy {   // wait cursor; and FL Studio's windows don't keep the focus
    HCURSOR cursor = SetCursor(LoadCursorA(nullptr, IDC_WAIT));
    HWND active = GetForegroundWindow();
    ~Busy() {
        if (active && GetForegroundWindow() != active) SetForegroundWindow(active);
        SetCursor(cursor);
    }
};

static std::string MoveToDomino(const std::string& controller) {   // returns what to tell the user if it fails
    Names inputs = Inputs(controller), ports = DominoPorts(), old = ports, want;
    if (inputs.empty() || !g_midiInIni[0]) return controller + " isn't connected.";
    for (auto& i : inputs)
        for (auto& p : ports)
            if (p == i) {
                want.push_back(i);
                break;
            }
    bool other = want.empty();
    if (other) {   // not chosen in Domino yet: put it on port A, in place of the controller there
        for (int i = 3; i >= 0; i--)
            if (!i || (!ports[0].empty() && SameController(ports[i], ports[0]))) ports[i].clear();
        want = {ports[0] = inputs[0]};
    }
    std::map<std::string, DWORD> fromFl;
    for (auto& i : want) {
        if (DominoHas(i) || IsFree(i)) continue;
        DWORD pid = 0;
        FlAnswer a = FlLetGo(i, &pid);
        Log("MIDI controller: the other program and '%s': %s", i.c_str(),
            a == FL_DONE ? "let go" : a == FL_REFUSED ? "didn't let go" : a == FL_NOT_READY ? "not ready" : "not running");
        if (a == FL_DONE) {
            fromFl[i] = pid;
        } else if (i == want[0]) {
            if (a == FL_NOT_RUNNING) return controller + " is in use. Close the other program.";
            if (a == FL_NOT_READY) return "The other program is busy or has a message open. Try again after that.";
            return controller + " is still in use. Switch it off in the other program's MIDI settings.";
        }
    }
    for (auto& i : want) g_letGo.erase(i);
    ReopenMidiIn(other ? &ports : nullptr);
    FlKeepEnabled(fromFl);
    for (auto& i : fromFl) g_fromFl[i.first] = i.second;
    if (other)
        for (auto& i : old)
            if (g_fromFl.count(i) && !DominoHas(i)) {
                FlTakeBack(i, g_fromFl[i]);
                g_fromFl.erase(i);
            }
    Log("MIDI controller: '%s' %s", want[0].c_str(), DominoHas(want[0]) ? "in Domino" : "couldn't be opened");
    return DominoHas(want[0]) ? "" : controller + " couldn't be opened.";
}

static void UseController(const std::string& controller) {
    std::string problem;
    {
        Busy busy;
        problem = MoveToDomino(controller);
    }
    if (!problem.empty()) MessageBoxA(g_main, problem.c_str(), "Domino+", MB_OK | MB_ICONINFORMATION);
}

static void LetGo(bool onlyFromFl) {
    Names back;
    for (auto& o : g_open)
        if (!onlyFromFl || g_fromFl.count(o.name)) back.push_back(o.name);
    if (back.empty()) return;
    Busy busy;
    for (auto& i : back) g_letGo.insert(i);
    ReopenMidiIn();
    for (auto& i : back) {
        DWORD pid = g_fromFl.count(i) ? g_fromFl[i] : 0;
        bool fl = (pid || FlHasEnabled(i)) && FlTakeBack(i, pid);
        g_fromFl.erase(i);
        Log("MIDI controller: Domino let go of '%s'%s", i.c_str(), fl ? ", the other program has it" : "");
    }
}

// ------------------------------------------------------------------------------------------ the menu --
enum { ID_CONTROLLER = 0x7E00, ID_NO_CONTROLLER = 0x7E40 };
static HMENU g_menu = nullptr, g_linkMenu = nullptr;   // MIDI Controller, Domino+
static Names g_menuNames;
static WNDPROC g_mainProc = nullptr;
static UINT g_showMenu = 0;   // from the button that older Domino Window plugins had
static UINT g_setSettings = 0;   // from the plugins' Domino+ menu

static std::string MenuText(std::string s) {
    for (size_t i = 0; (i = s.find('&', i)) != std::string::npos; i += 2) s.insert(i, "&");
    return s;
}

static bool DominoUses(const std::string& controller) {
    for (auto& o : g_open)
        if (SameController(o.name, controller)) return true;
    return false;
}

static void FillMenu() {
    while (DeleteMenu(g_menu, 0, MF_BYPOSITION)) {}
    if (!CanReopen()) {
        AppendMenuA(g_menu, MF_STRING | MF_GRAYED, 0, "Not with this Domino version");
        return;
    }
    g_menuNames = Controllers();
    if (g_menuNames.size() > ID_NO_CONTROLLER - ID_CONTROLLER) g_menuNames.resize(ID_NO_CONTROLLER - ID_CONTROLLER);
    bool any = false;
    for (size_t i = 0; i < g_menuNames.size(); i++) {
        const std::string& c = g_menuNames[i];
        bool used = DominoUses(c);
        std::string text = MenuText(c), input = Inputs(c)[0];
        if (!used && !IsFree(input)) text += "\tIn use";
        AppendMenuA(g_menu, MF_STRING, ID_CONTROLLER + i, text.c_str());
        if (used) CheckMenuRadioItem(g_menu, (UINT)i, (UINT)i, (UINT)i, MF_BYPOSITION);
        any = any || used;
    }
    if (g_menuNames.empty()) AppendMenuA(g_menu, MF_STRING | MF_GRAYED, 0, "No controller connected");
    AppendMenuA(g_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuA(g_menu, MF_STRING, ID_NO_CONTROLLER, "None");
    if (!any) CheckMenuRadioItem(g_menu, ID_NO_CONTROLLER, ID_NO_CONTROLLER, ID_NO_CONTROLLER, MF_BYCOMMAND);
}

// The same choice on the page in the Preferences
static std::vector<std::string> KeyboardChoices(int* now) {
    *now = 0;
    if (!CanReopen()) return {};
    Names r = {"None"};
    for (auto& c : Controllers()) {
        r.push_back(c);
        if (DominoUses(c)) *now = (int)r.size() - 1;
    }
    return r;
}

static std::string g_nextKeyboard;
static void UseKeyboard(const std::string& name) {   // after Domino is done with its Preferences
    g_nextKeyboard = name;
    PostMessageA(g_main, kUseKeyboard, 0, 0);
}

static void RefreshTitle() {   // "MIDI Controller: <the one Domino uses>"
    HMENU bar = GetMenu(g_main);
    std::string text = "MIDI &Controller";
    if (!g_open.empty()) text += ": " + MenuText(ControllerOf(g_open[0].name));
    for (int i = GetMenuItemCount(bar) - 1; i >= 0; i--) {
        if (GetSubMenu(bar, i) != g_menu) continue;
        char now[128] = "";
        GetMenuStringA(bar, i, now, sizeof now, MF_BYPOSITION);
        if (text == now) return;
        ModifyMenuA(bar, i, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)g_menu, text.c_str());
        DrawMenuBar(g_main);
    }
}

#include "connect.h"
#include "loop_status.h"
#include "start_fl.h"
#include "instrument.h"

// The "Domino+" menu (link_menu.h), right of MIDI Controller
static void NoteSettings() {   // for the plugins
    if (g_main) SetPropW(g_main, linkmenu::kProp, (HANDLE)linkmenu::Pack(LinkValues()));
}

static void FillLinkMenu() {
    while (DeleteMenu(g_linkMenu, 0, MF_BYPOSITION)) {}
    linkmenu::AppendPreroll(g_linkMenu, LinkValues());
    HMENU fl = CreatePopupMenu();
    AppendMenuW(fl, MF_STRING, linkmenu::ID_LAUNCH_FL, L"&Launch FL Studio");
    if (connect::g_share) {
        startfl::AppendProjects(fl);
        if (connect::On()) AppendMenuW(fl, MF_STRING, linkmenu::ID_DISCONNECT, L"Dis&connect Domino Live");
        else AppendMenuW(fl, MF_STRING, linkmenu::ID_CONNECT, L"&Connect Domino Live");
    }
    AppendMenuW(fl, MF_SEPARATOR, 0, nullptr);
    linkmenu::AppendFlSettings(fl, LinkValues());
    AppendMenuW(fl, MF_STRING | (g_set.catcher ? MF_CHECKED : 0), linkmenu::ID_CATCHER, L"&Select catcher when Domino records");
    AppendMenuW(fl, MF_STRING | (g_set.catcherFl ? MF_CHECKED : 0), linkmenu::ID_CATCHER_FL, L"Select catcher when &FL records");
    AppendMenuW(fl, MF_STRING | (g_set.catcherFront ? MF_CHECKED : 0), linkmenu::ID_CATCHER_FRONT, L"Select catcher &while in Domino");
    AppendMenuW(fl, MF_STRING | (g_set.showPlaying ? MF_CHECKED : 0), linkmenu::ID_PLAYING, linkmenu::kPlaying);
    startfl::AppendFiles(fl);
    AppendMenuW(g_linkMenu, MF_POPUP | MF_STRING, (UINT_PTR)fl, L"&FL Studio");
    AppendMenuW(g_linkMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(g_linkMenu, MF_STRING | (IsPluginDomino() ? MF_CHECKED : 0), linkmenu::ID_THIS_DOMINO,
                L"&Use in Domino Window plugin");
    AppendMenuW(g_linkMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(g_linkMenu, MF_STRING, linkmenu::ID_VALUES, L"&Settings...");
}

static bool IsLinkSubmenu(HMENU m, HMENU in) {
    for (int i = GetMenuItemCount(in) - 1; i >= 0; i--)
        if (HMENU sub = GetSubMenu(in, i); sub && (sub == m || IsLinkSubmenu(m, sub))) return true;
    return false;
}

static bool OnLinkMenu(UINT id) {
    if (id < linkmenu::ID_FIRST || id > linkmenu::ID_LAST) return false;
    if (connect::OnMenu(id)) return true;
    if (startfl::OnMenu(id)) return true;
    linkmenu::Values v = LinkValues();
    if (id == linkmenu::ID_CATCHER_NOW) playing::SelectCatcher();
    else if (linkmenu::Change(id, &v)) SetLinkValues(v), playing::Refresh();
    else if (id == linkmenu::ID_THIS_DOMINO) SetPluginDomino(!IsPluginDomino());
    else if (id == linkmenu::ID_VALUES || id == linkmenu::ID_LOOP || id == linkmenu::ID_FL_FILES) g_ourPageNext = PostMessageA(g_main, WM_COMMAND, linkmenu::kPreferences, 0);
    return true;
}

static bool OnMenu(UINT id) {
    if (id < ID_CONTROLLER || id > ID_NO_CONTROLLER) return false;
    if (!CanReopen()) return true;
    if (id == ID_NO_CONTROLLER) LetGo(false);
    else if (id - ID_CONTROLLER < g_menuNames.size()) UseController(std::string(g_menuNames[id - ID_CONTROLLER]));
    return true;
}

static LRESULT CALLBACK MainProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITMENUPOPUP && (HMENU)wp == g_menu) {
        FillMenu();
        return 0;
    }
    if (msg == WM_INITMENUPOPUP && (HMENU)wp == g_linkMenu) {
        FillLinkMenu();
        return 0;
    }
    if (msg == WM_INITMENUPOPUP && (HMENU)wp == connect::g_menu) {
        connect::Fill();
        return 0;
    }
    if (msg == WM_INITMENUPOPUP && (HMENU)wp == playing::g_menu) {
        playing::Fill();
        return 0;
    }
    if (msg == WM_MEASUREITEM && connect::MeasureDot((MEASUREITEMSTRUCT*)lp)) return TRUE;
    if (msg == WM_DRAWITEM && connect::DrawDotEntry((DRAWITEMSTRUCT*)lp)) return TRUE;
    if (msg == connect::g_message) {
        connect::Asked();
        return 0;
    }
    if (msg == WM_INITMENUPOPUP && (IsLinkSubmenu((HMENU)wp, g_linkMenu) || IsLinkSubmenu((HMENU)wp, connect::g_menu))) return 0;   // Domino would grey out what it doesn't know
    if (msg == WM_COMMAND && !lp && (OnMenu(LOWORD(wp)) || OnLinkMenu(LOWORD(wp)))) return 0;
    if (msg == kUseKeyboard) {
        if (CanReopen() && g_nextKeyboard.empty()) LetGo(false);
        else if (CanReopen()) UseController(std::string(g_nextKeyboard));
        return 0;
    }
    if (msg == g_setSettings) {
        linkmenu::Values v;
        if (IsWindowEnabled(w) && linkmenu::Unpack(wp, &v)) SetLinkValues(v);   // not while the Preferences are open
        return 0;
    }
    if (msg == playing::kAnswer) {
        playing::Refresh();
        return 0;
    }
    if (msg == kRefreshTitle) {
        RefreshTitle();
        return 0;
    }
    if (msg == g_showMenu && IsWindowEnabled(w)) {
        POINT at;
        GetCursorPos(&at);   // on the plugin's button
        if (!GetPropW(w, L"DominoWindowHost")) SetForegroundWindow(w);   // or a click elsewhere doesn't close the menu
        OnMenu(TrackPopupMenu(g_menu, TPM_RETURNCMD | TPM_LEFTBUTTON, at.x, at.y, 0, w, nullptr));
        return 0;
    }
    if (msg == WM_DESTROY) {   // Domino ends: FL Studio gets its controllers back, unless FL Studio has crashed
        HWND host = (HWND)GetPropW(w, L"DominoWindowHost");
        if (CanReopen() && !g_fromFl.empty() && (!host || IsWindow(host))) LetGo(true);
        connect::End(g_restart);
        StartAgain();
        g_main = nullptr;
    }
    return CallWindowProcA(g_mainProc, w, msg, wp, lp);
}

static void NoteMainWindow(HWND w) {   // also finds it when the plugin has already taken it in
    wchar_t title[256];
    if (g_main || !IsWindowVisible(w) || (GetWindowLongPtrA(w, GWL_STYLE) & WS_CHILD) || !GetMenu(w)) return;
    int n = InternalGetWindowText(w, title, 256);
    if (n >= 6 && !wcscmp(title + n - 6, L"Domino")) g_main = w;
}

static void AddMenu() {   // from the message loop, once the main window is there
    if (!g_main || g_menu) return;
    g_menu = CreatePopupMenu();
    g_linkMenu = CreatePopupMenu();
    g_setSettings = RegisterWindowMessageW(linkmenu::kMessage);
    g_showMenu = RegisterWindowMessageW(L"DominoLinkControllerMenu");
    g_mainProc = (WNDPROC)SetWindowLongPtrA(g_main, GWLP_WNDPROC, (LONG_PTR)MainProc);
    AppendMenuA(GetMenu(g_main), MF_POPUP | MF_STRING, (UINT_PTR)g_menu, "MIDI &Controller");
    AppendMenuW(GetMenu(g_main), MF_POPUP | MF_STRING, (UINT_PTR)g_linkMenu, L"&Domino+");
    SetPropW(g_main, L"DominoLinkControllerMenu", (HANDLE)1);   // tells the plugin that its button works
    SetPropW(g_main, linkmenu::kOwnProp, (HANDLE)1);
    NoteSettings();
    RefreshTitle();
    connect::Start();
    playing::Start();
    DrawMenuBar(g_main);
}
