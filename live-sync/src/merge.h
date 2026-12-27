// Live sync, both ways: what was changed in FL, and whether it goes together with what was changed in Domino.
// Three versions of a part are compared: what FL was given last, what FL has now and what Domino has now. They
// are compared as FL's notes, so a note that nobody touched keeps its exact place in Domino.
#pragma once
#include <algorithm>
#include <iterator>
#include "dms.h"
#include "flp.h"

namespace merge {
typedef std::vector<flp::Note> Notes;              // always sorted

struct Scale {                                     // Domino's ticks to FL's, rounded the way the notes are written to FL
    int from, to;
    int Fl(int64_t t) const { return (int)((t * to * 2 + from) / (2 * from)); }
    int Domino(int64_t t) const { return (int)((t * from * 2 + to) / (2 * to)); }
};

inline flp::Note ToFl(const LiveNote& n, Scale s) {
    int a = s.Fl(n.tick);
    return {a, (std::max)(1, s.Fl((int64_t)n.tick + n.gate) - a), n.key, (n.velocity * 256 + 127) / 254, 0};
}
inline LiveNote ToDomino(const flp::Note& n, Scale s, int part) {
    int a = s.Domino(n.position), length = n.length > 0 ? n.length : s.to / 4;   // 0: a step in the channel rack
    int velocity = (n.velocity * 254 + 128) / 256;
    return {a, (std::max)(1, s.Domino((int64_t)n.position + length) - a), (uint8_t)(part / 16), (uint8_t)(part % 16),
            (uint8_t)(std::min)(127, n.key), (uint8_t)(std::min)(127, (std::max)(1, velocity))};
}
inline Notes ToFl(const std::vector<LiveNote>& v, Scale s) {
    Notes r;
    r.reserve(v.size());
    for (const LiveNote& n : v) r.push_back(ToFl(n, s));
    std::sort(r.begin(), r.end());
    return r;
}

// What has to be taken out of and put into Domino's part. false: the same notes were changed in both.
inline bool Changes(const Notes& before, const Notes& fl, const std::vector<LiveNote>& domino, Scale s, int part, std::vector<LiveNote>& out, std::vector<LiveNote>& in) {
    std::vector<std::pair<flp::Note, LiveNote>> d;
    d.reserve(domino.size());
    for (const LiveNote& n : domino) d.push_back({ToFl(n, s), n});
    std::stable_sort(d.begin(), d.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    Notes now, gone, added, theirs, missing, fresh, others;
    for (auto& n : d) now.push_back(n.first);
    std::set_difference(before.begin(), before.end(), fl.begin(), fl.end(), std::back_inserter(gone));
    std::set_difference(fl.begin(), fl.end(), before.begin(), before.end(), std::back_inserter(added));
    std::set_difference(now.begin(), now.end(), before.begin(), before.end(), std::back_inserter(theirs));
    std::set_difference(gone.begin(), gone.end(), now.begin(), now.end(), std::back_inserter(missing));      // gone in both
    std::set_difference(added.begin(), added.end(), theirs.begin(), theirs.end(), std::back_inserter(fresh));   // new only in FL
    std::set_difference(theirs.begin(), theirs.end(), added.begin(), added.end(), std::back_inserter(others));  // new only in Domino
    size_t at = 0;
    for (const flp::Note& n : gone) {
        while (at < d.size() && d[at].first < n) at++;
        if (at < d.size() && d[at].first == n) out.push_back(d[at++].second);
    }
    for (const flp::Note& n : fresh) in.push_back(ToDomino(n, s, part));
    // A note that is gone in both and nothing else new: deleted twice, no question. Otherwise it was changed twice.
    return missing.empty() || (fresh.empty() && others.empty());
}

}  // namespace merge
