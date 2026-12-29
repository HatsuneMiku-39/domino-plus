// Tests names.h without FL: which channels get their "A01" back.
//   cl /EHsc /W4 /utf-8 /std:c++17 names_test.cpp && names_test.exe
#include "../src/names.h"
typedef std::vector<std::string> V;
static int fails = 0;
static void check(const char* what, bool ok) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
static int Fix(Kept& k, V& v) {                    // what KeepNames in domino_live.cpp does
    int n = 0;
    k.Look(v);
    for (int i = 0; i < (int)v.size(); i++) { std::string s = k.NewName(i); if (!s.empty()) k.Given(i, s), v[i] = s, n++; }
    return n;
}
int main() {
    Kept k;
    V v = {"catcher", "A01", "A02 Bass", "A03", "Kick"};
    check("nothing to do at first", !Fix(k, v));
    v[1] = "AlterEgo"; check("picked on A01", Fix(k, v) == 1 && v[1] == "A01 AlterEgo" && !Fix(k, v));
    v[2] = "FLEX", v[3] = "Sytrus"; check("two at once", Fix(k, v) == 2 && v[2] == "A02 FLEX" && v[3] == "A03 Sytrus");
    v[1] = "Harmor"; check("another one on A01", Fix(k, v) == 1 && v[1] == "A01 Harmor");
    v[1] = "Harmor"; check("undo or taken off: stays, but is still A01", !Fix(k, v) && v[1] == "Harmor" && k.lost.count(1) && k.lost[1] == 0 && !Fix(k, v) && k.lost.count(1));
    v[1] = "GMS"; check("the next one gets it again", Fix(k, v) == 1 && v[1] == "A01 GMS");
    v[1] = "A01 Piano"; check("a name with A01 stays", !Fix(k, v) && v[1] == "A01 Piano");
    v[4] = "Snare"; check("a channel without a part stays", !Fix(k, v) && k.lost.empty());
    std::swap(v[1], v[4]); check("moved in the channel rack", !Fix(k, v) && k.lost.empty());
    std::swap(v[1], v[4]); Fix(k, v);
    v[1] = "GMS", Fix(k, v), v[1] = "GMS", Fix(k, v); std::swap(v[1], v[4]); check("moved without its A01: the other one isn't A01", !Fix(k, v) && k.lost.empty());
    v = {"catcher", "Piano", "A02", "A03"}; check("another project", !Fix(k, v) && k.lost.empty());
    v = {"catcher", "A01", "A02", "A03"}; k.Forget(); Fix(k, v); k.Forget(); v[1] = "Piano"; check("another project of the same size", !Fix(k, v) && v[1] == "Piano");
    v = {"catcher", "A01", "A02"}; k.Forget(); Fix(k, v); v = {"catcher", "A02"}; check("deleted: A02 isn't A01", !Fix(k, v));
    v = {"catcher", "A01"}; k.Forget(); Fix(k, v); v[1] = "catcher"; check("made a catcher", !Fix(k, v)); v = {"A01", "B16 x"}; k.Forget(); Fix(k, v); v[1] = ""; check("no name at all", Fix(k, v) == 1 && v[1] == "B16");
    printf("failures: %d\n", fails);
    return fails;
}
