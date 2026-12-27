// Prints the notes the live sync reads from .dms files:  dms_dump <file> [repeat]
#include "../src/dms.h"
#include <stdio.h>
#include <stdlib.h>
#include <chrono>
int main(int c, char** v) {
    if (c < 2) return 2;
    FILE* f = nullptr;
    if (fopen_s(&f, v[1], "rb") || !f) return 2;
    std::vector<uint8_t> file, raw;
    uint8_t b[65536];
    for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) file.insert(file.end(), b, b + n);
    fclose(f);
    dms::Song s;
    auto t = std::chrono::steady_clock::now();
    bool ok = dms::Unpack(file.data(), file.size(), raw) && dms::Read(raw, s);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    if (c > 2) {   // damaged files must be refused, never crash
        int seen = 0;
        srand(1);
        for (int i = 0; i < atoi(v[2]); i++) {
            std::vector<uint8_t> g = i & 1 ? raw : file;
            for (int k = 0; k <= i % 5; k++) g[(size_t)rand() * 32768u % g.size() + 0] ^= (uint8_t)(1 << rand() % 8);
            if (i % 7 == 0) g.resize(rand() % g.size());
            std::vector<uint8_t> o;
            dms::Song q;
            seen += i & 1 ? dms::Read(g, q) : dms::Unpack(g.data(), g.size(), o) && dms::Read(o, q);
        }
        printf("damaged copies read: %d of %s, no crash\n", seen, v[2]);
    }
    printf("%s ppq %d notes %zu ms %.2f\n", ok ? "ok" : "BAD", s.ppq, s.notes.size(), ms);
    if (c <= 2) for (auto& n : s.notes) printf("%d %d %d %d %d %d\n", n.port, n.channel, n.tick, n.gate, n.key, n.velocity);
    return ok ? 0 : 1;
}
