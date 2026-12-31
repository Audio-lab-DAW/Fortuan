// Two seals side by side (dsp/al_seal.h): seal_compare a.seal b.seal [--all]
//   exit 0: the same bits; 1: only differences nobody hears; 3: one that may be heard. Needs nothing but a compiler.
#include "../../native/dsp/al_seal.h"
#include <cstdio>
#include <fstream>
#include <iterator>
using namespace al;
static bool slurp(const char* path, std::string& o) { std::ifstream f(path, std::ios::binary); if (!f) return false; o.assign(std::istreambuf_iterator<char>(f), {}); return true; }
int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: seal_compare a.seal b.seal [--all]\n"); return 2; }
    seal::Seal a, b; std::string t;
    if (!slurp(argv[1], t) || !seal::unpack(t, a) || !slurp(argv[2], t) || !seal::unpack(t, b)) { fprintf(stderr, "not a seal\n"); return 2; }
    if (a.points.size() != b.points.size()) { printf("%zu points against %zu\n", a.points.size(), b.points.size()); return 3; }
    int bits = 0, heard = 0, own = 0; std::string bad;   // own: differs although what goes in is the same
    for (size_t i = 0; i < a.points.size(); i++) {
        const seal::Diff d = seal::compare(a.points[i], b.points[i], a.frames); const seal::Point& p = a.points[i];
        if (p.type == "in") bad.clear();
        if (d.same) continue;
        bits++; heard += d.heard(); const bool first = bad != p.track; bad = p.track; own += first;
        if (first || argc > 3) printf("%s %-14s %-8s %-10s %7.1f dB under the sound, level %+.4f dB, from part %d\n", first ? "*" : " ", p.track.c_str(), p.id.c_str(), p.type.c_str(), -d.rel, d.level, d.first);
    }
    printf("%zu points: %zu the same bits, %d differ (%d begin one), %d may be heard\n", a.points.size(), a.points.size() - bits, bits, own, heard);
    return heard ? 3 : bits ? 1 : 0;
}
