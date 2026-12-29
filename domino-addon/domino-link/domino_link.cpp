// Domino Link add-on for Domino 1.45 (x64): "addons\Domino Link.dll", loaded into Domino by the loader (version.dll).
//
// It adds:
//   * Pre-roll: Domino's Play/Stop command (Space, toolbar, menu) starts playback a set distance before
//     the playhead, so FL Studio is already running when the first note comes. When playback stops and
//     Domino puts the playhead back where playback started, it goes back to where you had put it.
//   * Tempo for FL Studio: the MIDI clock Domino sends ("Broadcast timing clock") is turned into a tempo
//     and sent to the Domino Link FL script as SysEx (F0 7D 10 bpm*100 in 3 x 7 bit F7) on the port
//     Domino sends its MIDI Time Code to.
//   * Recording offset: how far the FL script keeps FL ahead of Domino. It is sent to the script the same
//     way (F0 7D 11 ms in 2 x 7 bit F7) when playback starts and when the setting changes.
//   * Whether the FL script selects the catcher while Domino plays (F0 7D 14 n F7; n: 1 = on, 2 = playback starts, 4 = the
//     user works in Domino: selected all the time). The settings are for playback started in Domino, for playback started
//     in FL, and for working in Domino. In FL each of Domino's ports has its own copy of the
//     script, so every port is told: when playback starts, when a setting changes, when the user gets to
//     Domino or leaves it, and before a note after a pause.
//   * Settings for these on the page "Domino+" in Domino's Preferences (prefs_page.h), saved in
//     DominoLink.ini next to Domino's own settings. The same page can make this Domino the one the Domino Window
//     plugin opens.
//   * On Domino's first start for a Windows user, it offers to load the Domino Link settings from
//     ..\setup\domino-settings\DominoLink.dmc, the way File > Import Preferences does.
//   * A "Domino+" menu with the same settings (link_menu.h).
//   * A "MIDI Controller" menu that gives a controller to Domino, or back to FL Studio (controller.h).
//   * "FL Studio" in the Domino+ menu: start it, connect Domino Live. And the dot that shows the connection (connect.h,
//     start_fl.h).
//   * Buttons on that page to get, set up and check loopMIDI (loopmidi.h).
//   * When a plugin opens Domino, it stays out of sight until it is in the plugin window (plugin_start.h).
//   * If FL Studio crashes while Domino is in its plugin window (fl-plugin), Domino saves a backup first.
// Live sync itself is not in here: it is an add-on of its own (domino-live), loaded when it gets connected.
// Domino's internals are found by the code of its own commands; if they don't match (another Domino
// build), the pre-roll stays off and the rest keeps working. A log is written to %TEMP%\DominoLink.log.
#include "../common/domino.h"
#include <commctrl.h>
#include <shlobj.h>
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include "tempo.h"
#include "link_menu.h"
#include "plugin_start.h"
#ifdef DOMINO_LINK_TEST
#include <share.h>
#include "../tests/fake_midi.h"
#endif

// --------------------------------------------------------------------------------- settings --
struct Settings {
    int amount = 1;      // pre-roll length; 0 = off
    int unit = 1;        // 0 = 16th notes, 1 = beats (quarter notes)
    int sendTempo = 1;   // send the tempo to FL Studio
    int offset = 0;      // recording offset in ms: 0 for FL Studio 2026, about 50 for FL Studio 21
    int catcher = 1;     // the FL script selects the catcher when playback is started in Domino
    int catcherFl = 1;   // and when it is started in FL Studio
    int catcherFront = 1;   // and all the time while the user works in Domino
    int showPlaying = 1;    // the selected track's instrument and FL's selected channel in the menu bar (instrument.h)
    int size = 100;      // of Domino in %, for "Domino Size.dll"
    std::wstring fl;     // where FL64.exe is, while the Preferences are open (kept in the registry)
    bool plugin = false; // FL Studio's Domino Window plugin opens this Domino (kept in the registry)
};
static const int kMaxOffset = 500;
static Settings g_set, g_pending;
static int g_startSize = 100;        // the size Domino started with
static char g_ini[MAX_PATH];        // DominoLink.ini
static char g_syncIni[MAX_PATH];    // Domino's MidiSync.ini (for the time code port)
static bool g_newProfile = false;   // Domino has no settings for this Windows user yet

static bool IsDir(const char* p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static void FindIniFiles() {
    char dir[MAX_PATH], user[128] = "";
    GetModuleFileNameA(nullptr, dir, MAX_PATH);
    if (char* slash = strrchr(dir, '\\')) *slash = 0;
    GetEnvironmentVariableA("USERNAME", user, sizeof user);
    char iniDir[MAX_PATH];
    sprintf_s(iniDir, "%s\\IniFiles\\%s", dir, user);   // where Domino keeps its own settings
    g_newProfile = user[0] && !IsDir(iniDir);
    if (!user[0] || !IsDir(iniDir)) strcpy_s(iniDir, dir);
    sprintf_s(g_ini, "%s\\DominoLink.ini", iniDir);
    sprintf_s(g_syncIni, "%s\\MidiSync.ini", iniDir);
}

static void LoadSettings() {
    g_set.amount = GetPrivateProfileIntA("Preroll", "Amount", 1, g_ini);
    g_set.unit = GetPrivateProfileIntA("Preroll", "Unit", 1, g_ini);
    g_set.sendTempo = GetPrivateProfileIntA("Tempo", "Send", 1, g_ini);
    g_set.offset = GetPrivateProfileIntA("Recording", "OffsetMs", 0, g_ini);
    g_set.catcher = GetPrivateProfileIntA("Catcher", "Select", 1, g_ini) ? 1 : 0;
    g_set.catcherFl = GetPrivateProfileIntA("Catcher", "SelectFromFL", 1, g_ini) ? 1 : 0;
    g_set.catcherFront = GetPrivateProfileIntA("Catcher", "SelectInDomino", 1, g_ini) ? 1 : 0;
    g_set.showPlaying = GetPrivateProfileIntA("Look", "ShowInstrument", 1, g_ini) ? 1 : 0;
    if (g_set.offset < 0) g_set.offset = 0;
    if (g_set.offset > kMaxOffset) g_set.offset = kMaxOffset;
    if (g_set.amount < 0) g_set.amount = 0;
    if (g_set.amount > 64) g_set.amount = 64;
    if (g_set.unit != 0) g_set.unit = 1;
    g_set.sendTempo = g_set.sendTempo ? 1 : 0;
    g_set.size = GetPrivateProfileIntA("Look", "Size", 100, g_ini);
    if (g_set.size < 100 || g_set.size > 300) g_set.size = 100;
    g_startSize = g_set.size;
}

static void SaveSettings() {
    char v[16];
    sprintf_s(v, "%d", g_set.amount);
    WritePrivateProfileStringA("Preroll", "Amount", v, g_ini);
    WritePrivateProfileStringA("Preroll", "Unit", g_set.unit ? "1" : "0", g_ini);
    WritePrivateProfileStringA("Tempo", "Send", g_set.sendTempo ? "1" : "0", g_ini);
    sprintf_s(v, "%d", g_set.offset);
    WritePrivateProfileStringA("Recording", "OffsetMs", v, g_ini);
    WritePrivateProfileStringA("Catcher", "Select", g_set.catcher ? "1" : "0", g_ini);
    WritePrivateProfileStringA("Catcher", "SelectFromFL", g_set.catcherFl ? "1" : "0", g_ini);
    WritePrivateProfileStringA("Catcher", "SelectInDomino", g_set.catcherFront ? "1" : "0", g_ini);
    WritePrivateProfileStringA("Look", "ShowInstrument", g_set.showPlaying ? "1" : "0", g_ini);
    sprintf_s(v, "%d", g_set.size);
    WritePrivateProfileStringA("Look", "Size", g_set.size == 100 ? nullptr : v, g_ini);
}

// ----------------------------------------------------------------------- Domino's internals --
// Found through the code of Domino's own Playback commands:
//   Play/Stop          sub rsp,38h / cmp byte [rcx+PLAYING],0 / je ...
//   Start of the Song  sub rsp,38h / mov r8b,1 / mov byte [rsp+20h],0 / xor edx,edx / call SetPlayhead
//   Previous Quantize  sub rsp,38h / mov edx,[quantize] / mov r9,rcx / mov rcx,[rcx+SONG] / call QuantizeTicks
//                      / mov edx,[r9+PLAYHEAD] ...;  QuantizeTicks: ... imul eax,[rcx+TIMEBASE] ...
typedef void (*SetPlayheadFn)(void* self, int tick, unsigned char a, void* unused, unsigned char b);
typedef void (*CommandFn)(void* self);
typedef float (*TempoAtFn)(void* song, int tick, unsigned char perQuarter);

static struct {
    bool ok = false;
    int offPlaying = 0, offPlayhead = 0, offSong = 0, offTimebase = 0;
    SetPlayheadFn setPlayhead = nullptr;
    CommandFn playStop = nullptr;    // Domino's own Play/Stop handler
    TempoAtFn tempoAt = nullptr;     // BPM at a position in the song; null: only measured
    int offTempo = 0;                // float: BPM at the playhead, kept by SetPlayhead and during playback
    void** self = nullptr;           // where Domino keeps the object the handlers get as `this`
    void** playStopSlot = nullptr;   // its entry in Domino's message map
} g_dom;

// MFC message map entry (x64): nMessage, nCode, nID, nLastID (4 bytes each), nSig (8), pfn (8)
static BYTE* FindCommandEntry(BYTE* start, size_t size, UINT id) {
    const UINT pattern[4] = {WM_COMMAND, 0, id, id};
    for (size_t i = 0; i + 32 <= size; i += 4)
        if (memcmp(start + i, pattern, 16) == 0) return start + i;
    return nullptr;
}

// SetPlayhead calls a routine that notes the position and the tempo there:
//   ... mov rcx,[rcx+SONG] / mov r8b,1 / mov edx,eax / call TempoAt / movss [rbx+TEMPO],xmm0
static TempoAtFn FindTempoAt() {
    BYTE* p = (BYTE*)g_dom.setPlayhead;
    if (!InImage(p) || !Bytes(p + 42, "8B AF .. .. .. .. 45 33 C0 8B D6 48 8B CF E8")) return nullptr;
    BYTE* note = p + 61 + *(int*)(p + 57);
    if (!InImage(note) || !Bytes(note, "40 53 48 83 EC 20 33 C0 48 8B D9 85 D2 0F 49 C2 89 81 .. .. .. .. 4D 85 C0 74 07 "
                                       "F3 41 0F 10 00 EB 11 48 8B 89 .. .. .. .. 41 B0 01 8B D0 E8 .. .. .. .. F3 0F 11 83"))
        return nullptr;
    if (*(int*)(note + 18) != g_dom.offPlayhead || *(int*)(note + 37) != g_dom.offSong) return nullptr;
    BYTE* f = note + 51 + *(int*)(note + 47);
    g_dom.offTempo = *(int*)(note + 55);
    return InImage(f) && g_dom.offTempo > 0 && g_dom.offTempo < 0x10000 ? (TempoAtFn)f : nullptr;
}

// The song's getter: mov rax,[rip+SELF] / mov rax,[rax+SONG] / ret. There is exactly one.
static void** FindSelf(BYTE* base) {
    BYTE* text;
    size_t size;
    if (!FindSection(base, ".text", &text, &size)) return nullptr;
    void** found = nullptr;
    for (size_t i = 0; i + 15 <= size; i++) {
        BYTE* p = text + i;
        if (p[0] != 0x48 || p[1] != 0x8B || p[2] != 0x05 || p[7] != 0x48 || p[8] != 0x8B || p[9] != 0x80 || p[14] != 0xC3 ||
            *(int*)(p + 10) != g_dom.offSong)
            continue;
        if (found) return nullptr;
        found = (void**)(p + 7 + *(int*)(p + 3));
    }
    return found && InImage(found) ? found : nullptr;
}

static bool FindInternals() {
    BYTE* base = (BYTE*)GetModuleHandleA(nullptr);
    BYTE* rdata;
    size_t rdataSize;
    if (!FindSection(base, ".rdata", &rdata, &rdataSize)) return Log("pre-roll off: no .rdata section"), false;
    BYTE* ePlay = FindCommandEntry(rdata, rdataSize, 32886);   // Play/Stop
    BYTE* eStart = FindCommandEntry(rdata, rdataSize, 32894);  // Start of the Song
    BYTE* ePrev = FindCommandEntry(rdata, rdataSize, 33326);   // Previous Quantize Unit
    if (!ePlay || !eStart || !ePrev) return Log("pre-roll off: Playback commands not found"), false;
    BYTE* fPlay = *(BYTE**)(ePlay + 24);
    BYTE* fStart = *(BYTE**)(eStart + 24);
    BYTE* fPrev = *(BYTE**)(ePrev + 24);
    if (!InImage(fPlay) || !InImage(fStart) || !InImage(fPrev)) return Log("pre-roll off: handlers outside Domino"), false;
    if (!Bytes(fPlay, "48 83 EC 38 80 B9 .. .. .. .. 00 74"))
        return Log("pre-roll off: Play/Stop doesn't match"), false;
    if (!Bytes(fStart, "48 83 EC 38 41 B0 01 C6 44 24 20 00 33 D2 E8"))
        return Log("pre-roll off: Start of the Song doesn't match"), false;
    if (!Bytes(fPrev, "48 83 EC 38 8B 15 .. .. .. .. 4C 8B C9 48 8B 89 .. .. .. .. E8 .. .. .. .. 41 8B 91"))
        return Log("pre-roll off: Previous Quantize Unit doesn't match"), false;
    BYTE* fQuant = fPrev + 25 + *(int*)(fPrev + 21);
    int offTimebase = -1;
    for (int i = 0; i < 40; i++)
        if (fQuant[i] == 0x0F && fQuant[i + 1] == 0xAF && fQuant[i + 2] == 0x41) {   // imul eax,[rcx+disp8]
            offTimebase = fQuant[i + 3];
            break;
        }
    if (offTimebase < 0) return Log("pre-roll off: timebase not found"), false;
    g_dom.offPlaying = *(int*)(fPlay + 6);
    g_dom.offSong = *(int*)(fPrev + 16);
    g_dom.offPlayhead = *(int*)(fPrev + 28);
    g_dom.offTimebase = offTimebase;
    g_dom.setPlayhead = (SetPlayheadFn)(fStart + 19 + *(int*)(fStart + 15));
    g_dom.playStop = (CommandFn)fPlay;
    g_dom.playStopSlot = (void**)(ePlay + 24);
    if (g_dom.offPlaying <= 0 || g_dom.offPlaying > 0x10000 || g_dom.offPlayhead <= 0 || g_dom.offPlayhead > 0x10000 ||
        g_dom.offSong <= 0 || g_dom.offSong > 0x10000)
        return Log("pre-roll off: unexpected offsets"), false;
    Log("Domino internals: playing +%#x, playhead +%#x, song +%#x, timebase +%#x", g_dom.offPlaying, g_dom.offPlayhead,
        g_dom.offSong, g_dom.offTimebase);
    g_dom.tempoAt = FindTempoAt();
    if (!g_dom.tempoAt) Log("tempo: only measured, not read from the song");
    else if (!(g_dom.self = FindSelf(base))) Log("tempo: not known before Play is pressed in FL");
    return true;
}

// ---------------------------------------------------------------------------------- pre-roll --
static struct {
    bool pending = false;    // a pre-rolled playback that hasn't been cleaned up yet
    bool seenPlaying = false;
    void* self = nullptr;
    int orig = 0;            // where the playhead was
    int start = 0;           // where playback started
    ULONGLONG since = 0;
} g_pre;
static UINT_PTR g_timer = 0;

static int PrerollTicks(void* self) {
    if (g_set.amount <= 0) return 0;
    BYTE* song = *(BYTE**)((BYTE*)self + g_dom.offSong);
    if (!song) return 0;
    int timebase = *(int*)(song + g_dom.offTimebase);
    if (timebase < 24 || timebase > 100000) return 0;
    return g_set.unit == 0 ? g_set.amount * timebase / 4 : g_set.amount * timebase;
}

static void FinishPreroll() {
    if (!g_pre.pending) return;
    g_pre.pending = false;
    int now = *(int*)((BYTE*)g_pre.self + g_dom.offPlayhead);
    if (now == g_pre.start)   // Domino put the playhead back where playback started: back to your spot
        g_dom.setPlayhead(g_pre.self, g_pre.orig, 1, nullptr, 0);
}

static VOID CALLBACK PrerollTimer(HWND, UINT, UINT_PTR id, DWORD) {
    if (g_pre.pending) {
        bool playing = ((BYTE*)g_pre.self)[g_dom.offPlaying] != 0;
        if (playing) {
            g_pre.seenPlaying = true;
            return;
        }
        if (!g_pre.seenPlaying && GetTickCount64() - g_pre.since < 1000) return;   // not started yet
        FinishPreroll();
    }
    KillTimer(nullptr, id);
    g_timer = 0;
}

static void SendSongTempo(double bpm);
static volatile ULONGLONG g_playPressed = 0;   // when Play was used in Domino. FL starts Domino in another way

static void PlayStopHook(void* self) {
    BYTE* s = (BYTE*)self;
    if (!s[g_dom.offPlaying]) {   // about to start: step back first
        if (g_pre.pending && g_pre.self == self) FinishPreroll();
        int ticks = PrerollTicks(self);
        int cur = *(int*)(s + g_dom.offPlayhead);
        int target = cur > ticks ? cur - ticks : 0;
        if (ticks > 0 && target != cur) {
            g_dom.setPlayhead(self, target, 1, nullptr, 0);
            g_pre.pending = true;
            g_pre.seenPlaying = false;
            g_pre.self = self;
            g_pre.orig = cur;
            g_pre.start = *(int*)(s + g_dom.offPlayhead);
            g_pre.since = GetTickCount64();
            if (!g_timer) g_timer = SetTimer(nullptr, 0, 50, PrerollTimer);
        }
        void* song = *(void**)(s + g_dom.offSong);
        if (g_dom.tempoAt && song) SendSongTempo(g_dom.tempoAt(song, *(int*)(s + g_dom.offPlayhead), 1));
        g_playPressed = GetTickCount64();
    }
    g_dom.playStop(self);
}

static void InstallPreroll() {
    if (!FindInternals()) return;
    DWORD old;
    if (!VirtualProtect(g_dom.playStopSlot, sizeof(void*), PAGE_READWRITE, &old)) return Log("pre-roll off: can't patch");
    *g_dom.playStopSlot = (void*)&PlayStopHook;
    VirtualProtect(g_dom.playStopSlot, sizeof(void*), old, &old);
    g_dom.ok = true;
    Log("pre-roll on");
}

// -------------------------------------------------------- tempo and recording offset for FL --
static CRITICAL_SECTION g_ticksLock;
static std::vector<double> g_ticks;     // clock tick times waiting for the tempo thread
static HANDLE g_ticksEvent = nullptr;
static std::vector<std::vector<BYTE>> g_messages;   // from DominoLinkSend, waiting for the tempo thread
static HMIDIOUT g_clockOut = nullptr;   // the one Domino port whose clock ticks are measured
static double g_qpcScale = 0;
static volatile LONG g_offsetDue = 0;   // the FL script needs the recording offset
static volatile LONG g_songTempo = 0;   // Play was pressed: the tempo there, in 1/100 BPM, for FL
static volatile LONG g_nextTempo = 0;   // Domino is stopped: the tempo at the playhead, for when FL starts first
static ULONGLONG g_songTempoAt = 0;     // when g_songTempo was last set
static ULONGLONG g_lastTimeCode = 0;

static HMIDIOUT g_dominoSyncOut = nullptr;   // Domino's own handle on its time code port (a port can't be
                                             // opened twice in one program, so the tempo goes out through it)
static char g_syncPort[MAXPNAMELEN] = "SysEx";

typedef MMRESULT(WINAPI* MidiOutShortMsgFn)(HMIDIOUT, DWORD);
typedef MMRESULT(WINAPI* MidiOutCloseFn)(HMIDIOUT);
typedef MMRESULT(WINAPI* MidiOutOpenFn)(LPHMIDIOUT, UINT, DWORD_PTR, DWORD_PTR, DWORD);
static MidiOutShortMsgFn g_realShortMsg = nullptr;
static MidiOutCloseFn g_realClose = nullptr;
static MidiOutOpenFn g_realOpen = nullptr;

// The ports Domino sends notes to. Each has a message of its own that stays prepared, so no note waits for it.
struct NotePort {
    HMIDIOUT out;
    ULONGLONG lastNote;
    MIDIHDR head;
    BYTE data[5];
};
static CRITICAL_SECTION g_portsLock;
static std::vector<std::unique_ptr<NotePort>> g_ports;
static bool g_running = false, g_startedByFl = false;   // Domino's playback, with g_portsLock
static bool g_front = false;                             // the user works in Domino, with g_portsLock

static void TellCatcher(NotePort& p, bool starts = false) {   // with g_portsLock
    if (!(p.head.dwFlags & MHDR_PREPARED) || (p.head.dwFlags & MHDR_INQUEUE)) return;
    p.data[3] = (BYTE)((g_startedByFl ? g_set.catcherFl : g_set.catcher) | (starts ? 2 : 0) |
                       (g_front && g_set.catcherFront ? 4 : 0));
    midiOutLongMsg(p.out, &p.head, sizeof p.head);
}

static void TellCatcherAll() {   // the setting has changed
    EnterCriticalSection(&g_portsLock);
    for (auto& p : g_ports) TellCatcher(*p);
    LeaveCriticalSection(&g_portsLock);
}

// On Domino's UI thread. In a plugin window Domino shares the keyboard focus with FL, so it may be on a window of FL's;
// as a program of its own Domino has no focus while another one is active. But a click on some of FL's windows leaves the
// focus in Domino: so a click elsewhere counts as leaving too, until the next click or key in Domino.
static bool g_clickedAway = false, g_mouseWasOut = false;

static bool InDomino() {
    if (g_clickedAway) return false;
    HWND w = GetFocus();
    DWORD process = 0;
    if (!w) w = GetActiveWindow();
    if (w) GetWindowThreadProcessId(w, &process);
    return process == GetCurrentProcessId();
}

static void NoteFront() {
    bool front = InDomino();
    EnterCriticalSection(&g_portsLock);
    if (front != g_front) {
        g_front = front;
        if (g_set.catcherFront)
            for (auto& p : g_ports) TellCatcher(*p);
    }
    LeaveCriticalSection(&g_portsLock);
}

static void WatchMouse();   // in_domino.h
namespace playing { static void Refresh(); static void Heard(const MIDIHDR* h); }   // instrument.h
namespace loopstatus { static void Start(); static void Refresh(); static void Opened(HMIDIOUT, UINT);
                       static void Closed(HMIDIOUT); static void Message(const MSG*);
                       static void Listens(HMIDIIN, const std::string&); static void ListensNoMore(HMIDIIN); }   // loop_status.h

static void NotePlayback() {   // Domino sends a note or time code, or some time has passed: has playback started or stopped?
    BYTE* self = g_dom.self ? (BYTE*)*g_dom.self : nullptr;
    bool playing = self && self[g_dom.offPlaying];
    EnterCriticalSection(&g_portsLock);
    if (playing && !g_running) {
        ULONGLONG now = GetTickCount64();
        g_startedByFl = now - g_playPressed > 1000;
        g_playPressed = 0;
        for (auto& p : g_ports) TellCatcher(*p, true), p->lastNote = now;
    } else if (!playing) {
        g_startedByFl = false;
    }
    g_running = playing;
    LeaveCriticalSection(&g_portsLock);
}

static void TellCatcherBeforeNote(HMIDIOUT h) {   // FL may have been started in the meantime
    NotePlayback();
    ULONGLONG now = GetTickCount64();
    EnterCriticalSection(&g_portsLock);
    for (auto& p : g_ports) {
        if (p->out != h) continue;
        if (now - p->lastNote > 2000) TellCatcher(*p);
        p->lastNote = now;
    }
    LeaveCriticalSection(&g_portsLock);
}

static void AddNotePort(HMIDIOUT h) {
    auto p = std::make_unique<NotePort>();
    *p = {h, 0, {}, {0xF0, 0x7D, 0x14, 1, 0xF7}};
    p->head.lpData = (LPSTR)p->data;
    p->head.dwBufferLength = sizeof p->data;
    midiOutPrepareHeader(h, &p->head, sizeof p->head);
    EnterCriticalSection(&g_portsLock);
    if (g_front && g_set.catcherFront) TellCatcher(*p);
    g_ports.push_back(std::move(p));
    LeaveCriticalSection(&g_portsLock);
}

static void RemoveNotePort(HMIDIOUT h) {
    std::unique_ptr<NotePort> gone;
    EnterCriticalSection(&g_portsLock);
    for (size_t i = g_ports.size(); i-- > 0;)
        if (g_ports[i]->out == h) gone = std::move(g_ports[i]), g_ports.erase(g_ports.begin() + i);
    LeaveCriticalSection(&g_portsLock);
    if (!gone) return;
    auto wait = [&] { for (int i = 0; i < 100 && (gone->head.dwFlags & MHDR_INQUEUE); i++) Sleep(1); };
    wait();
    if (gone->data[3] & 4 && gone->head.dwFlags & MHDR_PREPARED) {   // Domino closes: FL gets its channel back
        gone->data[3] &= 1;
        midiOutLongMsg(h, &gone->head, sizeof gone->head);
        wait();
    }
    if (midiOutUnprepareHeader(h, &gone->head, sizeof gone->head) == MIDIERR_STILLPLAYING) gone.release();   // still in use
}

static MMRESULT WINAPI HookMidiOutOpen(LPHMIDIOUT out, UINT device, DWORD_PTR cb, DWORD_PTR inst, DWORD flags) {
    MMRESULT r = g_realOpen(out, device, cb, inst, flags);
    MIDIOUTCAPSA caps;
    if (r == MMSYSERR_NOERROR && out) loopstatus::Opened(*out, device);
    if (r == MMSYSERR_NOERROR && out && midiOutGetDevCapsA(device, &caps, sizeof caps) == MMSYSERR_NOERROR &&
        strcmp(caps.szPname, g_syncPort) == 0)
        g_dominoSyncOut = *out;
    else if (r == MMSYSERR_NOERROR && out)
        AddNotePort(*out);
    return r;
}

static void SendOffsetSoon() {
    if (!g_ticksEvent) return;
    InterlockedExchange(&g_offsetDue, 1);
    SetEvent(g_ticksEvent);
}

static void SendSongTempo(double bpm) {   // FL has it before it starts, so it doesn't jump during the first note
    if (!g_set.sendTempo || !g_ticksEvent || !(bpm >= 10 && bpm <= 999)) return;
    InterlockedExchange(&g_songTempo, (LONG)(bpm * 100 + 0.5));
    g_songTempoAt = GetTickCount64();
    SetEvent(g_ticksEvent);
}

// The song belongs to Domino and may be changing: a failure only means no answer this time.
static double TempoAtPlayhead(BYTE* self) {
    __try {
        void* song = *(void**)(self + g_dom.offSong);
        return song ? g_dom.tempoAt(song, *(int*)(self + g_dom.offPlayhead), 1) : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Play in FL starts FL before Domino, so the FL script has to know the tempo beforehand. It gets it on every
// change and every 2 seconds, which also tells it that Domino is there.
static VOID CALLBACK NextTempoTimer(HWND, UINT, UINT_PTR, DWORD) {
    NotePlayback();
    WatchMouse();
    loopstatus::Refresh();
    playing::Refresh();
    static LONG last = 0;
    static ULONGLONG sent = 0;
    BYTE* self = (BYTE*)*g_dom.self;
    if (!self || !g_set.sendTempo || !g_dominoSyncOut || !g_ticksEvent || self[g_dom.offPlaying]) return;
    double bpm = TempoAtPlayhead(self);
    if (!(bpm >= 10 && bpm <= 999)) return;
    LONG value = (LONG)(bpm * 100 + 0.5);
    ULONGLONG now = GetTickCount64();
    if (value == last && now - sent < 2000) return;
    last = value;
    sent = now;
    InterlockedExchange(&g_nextTempo, value);
    SetEvent(g_ticksEvent);
}

static MMRESULT WINAPI HookMidiOutShortMsg(HMIDIOUT h, DWORD msg) {
    if ((msg & 0xF0) == 0x90 && (msg >> 16 & 0x7F)) TellCatcherBeforeNote(h);
    if ((msg & 0xFF) == 0xF1) {   // time code: only sent during playback
        NotePlayback();
        ULONGLONG now = GetTickCount64();
        if (now - g_lastTimeCode > 150) {   // just started; FL starts 8 of these later (67 ms)
            if (g_dom.self && *g_dom.self && now - g_songTempoAt > 1000)   // started by FL, not by PlayStopHook
                SendSongTempo(*(float*)((BYTE*)*g_dom.self + g_dom.offTempo));
            SendOffsetSoon();
        }
        g_lastTimeCode = now;
    }
    if ((msg & 0xFF) == 0xF8 && g_set.sendTempo && g_ticksEvent) {   // MIDI clock (Domino sends it to every port)
        if (!g_clockOut) g_clockOut = h;
        if (h == g_clockOut) {
            LARGE_INTEGER t;
            QueryPerformanceCounter(&t);
            EnterCriticalSection(&g_ticksLock);
            g_ticks.push_back(t.QuadPart * g_qpcScale);
            LeaveCriticalSection(&g_ticksLock);
            SetEvent(g_ticksEvent);
        }
    }
    return g_realShortMsg(h, msg);
}

static MMRESULT WINAPI HookMidiOutClose(HMIDIOUT h) {
    if (h == g_clockOut) g_clockOut = nullptr;
    if (h == g_dominoSyncOut) g_dominoSyncOut = nullptr;
    RemoveNotePort(h);
    loopstatus::Closed(h);
    return g_realClose(h);
}

static HMIDIOUT OpenSyncPort() {   // only used while Domino doesn't have the port open itself
    UINT n = midiOutGetNumDevs();
    for (UINT i = 0; i < n; i++) {
        MIDIOUTCAPSA caps;
        if (midiOutGetDevCapsA(i, &caps, sizeof caps) == MMSYSERR_NOERROR && strcmp(caps.szPname, g_syncPort) == 0) {
            HMIDIOUT h = nullptr;
            if (g_realOpen(&h, i, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) return h;
        }
    }
    Log("tempo: can't open MIDI port \"%s\"", g_syncPort);
    return nullptr;
}

static void SendSysEx(HMIDIOUT h, BYTE* data, DWORD size) {
    MIDIHDR hdr = {};
    hdr.lpData = (LPSTR)data;
    hdr.dwBufferLength = size;
    if (midiOutPrepareHeader(h, &hdr, sizeof hdr) != MMSYSERR_NOERROR) return;
    if (midiOutLongMsg(h, &hdr, sizeof hdr) == MMSYSERR_NOERROR)
        for (int i = 0; i < 100 && !(hdr.dwFlags & MHDR_DONE); i++) Sleep(1);
    midiOutUnprepareHeader(h, &hdr, sizeof hdr);
}

// kind 0x10: FL's tempo from now on, 0x13: FL's tempo once Play is pressed in FL
static void SendTempo(HMIDIOUT h, double bpm, BYTE kind = 0x10) {
    int v = (int)(bpm * 100 + 0.5);
    BYTE data[] = {0xF0, 0x7D, kind, (BYTE)((v >> 14) & 0x7F), (BYTE)((v >> 7) & 0x7F), (BYTE)(v & 0x7F), 0xF7};
    SendSysEx(h, data, sizeof data);
}

static void SendOffset(HMIDIOUT h) {
    int v = g_set.offset;
    BYTE data[] = {0xF0, 0x7D, 0x11, (BYTE)((v >> 7) & 0x7F), (BYTE)(v & 0x7F), 0xF7};
    SendSysEx(h, data, sizeof data);
}

static void Send(const BYTE* sysex, DWORD size) {   // for another add-on; a newer message of a kind replaces the older one
    if (!g_ticksEvent || size < 4) return;
    std::vector<BYTE> m(sysex, sysex + size);
    EnterCriticalSection(&g_ticksLock);
    for (size_t i = g_messages.size(); i-- > 0;) if (g_messages[i][2] == m[2]) g_messages.erase(g_messages.begin() + i);
    g_messages.push_back(m);
    LeaveCriticalSection(&g_ticksLock);
    SetEvent(g_ticksEvent);
}

static DWORD WINAPI TempoThread(LPVOID) {
    TempoReader reader;
    std::vector<double> batch;
    HMIDIOUT own = nullptr;
    ULONGLONG lastTry = 0;
    bool logged = false;
    for (;;) {
        WaitForSingleObject(g_ticksEvent, 1000);
        if (g_dominoSyncOut && InterlockedExchange(&g_offsetDue, 0)) SendOffset(g_dominoSyncOut);
        if (g_dominoSyncOut) {
            std::vector<std::vector<BYTE>> messages;
            EnterCriticalSection(&g_ticksLock);
            messages.swap(g_messages);
            LeaveCriticalSection(&g_ticksLock);
            for (auto& m : messages) SendSysEx(g_dominoSyncOut, m.data(), (DWORD)m.size());
        }
        LONG songTempo = InterlockedExchange(&g_songTempo, 0);
        if (songTempo && g_dominoSyncOut) {
            reader.begin(songTempo / 100.0);
            SendTempo(g_dominoSyncOut, songTempo / 100.0);
        }
        LONG nextTempo = InterlockedExchange(&g_nextTempo, 0);
        if (nextTempo && g_dominoSyncOut) SendTempo(g_dominoSyncOut, nextTempo / 100.0, 0x13);
        EnterCriticalSection(&g_ticksLock);
        batch.swap(g_ticks);
        LeaveCriticalSection(&g_ticksLock);
        for (double t : batch) {
            double bpm;
            if (!reader.feed(t, bpm)) continue;
            HMIDIOUT out = g_dominoSyncOut;
            if (!out) {
                if (!own && GetTickCount64() - lastTry > 5000) {
                    lastTry = GetTickCount64();
                    own = OpenSyncPort();
                }
                out = own;
            } else if (own) {
                midiOutClose(own);
                own = nullptr;
            }
            if (!out) continue;
            if (!logged) {
                Log("tempo goes to MIDI port \"%s\" (%s handle)", g_syncPort, out == own ? "own" : "Domino's");
                logged = true;
            }
            SendTempo(out, bpm);
        }
        batch.clear();
    }
}

// -------------------------------------------------------- settings in the Preferences and the menu --
// Which Domino the plugin opens: HKCU\Software\Domino Link, "DominoExe" (see fl-plugin)
static const wchar_t* const kPluginKey = L"Software\\Domino Link";

static bool IsPluginDomino() {
    wchar_t exe[MAX_PATH], saved[MAX_PATH];
    DWORD size = sizeof saved;
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return RegGetValueW(HKEY_CURRENT_USER, kPluginKey, L"DominoExe", RRF_RT_REG_SZ, nullptr, saved, &size) == ERROR_SUCCESS &&
           _wcsicmp(exe, saved) == 0;
}

static void SetPluginDomino(bool on) {   // off: the plugin asks again
    if (on == IsPluginDomino()) return;
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (on) RegSetKeyValueW(HKEY_CURRENT_USER, kPluginKey, L"DominoExe", REG_SZ, exe, (n + 1) * sizeof(wchar_t));
    else RegDeleteKeyValueW(HKEY_CURRENT_USER, kPluginKey, L"DominoExe");
}

// The same settings in the "Domino+" menu
static void NoteSettings();

static linkmenu::Values LinkValues() { return {g_set.amount, g_set.unit, g_set.offset, g_set.sendTempo != 0, g_dom.ok, g_set.catcher != 0,
                                                      g_set.catcherFl != 0, g_set.catcherFront != 0, g_set.showPlaying != 0}; }

static void KeepSettings() {
    SaveSettings();
    NoteSettings();
    SendOffsetSoon();
    Log("settings saved: pre-roll %d %s, tempo %s, recording offset %d ms", g_set.amount, g_set.unit ? "beat(s)" : "16th(s)",
        g_set.sendTempo ? "on" : "off", g_set.offset);
}

static void SetLinkValues(const linkmenu::Values& v) {
    g_set.amount = v.amount > 64 ? 64 : v.amount;
    g_set.unit = v.unit;
    g_set.offset = v.offset > kMaxOffset ? kMaxOffset : v.offset;
    g_set.sendTempo = v.tempo;
    bool told = v.catcher == (g_set.catcher != 0) && v.catcherFl == (g_set.catcherFl != 0) &&
                v.catcherFront == (g_set.catcherFront != 0);
    g_set.catcher = v.catcher;
    g_set.catcherFl = v.catcherFl;
    g_set.catcherFront = v.catcherFront;
    g_set.showPlaying = v.playing;
    KeepSettings();
    if (!told) TellCatcherAll();
}

#include "programs.h"
#include "loopmidi.h"
#include "prefs_page.h"

static LRESULT CALLBACK AfterWndProcHook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        auto c = (CWPRETSTRUCT*)lp;
        if (c->message == WM_SETFOCUS) NoteFront();   // before the click that brought the user here makes a note
        if (c->message == WM_INITDIALOG && !g_prefRoot && GetDlgItem(c->hwnd, ID_PAGES) && GetDlgItem(c->hwnd, ID_PAGE_PLACE))
            AddOurPage(c->hwnd);
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// ------------------------------------------------------- Domino in FL Studio's plugin window --
// The Domino Window plugin puts Domino's main window into its own and notes that window on it. When FL
// Studio crashes, Windows destroys everything in FL's windows, and Domino ends without asking to save.
// That can't be refused, but Domino still gets WM_NCDESTROY first. The add-on then makes Domino's own auto
// backup save the song, by sending it the backup's timer message. The plugin knows from the event
// DominoLinkGuard-<pid> that this works (not when auto backup is off: then there is no timer).
static const UINT_PTR kBackupTimer = 103;
static HWND g_backupWnd = nullptr;   // the window Domino's backup timer belongs to
typedef UINT_PTR(WINAPI* SetTimerFn)(HWND, UINT_PTR, UINT, TIMERPROC);
static SetTimerFn g_realSetTimer = nullptr;

static UINT_PTR WINAPI HookSetTimer(HWND w, UINT_PTR id, UINT ms, TIMERPROC proc) {
    if (w && id == kBackupTimer && !proc && ms >= 60000 && ms % 60000 == 0) {   // set in whole minutes
        if (!g_backupWnd) {
            char name[64];
            sprintf_s(name, "Local\\DominoLinkGuard-%lu", GetCurrentProcessId());
            CreateEventA(nullptr, TRUE, FALSE, name);   // stays open until Domino ends
        }
        g_backupWnd = w;
    }
    return g_realSetTimer(w, id, ms, proc);
}

static void NoteMainWindow(HWND w);

static void SaveIfHostIsGone() {
    HWND main = g_backupWnd;
    while (main && (GetWindowLongPtrA(main, GWL_STYLE) & WS_CHILD)) main = GetParent(main);
    HWND host = main ? (HWND)GetPropW(main, L"DominoWindowHost") : nullptr;
    if (!host || IsWindow(host)) return;   // Domino has its own window, or closes by itself
    HWND w = g_backupWnd;
    g_backupWnd = nullptr;
    SendMessageA(w, WM_TIMER, kBackupTimer, 0);
    Log("the plugin window is gone: saved a backup");
}

static LRESULT CALLBACK BeforeWndProcHook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        auto c = (CWPSTRUCT*)lp;
        NoteMainWindow(c->hwnd);
        if (c->message == WM_NCDESTROY && g_backupWnd) SaveIfHostIsGone();
        if (c->message == WM_COMMAND && g_prefRoot && c->hwnd == g_prefRoot && HIWORD(c->wParam) == BN_CLICKED) {
            if (LOWORD(c->wParam) == IDOK) {   // Preferences closed with OK: keep our settings too
                bool resized = g_pending.size != g_set.size;
                g_set = g_pending;
                SetPluginDomino(g_set.plugin);
                if (IsFile(g_set.fl) || g_set.fl.empty()) startfl::SetProgram(g_set.fl);
                g_moveKeyboard = true;
                KeepSettings();
                if (resized) AskForRestart();
            } else if (LOWORD(c->wParam) == IDCANCEL) {
                g_moveKeyboard = false;
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// ------------------------------------------------------------------ first start of Domino --
// Domino keeps its preferences per Windows user (IniFiles\<user>) and gives a new user its defaults. On
// that first start, once the main window is up, the add-on asks whether to load DominoLink.dmc. Yes does
// what File > Import Preferences does: start Domino again with /config"<file>" /wp<pid> and close this
// one; the new Domino waits for it, replaces IniFiles\<user> with the file's contents and starts.
static UINT_PTR g_firstStartTimer = 0;
static int g_firstStartTries = 0;

static BOOL CALLBACK FindMainWindow(HWND w, LPARAM out) {
    char title[256];
    if (GetWindowThreadProcessId(w, nullptr) != GetCurrentThreadId() || !IsWindowVisible(w) || GetWindow(w, GW_OWNER))
        return TRUE;
    int n = GetWindowTextA(w, title, sizeof title);
    if (n < 6 || strcmp(title + n - 6, "Domino") != 0) return TRUE;   // "Untitled [noname.dms] - Domino"
    *(HWND*)out = w;
    return FALSE;
}

static VOID CALLBACK FirstStartTimer(HWND, UINT, UINT_PTR, DWORD) {
    HWND main = nullptr;
    EnumWindows(FindMainWindow, (LPARAM)&main);
    if (!main && ++g_firstStartTries < 120) return;   // wait up to 30 s for the main window
    KillTimer(nullptr, g_firstStartTimer);
    if (!main) return;

    char exe[MAX_PATH], dmc[MAX_PATH], rel[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    strcpy_s(rel, exe);
    if (char* slash = strrchr(rel, '\\')) *slash = 0;
    strcat_s(rel, "\\..\\setup\\domino-settings\\DominoLink.dmc");
    if (!GetFullPathNameA(rel, MAX_PATH, dmc, nullptr) || GetFileAttributesA(dmc) == INVALID_FILE_ATTRIBUTES) {
        Log("first start: no %s, not asking", rel);
        return;
    }
    char msg[1024];
    sprintf_s(msg,
              "Load the Domino+ settings? Domino restarts.\n\n"
              "Later: File > Import Preferences >\n%s",
              dmc);
    if (MessageBoxA(main, msg, "Domino+", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        Log("first start: settings not loaded");
        return;
    }
    char cmd[3 * MAX_PATH];
    sprintf_s(cmd, "\"%s\" /config\"%s\" /wp%lu", exe, dmc, GetCurrentProcessId());
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(exe, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        Log("first start: couldn't start Domino again (error %lu)", GetLastError());
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    Log("first start: loading %s", dmc);
    PostMessageA(main, WM_CLOSE, 0, 0);
}

static bool g_restart = false;
static void StartAgain();
#include "controller.h"
#include "restart.h"
#include "in_domino.h"

// ------------------------------------------------------------------------------ start-up --
static DWORD g_mainThread = 0;
static bool g_uiReady = false, g_startDone = false;
typedef BOOL(WINAPI* GetMessageAFn)(LPMSG, HWND, UINT, UINT);
typedef BOOL(WINAPI* PeekMessageAFn)(LPMSG, HWND, UINT, UINT, UINT);
static GetMessageAFn g_realGetMessageA = nullptr;
static PeekMessageAFn g_realPeekMessageA = nullptr;

static BOOL CALLBACK NoteWindow(HWND w, LPARAM) {
    NoteMainWindow(w);
    return TRUE;
}

static void UiStart() {   // first time Domino's message loop runs, on its UI thread
    if (GetCurrentThreadId() != g_mainThread) return;
    AddMenu();
    if (g_uiReady) return;
    g_uiReady = true;
    InstallPreroll();
    FindMidiInSettings();
    EnumThreadWindows(g_mainThread, NoteWindow, 0);
    SetWindowsHookExA(WH_CALLWNDPROCRET, AfterWndProcHook, nullptr, g_mainThread);
    SetWindowsHookExA(WH_CALLWNDPROC, BeforeWndProcHook, nullptr, g_mainThread);
    if (HANDLE t = CreateThread(nullptr, 0, TempoThread, nullptr, 0, nullptr)) CloseHandle(t);
    loopstatus::Start();
    if (g_dom.self) SetTimer(nullptr, 0, 200, NextTempoTimer);
    if (g_newProfile && !strstr(GetCommandLineA(), "/config"))   // not while Domino imports or exports settings
        g_firstStartTimer = SetTimer(nullptr, 0, 250, FirstStartTimer);
    g_startDone = true;
}

static BOOL WINAPI HookGetMessageA(LPMSG m, HWND h, UINT a, UINT b) {
    UiStart();
    BOOL got = g_realGetMessageA(m, h, a, b);
    if (got > 0 && m->message == MM_MIM_LONGDATA) playing::Heard((MIDIHDR*)m->lParam);
    if (got > 0) loopstatus::Message(m);
    if (got > 0 && g_uiReady && GetCurrentThreadId() == g_mainThread) NoteInput(m);
    return got;
}

static BOOL WINAPI HookPeekMessageA(LPMSG m, HWND h, UINT a, UINT b, UINT r) {
    UiStart();
    BOOL got = g_realPeekMessageA(m, h, a, b, r);
    if (got && (r & PM_REMOVE) && m->message == MM_MIM_LONGDATA) playing::Heard((MIDIHDR*)m->lParam);
    if (got && (r & PM_REMOVE)) loopstatus::Message(m);
    if (got && (r & PM_REMOVE) && g_uiReady && GetCurrentThreadId() == g_mainThread) NoteInput(m);
    return got;
}

extern "C" __declspec(dllexport) const DominoLinkApi* DominoLinkGet() {   // on Domino's UI thread; null while Domino still starts
    if (!g_startDone || (g_dom.ok && !g_main)) return nullptr;
    static char dir[MAX_PATH];
    static DominoLinkApi api;
    strcpy_s(dir, g_syncIni);
    if (char* slash = strrchr(dir, '\\')) *slash = 0;
    api = {g_dom.ok, g_dom.offPlaying, g_dom.offPlayhead, g_dom.offSong, g_main, dir, Send};
    return &api;
}

// The numbers beside MEAS and TEMPO: the English Domino asks for MS Sans Serif, the original for MS Gothic.
typedef decltype(&CreateFontA) CreateFontAFn;
static CreateFontAFn g_realCreateFont = nullptr;
static HFONT WINAPI HookCreateFont(int h, int w, int e, int o, int weight, DWORD italic, DWORD underline, DWORD strike, DWORD charset,
                                   DWORD out, DWORD clip, DWORD quality, DWORD pitch, LPCSTR face) {
    if (h == 15 && weight == FW_BOLD && face && !strcmp(face, "MS Sans Serif")) face = "MS Gothic";
    return g_realCreateFont(h, w, e, o, weight, italic, underline, strike, charset, out, clip, quality, pitch, face);
}

// Domino turns its text into Unicode with the page of the user's regional format, but the text has the system's page. With
// different ones Japanese names were unreadable. The arrow keys are always Japanese, on any system: "Ctrl+" 81 A9.
typedef decltype(&MultiByteToWideChar) ToWideFn;
static ToWideFn g_realToWide = MultiByteToWideChar;
static int WINAPI HookToWide(UINT page, DWORD flags, LPCCH s, int n, LPWSTR out, int room) {
    if (page != CP_THREAD_ACP || !s || !n) return g_realToWide(page, flags, s, n, out, room);
    int size = n < 0 ? (int)strlen(s) + 1 : n, from = 0;
    std::wstring w;
    auto add = [&](int begin, int end) {
        int k = end > begin ? g_realToWide(CP_ACP, flags, s + begin, end - begin, nullptr, 0) : 0;
        if (k <= 0) return;
        size_t old = w.size();
        w.resize(old + k);
        g_realToWide(CP_ACP, flags, s + begin, end - begin, &w[old], k);
    };
    for (int i = 0; i + 1 < size; i++) {
        BYTE key = (BYTE)s[i + 1];
        char next = i + 2 < size ? s[i + 2] : 0;
        if ((BYTE)s[i] != 0x81 || key < 0xA8 || key > 0xAB || (i && s[i - 1] != '+' && s[i - 1] != '(') || (next && next != ')')) continue;
        add(from, i);
        w += L"\x2192\x2190\x2191\x2193"[key - 0xA8];   // right, left, up, down
        from = ++i + 1;
    }
    add(from, size);
    int all = (int)w.size();
    if (!room) return all;
    memcpy(out, w.data(), min(all, room) * sizeof(wchar_t));   // also if there isn't enough room: Domino leaves out the 0
    if (all <= room) return all;
    SetLastError(ERROR_INSUFFICIENT_BUFFER);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(instance);
    g_mainThread = GetCurrentThreadId();
    UseDominoSize(instance);
    pluginstart::Begin();
    connect::Begin(instance);
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_qpcScale = 1.0 / (double)f.QuadPart;
    InitializeCriticalSection(&g_ticksLock);
    InitializeCriticalSection(&g_portsLock);
    g_ticksEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    FindIniFiles();
    LoadSettings();
    GetPrivateProfileStringA("MTCMaster", "MidiDeviceName", "SysEx", g_syncPort, sizeof g_syncPort, g_syncIni);
#ifdef DOMINO_LINK_TEST
    fake::Install(PatchImport);
#endif
    g_realCreateFont = CreateFontA;
    PatchImport("GDI32.dll", "CreateFontA", (void*)&HookCreateFont);
    PatchImport("KERNEL32.dll", "MultiByteToWideChar", (void*)&HookToWide);
    g_realOpen = (MidiOutOpenFn)PatchImport("WINMM.dll", "midiOutOpen", (void*)&HookMidiOutOpen);
    if (!g_realOpen) g_realOpen = (MidiOutOpenFn)GetProcAddress(GetModuleHandleA("winmm.dll"), "midiOutOpen");
    g_realGetMessageA = (GetMessageAFn)PatchImport("USER32.dll", "GetMessageA", (void*)&HookGetMessageA);
    g_realPeekMessageA = (PeekMessageAFn)PatchImport("USER32.dll", "PeekMessageA", (void*)&HookPeekMessageA);
    g_realSetTimer = (SetTimerFn)PatchImport("USER32.dll", "SetTimer", (void*)&HookSetTimer);
    g_realShortMsg = (MidiOutShortMsgFn)PatchImport("WINMM.dll", "midiOutShortMsg", (void*)&HookMidiOutShortMsg);
    g_realClose = (MidiOutCloseFn)PatchImport("WINMM.dll", "midiOutClose", (void*)&HookMidiOutClose);
    if (!g_realShortMsg) g_realShortMsg = (MidiOutShortMsgFn)GetProcAddress(GetModuleHandleA("winmm.dll"), "midiOutShortMsg");
    if (!g_realClose) g_realClose = (MidiOutCloseFn)GetProcAddress(GetModuleHandleA("winmm.dll"), "midiOutClose");
    g_midiInHooked = HookMidiIn(PatchImport);
    Log("Domino Link add-on " DOMINO_PLUS_VERSION " loaded (settings: %s; message loop hook %s; MIDI hook %s)", g_ini,
        g_realGetMessageA || g_realPeekMessageA ? "ok" : "MISSING", g_realShortMsg ? "ok" : "MISSING");
    return TRUE;
}
