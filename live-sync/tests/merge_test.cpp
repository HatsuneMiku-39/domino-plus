// Tests the way back from FL to Domino without either program: dms::Written, merge.h, and flp.h with damaged files.
//   cl /EHsc /W4 /utf-8 /std:c++17 /fsanitize=address merge_test.cpp && merge_test.exe [project.flp ...]
#include "../src/merge.h"
#include <stdio.h>
#include <random>
#include <map>
typedef std::vector<uint8_t> B;
static std::mt19937 R(7);
static int rnd(int a, int b) { return a + (int)(R() % (unsigned)(b - a)); }
static void rec(B& o, int tag, const B& d) { uint16_t t = (uint16_t)tag; uint32_t n = (uint32_t)d.size(); o.insert(o.end(), (uint8_t*)&t, (uint8_t*)&t + 2); o.insert(o.end(), (uint8_t*)&n, (uint8_t*)&n + 4); o.insert(o.end(), d.begin(), d.end()); }
static void num(B& o, int tag, int v) { rec(o, tag, B((uint8_t*)&v, (uint8_t*)&v + 4)); }
static B file(const char* p) { B d; FILE* f; if (fopen_s(&f, p, "rb")) return d; fseek(f, 0, SEEK_END); d.resize(ftell(f)); rewind(f); fread(d.data(), 1, d.size(), f); fclose(f); return d; }
typedef std::map<std::tuple<int,int,int,int>, int> Bag;
static Bag bag(const merge::Notes& v) { Bag b; for (auto& n : v) b[{n.position, n.length, n.key, n.velocity}]++; return b; }
int main(int c, char** v) {
    int fails = 0, exact = 0, all = 0;
    for (int i = 0; i < 20000; i++) {              // Written() is the way back of Read()
        dms::Track t; t.shift = rnd(0, 3) ? rnd(-500, 500) : 0; t.gate = rnd(0, 3) ? 100 : rnd(10, 100); t.transpose = rnd(0, 2) ? 0 : rnd(-12, 13); int from = rnd(0, 3) ? 1 : rnd(1, 4);
        t.start = t.shift ? (from - 1) * 1920 : 0;
        LiveNote want = {rnd(0, 9000), rnd(1, 900), 0, 0, (uint8_t)rnd(20, 100), (uint8_t)rnd(1, 128)}, w = dms::Written(want, t);
        B e, tr, d; num(e, 1001, w.tick); num(e, 2001, w.key); num(e, 2002, w.velocity); num(e, 2003, w.gate);
        num(tr, 1012, t.shift); num(tr, 1016, t.gate); num(tr, 1017, t.transpose); num(tr, 1019, from); num(tr, 1015, 1); rec(tr, 2001, e); num(d, 1002, 480); rec(d, 1003, tr);
        dms::Song s; if (!dms::Read(d, s, true) || s.notes.size() != 1) { fails++; continue; }
        LiveNote g = s.notes[0]; all++;
        bool unreachable = t.shift > 0 && want.tick >= t.start && want.tick < t.start + t.shift;
        if (g == want) exact++; else if (!unreachable) { if (fails++ < 5) printf("back: %d %d -> %d %d shift %d start %d gate %d\n", want.tick, want.gate, g.tick, g.gate, t.shift, t.start, t.gate); }
    }
    printf("Written: %d of %d exact\n", exact, all);
    int asked = 0;
    for (int i = 0; i < 20000; i++) {              // three versions: result = Domino's - FL's removed + FL's added
        merge::Scale sc = {480, rnd(0, 2) ? 960 : 96}; std::vector<LiveNote> a;
        for (int k = rnd(0, 14); k; k--) a.push_back({rnd(0, 30) * 120, rnd(1, 4) * 60, 0, 2, (uint8_t)rnd(60, 64), (uint8_t)rnd(1, 128)});
        merge::Notes before = merge::ToFl(a, sc), fl; std::vector<LiveNote> dom, out, in;
        int m = rnd(0, 4);
        for (auto n : before) { int r = rnd(0, 8); if (m && !r) continue; if (m && r == 1) n.key++; fl.push_back(n); }
        if (m) for (int k = rnd(0, 3); k; k--) fl.push_back({rnd(0, 50) * 100, 77, 70, 50, 0});
        std::sort(fl.begin(), fl.end());
        int m2 = rnd(0, 3);
        for (auto n : a) { int r = rnd(0, 8); if (m2 && !r) continue; if (m2 && r == 1) n.key--; dom.push_back(n); }
        bool ok = merge::Changes(before, fl, dom, sc, 2, out, in);
        if (!m && (!out.empty() || !in.empty() || !ok)) fails++, printf("nothing changed in FL, but changes\n");
        if (!ok) { asked++; if (!m2) fails++, printf("asked for nothing\n"); continue; }
        std::vector<LiveNote> res = dom;
        for (auto& o : out) { auto at = std::find(res.begin(), res.end(), o); if (at == res.end()) { fails++; break; } res.erase(at); }
        for (auto& o : in) res.push_back(o);
        if (!m2 && sc.to == 960) { merge::Notes got = merge::ToFl(res, sc); Bag x = bag(got), y = bag(fl); if (x.size() != y.size()) { bool vel = true; for (auto& n : got) n.velocity = 0; auto f2 = fl; for (auto& n : f2) n.velocity = 0; std::sort(got.begin(), got.end()); std::sort(f2.begin(), f2.end()); vel = got == f2; if (!vel && fails++ < 5) printf("result is not FL's\n"); } }
    }
    printf("merge: asked %d times\n", asked);
    int read = 0;
    for (int f = 1; f < c; f++) {                  // damaged files
        B d = file(v[f]); flp::Project p; if (!flp::Read(d, "DominoLive2", p)) { printf("%s not read\n", v[f]); fails++; continue; }
        size_t notes = 0; for (auto& q : p.patterns) notes += q.second.notes.size(); printf("%s: %zu notes, %zu channels, %zu own\n", strrchr(v[f], '\\') ? strrchr(v[f], '\\') : v[f], notes, p.channels.size(), p.plugins.size());
        for (int i = 0; i < 300; i++) { B x = d; if (i % 3 == 0) { x.resize(rnd(0, (int)x.size())); if (x.size() > 22) { uint32_t n = (uint32_t)x.size() - 22; memcpy(&x[18], &n, 4); } } else for (int k = rnd(1, 9); k; k--) x[rnd(i % 2 ? 0 : 22, (int)x.size())] = (uint8_t)R(); x.shrink_to_fit(); read += flp::Read(x, "DominoLive2", p); }
    }
    printf("damaged files: no crash, %d still readable\nfails %d\n", read, fails);
    return fails != 0;
}
