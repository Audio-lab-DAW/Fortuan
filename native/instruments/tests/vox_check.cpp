// Throat sings words (vox.h, 28 Dec 2026): it sounds, is in tune, keeps the consonants before the beat (across the loop's end too), comes in
// inside a note, follows the tempo, sings the same at every block size and nearly the same at every rate, leaves the clip's own notes to
// the score, sings what is played by hand, asks for no memory while it plays, and is silent afterwards. Exit 1 on a failure.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>
#include <string>
#include <vector>
#include "../instrument.h"
#include "../../engine/core/sung_shelf.h"

static bool gWatch = false; static long gMade = 0;
void* operator new(std::size_t n) { if (gWatch) gMade++; if (void* p = std::malloc(n ? n : 1)) return p; std::abort(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace al::inst;
static int fails = 0;
static void check(bool ok, const char* what, double a = 0, double b = 0) { std::printf("%s %s (%.4g, %.4g)\n", ok ? "ok  " : "FAIL", what, a, b); if (!ok) fails++; }

// two bars: "see me hold on / sing a long day", the first word on the loop's start
static const char* kNotes = "\"vr\":[0,8],\"vs\":["
    "[0,1,60,0.8,0,0,1,\"S IY1\",1,1,null,0],[1,1,62,0.8,0,1,1,\"M IY1\",1,1,null,0],[2,1,64,0.8,0,2,1,\"HH OW1 L D\",1,1,null,0],[3,0.75,60,0.8,0,3,1,\"AA1 N\",1,1,null,0],"
    "[4,1,65,0.8,1,0,1,\"S IH1 NG\",1,1,null,0],[5,0.5,64,0.7,1,1,0,\"AH0\",1,1,null,0],[5.5,0.5,62,0.8,1,2,1,\"L AO1 NG\",1,1,null,0],[6,1.75,60,0.8,1,3,1,\"D EY1\",1,1,null,0]]";
static std::unique_ptr<Instrument> make(double sr, const std::string& more = "", double bpm = 120) {
    al::JValue j; std::string err; if (!al::parseJson("{\"size\":16,\"press\":50,\"breath\":15,\"vib\":20,\"space\":0,\"human\":30" + (more.empty() ? "" : "," + more) + "}", j, err)) { std::printf("FAIL json %s\n", err.c_str()); std::exit(1); }
    auto I = makeInstrument("thrt"); I->prepare(sr); I->setTempo(bpm); I->setJson(j); return I;
}
struct Run { double sr = 48000, bpm = 120, from = 0, to = 10, loop = 0; std::function<int(int)> block = [](int) { return 128; }; std::function<double(double)> tempo; };
static std::vector<float> sing(Instrument& I, const Run& r) {
    const double secs = (r.to - r.from) * 60 / r.bpm; const long n = (long)(secs * r.sr); std::vector<float> L((size_t)n + 4096), R(L.size()); double u = r.from; int k = 0;
    for (long p = 0; p < n;) {
        const int b = r.block(k++); const double bpf = (r.tempo ? r.tempo(u) : r.bpm) / 60 / r.sr;
        gWatch = true; I.songLoop(0, r.loop > 0 ? r.loop : -1); I.songBeat(u, bpf, true); I.process(&L[(size_t)p], &R[(size_t)p], b); gWatch = false;
        p += b; u += b * bpf; if (r.loop > 0 && u >= r.loop) u -= r.loop;
    }
    L.resize((size_t)n); return L;
}
static double rms(const std::vector<float>& x, double a, double b, double sr) { double s = 0; long n = 0; for (long i = std::max(0L, (long)(a * sr)); i < (long)(b * sr) && i < (long)x.size(); i++) s += x[(size_t)i] * (double)x[(size_t)i], n++; return std::sqrt(s / std::max(1L, n)); }
static double hissOf(const std::vector<float>& x, double a, double b, double sr) { double s = 0; long n = 0; for (long i = std::max(1L, (long)(a * sr)); i < (long)(b * sr) && i < (long)x.size(); i++) { const double d = x[(size_t)i] - x[(size_t)i - 1]; s += d * d; n++; } return std::sqrt(s / std::max(1L, n)); }
static double pitchOf(const std::vector<float>& x, double at, double sr) {   // by its own copy one period later
    const long o = (long)(at * sr), w = (long)(.04 * sr); double best = -1e9, lag = 0; std::vector<double> c((size_t)(sr / 80) + 2);
    for (long t = (long)(sr / 700); t < (long)(sr / 80); t++) { double s = 0, e = 1e-12, f = 1e-12; for (long i = 0; i < w; i++) { const double p = x[(size_t)(o + i)], q = x[(size_t)(o + i + t)]; s += p * q; e += p * p; f += q * q; } c[(size_t)t] = s / std::sqrt(e * f); }
    for (long t = (long)(sr / 700) + 1; t < (long)(sr / 80) - 1; t++) if (c[(size_t)t] > best + .03 && c[(size_t)t] >= c[(size_t)t - 1] && c[(size_t)t] >= c[(size_t)t + 1]) { best = c[(size_t)t]; const double a = c[(size_t)t - 1], b = c[(size_t)t + 1]; lag = t + .5 * (a - b) / (a - 2 * best + b); }
    return 69 + 12 * std::log2(sr / lag / 440);
}

int main() {
    const std::string S = kNotes; const double sr = 48000;
    { auto I = make(sr, S); Run r; r.from = -1; r.to = 13; const auto x = sing(*I, r); double pk = 0; bool fin = true; for (float v : x) { fin &= std::isfinite(v); pk = std::max(pk, (double)std::fabs(v)); }
      check(fin && pk > .2 && pk < 1.6, "it sings, no bad numbers: peak", pk); check(rms(x, .5, 4.4, sr) > .05, "loud enough", rms(x, .5, 4.4, sr)); check(rms(x, 6, 7, sr) < 1e-4, "silent after the last word", rms(x, 6, 7, sr));
      check(gMade == 0, "no memory asked for while it plays", (double)gMade);
      // the beat 4 word begins with S: 2.5 s here. Air before the beat, the vowel on it
      check(hissOf(x, 2.42, 2.49, sr) > .004 && rms(x, 2.52, 2.62, sr) > rms(x, 2.42, 2.49, sr), "the consonant lies before the beat", hissOf(x, 2.42, 2.49, sr), rms(x, 2.52, 2.62, sr));
      const double want[] = {62, 64, 60}, when[] = {1.3, 1.8, 4.1}; for (int i = 0; i < 3; i++) { const double p = pitchOf(x, when[i], sr); check(std::fabs(p - want[i]) < .45, "in tune", p, want[i]); }
      auto J = make(sr, S); const auto y = sing(*J, r); check(x == y, "the same song gives the same take");
      for (int b : {32, 64, 441, 1024, -1}) { auto K = make(sr, S); Run q = r; q.block = [b](int k) { return b > 0 ? b : 1 + (k * 7919) % 700; }; const auto z = sing(*K, q); double d = 0, e = 0; for (size_t i = 0; i < std::min(x.size(), z.size()); i++) d += (x[i] - z[i]) * (double)(x[i] - z[i]), e += x[i] * (double)x[i]; check(d < e * 1e-4 || std::fabs(20 * std::log10(rms(z, .5, 4.4, sr) / rms(x, .5, 4.4, sr))) < .5, "another block size", b, d / e); }
      for (double q : {44100., 88200., 96000.}) { auto K = make(q, S); Run t = r; t.sr = q; const auto z = sing(*K, t); const double dB = 20 * std::log10(rms(z, .5, 4.4, q) / rms(x, .5, 4.4, sr)); check(std::fabs(dB) < 2, "another rate: dB apart", q, dB); const double p = pitchOf(z, 1.8, q); check(std::fabs(p - 64) < .45, "and in tune", p); } }
    { auto I = make(sr, S); Run r; r.to = 24; r.loop = 8; const auto x = sing(*I, r);   // round two begins at 4 s, three at 8 s
      check(hissOf(x, 3.92, 3.99, sr) > .004, "the loop's first consonant lies before its end", hissOf(x, 3.92, 3.99, sr)); double jump = 0; for (double at : {4., 8.}) for (long i = (long)((at - .002) * sr); i < (long)((at + .002) * sr); i++) jump = std::max(jump, (double)std::fabs(x[(size_t)i] - x[(size_t)i - 1])); check(jump < .35, "no click where it turns", jump);
      const double d = 20 * std::log10(rms(x, 8.5, 11.5, sr) / rms(x, 4.5, 7.5, sr)); check(std::fabs(d) < .5, "each round as loud", d); }
    { auto I = make(sr, S); Run r; r.from = 6.6; r.to = 8; const auto x = sing(*I, r); check(rms(x, .06, .3, sr) > .03, "started inside a note, it comes in on the vowel", rms(x, .06, .3, sr)); check(std::fabs(pitchOf(x, .3, sr) - 60) < .45, "in tune", pitchOf(x, .3, sr)); }
    { auto I = make(sr, S); Run r; r.to = 9; r.tempo = [](double u) { return 120 - 5 * u; }; const auto x = sing(*I, r); bool fin = true; for (float v : x) fin &= std::isfinite(v); check(fin && rms(x, .5, 4, sr) > .05, "a song that slows down", rms(x, .5, 4, sr)); }
    { auto I = make(sr, S), J = make(sr, S); Run r; r.to = 2; std::vector<float> a((size_t)sr), b(a.size()), c(a.size()); double u = 0;   // the clip's notes come too; the score has them already
      for (size_t p = 0; p + 128 <= a.size(); p += 128) { if (p == 0 || p == 24064) { I->noteOn(0, p ? 62 : 60, .8, 20000); } for (auto* K : {I.get(), J.get()}) { K->songLoop(0, -1); K->songBeat(u, 2 / sr, true); K->process(K == I.get() ? &a[p] : &b[p], &c[p], 128); } u += 128 * 2 / sr; }
      check(a == b, "the clip's own notes do not sound twice"); }
    { auto I = make(sr, S); std::vector<float> a((size_t)sr * 2), c(a.size()); I->songBeat(0, 2 / sr, false); for (size_t p = 0; p + 128 <= a.size(); p += 128) { if (p == 0) I->noteOn(0, 67, .8, -1); if (p == 48000) I->noteOff(0, 67); I->songBeat(0, 2 / sr, false); I->process(&a[p], &c[p], 128); }
      check(rms(a, .3, .9, sr) > .03 && std::fabs(pitchOf(a, .6, sr) - 67) < .5, "a key by hand sings while the song stands", rms(a, .3, .9, sr), pitchOf(a, .6, sr)); check(rms(a, 1.7, 2, sr) < 1e-3, "and ends", rms(a, 1.7, 2, sr)); }
    { const char* crew = "\"vox\":{\"who\":\"mira\",\"crew\":[{\"id\":1,\"k\":\"lead\",\"x\":0,\"y\":0},{\"id\":2,\"k\":\"dbl\",\"x\":-0.8,\"y\":0.3},{\"id\":3,\"k\":\"dbl\",\"x\":0.8,\"y\":0.3},{\"id\":4,\"k\":\"up\",\"x\":0.4,\"y\":0.5},{\"id\":5,\"k\":\"dn\",\"x\":-0.4,\"y\":0.5}]},\"vk\":{\"kp\":2741,\"kr\":0,\"tl\":[0,594577]},";
      auto I = make(sr, crew + S), J = make(sr, S); Run r; const auto x = sing(*I, r), y = sing(*J, r); check(rms(x, .5, 4, sr) > rms(y, .5, 4, sr) * 1.02, "doubles and harmonies join", rms(x, .5, 4, sr), rms(y, .5, 4, sr)); }
    { auto I = make(sr, S), J = make(sr, "\"vdist\":100," + S), K = make(sr, "\"vox\":{\"crew\":[{\"id\":1,\"k\":\"lead\",\"vol\":50}]}," + S); Run r; const auto x = sing(*I, r), y = sing(*J, r), z = sing(*K, r); const double a = rms(x, .5, 4, sr);
      check(rms(y, .5, 4, sr) < a * .6 && hissOf(y, .5, 4, sr) / rms(y, .5, 4, sr) < .8 * hissOf(x, .5, 4, sr) / a, "further away: softer and duller", rms(y, .5, 4, sr), a); check(std::fabs(rms(z, .5, 4, sr) / a - .5) < .02, "a singer's own level", rms(z, .5, 4, sr) / a); }
    // a line a voice network has finished (sung_shelf.h): with a real singer only such lines are heard
    {
        using namespace al::shelf;
        auto put = [](uint64_t id, double hz, double bpm, float gain) {
            auto w = std::make_shared<std::vector<float>>((size_t)(2.6 * kRate)); const double n = (double)w->size();   // 0.3 s before beat 0, 2 s of song, 0.3 s after
            for (size_t i = 0; i < w->size(); i++) (*w)[i] = (float)(.3 * std::sin(6.283185307 * hz * (double)i / kRate) * std::min({1., (double)i / 480, (n - (double)i) / 480}));
            auto s = std::make_unique<Set>(); s->id = id; s->bps = bpm / 60; Line l; l.at = -.3 * s->bps; l.from = -.2 * s->bps; l.to = 4; l.wav = w; if (gain != 1) l.gain = {{0.f, gain}, {9.f, gain}}; s->lines.push_back(l); Shelf::get().put(std::move(s));
        };
        put(1, 440, 120, 1); put(2, 440, 120, .5f); put(3, 440, 100, 1); const auto vn = [](uint64_t id) { return ",\"vn\":\"" + nameOf(id) + "\""; };
        check(idOf(nameOf(0xfedcba9876543210ull)) == 0xfedcba9876543210ull && !idOf("xyz"), "a set's name and back");
        Run r; r.to = 10; auto I = make(sr, S + vn(1)); const auto x = sing(*I, r); auto P = make(sr, S); const auto plain = sing(*P, r);
        double p = pitchOf(x, 1.0, sr); check(std::fabs(p - 69) < .03, "the finished line sounds", p, 69);
        double res = 0, all = 0; for (size_t i = (size_t)(.5 * sr); i < (size_t)(1.9 * sr); i++) { const double c = 2 * std::cos(6.283185307 * 440 / sr), e = x[i + 1] - c * x[i] + x[i - 1]; res += e * e; all += x[i] * (double)x[i]; }
        check(std::sqrt(res / all) < 2e-3, "nothing else under it, and it is clean", std::sqrt(res / all));
        check(rms(x, 2.5, 3.4, sr) < 1e-5 && rms(plain, 2.5, 3.4, sr) > .03, "a line that is not sung yet is silent", rms(x, 2.5, 3.4, sr), rms(plain, 2.5, 3.4, sr));
        { auto Z = make(sr, S + vn(0)); const auto z = sing(*Z, r); check(rms(z, .1, 4.5, sr) < 1e-6, "nothing is sung yet: silence", rms(z, .1, 4.5, sr)); }
        auto H = make(sr, S + vn(2)); const auto h = sing(*H, r); check(std::fabs(rms(h, .5, 1.9, sr) / rms(x, .5, 1.9, sr) - .5) < .01, "as loud as it is told", rms(h, .5, 1.9, sr), rms(x, .5, 1.9, sr));
        auto T = make(sr, S + vn(3)); const auto t = sing(*T, r); check(rms(t, .1, 4.5, sr) < 1e-5, "sung at quite another tempo: silence", rms(t, .1, 4.5, sr));
        // it arrives while the song plays, and goes again
        auto V = make(sr, S); std::vector<float> L(48000 * 4), R(L.size()); double jump = 0; long k = 0; const std::string on = nameOf(1), off; gMade = 0;
        for (size_t q = 0; q + 128 <= L.size(); q += 128, k++) { gWatch = true; if (k == 300) V->setText("vn", on); if (k == 560) V->setText("vn", off); V->songLoop(0, -1); V->songBeat((double)q / sr * 2, 2 / sr, true); V->process(&L[q], &R[q], 128); gWatch = false; }
        for (size_t i = (size_t)(1.0 * sr); i < L.size(); i++) jump = std::max(jump, (double)std::fabs(L[i] - L[i - 1]));
        p = pitchOf(L, 1.2, sr); check(gMade == 0 && std::fabs(p - 69) < .1 && V->liveText("vn", on), "it comes in while the song plays, without memory", p, (double)gMade);
        // round a loop of two beats: the line starts again at every turn
        auto O = make(sr, S + vn(1)); Run lp; lp.to = 12; lp.loop = 2; const auto o = sing(*O, lp); p = pitchOf(o, 4.5, sr); check(std::fabs(p - 69) < .05 && rms(o, 4.2, 4.8, sr) > .8 * rms(o, .2, .8, sr), "round the loop", p, rms(o, 4.2, 4.8, sr));
        // a new version of a line that sounds: the old one sings to its end, and round the next turn the new one is heard
        put(4, 660, 120, 1); { auto W = make(sr, S + vn(1)); std::vector<float> L2(48000 * 5), R2(L2.size()); k = 0; jump = 0; const std::string nu = nameOf(4); gMade = 0;
          for (size_t q = 0; q + 128 <= L2.size(); q += 128, k++) { gWatch = true; if (k == 300) W->setText("vn", nu); const double u = (double)q / sr * 2; W->songLoop(0, 5); W->songBeat(u < 5 ? u : u - 5, 2 / sr, true); W->process(&L2[q], &R2[q], 128); gWatch = false; }
          for (size_t i = (size_t)(.7 * sr); i < (size_t)(1.9 * sr); i++) jump = std::max(jump, (double)std::fabs(L2[i] - L2[i - 1]));
          check(gMade == 0 && std::fabs(pitchOf(L2, 1.6, sr) - 69) < .1 && jump < .02, "a line that sounds goes on when its new version comes", pitchOf(L2, 1.6, sr), jump); p = pitchOf(L2, 3.6, sr); check(std::fabs(p - 76.02) < .1, "and the next time the new one is sung", p, 76.02); }
        // a double sings its own finished line, at its own place
        { const char* two = "\"vox\":{\"crew\":[{\"id\":1,\"k\":\"lead\"},{\"id\":2,\"k\":\"dbl\",\"x\":-1}]},"; auto s2 = std::make_unique<Set>(); s2->id = 5; s2->bps = 2; Line l; l.at = 0; l.to = 4; l.part = 1; auto w = std::make_shared<std::vector<float>>((size_t)(2 * kRate)); for (size_t i = 0; i < w->size(); i++) (*w)[i] = (float)(.3 * std::sin(6.283185307 * 330 * (double)i / kRate)); l.wav = w; s2->lines.push_back(l); Shelf::get().put(std::move(s2));
          auto D = make(sr, two + S + vn(5)); std::vector<float> a((size_t)sr * 2), b(a.size()); for (size_t q = 0; q + 128 <= a.size(); q += 128) { D->songLoop(0, -1); D->songBeat((double)q / sr * 2, 2 / sr, true); D->process(&a[q], &b[q], 128); }
          p = pitchOf(a, 1, sr); check(std::fabs(p - 64.02) < .1 && rms(a, .5, 1.5, sr) > 1.3 * rms(b, .5, 1.5, sr), "a double sings its own line, on its side", rms(a, .5, 1.5, sr), rms(b, .5, 1.5, sr)); }
        // keys by hand: a plain tone, no robot
        { auto G = make(sr, S + vn(0)); std::vector<float> a((size_t)sr * 2), c(a.size()); for (size_t q = 0; q + 128 <= a.size(); q += 128) { if (q == 0) G->noteOn(0, 67, .8, -1); if (q == 48000) G->noteOff(0, 67); G->songBeat(0, 2 / sr, false); G->process(&a[q], &c[q], 128); }
          p = pitchOf(a, .6, sr); check(rms(a, .3, .9, sr) > .02 && std::fabs(p - 67) < .5 && rms(a, 1.7, 2, sr) < 1e-3, "a key by hand: a soft tone in tune, and it ends", rms(a, .3, .9, sr), p); }
        Shelf::get().sweep({1, 2, 3});
        check(Shelf::get().count() == 3, "three sets lie there"); Shelf::get().sweep({}); check(Shelf::get().has(1) && Shelf::get().has(2) && Shelf::get().has(3), "a set that an instrument holds stays");
        I.reset(); O.reset(); V.reset(); H.reset(); T.reset(); Shelf::get().sweep({2}); check(Shelf::get().count() == 1 && Shelf::get().has(2), "the others are freed", Shelf::get().count());
    }
    std::printf("vox_check: %d failed\n", fails); return fails ? 1 : 0;
}
