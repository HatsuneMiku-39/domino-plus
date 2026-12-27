// Live sync, the way back (included by live_export.h): makes the changes the Domino Live plugin
// found in FL's saved project.
//
// They go through Domino's own edit commands, all of them in one, so they are one step in Domino's undo list and
// every window shows them. Before anything is touched, each note to take out is compared with the one in Domino's
// memory; if a single one isn't there as expected, nothing is changed.
// The functions are at fixed places in Domino 1.45 (x64). Their code is compared first; if it differs, the sync
// stays one way.
#pragma once

namespace live {

static struct {
    bool ok = false;
    void* (*alloc)(size_t);
    void* (*note)(void* at, int key, int velocity, int gate);            // CEventNote, 0x20 bytes
    void* (*insert)(void* at, int tick, void* event, int track, int index);   // CCommandEventInsertSingle, 0x48
    void* (*remove)(void* at, int index, int track);                     // CCommandEventDeleteSingle, 0x30
    void* (*all)(void* at);                                              // CCommandEventInsertMulti, 0x68: a list of commands
    void* (*append)(void* list, void* command);                          // to the end of the list at +0x30 in it
    bool (*run)(void* command, void*, bool now);                         // does it and puts it into the undo list
    void (*deselect)(void* app, bool sound);
    void* noteTable;
    BYTE *linkInsert, *linkDelete, *twice;   // while 1: linked measures are left alone (first two), equal notes are allowed
} e;

static void FindEditor() {
    BYTE* base = (BYTE*)GetModuleHandleA(nullptr);
    static const struct { DWORD at; const char* code; } known[] = {
        {0x136C3C, "48 89 5C 24 08 57 48 83 EC 20 48 8B F9 EB 1C 48 8B 05"},
        {0x075A00, "48 83 EC 28 44 0F B6 D2 E8 .. .. .. .. 4C 8D 1D .. .. .. .. 44 88 51 10 4C 89 19 48 8B C1 44 88 41 11 44 89 49 14 C6 41 18 01"},
        {0x01B1E0, "48 83 EC 28 44 8B D2 E8 .. .. .. .. 4C 8D 1D .. .. .. .. 4C 89 19 41 83 F9 FF 75 09"},
        {0x017B30, "48 83 EC 28 44 8B CA E8 .. .. .. .. 44 89 49 1C 4C 8D 15 .. .. .. .. 4C 89 11 41 83 F8 FF 75 09"},
        {0x01ACB0, "48 83 EC 28 4C 8B C9 E8 .. .. .. .. 48 8D 0D .. .. .. .. 49 89 09 49 8D 49 18"},
        {0x01AD50, "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 30 48 8B D9 49 8B F8 B9 48 00 00 00"},
        {0x01ADAE, "48 8D 4B 30 C6 40 08 00 48 8B D0"},                  // the list in InsertMulti starts at +0x30
        {0x027F5D, "48 8D 4F 18 48 8B D3 E8"},                           // appends to the end of a list; its command runs last
        {0x0CB380, "48 83 EC 38 48 8B D1 C6 44 24 20 01 48 8B 0D .. .. .. .. 45 0F B6 C8 E8"},
        {0x0D3100, "48 89 5C 24 10 57 48 83 EC 20 0F B6 FA 48 8B D9 48 8B 89 20 01 00 00"},
        {0x01B435, "80 3D .. .. .. .. 00 75 65 B9 60 00 00 00 C6 05"},   // insert: "not while linked measures are updated"
        {0x017CB0, "80 3D .. .. .. .. 00 75 72 80 3D"},                  // delete: the same
        {0x01B328, "80 3D .. .. .. .. 00 0F 85"}};                       // insert: equal notes are allowed
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    for (auto& k : known)
        if (k.at + 64 > nt->OptionalHeader.SizeOfImage || !Bytes(base + k.at, k.code)) return Log("live sync: one way, code at %#lx differs", k.at);
    auto flag = [&](DWORD at) { return base + at + 7 + *(int*)(base + at + 2); };   // cmp byte [rip+x],0
    e.alloc = (void* (*)(size_t))(base + 0x136C3C);
    e.note = (void* (*)(void*, int, int, int))(base + 0x075A00);
    e.insert = (void* (*)(void*, int, void*, int, int))(base + 0x01B1E0);
    e.remove = (void* (*)(void*, int, int))(base + 0x017B30);
    e.all = (void* (*)(void*))(base + 0x01ACB0);
    e.append = (void* (*)(void*, void*))(base + 0x027F69 + *(int*)(base + 0x027F65));
    e.run = (bool (*)(void*, void*, bool))(base + 0x0CB380);
    e.deselect = (void (*)(void*, bool))(base + 0x0D3100);
    e.noteTable = base + 0x075A0D + 7 + *(int*)(base + 0x075A10);
    e.linkInsert = flag(0x01B435);
    e.linkDelete = flag(0x017CB0);
    e.twice = flag(0x01B328);
    e.ok = InImage((void*)e.append) && InImage(e.noteTable) && InImage(e.linkInsert) && InImage(e.linkDelete) && InImage(e.twice);
    Log(e.ok ? "live sync: both ways" : "live sync: one way, unexpected addresses");
}

template <class T> static T& At(void* p, size_t offset) { return *(T*)((BYTE*)p + offset); }

// Domino's note in memory: tick +8, key +0x10, velocity +0x11, gate +0x14. Tracks of the song and events of a track
// are arrays at +0x28 with their length at +0x30.
static bool Stands(void* song, const dms::Source& s) {
    if (s.track < 0 || s.track >= At<LONGLONG>(song, 0x30)) return false;
    void* track = At<void**>(song, 0x28)[s.track];
    if (!track || s.event < 0 || s.event >= At<LONGLONG>(track, 0x30)) return false;
    void* n = At<void**>(track, 0x28)[s.event];
    return n && At<void*>(n, 0) == e.noteTable && At<int>(n, 8) == s.written.tick && At<BYTE>(n, 0x10) == s.written.key &&
           At<BYTE>(n, 0x11) == s.written.velocity && At<int>(n, 0x14) == s.written.gate;
}

static LONG Change(const State& now, LONG& where) {
    LONG count = g_share->editCount;
    if (!e.ok || count <= 0 || (uint32_t)count > kLiveMaxEdits) return LIVE_FAILED;
    std::vector<LiveEdit> edits(g_share->edits, g_share->edits + count);
    dms::Song song;
    if (!ReadSong(now.song, song, true)) return LIVE_FAILED;
    if (g_share->editVersion != g_share->version || song.notes != g_notes) return LIVE_LATER;
    if ((LONGLONG)song.tracks.size() != At<LONGLONG>(now.song, 0x30)) return LIVE_FAILED;

    auto before = [](const LiveNote& a, const LiveNote& b) {   // the order of song.notes
        return std::tie(a.port, a.channel, a.tick, a.key, a.gate, a.velocity) < std::tie(b.port, b.channel, b.tick, b.key, b.gate, b.velocity);
    };
    std::vector<bool> gone(song.notes.size());
    std::vector<dms::Source> out;
    std::vector<std::pair<LiveNote, int>> left;    // taken out notes and their track, for the ones that only moved
    for (const LiveEdit& c : edits) {
        if (c.add) continue;
        size_t i = std::lower_bound(song.notes.begin(), song.notes.end(), c.note, before) - song.notes.begin();
        while (i < song.notes.size() && song.notes[i] == c.note && gone[i]) i++;
        if (i == song.notes.size() || !(song.notes[i] == c.note)) return LIVE_LATER;
        if (!Stands(now.song, song.sources[i])) return LIVE_FAILED;
        gone[i] = true;
        out.push_back(song.sources[i]);
        left.push_back({c.note, song.sources[i].track});
    }
    std::vector<dms::Source> in;
    for (const LiveEdit& c : edits) {
        if (!c.add) continue;
        // Several tracks can have the same channel: a changed note stays in its track, a new one goes to the first
        int track = -1;
        int64_t nearest = INT64_MAX;
        size_t from = 0;
        for (size_t i = 0; i < left.size() && left.size() <= 2000; i++) {
            const LiveNote& l = left[i].first;
            if (l.port != c.note.port || l.channel != c.note.channel || left[i].second < 0) continue;
            int64_t d = std::abs((int64_t)l.tick - c.note.tick) + std::abs(l.key - c.note.key) * (int64_t)song.ppq / 4;
            if (d < nearest) nearest = d, from = i;
        }
        if (nearest <= song.ppq * 8LL) track = left[from].second, left[from].second = -1;
        for (size_t i = 0; i < song.tracks.size() && track < 0; i++) {
            const dms::Track& t = song.tracks[i];
            if (t.port == c.note.port && t.channel == c.note.channel && t.heard && !t.conductor) track = (int)i;
        }
        if (track < 0) return where = c.note.port * 16 + c.note.channel, LIVE_NO_TRACK;
        in.push_back({track, 0, dms::Written(c.note, song.tracks[track])});
    }
    if (out.empty() && in.empty()) return LIVE_DONE;

    // Taken out from the back, so that the places of the others stay right
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.track != b.track ? a.track < b.track : a.event > b.event; });
    auto make = [](size_t size) { return memset(e.alloc(size), 0, size); };
    void* all = e.all(make(0x68));
    auto add = [&](void* command) {
        At<BYTE>(command, 8) = 0;                  // the windows are refreshed once, at the end
        e.append((BYTE*)all + 0x30, command);
    };
    for (const dms::Source& s : out) add(e.remove(make(0x30), s.event, s.track));
    for (const dms::Source& s : in)
        add(e.insert(make(0x48), s.written.tick, e.note(make(0x20), s.written.key, s.written.velocity, s.written.gate), s.track, -1));
    e.deselect(*f.app, false);                     // a selection remembers places in the track
    BYTE a = *e.linkInsert, b = *e.linkDelete, c = *e.twice;
    *e.linkInsert = *e.linkDelete = *e.twice = 1;
    bool ok = e.run(all, nullptr, true);
    *e.linkInsert = a;
    *e.linkDelete = b;
    *e.twice = c;
    return ok ? LIVE_DONE : LIVE_FAILED;
}

static bool g_editDone = false;                    // the song was changed; answered when it was read again

static bool Import(const State& now) {             // true = the song was changed
    if (GetCapture() || GetAsyncKeyState(VK_LBUTTON) < 0) return false;   // you are drawing something: in a moment
    LONG id = g_share->edit, where = -1, result = Change(now, where);
    Log("live sync: %ld changes from FL Studio, result %ld", g_share->editCount, result);
    g_share->editPart = where;
    g_share->editResult = result;
    MemoryBarrier();
    g_editDone = result == LIVE_DONE;
    if (!g_editDone) g_share->edited = id;
    return g_editDone;
}

}  // namespace live
