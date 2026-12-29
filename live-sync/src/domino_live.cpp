// Domino Live: a native FL Studio plugin (effect, x64) that shows Domino in its window, like the Domino Window
// plugin, and keeps FL Studio's patterns equal to the song that is open in Domino. Experimental.
//
//   Domino add-on (live_export.h)  -- all notes, in shared memory -->  this plugin  -->  FL's piano rolls
//   Domino add-on (live_import.h)  <--  only the changes  --  this plugin  <--  the project, when it is saved in FL
//
//   * Each Domino channel has an FL channel (named A01..P16, or on a mixer track with that name) and a pattern
//     named A01..P16 as well ("Domino A01" in older projects). Only these patterns are ever written. The template
//     has them, with a clip each in the playlist: scripts and plugins can't place clips.
//   * Domino's track names follow the code in both names: "A01 Bass".
//   * When notes change, only the changed channels are written, each as a whole (one undo step each in FL).
//   * FL starts, jumps, loops and stops together with Domino and plays these notes itself; Domino keeps them to
//     itself then, so nothing sounds twice. (Play Track, Play Bar and Loop Bar are Domino's alone.)
//   * Back from FL to Domino: FL has no way to read a piano roll, so the project file is read after each save (never
//     written). A stamp in the plugin's own data tells which save the file is from. The notes are compared with what
//     FL was given last, and the differences go to Domino. The same notes changed in both: the user is asked.
//   * The pattern decides which part a note belongs to. FL draws on the channel that is selected, so when a part's
//     pattern is opened in the piano roll, its channel is selected; notes that are still on the catcher or on another
//     part's channel count as well, and are moved to the right channel once Domino has them.
//   * A part that was changed in FL and not saved yet is not written. FL's undo history shows that there was a change,
//     the selected pattern and the focused window show where.
//   * A project remembers its Domino song. With another song open in Domino, nothing is written until the
//     user says so.
#include "../../fl-plugin/src/domino_view.h"
#include "connect_share.h"
#include "fl_plugin.h"
#include "fl_python.h"
#include "live_share.h"
#include "merge.h"
#include "names.h"
#include "projects.h"
#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

static FlPlugInfo g_info = {1, "Domino Live", "Domino Live", FPF_WantNewTick | FPF_NewVoiceParams | FPF_CantSmartDisable, 0, 0, 0, 0, {}};
enum { ID_LIVE = 200, ID_SEND, ID_LIVE_STATUS, ID_USE_DOMINO, ID_USE_FL };
static const char kState[] = "DominoLive2", kStateOld[] = "DominoLive1";

struct Saved {                                     // the plugin's data in the project; the first version had no stamp
    char kind[12];
    int w, h, on, bound;
    char path[260];
    uint64_t content, written[256];
    uint64_t stamp;                                // another one with every save
};

static const char kOldPattern[] = "Domino ";       // patterns were called "Domino A01" first
static int PatternPart(const std::string& name, bool& old) {
    old = !name.compare(0, 7, kOldPattern);
    return PartOf(name.c_str() + (old ? 7 : 0));
}
// Of several patterns for one part: the first one with the old name, else the first. Old projects keep theirs that way.
struct Pick {
    int pattern = 0;
    bool old = false, alone = true;                // alone: it is still the one when it loses its old name
    void Add(int number, bool isOld) {             // in the order of their numbers
        if (!pattern) pattern = number, old = isOld;
        else if (isOld && !old) pattern = number, old = true, alone = false;
    }
};
static std::string PyText(const std::string& s) {  // as Python code
    std::string hex;
    char h[3];
    for (unsigned char k : s) sprintf_s(h, "%02x", k), hex += h;
    return "bytes.fromhex('" + hex + "').decode('utf-8', 'replace')";
}
static uint64_t Hash(const void* data, size_t n, uint64_t h = 14695981039346656037ull) {
    for (const uint8_t* p = (const uint8_t*)data; n; n--) h = (h ^ *p++) * 1099511628211ull;
    return h;
}
static std::wstring Wide(const char* text, UINT page = CP_UTF8) {
    wchar_t w[600];
    return MultiByteToWideChar(page, 0, text, -1, w, 600) ? w : L"";
}
static uint64_t Hash(const merge::Notes& v) { return v.empty() ? 0 : Hash(v.data(), v.size() * sizeof(flp::Note)); }
static const char* FileName(const char* path) {    // the path is in the Windows code page
    const char* name = path;
    for (const char* p = path; *p; p = CharNextA(p))
        if (*p == '\\' || *p == '/') name = p + 1;
    return name;
}

struct Live;
static Live* g_active = nullptr;                   // only one plugin in the project does the work

struct Live : FlPlugin {
    FlHost* host;
    Plugin view;
    bool warn = false;
    std::wstring shown;

    // Domino
    HANDLE domino = nullptr, map = nullptr;
    DWORD seenPid = 0;                             // a Domino without the shared memory, and since when
    ULONGLONG seenSince = 0;
    LiveShare* volatile share = nullptr;
    LiveShare* old = nullptr;                      // of a Domino that is gone; NewTick could still be using it
    HANDLE oldMap = nullptr;
    LONG version = 0, song = 0;
    std::vector<LiveNote> notes;
    int ppq = 480;
    char path[260] = "";
    uint64_t content = 0;                          // hash of all notes
    bool tooMany = false;

    // FL
    struct Slot { int channel = -1, pattern = 0; };
    Slot slots[256];
    bool scripts = false, recording = false, songMode = true;
    bool oldScript = false;                        // the Domino Link script would start and move FL as well
    int flPpq = 0, lastPart = -1;
    Kept kept;                                     // channels whose name lost its "A01" to an instrument
    double flTempo = 120;
    LONG run = 0, running = 0, looped[2] = {0, 0};   // what FL was told last
    bool loopSet = false;
    int apart = 0;                                 // how often in a row FL was found somewhere else than Domino
    ULONGLONG nextTable = 0, nextState = 0, nextFind = 0;

    // saved in the project
    bool on = true, bound = false;                 // bound: this project belongs to the song below
    char boundPath[260] = "";
    uint64_t boundContent = 0;
    uint64_t written[256] = {};                    // hash of what FL's pattern was given last, 0 = no notes, 1 = write it anyway

    // the way back
    typedef std::shared_ptr<const merge::Notes> NotesPtr;
    NotesPtr base[256];                            // what written[] is the hash of; empty pointer = not known
    int writes[256] = {};                          // +1 whenever FL's pattern is written
    struct Save { uint64_t stamp; ULONGLONG time; NotesPtr base[256]; uint64_t written[256]; int writes[256]; };
    std::vector<Save> saves;                       // how it was when FL saved, until the file with that stamp is there
    bool opened = false;                           // it's the project that was just opened: nothing is written until it was read
    ULONGLONG lookUntil = 0, nextLook = 0;
    WIN32_FILE_ATTRIBUTE_DATA seenFile = {};
    bool noFile = false;
    struct Found { bool on, ask, noTrack, useFl; NotesPtr now, before; uint64_t written; int writes; } found[256] = {};   // changed in FL
    bool sent = false, compare = false, refused = false;   // waiting for Domino; look at found[] again; Domino can't do it
    std::vector<int> sentParts;
    ULONGLONG retry = 0;
    ULONGLONG dirty[256] = {};                     // changed in FL after the last save: when
    int undo[3] = {}, held = -1;                   // FL's undo history; a part that waits for a save
    bool undoKnown = false;
    ULONGLONG lastState = 0;
    std::vector<std::string> channelNames;
    LiveTracks* tracks = nullptr;                  // the names of Domino's tracks; null: an older Domino
    HANDLE tracksMap = nullptr;
    LONG tracksVersion = 0;
    BYTE hasTrack[256] = {};                       // Domino has a track for it
    std::string names[256];                        // what channels and patterns should be called after "A01"
    std::string named[256], namedPattern[256];     // and what they were given
    std::string patternNames[256];                 // of the parts' patterns
    bool patternFree[256] = {};                    // it can lose the "Domino " of older projects
    std::vector<std::pair<int, std::string>> stray[256];   // channels that have notes of this part, to be emptied: place, name
    bool elsewhere[256] = {};                      // it only has notes on channels that aren't Domino's
    int shownPattern = 0, picked = -1;             // the pattern in the piano roll, the channel that was selected for it
    bool turn = false;                             // the piano roll still shows the channel from before

    bool paused = false, settled = false;          // settled: FL has everything, nothing to compare
    // Domino's "Connect Domino Live"
    ConnectShare* line = nullptr;                  // of the connected Domino; null: none, or one from before there was Connect
    HANDLE lineMap = nullptr;
    DWORD linePid = 0, sharePid = 0;
    LONG commands = 0;                             // from its menu, done already
    HWND asked = nullptr;                          // the Domino in our window that was asked to connect
    bool canConnect = false;                       // the Domino that is there has Connect: it also has the settings
    std::wstring told;
    std::vector<LiveNote> part[256];

    Live(FlHost* h, intptr_t tag) : host(h) {
        hostTag = tag;
        info = &g_info;
        view.owner = this;
        view.sizeWindow = [](Plugin*, int, int) { return true; };
        view.addControls = [](Plugin* p) { ((Live*)p->owner)->AddControls(); };
        view.addItems = [](Plugin* p, HMENU m) { ((Live*)p->owner)->AddItems(m); };
        view.command = [](Plugin* p, int id) { ((Live*)p->owner)->Command(id); };
        view.color = [](Plugin* p, HDC dc, HWND c) -> LRESULT {
            Live* l = (Live*)p->owner;
            if (c != p->extraStatus || !l->warn) return 0;
            SetTextColor(dc, RGB(176, 60, 0));
            SetBkMode(dc, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        };
        if (!g_active) g_active = this;
    }

    // ------------------------------------------------------------------------------ window --
    void AddControls() {
        view.extraButton = AddControl(&view, L"BUTTON", L"Use this song", ID_SEND);
        view.extraButton2 = AddControl(&view, L"BUTTON", L"Use FL's", ID_USE_FL);
        view.extraStatus = AddControl(&view, L"STATIC", L"", ID_LIVE_STATUS);
        view.showExtra = view.showExtra2 = false;
        shown.clear();
    }
    int Asks() const {                             // the first part that was changed in both
        for (int p = 0; p < 256; p++) if (found[p].on && found[p].ask) return p;
        return -1;
    }
    void Buttons() {
        bool ask = !line && on && !paused && share && Asks() >= 0, use = !line && paused;
        if (!view.view || (view.showExtra == (use || ask) && view.showExtra2 == ask)) return;
        SetWindowTextW(view.extraButton, ask ? L"Use Domino's" : L"Use this song");
        SetWindowLongPtrW(view.extraButton, GWLP_ID, ask ? ID_USE_DOMINO : ID_SEND);
        view.showExtra = use || ask;
        view.showExtra2 = ask;
        LayoutBar(&view);
    }
    void AddItems(HMENU m) {                       // for a Domino that has no Connect
        HWND w = view.domino ? view.domino : g_holder ? g_holder->domino : RunningDomino();
        if (canConnect || !w || GetPropW(w, linkmenu::kOwnProp)) return;
        AppendMenuW(m, MF_STRING | (on ? MF_CHECKED : 0), ID_LIVE, L"Li&ve sync");
        AppendMenuW(m, MF_STRING, ID_SEND, paused ? L"&Use this song" : L"S&end everything again");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    }
    void Command(int id) {
        if (id == ID_LIVE) {
            on = !on;
            nextFind = 0;
            if (on && g_active != this && !g_active) g_active = this;
        } else if (id == ID_SEND) {                // also "Use this song"
            if (bound) for (uint64_t& w : written) w = 1;   // every part again, also the empty ones
            for (NotesPtr& b : base) b = nullptr;
            ForgetFl();
            settled = false;
            paused = false;
            bound = true;
            Bind();
        } else if (id == ID_USE_DOMINO || id == ID_USE_FL) {
            for (int p = 0; p < 256; p++) {
                Found& f = found[p];
                if (!f.on || !f.ask) continue;
                f.ask = false;
                f.useFl = id == ID_USE_FL;
                if (f.useFl) continue;
                f.on = false;
                written[p] = 1;
                base[p] = nullptr;
            }
            compare = true;
            settled = false;
        }
    }
    void Tell(const std::wstring& text, LONG state) {   // Domino shows it at its dot
        LONG choices = paused ? CONNECT_USE_SONG : share && Asks() >= 0 ? CONNECT_BOTH : 0;
        if (!line || (text == told && line->state == state && line->choices == choices)) return;
        told = text;
        InterlockedIncrement(&line->lock);
        line->state = state;
        line->choices = choices;
        wcsncpy_s(line->text, text.c_str(), _TRUNCATE);
        MemoryBarrier();
        InterlockedIncrement(&line->lock);
    }
    void Status(const std::wstring& text, bool warning = false, LONG state = CONNECT_WAIT) {
        Buttons();
        Tell(text, warning ? CONNECT_WRONG : state);
        if (text == shown) return;
        shown = text;
        warn = warning;
        if (view.view && view.extraStatus) {
            SetWindowTextW(view.extraStatus, line ? L"" : text.c_str());
            InvalidateRect(view.extraStatus, nullptr, TRUE);
        }
        if (warning) {                             // also in FL's hint bar, for when this window is closed
            char u[1200] = "";
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, u, sizeof u, nullptr, nullptr);
            std::string quoted, none;
            for (char* c = u; *c; c++) {
                if (*c == '\\' || *c == '\'') quoted += '\\';
                quoted += *c;
            }
            py::Run("import ui\nui.setHintMsg('Domino Live: " + quoted + "')", none);
        }
    }

    // ------------------------------------------------------------------------------ Domino --
    void SetLine(DWORD pid) {                      // 0 = none
        if (pid == linePid) return;
        if (line) line->alive = 0, UnmapViewOfFile(line);
        if (lineMap) CloseHandle(lineMap);
        line = nullptr;
        lineMap = nullptr;
        linePid = 0;
        shown.clear();                             // our window shows it only without a line
        told.clear();
        if (!pid) return;
        wchar_t name[64];
        ConnectName(name, pid);
        lineMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
        line = lineMap ? (ConnectShare*)MapViewOfFile(lineMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(ConnectShare)) : nullptr;
        if (line && line->magic == kConnectMagic) {
            linePid = pid;
            commands = line->command;
            return;
        }
        if (line) UnmapViewOfFile(line);
        if (lineMap) CloseHandle(lineMap);         // it has ended
        line = nullptr;
        lineMap = nullptr;
    }
    static DWORD ConnectedDomino() {
        HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, ConnectedName());
        volatile LONG* p = m ? (volatile LONG*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, sizeof(LONG)) : nullptr;
        DWORD pid = p ? *p : 0;
        if (p) UnmapViewOfFile((void*)p);
        if (m) CloseHandle(m);
        return pid;
    }
    static ConnectShare* CanConnect(DWORD pid) {   // to be unmapped
        wchar_t name[64];
        ConnectName(name, pid);
        HANDLE m = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
        auto c = m ? (ConnectShare*)MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(ConnectShare)) : nullptr;
        if (m) CloseHandle(m);
        return c;
    }
    void AskToConnect() {                          // opened inside of our window: no click needed
        if (view.domino == asked) return;
        asked = view.domino;
        DWORD pid = 0;
        if (asked) GetWindowThreadProcessId(asked, &pid);
        ConnectShare* c = pid ? CanConnect(pid) : nullptr;
        if (!c) return;
        InterlockedIncrement(&c->ask);
        UnmapViewOfFile(c);
        PostMessageW(asked, RegisterWindowMessageW(kConnectMessage), 0, 0);
    }
    void Detach() {
        if (!share) return;
        share->alive = 0;                          // Domino plays everything itself again
        share->playing = share->follow = 0;
        if (tracks) UnmapViewOfFile(tracks);
        if (tracksMap) CloseHandle(tracksMap);
        tracks = nullptr;
        tracksMap = nullptr;
        if (old) UnmapViewOfFile(old);
        if (oldMap) CloseHandle(oldMap);
        old = share;
        oldMap = map;
        share = nullptr;
        map = nullptr;
        CloseHandle(domino);
        domino = nullptr;
    }
    bool Attach() {                                // finds Domino and its shared memory
        AskToConnect();
        bool alive = share && WaitForSingleObject(domino, 0) == WAIT_TIMEOUT, before = share && !linePid;
        DWORD pid = ConnectedDomino();
        SetLine(pid);
        HWND w = nullptr;
        if (line) {
            canConnect = on = true;                // Domino has the switch
            if (alive && sharePid == pid) return true;
        } else {
            if (before && alive && on) return true;
            w = view.domino ? view.domino : g_holder ? g_holder->domino : RunningDomino();
            pid = 0;
            if (w) GetWindowThreadProcessId(w, &pid);
            ConnectShare* c = w ? CanConnect(pid) : nullptr;
            canConnect = c != nullptr;
            if (c) UnmapViewOfFile(c);
        }
        Detach();
        if (canConnect && !line) return Status(L"Not connected. In Domino: Domino+ > FL Studio > Connect Domino Live."), false;
        if (!line && !on) return Status(L"Live sync is off."), false;
        if (!pid) return Status(L"Waiting for Domino."), false;
        wchar_t name[64];
        LiveName(name, pid);
        HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid), m = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
        LiveShare* s = m && process ? (LiveShare*)MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, kLiveBytes) : nullptr;
        if (!s || s->magic != kLiveMagic) {
            if (s) UnmapViewOfFile(s);
            if (m) CloseHandle(m);
            if (process) CloseHandle(process);
            OldLiveStartName(name, pid);
            if (HANDLE start = OpenEventW(EVENT_MODIFY_STATE, FALSE, name)) {   // Domino 1.00: its half sleeps until it is asked for
                SetEvent(start);
                CloseHandle(start);
            }
            ULONGLONG now = GetTickCount64();      // while it starts or asks something, it is not there yet
            if (pid != seenPid || (w && !IsWindowEnabled(w))) seenPid = pid, seenSince = now;
            if (now - seenSince < 5000) return Status(L"Waiting for Domino."), false;
            return Status(L"\u26A0 This Domino has no live sync.", true), false;
        }
        domino = process;
        sharePid = pid;
        map = m;
        version = 0;
        for (volatile LONG& p : s->parts) p = 0;
        s->playing = s->follow = 0;
        run = s->run;
        running = 0;
        s->edit = s->edited;
        sent = false;
        InterlockedIncrement(&s->request);         // what is there may be old: have the song read now
        share = s;
        LiveTracksName(name, pid);
        tracksMap = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
        tracks = tracksMap ? (LiveTracks*)MapViewOfFile(tracksMap, FILE_MAP_READ, 0, 0, sizeof(LiveTracks)) : nullptr;
        tracksVersion = 0;
        memset(hasTrack, 0, sizeof hasTrack);
        return true;
    }
    bool Fetch() {                                 // copies the notes when there is a new version
        LiveShare* s = share;
        LONG lock = s->lock;
        if (s->version == version || (lock & 1) || (!version && s->answered != s->request)) return false;
        MemoryBarrier();
        uint32_t n = s->noteCount;
        bool many = n > kLiveMaxNotes;
        std::vector<LiveNote> got(many ? 0 : n);
        if (!got.empty()) memcpy(got.data(), s->notes, n * sizeof(LiveNote));
        int q = s->ppq;
        char where[260];
        memcpy(where, s->path, sizeof where);
        LONG v = s->version, id = s->song;
        MemoryBarrier();
        if (s->lock != lock) return false;         // Domino wrote meanwhile: next time
        where[259] = 0;
        bool first = !version, other = id != song;
        version = v;
        song = id;
        tooMany = many;
        ppq = q > 0 ? q : 480;
        settled = false;
        compare = true;
        refused = false;
        for (Found& f : found) f.noTrack = false;
        notes.swap(got);
        strcpy_s(path, where);
        content = notes.empty() ? 0 : Hash(notes.data(), notes.size() * sizeof(LiveNote), 1469598103934665603ull + ppq);
        for (auto& p : part) p.clear();
        for (const LiveNote& k : notes)
            if (k.port < 16 && k.channel < 16) part[k.port * 16 + k.channel].push_back(k);
        // A new project doesn't take a song that was already open in Domino without asking
        bool clicked = line && InterlockedExchange(&line->clicked, 0);   // unless someone just clicked Connect
        if (other) for (auto& i : named) i.clear();
        if (first || other) paused = bound ? !SameSong() : first && !notes.empty() && !clicked;
        if (!paused) Bind();
        return true;
    }
    bool SameSong() const {
        return content == boundContent || (!_stricmp(path, boundPath) && _stricmp(path, "noname.dms"));
    }
    void Bind() {
        if (notes.empty() && !bound) return;       // an empty new song: the user is about to open or write one
        bound = true;
        strcpy_s(boundPath, path);
        boundContent = content;
    }

    // ---------------------------------------------------------------------------------- FL --
    void ReadState(ULONGLONG now) {
        std::string out;
        nextState = now + 100;
        scripts = py::Run("import transport, general, mixer\nsay(int(transport.isPlaying()), int(transport.isRecording()), general.getRecPPQ(), "
                          "transport.getLoopMode(), mixer.getCurrentTempo(), transport.getSongPos(2))\n"
                          "import patterns, ui\nsay(general.getUndoHistoryPos(), general.getUndoHistoryCount(), general.getUndoHistoryLast(), "
                          "patterns.patternNumber(), int(ui.getFocused(3)))\n"
                          "import channels\nsay(int(ui.getVisible(3)), channels.selectedChannel(0, 0, 1))", out);
        int playing = 0, rec = 0, q = 0, loop = 1, tempo = 0, pos = 0, u[3] = {}, pattern = 0, pianoRoll = 0, visible = 0, channel = -1;
        if (!scripts || sscanf_s(out.c_str(), "%d %d %d %d %d %d %d %d %d %d %d %d %d", &playing, &rec, &q, &loop, &tempo, &pos, &u[0], &u[1], &u[2], &pattern, &pianoRoll, &visible, &channel) != 13) return;
        if (undoKnown && memcmp(u, undo, sizeof u) && pianoRoll)
            for (int p = 0; p < 256; p++) if (slots[p].pattern == pattern && slots[p].channel >= 0) dirty[p] = lastState;   // it was after this
        memcpy(undo, u, sizeof u);
        undoKnown = true;
        lastState = now;
        if (tempo > 0) flTempo = tempo / 1000.0;
        recording = playing && rec;
        songMode = loop != 0;
        if (q != flPpq) {
            if (flPpq) {                           // the project's timebase was changed
                for (int i = 0; i < 256; i++) if (written[i]) written[i] = 1, base[i] = nullptr;
                ForgetFl();
            }
            flPpq = q;
            settled = false;
        }
        if (!share) return;
        if (!paused && !recording) ShowPart(visible ? pattern : 0, channel, pianoRoll != 0);
        share->playing = playing && songMode;
        if (share->running == 1 && share->follow && share->playing && run == share->run && Apart(pos)) {
            // Together again after 0.8 s. Not sooner: when you move FL's playhead, Domino needs a moment to follow.
            if (++apart >= 8) GoTo(share->pos, false);
        } else {
            apart = 0;
        }
    }

    void ShowPart(int pattern, int channel, bool front) {   // the piano roll shows the notes of the selected channel: make it the pattern's
        int shows = -1, catcher = -1, want = -1;
        bool ours = false;
        if (GetAsyncKeyState(VK_LBUTTON) < 0) return;   // a note is being drawn
        for (int i = (int)channelNames.size(); i-- > 0;) if (IsCatcher(channelNames[i])) catcher = i;
        for (int p = 0; p < 256; p++) {
            if (slots[p].channel < 0) continue;
            if (pattern && slots[p].pattern == pattern && shows < 0) shows = p;
            if (slots[p].channel == channel) ours = true;
        }
        if (shows >= 0 && channel != slots[shows].channel && (channel == catcher || (ours && pattern != shownPattern))) want = slots[shows].channel;
        if (!pattern && picked >= 0 && picked == channel) want = catcher;   // closed again
        shownPattern = pattern;
        if (!pattern) picked = -1;
        std::string out;
        if (turn && channel != picked) turn = false;
        if (turn && front) {                       // selecting alone doesn't change what an open piano roll shows
            // If it already shows this channel, FL closes it instead: then once more.
            py::Run("import ui, channels, midi\nfor i in range(2):\n    if i == 0 or not ui.getVisible(3):\n"
                    "        ui.openEventEditor(channels.getRecEventId(" + std::to_string(channel) + ", 1) + midi.REC_Chan_PianoRoll, midi.EE_PR)", out);
            turn = false;
        }
        if (want < 0 || channel < 0) return;
        py::Run("import channels\nif sum(channels.isChannelSelected(i, 1) for i in range(channels.channelCount(1))) == 1:\n"
                "    channels.selectOneChannel(" + std::to_string(want) + ", 1)\n    say(1)", out);
        if (out.empty()) return;
        picked = pattern ? want : -1;
        turn = pattern != 0;
        undoKnown = false;
    }

    // -------------------------------------------------------------------- playing together --
    int FlTicks(int64_t t) const { return (int)((t * flPpq * 2 + ppq) / (2 * ppq)); }
    bool Apart(int flPos) const {                  // more than a quarter of a second
        int64_t d = std::abs((int64_t)flPos - FlTicks(share->pos)), length = FlTicks(looped[1]) - FlTicks(looped[0]);
        if (loopSet && length > 0) d = (std::min)(d, std::abs(length - d));
        return d > flTempo / 60 * flPpq / 4;
    }
    void GoTo(LONG tick, bool start) {
        std::string none, code = "import transport\n";
        if (start) code += "if not transport.getLoopMode(): transport.setLoopMode()\n";
        code += "transport.setSongPos(" + std::to_string(FlTicks(tick)) + ", 2)\n";
        if (start) code += "if not transport.isPlaying(): transport.start()\n";
        py::Run(code, none);
        apart = 0;
    }
    void Follow(bool can) {
        LiveShare* s = share;
        s->follow = can;
        LONG now = can ? s->running : 0, r = s->run;
        std::string out;
        if (now == 1) {
            LONG from = s->loopStart, to = s->loopEnd;
            if (r != run || from != looped[0] || to != looped[1]) {   // FL repeats the same part by itself
                if (to > from) py::Run("import arrangement\narrangement.selectionSet(" + std::to_string(FlTicks(from)) + ", " + std::to_string(FlTicks(to)) + ")", out);
                else py::Run("import arrangement\narrangement.selectionClear()", out);
                looped[0] = from;
                looped[1] = to;
                loopSet = to > from;
            }
            if (r != run) {
                // When Play was pressed in FL, FL plays already and Domino comes along: leave FL alone
                bool there = py::Run("import transport\nsay(int(transport.isPlaying() and transport.getLoopMode()), transport.getSongPos(2))", out) &&
                             out[0] == '1' && !Apart(atoi(out.c_str() + 1));
                if (!there) GoTo(s->runTick, true);
                nextState = 0;
            }
        } else if (running == 1) {                 // Domino stopped
            py::Run("import transport, arrangement\nif transport.isPlaying(): transport.stop()" + std::string(loopSet ? "\narrangement.selectionClear()" : ""), out);
            loopSet = false;
            looped[0] = looped[1] = 0;
            nextState = 0;
        }
        if (!can || now == 1) run = r;             // a start can be announced before "running"
        running = now;
    }

    void CheckScript() {
        std::string out;
        bool foundOld = false;
        if (!py::Ready()) return;
        for (void* i = py::f.PyInterpreterState_Head(); i; i = py::f.PyInterpreterState_Next(i))
            if (py::RunIn(i, "import sys\nl = sys.modules['__main__'].__dict__.get('_link')\nif l is not None: say('new' if hasattr(l, 'set_live') else 'old')", out) && out == "old") foundOld = true;
        oldScript = foundOld;
    }
    bool ReadTable(ULONGLONG now) {                // which channel and pattern belongs to which part
        std::string out;
        nextTable = now + 1000;
        CheckScript();
        if (!py::Run("import channels, patterns, mixer\n"
                     "for i in range(channels.channelCount(1)):\n"
                     "    say('C', i, mixer.getTrackName(channels.getTargetFxTrack(i, 1)))\n"
                     "    say('c', i, channels.getChannelName(i, 1))\n"
                     "for i in range(1, patterns.patternMax() + 1):\n"
                     "    n = patterns.getPatternName(i)\n"
                     "    c = n[7:].lstrip(' ') if n.startswith('Domino ') else n\n"
                     "    if c[1:3].isdigit(): say('P', i, n)\n", out)) return false;
        Slot before[256];
        memcpy(before, slots, sizeof slots);
        for (Slot& s : slots) s = Slot();
        lastPart = -1;
        channelNames.clear();
        Pick picks[256];
        std::map<int, std::string> all;            // the patterns' names
        for (size_t a = 0; a < out.size();) {
            size_t b = out.find('\n', a);
            if (b == std::string::npos) b = out.size();
            std::string row = out.substr(a, b - a);
            a = b + 1;
            int number = 0, used = 0;
            if (row.size() < 3 || sscanf_s(row.c_str() + 1, "%d %n", &number, &used) != 1) continue;
            if (row[0] == 'c') channelNames.push_back(row.c_str() + 1 + used);
            bool prefix = false;
            int p = row[0] == 'P' ? PatternPart(row.substr(1 + used), prefix) : PartOf(row.c_str() + 1 + used);
            if (p < 0) continue;
            if (row[0] == 'P') {
                picks[p].Add(number, prefix);
                all[number] = row.substr(1 + used);
            } else {
                if (slots[p].channel < 0) slots[p].channel = number;
                lastPart = (std::max)(lastPart, p);
            }
        }
        kept.Look(channelNames);
        for (auto& i : kept.lost) {
            int& channel = slots[i.second].channel;
            if (channel < 0 || i.first < channel) channel = i.first;
            lastPart = (std::max)(lastPart, i.second);
        }
        for (int p = 0; p < 256; p++) {
            slots[p].pattern = picks[p].pattern;
            patternFree[p] = picks[p].alone;
            patternNames[p] = picks[p].pattern ? all[picks[p].pattern] : "";
        }
        if (memcmp(before, slots, sizeof slots)) settled = false;
        return true;
    }

    // ------------------------------------------------------------------- from FL to Domino --
    void ForgetFl() {                              // Domino's notes count
        for (Found& f : found) f = Found();
        memset(dirty, 0, sizeof dirty);
        memset(elsewhere, 0, sizeof elsewhere);
        saves.clear();
        opened = undoKnown = false;
    }
    void Remember(uint64_t stamp, bool opening) {  // FL saves or opens the project; its file is read later
        ULONGLONG now = GetTickCount64();
        if (opening) {
            ForgetFl();
            kept.Forget();
            for (NotesPtr& b : base) b = nullptr;
            for (auto& i : named) i.clear();
            for (auto& i : namedPattern) i.clear();
            for (auto& s : stray) s.clear();
        }
        if (!stamp) return;
        if (saves.size() > 7) saves.erase(saves.begin());
        saves.emplace_back();
        Save& s = saves.back();
        s.stamp = stamp;
        s.time = now;
        for (int p = 0; p < 256; p++) s.base[p] = base[p], s.written[p] = written[p], s.writes[p] = writes[p];
        opened = opening;
        lookUntil = opening ? 0 : now + 15000;
        nextLook = 0;
        seenFile = {};
    }
    std::wstring ProjectFile() {                   // FL shows its name in the title and can tell where it is
        struct Main { HWND w; } m = {};
        EnumWindows([](HWND w, LPARAM l) -> BOOL {
            DWORD pid = 0;
            char c[40] = "";
            GetWindowThreadProcessId(w, &pid);
            if (pid != GetCurrentProcessId() || !GetClassNameA(w, c, sizeof c) || strcmp(c, "TFruityLoopsMainForm")) return TRUE;
            ((Main*)l)->w = w;
            return FALSE;
        }, (LPARAM)&m);
        wchar_t title[600] = L"";
        if (!m.w || !GetWindowTextW(m.w, title, 600)) return L"";
        std::wstring name = title;
        size_t end = std::wstring::npos;
        for (size_t i = 0; i + 4 <= name.size(); i++) if (!_wcsnicmp(&name[i], L".flp", 4)) end = i;
        if (end == std::wstring::npos) return L"";   // a new project, never saved
        name.resize(end + 4);
        noFile = false;
        for (UINT page : {(UINT)CP_UTF8, (UINT)CP_ACP}) {
            char n[1200] = "";
            if (!WideCharToMultiByte(page, 0, name.c_str(), -1, n, sizeof n, nullptr, nullptr)) continue;
            const char* r = (const char*)host->Dispatcher(hostTag, FHD_LocateDataFile, 0, (intptr_t)n);
            if (!r || !*r) continue;
            for (UINT back : {(UINT)CP_UTF8, (UINT)CP_ACP}) {
                std::wstring file = Wide(r, back);
                DWORD a = GetFileAttributesW(file.c_str());
                if (!file.empty() && a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) return file;
            }
        }
        noFile = true;
        return L"";
    }
    static bool ReadFileInto(const std::wstring& path, std::vector<uint8_t>& d) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size = {};
        DWORD n = 0;
        bool ok = GetFileSizeEx(h, &size) && size.QuadPart < 512 << 20;
        if (ok) {
            d.resize((size_t)size.QuadPart);
            ok = !d.empty() && ReadFile(h, d.data(), (DWORD)d.size(), &n, nullptr) && n == d.size();
        }
        CloseHandle(h);
        return ok;
    }
    void LookAtProject(ULONGLONG now) {
        if (sent && !saves.empty() && lookUntil) lookUntil = (std::max)(lookUntil, now + 3000);
        if (saves.empty() || now < nextLook || sent) return;   // one after the other
        nextLook = now + 100;
        if (!ReadTable(now)) return;               // FL is still starting
        if (!lookUntil) lookUntil = now + 5000;
        if (now > lookUntil) {                     // it was an autosave or a new project from a template
            saves.clear();
            opened = false;
            return;
        }
        std::wstring file = ProjectFile();
        WIN32_FILE_ATTRIBUTE_DATA a = {};
        if (file.empty() || !GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a)) return;
        a.ftLastAccessTime = {};
        if (!memcmp(&a, &seenFile, sizeof a)) return;
        std::vector<uint8_t> d;
        flp::Project project;
        if (!ReadFileInto(file, d) || !flp::Read(d, kState, project)) {   // FL is still writing
            nextLook = now + 300;
            return;
        }
        seenFile = a;
        for (const std::string& own : project.plugins) {
            Saved s;
            if (own.size() < sizeof s) continue;
            memcpy(&s, own.data(), sizeof s);
            for (size_t i = saves.size(); i-- > 0;) {
                if (saves[i].stamp != s.stamp) continue;
                Save save = std::move(saves[i]);
                saves.erase(saves.begin(), saves.begin() + i + 1);
                opened = false;
                if (bound) NoteProject(Wide(boundPath, CP_ACP), file);
                ReadChanges(project, save);
                return;
            }
        }
    }
    int NumberOf(const flp::Project& project, int channel) const {   // of the channel in the file, by its place and name
        std::wstring name = channel < (int)channelNames.size() ? Wide(channelNames[channel].c_str()) : L"";
        const flp::Channel* there = channel < (int)project.channels.size() ? &project.channels[channel] : nullptr;
        if (there && (there->name.empty() || there->name == name)) return there->number;
        int number = -1, same = 0;
        for (const flp::Channel& c : project.channels) if (c.name == name) number = c.number, same++;
        if (same == 1) return number;
        return there && project.channels.size() == channelNames.size() ? there->number : -1;
    }
    void ReadChanges(const flp::Project& project, const Save& save) {
        const flp::Pattern* patterns[256] = {};
        Pick picks[256];
        for (auto& i : project.patterns) {
            std::string n;
            for (wchar_t c : i.second.name.substr(0, 16)) n += (char)(c < 128 ? c : '?');
            bool prefix = false;
            int p = PatternPart(n, prefix);
            if (p >= 0) picks[p].Add(i.first, prefix);
        }
        for (int p = 0; p < 256; p++) if (picks[p].pattern) patterns[p] = &project.patterns.at(picks[p].pattern);
        std::map<int, int> ours;                   // the catcher and the parts' channels: number in the file -> place
        for (int i = 0; i < (int)channelNames.size(); i++) {
            bool own = IsCatcher(channelNames[i]);
            for (int p = 0; p < 256 && !own; p++) own = slots[p].channel == i;
            int number = own ? NumberOf(project, i) : -1;
            if (number >= 0) ours[number] = i;
        }
        for (int p = 0; p < 256; p++) {
            stray[p].clear();
            elsewhere[p] = false;
            if (!patterns[p] || slots[p].channel < 0 || !slots[p].pattern) continue;
            int number = NumberOf(project, slots[p].channel);
            auto now = std::make_shared<merge::Notes>();
            std::map<int, merge::Notes> others;    // of this part, but on another channel
            for (flp::Note n : patterns[p]->notes) {
                auto at = ours.find(n.channel);
                if (n.channel != number && at == ours.end()) continue;
                merge::Notes& to = n.channel == number ? *now : others[at->second];
                n.channel = 0;
                to.push_back(n);
            }
            if (dirty[p] && dirty[p] <= save.time) dirty[p] = 0;
            if (now->empty() && others.empty() && !patterns[p]->notes.empty()) {   // don't take that for deleted
                elsewhere[p] = true;
                continue;
            }
            std::sort(now->begin(), now->end());
            for (auto& i : others) {               // the same note on both channels is one note
                merge::Notes more;
                std::sort(i.second.begin(), i.second.end());
                std::set_difference(i.second.begin(), i.second.end(), now->begin(), now->end(), std::back_inserter(more));
                now->insert(now->end(), more.begin(), more.end());
                std::sort(now->begin(), now->end());
                stray[p].push_back({i.first, channelNames[i.first]});
            }
            uint64_t hash = Hash(*now);
            NotesPtr before = save.base[p];
            if (!before && !save.written[p]) before = std::make_shared<merge::Notes>();
            if (!before && hash == save.written[p]) before = now;
            Found& f = found[p];
            f = Found();
            if (before && *before == *now) {       // nothing was changed in FL
                if (writes[p] == save.writes[p]) base[p] = now;
                continue;
            }
            f.on = true;
            f.now = now;
            f.before = before;
            f.written = save.written[p];
            f.writes = save.writes[p];
        }
        compare = true;
        settled = false;
    }
    void Finish(int p) {                           // Domino has FL's changes of this part
        Found& f = found[p];
        if (!f.on) return;                         // "Send everything again" came in between
        if (writes[p] == f.writes) {
            base[p] = f.now;
            written[p] = Hash(*f.now);
            for (Save& s : saves)                  // saved again meanwhile: these changes are in Domino now
                if (s.writes[p] == f.writes) s.base[p] = f.now, s.written[p] = written[p];
        }
        f = Found();
        settled = false;
    }
    void SendChanges(ULONGLONG now) {
        LiveShare* s = share;
        if (sent) {
            if (s->edited != s->edit) return;      // Domino has a dialog open or is being drawn in
            MemoryBarrier();
            if (s->version != version) return;     // fetch the result first
            sent = false;
            LONG result = s->editResult, where = s->editPart;
            if (result == LIVE_DONE) for (int p : sentParts) Finish(p);
            else if (result == LIVE_NO_TRACK && where >= 0 && where < 256) found[where].noTrack = true;
            else if (result != LIVE_LATER) refused = true;
            compare = !refused;
            retry = result == LIVE_LATER ? now + 300 : 0;
        }
        if (!compare || refused || now < retry || s->version != version) return;
        compare = false;
        sentParts.clear();
        merge::Scale scale = {ppq, flPpq};
        std::vector<LiveEdit> edits;
        for (int p = 0; p < 256; p++) {
            Found& f = found[p];
            if (!f.on || f.noTrack) continue;
            merge::Notes theirs = merge::ToFl(part[p], scale);
            std::vector<LiveNote> out, in;
            NotesPtr before = f.before;
            if (f.useFl || (!before && Hash(theirs) == f.written)) before = std::make_shared<merge::Notes>(theirs);
            if (theirs == *f.now) {                // the same in both
                Finish(p);
                continue;
            }
            f.ask = !before || !merge::Changes(*before, *f.now, part[p], scale, p, out, in);
            if (f.ask) continue;
            if (out.empty() && in.empty()) {
                Finish(p);
                continue;
            }
            if (edits.size() + out.size() + in.size() > kLiveMaxEdits) {
                if (edits.empty()) refused = true;
                compare = true;                    // the rest with the next ones
                break;
            }
            for (const LiveNote& n : out) edits.push_back({n, 0});
            for (const LiveNote& n : in) edits.push_back({n, 1});
            sentParts.push_back(p);
        }
        if (edits.empty()) return;
        memcpy(s->edits, edits.data(), edits.size() * sizeof(LiveEdit));
        s->editCount = (LONG)edits.size();
        s->editVersion = version;
        MemoryBarrier();
        InterlockedIncrement(&s->edit);
        sent = true;
    }

    std::vector<FlNote> Convert(int p) const {
        std::vector<FlNote> v;
        v.reserve(part[p].size());
        for (const LiveNote& k : part[p]) {
            FlNote n = {};
            n.position = FlTicks(k.tick);
            n.length = (std::max)(1, FlTicks((int64_t)k.tick + k.gate) - n.position);
            n.volume = k.velocity / 127.0f;           // FL keeps it in steps of 1/128
            n.key = k.key;
            v.push_back(n);
        }
        return v;
    }
    void Write() {                                 // the parts whose notes changed; the rest waits a moment if it takes long
        if (settled || opened) return;
        held = -1;
        struct Job { int part; std::vector<FlNote> notes; uint64_t hash; NotesPtr base; };
        std::vector<Job> jobs;
        size_t total = 0;
        for (int p = 0; p < 256; p++) {
            if (slots[p].channel < 0 || !slots[p].pattern) continue;
            if (part[p].empty() && !written[p] && stray[p].empty()) continue;
            if (found[p].on) continue;             // first FL's changes
            NotesPtr now = std::make_shared<merge::Notes>(merge::ToFl(part[p], {ppq, flPpq}));
            uint64_t hash = Hash(*now);
            if (hash == written[p] && stray[p].empty()) continue;
            if (dirty[p]) {
                if (held < 0) held = p;
                continue;
            }
            Job j = {p, Convert(p), hash, now};
            total += j.notes.size();
            jobs.push_back(std::move(j));
            if (jobs.size() >= 8 || total > 8000) break;
        }
        settled = jobs.empty();
        if (settled) return;
        std::string before, none;
        if (!py::Run("import channels, patterns\nsay(patterns.patternNumber(), *[i for i in range(channels.channelCount(1)) if channels.isChannelSelected(i, 1)])", before)) return;
        for (Job& j : jobs) {
            const Slot& s = slots[j.part];
            // the project may have changed since the table was read: write only if the names are still right
            std::string code = "import channels, patterns\nif patterns.getPatternName(" + std::to_string(s.pattern) + ") == " + PyText(patternNames[j.part]) +
                               ":\n    channels.selectOneChannel(" + std::to_string(s.channel) + ", 1)\n    say(channels.selectedChannel(0, 0, 1))";
            std::string now;
            if (!py::Run(code, now) || now.empty() || atoi(now.c_str()) != s.channel) {
                nextTable = 0;
                continue;
            }
            std::vector<char> buffer(sizeof(FlNotes) + j.notes.size() * sizeof(FlNote));
            FlNotes* n = (FlNotes*)buffer.data();
            n->target = 1;
            n->flags = 1;
            n->pattern = s.pattern;
            n->channel = -1;
            n->count = (int)j.notes.size();
            if (n->count) memcpy(n->notes, j.notes.data(), j.notes.size() * sizeof(FlNote));
            host->Dispatcher(hostTag, FHD_AddNotesToPR, 0, (intptr_t)n);
            n->count = 0;
            for (auto& i : stray[j.part]) {        // these notes are on the right channel now
                if (!py::Run("import channels\nif " + std::to_string(i.first) + " < channels.channelCount(1):\n    say(channels.getChannelName(" + std::to_string(i.first) + ", 1))", now) || now != i.second) continue;
                if (py::Run("import channels\nchannels.selectOneChannel(" + std::to_string(i.first) + ", 1)\nsay(channels.selectedChannel(0, 0, 1))", now) && !now.empty() && atoi(now.c_str()) == i.first)
                    host->Dispatcher(hostTag, FHD_AddNotesToPR, 0, (intptr_t)n);
            }
            stray[j.part].clear();
            written[j.part] = j.hash;
            base[j.part] = j.base;
            writes[j.part]++;
        }
        undoKnown = false;                         // these were steps in FL's undo history
        const char* t = before.c_str();
        char* rest = nullptr;
        long pattern = strtol(t, &rest, 10);
        std::string code = "import channels, patterns\npatterns.jumpToPattern(" + std::to_string(pattern) + ")\nchannels.deselectAll()\nfor i in (";
        for (long c; *rest; code += std::to_string(c) + ",") {
            char* next;
            c = strtol(rest, &next, 10);
            if (next == rest) break;
            rest = next;
        }
        py::Run(code + "): channels.selectChannel(i, 1, 1)", none);
    }

    void ReadTracks() {
        if (!tracks) return;
        LONG lock = tracks->lock, v = tracks->version;
        if (v != tracksVersion && !(lock & 1)) {
            static wchar_t got[256][48];
            MemoryBarrier();
            BYTE has[256];
            memcpy(got, tracks->names, sizeof got);
            memcpy(has, tracks->there, sizeof has);
            MemoryBarrier();
            if (tracks->lock != lock) return;
            tracksVersion = v;
            memcpy(hasTrack, has, sizeof has);
            for (int p = 0; p < 256; p++) {
                char utf8[200] = "";
                got[p][47] = 0;
                WideCharToMultiByte(CP_UTF8, 0, got[p], -1, utf8, sizeof utf8, nullptr, nullptr);
                names[p] = utf8;
            }
        }
    }
    bool Rename(int c, const std::string& name) {
        std::string at = std::to_string(c), out;
        if (!py::Run("import channels\nif " + at + " < channels.channelCount(1) and channels.getChannelName(" + at + ", 1) == " + PyText(channelNames[c]) +
                     ":\n    channels.setChannelName(" + at + ", " + PyText(name) + ", 1)\n    say(1)", out) || out != "1") {
            nextTable = 0;                         // the channels changed since the table was read
            return false;
        }
        channelNames[c] = name;
        undoKnown = false;                         // it may be a step in FL's undo history
        return true;
    }
    void KeepNames() {                             // "FLEX", which was picked on A01, becomes "A01 FLEX"
        if (opened || !saves.empty()) return;
        for (int c = 0; c < (int)channelNames.size(); c++) {
            std::string name = kept.NewName(c);
            if (name.empty()) continue;
            if (!Rename(c, name)) return;
            kept.Given(c, name);
        }
    }
    // Domino's track names, after "A01" in the names of FL's channels and patterns. A name changed in FL stays until
    // Domino's changes.
    void WriteNames() {
        if (!tracks || opened || !saves.empty()) return;   // a saved file is still being compared with the channels
        for (int p = 0; p < 256; p++) {
            int c = slots[p].channel;
            if (c >= 0 && slots[p].pattern && !NamePattern(p)) return;
            if (names[p] == named[p] || c < 0 || c >= (int)channelNames.size()) continue;
            if (PartOf(channelNames[c].c_str()) != p) continue;   // found by its mixer track: it has a name of its own
            std::string name = PartName(p) + (names[p].empty() ? "" : " " + names[p]);
            if (name != channelNames[c]) {
                if (!Rename(c, name)) return;
                kept.names[c] = name;
            }
            named[p] = names[p];
        }
    }

    bool NamePattern(int p) {
        bool prefix = !patternNames[p].compare(0, 7, kOldPattern);
        if ((names[p] == namedPattern[p] && !prefix) || (prefix && !patternFree[p])) return true;
        std::string name = names[p] == namedPattern[p] ? patternNames[p].substr(7) : PartName(p) + (names[p].empty() ? "" : " " + names[p]), out;
        if (name != patternNames[p]) {
            std::string at = std::to_string(slots[p].pattern);
            if (!py::Run("import patterns\nif patterns.getPatternName(" + at + ") == " + PyText(patternNames[p]) +
                         ":\n    patterns.setPatternName(" + at + ", " + PyText(name) + ")\n    say(1)", out) || out != "1") {
                nextTable = 0;
                return false;
            }
            patternNames[p] = name;
            undoKnown = false;
        }
        namedPattern[p] = names[p];
        return true;
    }

    void Report() {
        if (!scripts) return Status(L"\u26A0 The Domino Link script is missing (see the README).", true);
        if (oldScript) return Status(L"\u26A0 The Domino Link script is too old (see the README).", true);
        if (share->failed) return Status(L"\u26A0 The song can't be read.", true);
        if (!version) return Status(L"Reading the song...");
        if (tooMany) return Status(L"\u26A0 Too many notes for live sync.", true);
        std::wstring name = Wide(FileName(path), CP_ACP);
        if (paused && !bound)
            return Status(L"\u26A0 " + name + L" is still open in Domino.", true);
        if (paused)
            return Status(L"\u26A0 Paused: this project belongs to " + Wide(FileName(boundPath), CP_ACP) + L".", true);
        int ask = Asks();
        if (ask >= 0) return Status(L"\u26A0 " + Wide(PartName(ask).c_str()) + L" was changed in FL and in Domino.", true);
        if (refused) return Status(L"\u26A0 FL's changes can't be put into Domino.", true);
        for (int p = 0; p < 256; p++)
            if (found[p].on && found[p].noTrack) return Status(L"\u26A0 Domino has no track for " + Wide(PartName(p).c_str()) + L".", true);
        if (held >= 0 && dirty[held]) return Status(L"\u26A0 " + Wide(PartName(held).c_str()) + L" was changed in FL. Save there to sync it.", true);
        std::vector<int> missing, noPart;
        int used = 0;
        for (int p = 0; p < 256; p++) {
            if (part[p].empty()) continue;
            used++;
            if (slots[p].channel < 0) missing.push_back(p);
            else if (!slots[p].pattern) noPart.push_back(p);
        }
        auto list = [](const std::vector<int>& v) {
            std::string s;
            for (size_t i = 0; i < v.size() && i < 3; i++) s += (i ? i + 1 == v.size() ? " and " : ", " : "") + PartName(v[i]);
            if (v.size() > 3) s += " and " + std::to_string(v.size() - 3) + " more";
            return s + (v.size() == 1 ? " has notes, but " : " have notes, but ");
        };
        if (lastPart < 0)
            return Status(L"\u26A0 No Domino channels here. Use the Domino Live template, or name a channel A01.", true);
        if (!noPart.empty())
            return Status(L"\u26A0 " + Wide((list(noPart) + "there is no pattern \"" + PartName(noPart[0]) + "\" in this project. Add it and put it in the playlist.").c_str()), true);
        if (!missing.empty()) {
            std::string last = PartName(lastPart), text = list(missing);
            text += missing[0] > lastPart ? "this FL project only goes up to " + last + "." : "this FL project doesn't have " + std::string(missing.size() == 1 ? "it." : "them.");
            text += " Add a channel and a pattern \"" + PartName(missing[0]) + "\", and put the pattern in the playlist.";
            return Status(L"\u26A0 " + Wide(text.c_str()), true);
        }
        bool port[16] = {};                        // an empty track counts as missing when FL has nothing for its port
        for (int p = 0; p < 256; p++) if (slots[p].channel >= 0) port[p / 16] = true;
        for (int p = 0; p < 256; p++)
            if (hasTrack[p] && !port[p / 16])
                return Status(Wide(("\xE2\x9A\xA0 Domino has a track for " + PartName(p) + ", but FL has no channel for it. Add a channel and a pattern \"" + PartName(p) + "\", and put the pattern in the playlist.").c_str()), true);
        for (int p = 0; p < 256; p++)
            if (elsewhere[p]) return Status(L"\u26A0 The notes in the pattern " + Wide(PartName(p).c_str()) + L" are not on its channel.", true);
        if (recording) return Status(L"Recording: changes wait.", false, CONNECT_OK);
        for (int p = 0; p < 256; p++)
            if (dirty[p]) return noFile ? Status(L"\u26A0 Can't find the FL project file.", true) : Status(L"Save in FL to send " + Wide(PartName(p).c_str()) + L" to Domino.", false, CONNECT_WRONG);
        wchar_t text[400];
        swprintf_s(text, L"Live: %zu note%s in %d channel%s, from %s.", notes.size(), notes.size() == 1 ? L"" : L"s", used, used == 1 ? L"" : L"s", name.substr(0, 200).c_str());
        Status(text, false, CONNECT_OK);
    }

#ifdef DOMINO_LIVE_TEST
#include "../tests/live_hook.h"
#endif

    void Idle() override {
#ifdef DOMINO_LIVE_TEST
        TestHook();
#endif
        if (!g_active) g_active = this;
        if (g_active != this) return Status(L"Another Domino Live is syncing.");
        ULONGLONG now = GetTickCount64();
        LookAtProject(now);
        if (line) {
            line->alive = (LONGLONG)now;
            if (line->command != commands) {       // from Domino's menu
                commands = line->command;
                Command(line->commandId == CONNECT_DOMINO ? ID_USE_DOMINO : line->commandId == CONNECT_FL ? ID_USE_FL : ID_SEND);
            }
        }
        if (!share || now >= nextFind) {
            if (!share && now < nextFind) return;
            nextFind = now + 250;
            if (!Attach()) return;
        }
        if (line && !line->alive) {                // just found: Domino must not take this one for an old plugin
            Status(L"Reading the song...");
            line->alive = (LONGLONG)now;
        }
        share->alive = (LONGLONG)now;
        if (now >= nextState) ReadState(now);
        bool fresh = Fetch();
        ReadTracks();
        if (scripts && (fresh || now >= nextTable)) ReadTable(now);
        LONG have[8] = {};                         // the notes FL plays by itself
        for (int p = 0; p < 256 && !paused && scripts && !oldScript; p++)
            if (slots[p].channel >= 0 && slots[p].pattern) have[p >> 5] |= 1L << (p & 31);
        for (int i = 0; i < 8; i++) share->parts[i] = have[i];
        Follow(scripts && !oldScript && version && !paused && !tooMany && !share->failed && flPpq > 0 && lastPart >= 0);
        if (scripts && version && !paused && !tooMany && !share->failed && flPpq > 0) {
            SendChanges(now);
            if (!recording) Write(), KeepNames(), WriteNames();
        }
        Report();
    }

    // -------------------------------------------------------------------------- FL's calls --
    void DestroyObject() override {
        if (g_active == this) g_active = nullptr;
        FreeView(&view);
        Detach();
        SetLine(0);
        if (old) UnmapViewOfFile(old);
        if (oldMap) CloseHandle(oldMap);
        delete this;
    }
    intptr_t Dispatcher(intptr_t id, intptr_t, intptr_t value) override {
        if (id == FPD_ShowEditor) {
            if (value) {
                if (view.view) SetParent(view.view, (HWND)value);
                else OpenView(&view, (HWND)value);
                editor = view.view;
                ShowWindow(editor, SW_SHOW);
            } else {
                CloseView(&view);
                editor = nullptr;
            }
        } else if (id == FPD_SetPlaying) {
            LiveShare* s = share;
            if (s && g_active == this) s->playing = value && songMode;
            nextState = 0;
        }
        return 0;
    }
    void NewTick() override {                      // while FL plays, also when its window thread is busy
        LiveShare* s = share;
        if (s && s->playing) s->alive = (LONGLONG)GetTickCount64();
    }
    void SaveRestoreState(IStream* stream, BOOL save) override {
        Saved s = {};
        ULONG n = 0;
        const size_t oldSize = offsetof(Saved, stamp);
        if (save) {
            strcpy_s(s.kind, kState);
            s.w = view.w;
            s.h = view.h;
            s.on = on;
            s.bound = bound;
            strcpy_s(s.path, boundPath);
            s.content = boundContent;
            memcpy(s.written, written, sizeof written);
            LARGE_INTEGER t;
            QueryPerformanceCounter(&t);
            s.stamp = Hash(&t, sizeof t, GetCurrentProcessId() ^ GetTickCount64() << 20) | 1;
            stream->Write(&s, sizeof s, &n);
            Remember(s.stamp, false);
        } else if (SUCCEEDED(stream->Read(&s, sizeof s, &n)) && ((n == sizeof s && !strcmp(s.kind, kState)) || (n == oldSize && !strcmp(s.kind, kStateOld)))) {
            if (s.w >= kMinW && s.h >= kMinH && s.w <= 8000 && s.h <= 8000) view.w = s.w, view.h = s.h;
            on = s.on != 0;
            bound = s.bound != 0;
            s.path[259] = 0;
            strcpy_s(boundPath, s.path);
            boundContent = s.content;
            for (int p = 0; p < 256; p++) written[p] = n == sizeof s ? s.written[p] : s.written[p] != 0;
            Remember(n == sizeof s ? s.stamp : 0, true);
            settled = false;
            version = 0;                           // look at Domino's song again
        }
    }
    void GetName(int, int, int, char* name) override { *name = 0; }
    int ProcessEvent(int, int, int) override { return 0; }
    int ProcessParam(int, int, int) override { return 0; }
    void EffRender(void* in, void* out, int frames) override { if (in != out) memcpy(out, in, (size_t)frames * 8); }
    void GenRender(void*, int& frames) override { frames = 0; }
    intptr_t TriggerVoice(void*, intptr_t) override { return 0; }
    void VoiceRelease(intptr_t) override {}
    void VoiceKill(intptr_t) override {}
    int VoiceProcessEvent(intptr_t, int, int, int) override { return 0; }
    int VoiceRender(intptr_t, void*, int&) override { return 1; }
    void MidiTick() override {}
    void MidiIn(int&) override {}
    void MsgIn(intptr_t) override {}
    int OutVoiceProcessEvent(intptr_t, int, int, int) override { return 0; }
    void OutVoiceKill(intptr_t) override {}
};

extern "C" __declspec(dllexport) FlPlugin* CreatePlugInstance(FlHost* host, intptr_t tag) {
    Live* p = new Live(host, tag);
    p->view.sizeWindow = [](Plugin* v, int w, int h) {
        Live* l = (Live*)v->owner;
        SetWindowPos(v->view, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        l->host->Dispatcher(l->hostTag, FHD_EditorResized, 0, 0);
        return true;
    };
    host->Dispatcher(tag, FHD_WantIdle, 0, 2);     // also while the window is closed
    return p;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}
