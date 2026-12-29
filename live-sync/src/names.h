// Which of FL's channels belongs to which part of Domino: by its name, "A01" or "A01 drums".
//
// An instrument that is picked in FL names its channel after itself, so "A01" becomes "FLEX". Kept notices that and says
// what to call it instead: "A01 FLEX". Only once for each pick, so that undo in FL and a name of the user's own stay.
#pragma once
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

static std::string PartName(int part) {
    char n[8];
    sprintf_s(n, "%c%02d", 'A' + part / 16, part % 16 + 1);
    return n;
}
static int PartOf(const char* name) {              // "A01", "B10 drums" -> 0..255, else -1
    while (*name == ' ') name++;
    int port = (name[0] & ~32) - 'A';
    if (port < 0 || port > 15 || name[1] < '0' || name[1] > '9' || name[2] < '0' || name[2] > '9' || (name[3] >= '0' && name[3] <= '9')) return -1;
    int channel = (name[1] - '0') * 10 + name[2] - '0';
    return channel >= 1 && channel <= 16 ? port * 16 + channel - 1 : -1;
}
static bool IsCatcher(const std::string& name) { return !_strnicmp(name.c_str(), "catcher", 7); }   // the template's silent channel

struct Kept {
    std::vector<std::string> names;                // of all channels, at the last look
    std::map<int, int> lost;                       // channel -> the part that its name no longer says
    std::map<int, std::string> given;              // channel -> the name that got its part back

    void Forget() { names.clear(), lost.clear(), given.clear(); }
    void Look(const std::vector<std::string>& now) {
        if (now.size() != names.size()) {          // another project, or channels were added or deleted
            Forget();
            names = now;
            return;
        }
        auto in = [](const std::vector<std::string>& all, const std::string& n) { return std::find(all.begin(), all.end(), n) != all.end(); };
        for (int i = 0; i < (int)now.size(); i++) {
            if (now[i] == names[i]) continue;
            int part = PartOf(names[i].c_str());
            bool elsewhere = false;
            for (auto& n : now) elsewhere = elsewhere || (part >= 0 && PartOf(n.c_str()) == part);
            if (PartOf(now[i].c_str()) >= 0 || IsCatcher(now[i]) || elsewhere || (in(names, now[i]) && in(now, names[i]))) lost.erase(i);   // renamed or moved
            else if (part >= 0) lost[i] = part;
        }
        names = now;
    }
    std::string NewName(int channel) const {       // empty: leave it
        auto l = lost.find(channel);
        if (l == lost.end()) return "";
        auto g = given.find(channel);
        if (g != given.end() && g->second == names[channel]) return "";
        return PartName(l->second) + (names[channel].empty() ? "" : " " + names[channel]);
    }
    void Given(int channel, const std::string& name) {
        given[channel] = names[channel];
        names[channel] = name;
        lost.erase(channel);
    }
};
