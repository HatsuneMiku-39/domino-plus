// Live sync, Domino's side (included by domino_live_addon.cpp).
//
// While the Domino Live plugin runs in FL Studio, the add-on looks for changes of the song 20 times a second
// and gives the plugin all notes when there is one. To read the song it lets Domino save it to a temporary
// file with the function Domino's own auto backup uses, reads it (dms.h) and deletes it. That doesn't touch
// the user's file, the backups or "modified".
//   * Edits, undo and redo are counted by Domino itself. Mute and solo aren't, so the song is also read again
//     shortly after a click or a key.
//   * While Domino and FL both play, FL plays the notes from its own patterns. The add-on then keeps Domino
//     from sending the same notes; controllers and pitch bend still go out, and so do notes FL doesn't have.
// The functions are found by their code. If that doesn't match (another Domino build), live sync stays off.
#pragma once
#include "../../live-sync/src/live_share.h"

namespace live {

typedef bool (*SaveFn)(void* song, char** path);   // the path is a CString by value: Domino releases it
static struct {
    bool ok = false;
    BYTE** app = nullptr;                          // Domino's main object, the one the commands get
    int offSong = 0, offUndo = 0, offPath = 0;
    SaveFn save = nullptr;
    void* (*strings)() = nullptr;                  // the manager every CString needs
} f;

static LiveShare* g_share = nullptr;
static LiveTracks* g_tracks = nullptr;
static HWND g_main = nullptr;
static volatile ULONGLONG g_input = 0;             // last click, key or command
static volatile LONG g_inputs = 0;                 // how many of them
static LONG g_inputsRead = 0;
static ULONGLONG g_next = 0;
static int g_failures = 0;
static std::vector<LiveNote> g_notes;              // what FL was given last
static int g_ppq = 0;
static char g_outIni[MAX_PATH];                    // Domino's MidiOut.ini

struct State {                                     // changes with every edit, undo, redo and opened song
    void* song; void* top; LONGLONG undo, redo, bytes; LONG edits, sinceBackup;
};
static State g_state = {};

static BYTE* Find(BYTE* p, size_t n, const char* pattern, size_t length) {
    for (size_t i = 0; i + length <= n; i++)
        if (Bytes(p + i, pattern)) return p + i;
    return nullptr;
}

// Domino's auto backup:  mov r13,[APP] / call STRINGS / mov rcx,rax / test rax,rax / je ...
//   ... mov rcx,[r13+PATH] / sub rcx,18h / call ...      ... mov rax,[r13+UNDO] / cmp dword [rax+88h],0 / jne / cmp byte [rax+8Ch],0
//   ... lea rdx,[path] / mov rcx,[r13+SONG] / call SAVE / test al,al / je ...
static bool FindInternals() {
    BYTE *base = (BYTE*)GetModuleHandleA(nullptr), *text;
    size_t size;
    if (!FindSection(base, ".text", &text, &size)) return false;
    for (size_t i = 0; i + 0x600 < size; i++) {
        BYTE* p = text + i;
        if (p[0] != 0x4C || p[1] != 0x8B || p[2] != 0x2D) continue;
        if (!Bytes(p, "4C 8B 2D .. .. .. .. E8 .. .. .. .. 48 8B C8 48 85 C0 0F 84")) continue;
        BYTE* path = Find(p + 24, 0x80, "49 8B 8D .. .. .. .. 48 83 E9 18 E8", 12);
        BYTE* undo = Find(p + 24, 0x200, "49 8B 85 .. .. .. .. 83 B8 88 00 00 00 00 75 .. 80 B8 8C 00 00 00 00", 23);
        BYTE* save = undo ? Find(undo, 0x380, "48 8D 55 .. 49 8B 8D .. .. .. .. E8 .. .. .. .. 84 C0 74", 19) : nullptr;
        if (!path || !undo || !save) continue;
        if (f.app) return Log("live sync off: more than one match"), f.app = nullptr, false;
        f.app = (BYTE**)(p + 7 + *(int*)(p + 3));
        f.strings = (void* (*)())(p + 12 + *(int*)(p + 8));
        f.offPath = *(int*)(path + 3);
        f.offUndo = *(int*)(undo + 3);
        f.offSong = *(int*)(save + 7);
        f.save = (SaveFn)(save + 16 + *(int*)(save + 12));
    }
    if (!f.app) return Log("live sync off: Domino's backup function not found"), false;
    if (!InImage(f.app) || !InImage((void*)f.save) || !InImage((void*)f.strings) || !g_dom.ok || f.offSong != g_dom.offSong ||
        f.offPath <= 0 || f.offPath > 0x10000 || f.offUndo <= 0 || f.offUndo > 0x10000)
        return Log("live sync off: unexpected offsets"), false;
    return true;
}

static bool GetState(State& s) {
    BYTE* app = *f.app;
    if (!app) return false;
    BYTE* undo = *(BYTE**)(app + f.offUndo);
    memset(&s, 0, sizeof s);
    s.song = *(void**)(app + f.offSong);
    if (!undo || !s.song) return false;
    s.top = *(void**)(undo + 0x18);
    s.undo = *(LONGLONG*)(undo + 0x20);
    s.redo = *(LONGLONG*)(undo + 0x58);
    s.bytes = *(LONGLONG*)(undo + 0x78);
    s.edits = *(LONG*)(undo + 0x80);
    s.sinceBackup = *(LONG*)(undo + 0x88);
    return true;
}

static bool Alive() { return g_share && GetTickCount64() - (ULONGLONG)g_share->alive < kLiveTimeout; }
static bool Playing() { return *f.app && (*f.app)[g_dom.offPlaying] != 0; }

static bool ReadSong(void* song, dms::Song& out, bool sources = false) {
    char path[MAX_PATH];
    DWORD n = GetTempPathA(MAX_PATH, path);
    if (!n || n > MAX_PATH - 40) return false;
    sprintf_s(path + n, sizeof path - n, "DominoLinkLive-%lu.dms", GetCurrentProcessId());
    // Domino shows a message when it can't write a file, so try that first
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    static struct { void* manager; int length, room; volatile LONG users; LONG unused; char text[MAX_PATH]; } str;
    static_assert(offsetof(decltype(str), text) == 24, "CString's layout");
    str.manager = f.strings();
    str.length = str.room = (int)strlen(path);
    str.users = 1000;                              // never freed by Domino
    strcpy_s(str.text, path);
    char* arg = str.text;
    bool ok = f.save(song, &arg);
    std::vector<uint8_t> file, raw;
    if (ok) {
        h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        LARGE_INTEGER size = {};
        DWORD got = 0;
        if (h != INVALID_HANDLE_VALUE) {
            if (GetFileSizeEx(h, &size) && size.QuadPart > 0 && size.QuadPart < (256 << 20)) {
                file.resize((size_t)size.QuadPart);
                if (!ReadFile(h, file.data(), (DWORD)file.size(), &got, nullptr)) got = 0;
            }
            CloseHandle(h);
        }
        ok = got && got == file.size() && dms::Unpack(file.data(), file.size(), raw) && dms::Read(raw, out, sources);
    }
    DeleteFileA(path);
    return ok;
}

// "A1 Lead", "A01 - Lead" or "a1: Lead" on port A, channel 1 is "Lead": FL's channel already starts with its code.
static std::wstring TrackName(const dms::Track& t) {
    wchar_t w[256];
    int n = t.name.empty() ? 0 : MultiByteToWideChar(CP_ACP, 0, t.name.data(), (int)(std::min)(t.name.size(), (size_t)255), w, 255);
    std::wstring s;
    for (int i = 0; i < n && w[i]; i++) if (w[i] >= 32) s += w[i];
    auto trim = [&] {
        size_t a = s.find_first_not_of(L" \x3000"), b = s.find_last_not_of(L" \x3000");
        s = a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
    };
    trim();
    for (const wchar_t* form : {L"%c%02d", L"%c%d"}) {
        wchar_t code[8];
        swprintf_s(code, form, L'A' + t.port, t.channel + 1);
        size_t k = wcslen(code);
        if (_wcsnicmp(s.c_str(), code, k) || (s.size() > k && !wcschr(L" \x3000-_:.,", s[k]))) continue;
        s.erase(0, (std::min)(s.find_first_not_of(L" \x3000-_:.,", k), s.size()));
        trim();
        break;
    }
    if (s.size() > 47) s.resize(IS_HIGH_SURROGATE(s[46]) ? 46 : 47);
    return s;
}
static void ShareNames(const dms::Song& song) {
    if (!g_tracks) return;
    static wchar_t names[256][48];
    BYTE there[256] = {};
    memset(names, 0, sizeof names);
    for (int turn = 0; turn < 2; turn++)            // of several tracks on one channel: one with notes first
        for (const dms::Track& t : song.tracks) {
            if (t.conductor || t.port < 0 || t.port > 15 || t.channel < 0 || t.channel > 15) continue;
            there[t.port * 16 + t.channel] = 1;
            std::wstring name = TrackName(t);
            wchar_t(&to)[48] = names[t.port * 16 + t.channel];
            if (!_wcsicmp(name.c_str(), L"Setup")) continue;   // a new song has it on A01, beside the real A01: not an instrument's name
            if (!to[0] && turn == (t.notes ? 0 : 1)) wcscpy_s(to, name.c_str());
        }
    if (g_tracks->version && !memcmp(names, g_tracks->names, sizeof names) && !memcmp(there, g_tracks->there, sizeof there)) return;
    InterlockedIncrement(&g_tracks->lock);
    memcpy(g_tracks->names, names, sizeof names);
    memcpy(g_tracks->there, there, sizeof there);
    g_tracks->version++;
    InterlockedIncrement(&g_tracks->lock);
}

static bool Check(const State& now) {
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    dms::Song song;
    if (!ReadSong(now.song, song)) {
        if (++g_failures == 3) Log("live sync: Domino's song can't be read");
        if (g_failures >= 3) InterlockedExchange(&g_share->failed, 1);
        g_next = GetTickCount64() + 2000;
        return false;
    }
    g_failures = 0;
    InterlockedExchange(&g_share->failed, 0);
    ShareNames(song);
    const char* path = *(const char**)(*f.app + f.offPath);
    if (!path) path = "";
    bool first = !g_share->version, renamed = strncmp(path, g_share->path, sizeof g_share->path - 1) != 0;
    bool changed = first || song.ppq != g_ppq || song.notes != g_notes;
    if (changed || renamed) {
        // opening a song (or File > New) empties the undo list; "save as" and undoing everything don't
        bool opened = !first && changed && !now.undo && !now.redo && (renamed || g_state.undo || g_state.redo);
        g_notes.swap(song.notes);
        g_ppq = song.ppq;
        InterlockedIncrement(&g_share->lock);
        g_share->ppq = g_ppq;
        g_share->noteCount = (uint32_t)g_notes.size();
        if (g_notes.size() <= kLiveMaxNotes && !g_notes.empty()) memcpy(g_share->notes, g_notes.data(), g_notes.size() * sizeof(LiveNote));
        strncpy_s(g_share->path, path, _TRUNCATE);
        if (opened) g_share->song++;
        g_share->version++;
        InterlockedIncrement(&g_share->lock);
    }
    QueryPerformanceCounter(&t1);
    double ms = (t1.QuadPart - t0.QuadPart) * g_qpcScale * 1000;
    if (first) Log("live sync on: %zu notes, read in %.1f ms", g_notes.size(), ms);
    g_next = GetTickCount64() + (ULONGLONG)(ms * 3);   // at most a quarter of Domino's time, however big the song is
    return true;
}

// ----------------------------------------------------------------------- where Domino is playing --
// The object behind Domino's "playing" flag: exact position (double, in ticks), loop range, and the track when only
// one is played (Play Track, Play Bar, Loop Bar).
static const int kPlayerPos = 0x28, kPlayerLoop = 0x88, kPlayerTrack = 0xA0;
static ULONGLONG g_runSince = 0;
static DWORD g_uiThread = 0;

static double Now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * g_qpcScale * 1000; }

static BYTE* Player() {
    BYTE* app = *f.app;
    return app ? *(BYTE**)(app + g_dom.offPlaying - 8) : nullptr;
}

static void Watch() {                              // from the thread below and with everything Domino sends
    static SRWLOCK lock = SRWLOCK_INIT;
    static double last = 0, lastTime = 0, since = 0;
    if (!f.ok || !g_share || !Alive()) return;
    AcquireSRWLockExclusive(&lock);
    LiveShare* s = g_share;
    BYTE* player = Player();
    if (!player || !Playing()) {
        InterlockedExchange(&s->running, 0);
    } else {
        double pos = *(volatile double*)(player + kPlayerPos), now = Now();
        int from = *(volatile int*)(player + kPlayerLoop), to = *(volatile int*)(player + kPlayerLoop + 4), ppq = g_ppq > 0 ? g_ppq : 480;
        if (to <= from) from = to = 0;
        bool starts = !s->running, jumps = false;
        int tick = *(volatile int*)(*f.app + g_dom.offPlayhead);
        double most = (now - lastTime) * ppq / 100 + ppq / 8;   // further than 600 beats a minute: a jump
        if (starts) {
            last = tick;
            since = now;
        } else if (now - since < 100 && (pos < last - 1 || pos > last + most)) {
            pos = last;                            // the position is still the one of the last time it played
        } else if (pos < last - 1 || pos > last + most) {
            bool loops = to && pos < last && last > to - most && pos >= from - 1 && pos < from + most;
            jumps = !loops;
            int grid = ppq / 4;                    // seen a few ms late: when it was a 16th note, go exactly there
            tick = (int)pos;
            if (tick % grid < ppq / 25) tick -= tick % grid;
        }
        if (!starts) last = pos;
        lastTime = now;
        s->pos = (LONG)last;
        s->loopStart = from;
        s->loopEnd = to;
        if (starts || jumps) {
            g_runSince = GetTickCount64();
            s->runTick = tick;
            MemoryBarrier();
            InterlockedIncrement(&s->run);
        }
        InterlockedExchange(&s->running, *(volatile int*)(player + kPlayerTrack) >= 0 ? 2 : 1);
    }
    ReleaseSRWLockExclusive(&lock);
}

static void SendLive() {                           // tells the FL script whether the plugin starts, moves and stops FL
    BYTE data[] = {0xF0, 0x7D, 0x12, (BYTE)(Alive() && g_share->follow ? 1 : 0), 0xF7};
    g_dom.send(data, sizeof data);
}

static DWORD WINAPI WatchThread(LPVOID) {
    LONG told = 0;
    for (;;) {
        Sleep(Alive() ? 4 : 100);
        Watch();
        LONG follow = Alive() && g_share->follow;
        if (follow != told) {
            told = follow;
            SendLive();
        }
    }
}

// ------------------------------------------------------------------- notes FL plays by itself --
struct Out { HMIDIOUT h; char device[MAXPNAMELEN]; int port; };
static Out g_outs[32];
static SRWLOCK g_outLock = SRWLOCK_INIT;
static BYTE g_kept[16][256];                       // bit per key and channel: this note was kept back

static char g_portNames[16][MAXPNAMELEN];          // the device of each of Domino's ports A..P
static int PortOf(const char* device) {
    for (int i = 0; i < 16; i++) if (g_portNames[i][0] && !strcmp(g_portNames[i], device)) return i;
    return -1;
}

typedef MMRESULT(WINAPI* GetIDFn)(HMIDIOUT, LPUINT);
typedef MMRESULT(WINAPI* GetDevCapsFn)(UINT_PTR, LPMIDIOUTCAPSA, UINT);
static GetIDFn g_getID = nullptr;                  // as Domino.exe calls them
static GetDevCapsFn g_getDevCaps = nullptr;

static void Opened(HMIDIOUT h) {                   // Domino had its ports open before live sync started: known when it sends something
    MIDIOUTCAPSA caps;
    UINT device = 0;
    if (!g_getID || !g_getDevCaps || g_getID(h, &device) != MMSYSERR_NOERROR || g_getDevCaps(device, &caps, sizeof caps) != MMSYSERR_NOERROR) return;
    AcquireSRWLockExclusive(&g_outLock);
    for (Out& o : g_outs)
        if (!o.h || o.h == h) {
            o.h = h;
            strcpy_s(o.device, caps.szPname);
            o.port = PortOf(caps.szPname);
            break;
        }
    ReleaseSRWLockExclusive(&g_outLock);
}
static void Closed(HMIDIOUT h) {
    AcquireSRWLockExclusive(&g_outLock);
    for (Out& o : g_outs)
        if (o.h == h) o = {};
    ReleaseSRWLockExclusive(&g_outLock);
}
static void FindPorts() {
    char names[16][MAXPNAMELEN], section[] = "PortA";
    for (int i = 0; i < 16; i++, section[4]++) GetPrivateProfileStringA(section, "DevName", "", names[i], MAXPNAMELEN, g_outIni);
    AcquireSRWLockExclusive(&g_outLock);
    memcpy(g_portNames, names, sizeof names);
    for (Out& o : g_outs) o.port = o.h ? PortOf(o.device) : -1;
    ReleaseSRWLockExclusive(&g_outLock);
}

static bool Drop(HMIDIOUT h, DWORD msg) {          // called for everything Domino sends, also on its play thread
    BYTE kind = msg & 0xF0, channel = msg & 0x0F, key = (msg >> 8) & 0x7F, velocity = (msg >> 16) & 0x7F;
    if ((kind != 0x80 && kind != 0x90) || !g_share) return false;
    int port = -1;
    bool known = false;
    for (int i = 0; i < 2 && !known; i++) {
        if (i) Opened(h);
        AcquireSRWLockShared(&g_outLock);
        for (Out& o : g_outs)
            if (o.h == h) port = o.port, known = true;
        ReleaseSRWLockShared(&g_outLock);
    }
    if (port < 0) return false;
    BYTE &kept = g_kept[port][(channel << 4 | key >> 3) & 0xFF], bit = (BYTE)(1 << (key & 7));
    int part = port * 16 + channel;
    bool played = GetCurrentThreadId() != g_uiThread;   // not a note you click in the piano roll meanwhile
    bool keep = kind == 0x90 && velocity ? played && g_share->running == 1 && g_share->follow && (g_share->parts[part >> 5] >> (part & 31) & 1) &&
                                               Alive() && (g_share->playing || GetTickCount64() - g_runSince < 700)
                                         : (kept & bit) != 0;   // the end of a note that was kept back
    if (keep && kind == 0x90 && velocity) kept |= bit;
    else kept &= ~bit;
    return keep;
}

// ----------------------------------------------------------------------------------- the timer --
}  // namespace live
#include "live_import.h"
namespace live {

static VOID CALLBACK Timer(HWND, UINT, UINT_PTR, DWORD) {
    static bool busy = false;
    static ULONGLONG ports = 0;
    if (busy) return;
    if (!IsWindow(g_main) || !Alive()) return;
    ULONGLONG now = GetTickCount64();
    if (now - ports > 1000) {
        ports = now;
        FindPorts();
    }
    if (!IsWindowEnabled(g_main) || now < g_next) return;   // a dialog is open: the song may be half loaded
    State s;
    if (!GetState(s)) return;
    LONG inputs = g_inputs;
    bool edited = memcmp(&s, &g_state, sizeof s) != 0, touched = inputs != g_inputsRead && now - g_input > 200;
    LONG request = g_share->request, edit = g_share->edit;
    if (edit != g_share->edited && !edited && g_share->version) {
        busy = true;
        if (Import(s)) edited = GetState(s);       // read the song again at once, and only then answer
        busy = false;
    }
    if (!edited && !touched && g_share->version && request == g_share->answered) return;
    busy = true;
    g_inputsRead = inputs;
    if (Check(s)) InterlockedExchange(&g_share->answered, request);
    g_state = s;
    if (g_editDone) {
        g_editDone = false;
        InterlockedExchange(&g_share->edited, edit);
    }
    busy = false;
}

static void Input(UINT msg) {
    if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK ||
        msg == WM_RBUTTONUP || msg == WM_COMMAND) {
        g_input = GetTickCount64();
        InterlockedIncrement(&g_inputs);
    }
}

static void Start(const char* iniDir) {            // on Domino's UI thread
    sprintf_s(g_outIni, "%s\\MidiOut.ini", iniDir);
    FindPorts();
    if (!FindInternals()) return;
    FindEditor();
    BYTE* player = Player();
    if (player && !InImage(*(void**)player)) return Log("live sync off: unexpected player");
    g_uiThread = GetCurrentThreadId();
    g_main = g_dom.window;
    wchar_t name[64];
    LiveName(name, GetCurrentProcessId());
    HANDLE m = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)kLiveBytes, name);
    LiveShare* s = m ? (LiveShare*)MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 0) : nullptr;
    if (!s) return Log("live sync off: no shared memory");
    LiveTracksName(name, GetCurrentProcessId());
    HANDLE names = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(LiveTracks), name);
    g_tracks = names ? (LiveTracks*)MapViewOfFile(names, FILE_MAP_ALL_ACCESS, 0, 0, 0) : nullptr;
    if (g_tracks) g_tracks->magic = kLiveMagic;
    s->magic = kLiveMagic;
    f.ok = true;
    g_share = s;
    SetTimer(nullptr, 0, 50, Timer);
    if (HANDLE t = CreateThread(nullptr, 0, WatchThread, nullptr, 0, nullptr)) CloseHandle(t);
    Log("live sync ready");
}

}  // namespace live
