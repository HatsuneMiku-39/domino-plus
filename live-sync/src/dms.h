// Reads the notes out of a Domino song (.dms), the way Domino plays them.
//
// File: "PortalSequenceData", 4 bytes unpacked size, then a zlib stream. Unpacked, it is a list of records:
// tag (2 bytes), length (4 bytes), data; the data of tracks and events is again such a list.
//   song    1002 ticks per quarter note, 1003 track (once per track; the first is the conductor)
//   track   1000 port, 1001 channel, 1002 name, 1003 is conductor, 1012 tick shift, 1015 is heard (mute, solo),
//           1016 gate %, 1017 transpose, 1019 measure the shift starts at, then the events:
//           2001 note, 2015 time signature, and others that aren't needed here
//   event   1001 tick; note: 2001 key, 2002 velocity, 2003 gate; time signature: 2001 / 2002
// What the track settings do was checked against what Domino sends while playing (tests\): shifted before
// the start = not played, transposed too far = the last key, gate at least 1 tick, the key range changes nothing.
#pragma once
#include <stdint.h>
#include <string.h>
#include <string>
#include <algorithm>
#include <tuple>
#include <vector>

struct LiveNote {
    int32_t tick, gate;
    uint8_t port, channel, key, velocity;   // port and channel from 0
    bool operator==(const LiveNote& o) const { return !memcmp(this, &o, sizeof o); }
};

namespace dms {

// ----------------------------------------------------------------------------------- unpacking --
class Inflate {   // RFC 1951
    const uint8_t *p, *end;
    uint32_t bits = 0;
    int count = 0;
    bool bad = false;
    struct Codes { uint16_t n[16], symbol[288]; };

    int Bit() {
        if (!count) {
            if (p == end) { bad = true; return 0; }
            bits = *p++;
            count = 8;
        }
        int b = bits & 1;
        bits >>= 1;
        count--;
        return b;
    }
    int Bits(int n) {
        int v = 0;
        for (int i = 0; i < n; i++) v |= Bit() << i;
        return v;
    }
    static bool Make(Codes& c, const uint8_t* len, int n) {
        memset(c.n, 0, sizeof c.n);
        for (int i = 0; i < n; i++) c.n[len[i]]++;
        c.n[0] = 0;
        int left = 1;
        for (int i = 1; i < 16; i++)
            if ((left = (left << 1) - c.n[i]) < 0) return false;
        uint16_t at[16] = {};
        for (int i = 1; i < 15; i++) at[i + 1] = at[i] + c.n[i];
        for (int i = 0; i < n; i++)
            if (len[i]) c.symbol[at[len[i]]++] = (uint16_t)i;
        return true;
    }
    int Symbol(const Codes& c) {
        int code = 0, first = 0, index = 0;
        for (int i = 1; i < 16; i++) {
            code |= Bit();
            if (code - c.n[i] < first) return c.symbol[index + code - first];
            index += c.n[i];
            first = (first + c.n[i]) << 1;
            code <<= 1;
        }
        bad = true;
        return 256;
    }
    bool Block(const Codes& lit, const Codes& dist, std::vector<uint8_t>& out, size_t limit) {
        static const uint16_t base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const uint8_t extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const uint16_t dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        while (!bad) {
            int s = Symbol(lit);
            if (s < 256) {
                out.push_back((uint8_t)s);
            } else if (s == 256) {
                return !bad;
            } else {
                if ((s -= 257) >= 29) break;
                int n = base[s] + Bits(extra[s]), d = Symbol(dist);
                if (bad || d >= 30) break;
                size_t back = dbase[d] + (size_t)Bits(d < 4 ? 0 : (d >> 1) - 1);
                if (back > out.size()) break;
                for (; n; n--) out.push_back(out[out.size() - back]);
            }
            if (out.size() > limit) break;
        }
        return false;
    }

public:
    Inflate(const uint8_t* data, size_t size) : p(data), end(data + size) {}
    bool Run(std::vector<uint8_t>& out, size_t limit) {
        for (bool last = false; !last && !bad;) {
            last = Bit() != 0;
            int type = Bits(2);
            if (type == 0) {
                count = 0;
                if (end - p < 4) return false;
                size_t n = p[0] | p[1] << 8;
                p += 4;
                if ((size_t)(end - p) < n || out.size() + n > limit) return false;
                out.insert(out.end(), p, p + n);
                p += n;
            } else if (type < 3) {
                uint8_t len[320] = {};
                int nl = 288, nd = 30;
                if (type == 1) {
                    for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                    for (int i = 0; i < 30; i++) len[288 + i] = 5;
                } else {
                    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
                    nl = Bits(5) + 257;
                    nd = Bits(5) + 1;
                    int nc = Bits(4) + 4;
                    if (nl > 286 || nd > 30) return false;
                    uint8_t cl[19] = {};
                    for (int i = 0; i < nc; i++) cl[order[i]] = (uint8_t)Bits(3);
                    Codes c;
                    if (!Make(c, cl, 19)) return false;
                    for (int i = 0; i < nl + nd && !bad;) {
                        int s = Symbol(c), prev = 0, n;
                        if (s < 16) { len[i++] = (uint8_t)s; continue; }
                        if (s == 16) {
                            if (!i) return false;
                            prev = len[i - 1];
                            n = 3 + Bits(2);
                        } else {
                            n = s == 17 ? 3 + Bits(3) : 11 + Bits(7);
                        }
                        if (i + n > nl + nd) return false;
                        while (n--) len[i++] = (uint8_t)prev;
                    }
                }
                Codes lit, dist;
                if (bad || !Make(lit, len, nl) || !Make(dist, len + nl, nd)) return false;
                if (!Block(lit, dist, out, limit)) return false;
            } else {
                return false;
            }
        }
        return !bad;
    }
};

// ------------------------------------------------------------------------------------- records --
struct Rec { int tag; const uint8_t* data; uint32_t size; };

class Reader {
    const uint8_t *p, *end;
public:
    bool bad = false;
    Reader(const uint8_t* d, size_t n) : p(d), end(d + n) {}
    bool Next(Rec& r) {
        if (p == end) return false;
        if (end - p < 6) { bad = true; return false; }
        uint32_t n;
        memcpy(&n, p + 2, 4);
        r = {p[0] | p[1] << 8, p + 6, n};
        if ((size_t)(end - p - 6) < n) { bad = true; return false; }
        p += 6 + (size_t)n;
        return true;
    }
};
static inline int Int(const Rec& r) {   // 1, 2 or 4 bytes
    uint32_t v = 0;
    memcpy(&v, r.data, r.size < 4 ? r.size : 4);
    return (int)v;
}

struct Track {                       // how the notes of a track become what is heard
    int port = 0, channel = 0, shift = 0, start = 0, gate = 100, transpose = 0;   // start: from this tick on they are shifted
    bool heard = true, conductor = false;
    int notes = 0;                   // how many are written in it
    std::string name;                // in the code page of Domino's Windows
};
struct Source { int track, event; LiveNote written; };   // where a note stands in the song, and as what
struct Song {
    int ppq = 480;
    std::vector<LiveNote> notes;     // by port, channel, tick, key
    std::vector<Track> tracks;
    std::vector<Source> sources;     // one per note, only when asked for
};

// The way back: what has to be written into the track so that this note is heard
inline LiveNote Written(LiveNote n, const Track& t) {
    if (t.shift) n.tick = n.tick - t.shift >= t.start ? n.tick - t.shift : (std::min)(n.tick, t.start);   // some places can't be reached
    n.tick = (std::max)(0, n.tick);
    if (t.gate > 0 && t.gate != 100) n.gate = (int)(((int64_t)n.gate * 100 + t.gate - 1) / t.gate);
    n.key = (uint8_t)(std::min)(127, (std::max)(0, n.key - t.transpose));
    return n;
}

inline bool Unpack(const uint8_t* file, size_t size, std::vector<uint8_t>& out) {
    static const char magic[] = "PortalSequenceData";
    if (size < 24 || memcmp(file, magic, 18)) return false;
    uint32_t n;
    memcpy(&n, file + 18, 4);
    if (n > 256u << 20) return false;
    out.clear();
    out.reserve(n);
    Inflate z(file + 24, size - 24);   // 2 more bytes: the zlib header
    return z.Run(out, n) && out.size() == n;
}

inline bool Read(const std::vector<uint8_t>& d, Song& song, bool sources = false) {
    struct Sig { int tick, num, den; };
    std::vector<Sig> sigs;
    song.notes.clear();
    song.tracks.clear();
    song.sources.clear();
    song.ppq = 480;
    Rec r, t, e;
    Reader top(d.data(), d.size());
    while (top.Next(r)) {
        if (r.tag == 1002) song.ppq = Int(r);
        if (r.tag != 1003) continue;
        int port = 0, channel = 0, shift = 0, heard = 1, gate = 100, transpose = 0, from = 1, conductor = 0, event = -1;
        int number = (int)song.tracks.size();
        song.tracks.emplace_back();
        size_t first = song.notes.size();
        std::string name;
        Reader track(r.data, r.size);
        while (track.Next(t)) {
            if (t.tag >= 2000) event++;
            switch (t.tag) {
            case 1000: port = Int(t); break;
            case 1001: channel = Int(t); break;
            case 1002: name.assign((const char*)t.data, t.size); break;
            case 1003: conductor = Int(t); break;
            case 1012: shift = Int(t); break;
            case 1015: heard = Int(t); break;
            case 1016: gate = Int(t); break;
            case 1017: transpose = Int(t); break;
            case 1019: from = Int(t); break;
            case 2001: case 2015: {
                int tick = 0, a = 0, b = 0, c = 0;
                Reader ev(t.data, t.size);
                while (ev.Next(e)) {
                    if (e.tag == 1001) tick = Int(e);
                    else if (e.tag == 2001) a = Int(e);
                    else if (e.tag == 2002) b = Int(e);
                    else if (e.tag == 2003) c = Int(e);
                }
                if (ev.bad) return false;
                if (t.tag == 2015) sigs.push_back({tick, a, b});
                else if (b > 0) {
                    song.notes.push_back({tick, c, 0, 0, (uint8_t)a, (uint8_t)b});
                    if (sources) song.sources.push_back({number, event, song.notes.back()});
                }
            }
            }
        }
        if (track.bad) return false;
        Track& info = song.tracks.back();
        info.port = port;
        info.channel = channel;
        info.shift = shift;
        info.gate = gate;
        info.transpose = transpose;
        info.heard = heard != 0;
        info.conductor = conductor != 0;
        info.notes = (int)(song.notes.size() - first);
        info.name = name;
        if (!heard || port < 0 || port > 15 || channel < 0 || channel > 15) {
            song.notes.resize(first);
            if (sources) song.sources.resize(first);
            continue;
        }
        int start = 0;   // where measure "from" starts
        if (shift) {
            int num = 4, den = 4;
            size_t s = 0;
            for (int m = 1; m < from; m++) {
                for (; s < sigs.size() && sigs[s].tick <= start; s++)
                    if (sigs[s].num > 0 && sigs[s].den > 0) num = sigs[s].num, den = sigs[s].den;
                start += song.ppq * 4 * num / den;
            }
        }
        info.start = start;
        size_t keep = first;
        for (size_t i = first; i < song.notes.size(); i++) {
            LiveNote n = song.notes[i];
            if (shift && n.tick >= start) n.tick += shift;
            if (n.tick < 0) continue;
            n.gate = (std::max)(1, (int)((int64_t)n.gate * gate / 100));
            n.key = (uint8_t)(std::min)(127, (std::max)(0, n.key + transpose));
            n.port = (uint8_t)port;
            n.channel = (uint8_t)channel;
            if (sources) song.sources[keep] = song.sources[i];
            song.notes[keep++] = n;
        }
        song.notes.resize(keep);
        if (sources) song.sources.resize(keep);
    }
    if (top.bad || song.ppq < 24 || song.ppq > 100000) return false;
    auto before = [](const LiveNote& a, const LiveNote& b) {
        return std::tie(a.port, a.channel, a.tick, a.key, a.gate, a.velocity) < std::tie(b.port, b.channel, b.tick, b.key, b.gate, b.velocity);
    };
    if (sources) {
        std::vector<std::pair<LiveNote, Source>> both;
        both.reserve(song.notes.size());
        for (size_t i = 0; i < song.notes.size(); i++) both.push_back({song.notes[i], song.sources[i]});
        std::stable_sort(both.begin(), both.end(), [&](const auto& a, const auto& b) { return before(a.first, b.first); });
        for (size_t i = 0; i < both.size(); i++) song.notes[i] = both[i].first, song.sources[i] = both[i].second;
    } else {
        std::sort(song.notes.begin(), song.notes.end(), before);
    }
    return true;
}

}  // namespace dms
