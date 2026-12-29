// Reads the notes of the parts' patterns ("A01"..) out of a saved FL Studio project (.flp). It only reads.
//
// File: "FLhd", header with the ticks per beat, "FLdt", then events: a number (1 byte) and its data, which is
// 1, 2 or 4 bytes for numbers up to 63, 127 and 191, and has its length in front from 192 on. Used here:
//   64 channel starts (its number)   203 name (the first one after 64 is the channel's)
//   65 pattern starts (its number)   193 pattern name   224 pattern notes, 24 bytes each
//   213 data of a plugin (Domino Live finds its own, to know which save this is)
//   172 is an exception, new in FL 2026: 3 bytes when the first is 1, else 5
#pragma once
#include <stdint.h>
#include <string.h>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace flp {

struct Note {
    int position, length, key, velocity, channel;   // velocity: 0..128, 100 = 78 %; channel: its number in the file
    bool operator<(const Note& o) const { return std::tie(position, key, length, velocity) < std::tie(o.position, o.key, o.length, o.velocity); }
    bool operator==(const Note& o) const { return position == o.position && key == o.key && length == o.length && velocity == o.velocity; }
};
struct Channel { int number; std::wstring name; };
struct Pattern { std::wstring name; std::vector<Note> notes; };
struct Project {
    int ppq = 0;
    std::vector<Channel> channels;                 // in the order of the channel rack
    std::map<int, Pattern> patterns;
    std::vector<std::string> plugins;              // the data that starts with the wanted word
};

inline bool Read(const std::vector<uint8_t>& d, const char* wanted, Project& out) {
    out = Project();
    auto u16 = [&](size_t i) { return d[i] | d[i + 1] << 8; };
    auto u32 = [&](size_t i) { uint32_t v; memcpy(&v, &d[i], 4); return v; };
    if (d.size() < 22 || memcmp(&d[0], "FLhd", 4) || u32(4) != 6) return false;
    out.ppq = u16(12);
    if (out.ppq < 24 || memcmp(&d[14], "FLdt", 4)) return false;
    size_t p = 22, end = d.size();
    if (u32(18) != end - p) return false;          // not written to the end yet
    int pattern = 0;
    bool named = true;
    auto text = [&](size_t at, size_t n) {
        std::wstring s((n / 2), L' ');
        if (n > 1) memcpy(&s[0], &d[at], n / 2 * 2);
        return s.substr(0, s.find(L'\0'));
    };
    while (p < end) {
        int id = d[p++];
        size_t n = id < 64 ? 1 : id < 128 ? 2 : 4;
        if (id >= 192) {
            n = 0;
            for (int shift = 0;; shift += 7) {
                if (p == end || shift > 28) return false;
                n |= (size_t)(d[p] & 127) << shift;
                if (!(d[p++] & 128)) break;
            }
        }
        if (id == 172 && p < end) n = d[p] == 1 ? 3 : 5;
        if (n > end - p) return false;
        if (id == 64) {
            out.channels.push_back({u16(p), L""});
            named = false;
            pattern = 0;
        } else if (id == 65) {
            pattern = u16(p);
            named = true;
        } else if (id == 203 && !named) {
            out.channels.back().name = text(p, n);
            named = true;
        } else if (id == 193 && pattern) {
            out.patterns[pattern].name = text(p, n);
        } else if (id == 224 && pattern) {
            if (n % 24) return false;              // another FL version with other notes
            for (size_t i = p; i < p + n; i += 24) {
                if (u16(i + 4) & 8) continue;      // a slide: no note of its own
                out.patterns[pattern].notes.push_back({(int)u32(i), (int)u32(i + 8), u16(i + 12), d[i + 21], u16(i + 6)});
            }
        } else if (id == 213) {
            std::string all((const char*)&d[p], n);
            size_t at = all.find(wanted);
            if (at != std::string::npos) out.plugins.push_back(all.substr(at));
        }
        p += n;
    }
    return true;
}

}  // namespace flp
