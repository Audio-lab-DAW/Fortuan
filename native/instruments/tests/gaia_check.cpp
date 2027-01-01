// Gaia (gaia.cpp and the effect, engine/core/dev_gaia.h): its Ceremony. In the song's key and tuning, on the bars, counted rounds,
// places that ring as long as they should, nothing while the song stands, block sizes, cost. And the arithmetic of its tones.
#include <chrono>
#include <complex>
#include <cstdio>
#include "../../engine/core/dev_gaia.h"
#include "../instrument.h"
using namespace al::inst;
static int good = 0, bad = 0;
static void check(bool ok, const std::string& what, double v = 0) { (ok ? good : bad)++; printf("%s %s (%.4g)\n", ok ? "ok  " : "FAIL", what.c_str(), v); }
constexpr double SR = 48000, BPF = 120 / (60 * SR);
using Txt = std::vector<std::pair<std::string, std::string>>; using Num = std::vector<std::pair<std::string, double>>;
struct Out { std::vector<float> L, R; };
static al::JValue js(const std::string& t) { al::JValue v; std::string e; al::parseJson(t, v, e); return v; }
static std::unique_ptr<Instrument> make(const Txt& t, const Num& n, const std::string& song = "{}") {
    auto i = makeInstrument("gaia"); i->setJson(js(song)); i->keyNotes(js(song)); i->setText("cere", "on"); i->setText("sacred", "off");
    for (auto& q : t) i->setText(q.first, q.second); for (auto& q : n) i->set(q.first, q.second); i->setTempo(120); i->prepare(SR); return i;
}
static void run(Instrument& i, Out& o, double sec, double& beat, bool roll = true, int block = 128) {
    long n = std::lround(sec * SR);
    while (n > 0) { const int m = (int)std::min<long>(n, block); const size_t at = o.L.size(); o.L.resize(at + m); o.R.resize(at + m); i.songBeat(beat, BPF, roll); i.process(&o.L[at], &o.R[at], m); if (roll) beat += m * BPF; n -= m; }
}
static double tone(const std::vector<float>& x, size_t a, size_t n, double f) { std::complex<double> s = 0; double w = 0; for (size_t i = 0; i < n; i++) { const double h = .5 - .5 * std::cos(6.283185307 * i / n); s += h * (double)x[a + i] * std::polar(1.0, -6.283185307 * f * (double)i / SR); w += h; } return 2 * std::abs(s) / w; }
static double peak(const std::vector<float>& x, size_t a, size_t b) { double p = 0; for (size_t i = a; i < b && i < x.size(); i++) p = std::max(p, (double)std::fabs(x[i])); return p; }
static double db(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += (double)x[i] * x[i]; return 10 * std::log10(s / (double)(b - a) + 1e-20); }
static double hz(double m) { return 440 * std::exp2((m - 69) / 12); }

int main() {
    // the drone stands on the song's key, on the note picked, and in the song's own tuning
    for (const char* d : {"tanpura", "ison", "organ"}) {
        auto share = [&](const Txt& more, const std::string& song, int pc, double cents = 0) {
            Txt t{{"drone", d}}; t.insert(t.end(), more.begin(), more.end()); auto i = make(t, {}, song); Out o; double b = 0; run(*i, o, 8, b);
            double on = 0, off = 0; for (int m = 36; m < 72; m++) { const double q = tone(o.L, 4 * 48000, 96000, hz(m + cents / 100)); const int c = ((m - pc) % 12 + 12) % 12; if (c == 0 || c == 7) on += q * q; else off += q * q; }
            check(peak(o.L, 0, o.L.size()) < .5, std::string(d) + ": peak", peak(o.L, 0, o.L.size())); check(db(o.L, 192000, 384000) > -42, std::string(d) + ": loud enough, dB", db(o.L, 192000, 384000)); return on / (on + off);
        };
        double q = share({}, R"({"kp":1453,"kr":2})", 2); check(q > .95, std::string(d) + " on the song's key, D: share on the root and fifth", q);
        q = share({{"dnote", "9"}}, R"({"kp":1453,"kr":2})", 9); check(q > .95, std::string(d) + " on the note picked, A", q);
    }
    {   // tuned with the song: every key 32 cents lower
        auto i = make({{"drone", "organ"}}, {}, R"({"kr":9,"tun":"69 -32000 100000 200000 300000 400000 500000 600000 700000 800000 900000 1000000 1100000 1200000"})");
        Out o; double b = 0; run(*i, o, 6, b); const double a = tone(o.L, 144000, 96000, hz(45 - .32)), w = tone(o.L, 144000, 96000, hz(45)); check(a > 3 * w, "the drone follows the song's tuning", a / std::max(1e-9, w));
    }
    for (const char* k : {"church", "bowl", "gong", "hand"}) {   // struck at the first bar and every two bars, silent before
        auto i = make({{"bell", k}}, {{"bbars", 2}}); Out o; double b = 4; run(*i, o, 2, b); check(peak(o.L, 0, 95900) == 0, std::string(k) + ": nothing between its bars"); run(*i, o, 1, b);
        check(peak(o.L, 95900, 100800) > .01, std::string(k) + ": on its bar", peak(o.L, 95900, 100800)); check(peak(o.L, 0, o.L.size()) < .6, std::string(k) + ": peak", peak(o.L, 0, o.L.size()));
    }
    {   // a round of 7 beats, then the soft bell, and round again
        auto i = make({{"count", "7"}}, {{"bead", 0}}); Out o; double b = 0; run(*i, o, 7.5, b);
        std::string at; for (int k = 0; k < 15; k++) { const size_t f = (size_t)k * 24000; if (peak(o.L, f, f + 2400) > 1.2 * peak(o.L, f >= 2400 ? f - 2400 : 0, f) + 1e-4) at += std::to_string(k) + " "; }
        check(at == "7 14 ", "7 counted: the bell on beats " + at); float dr[64]; uint32_t s; i->drRead(dr, s); check(dr[3] == 1 && dr[4] == 2, "it tells where the count is", dr[3]);
        auto j = make({{"count", "108"}}, {{"bead", 60}}); Out p; double c = 0; run(*j, p, 3, c); int beads = 0; for (int k = 0; k < 6; k++) beads += peak(p.L, (size_t)k * 24000, (size_t)k * 24000 + 1500) > .002 && peak(p.L, (size_t)k * 24000 + 12000, (size_t)k * 24000 + 23000) < 1e-4; check(beads == 6, "a bead on every beat", beads);
    }
    for (const char* d : {"heart", "walk", "six", "trance"}) { auto i = make({{"drum", d}}, {}); Out o; double b = 0; run(*i, o, 4, b); const double p = peak(o.L, 0, o.L.size()); check(p > .05 && p < .7, std::string("drum ") + d + ": peak", p); check(peak(o.L, 0, 2400) > .5 * p, std::string("drum ") + d + " begins on the bar"); }
    { auto i = make({}, {{"voices", 80}}); Out o; double b = 0; run(*i, o, 8, b); check(db(o.L, 48000, 384000) > -42 && peak(o.L, 0, o.L.size()) < .5, "the voices sing by themselves, dB", db(o.L, 48000, 384000)); }
    {   // the places: a short sound, and how long it takes to die (20 dB of it, times three)
        double was = 0;
        for (auto& q : std::vector<std::pair<const char*, double>>{{"desert", 0}, {"temple", 2.4}, {"cave", 3.1}, {"cathedral", 6.4}}) {
            auto i = make({{"sacred", q.first}}, {{"space", 0}, {"nspace", 0}, {"samt", 100}, {"att", .001}, {"rel", .02}, {"cut", 20000}}); Out o; double b = 0; i->noteOn(0, 72, 1); run(*i, o, .2, b); i->noteOff(0, 72); run(*i, o, 9, b);
            double dry = db(o.L, 2400, 9600); std::vector<double> v; for (size_t a = 14400; a + 4800 < o.L.size(); a += 4800) v.push_back(db(o.L, a, a + 4800));
            size_t k = 0; const double top = v[2]; while (k + 1 < v.size() && v[k] > top - 20) k++; const double T = 3 * ((double)k - 2) * .1;
            if (q.second > 0) check(T > .6 * q.second && T < 1.4 * q.second && T > was, std::string(q.first) + " rings, s", T); else check(v[8] < dry - 12, "the desert answers faintly, dB under", dry - v[8]);
            if (q.second > 0) check(v[1] > dry - 26 && v[1] < dry - 3, std::string(q.first) + ": the ring under the sound, dB", dry - v[1]);
            if (q.second > 0) was = T;
        }
    }
    const Txt all{{"sacred", "cathedral"}, {"drone", "tanpura"}, {"bell", "church"}, {"count", "3"}, {"drum", "trance"}, {"nsource", "bowls"}};
    {   // standing: nothing, whatever is on
        auto i = make(all, {{"voices", 50}}); Out o; double b = 0; run(*i, o, 2, b, false); check(peak(o.L, 0, o.L.size()) == 0, "silent while the song stands");
        run(*i, o, 3, b); const size_t end = o.L.size(); run(*i, o, 40, b, false); check(peak(o.L, 0, end) > .02 && peak(o.L, o.L.size() - 48000, o.L.size()) < 1e-5, "and it dies away after Stop", peak(o.L, o.L.size() - 48000, o.L.size()));
    }
    for (int k : {17, 480, 1024}) { Out x, y; for (int w = 0; w < 2; w++) { auto i = make(all, {{"voices", 50}}); double b = 0; i->noteOn(0, 60, .8); run(*i, w ? y : x, 4, b, true, w ? k : 128); } double d = 0; for (size_t q = 0; q < x.L.size(); q++) d = std::max(d, (double)std::fabs(x.L[q] - y.L[q])); check(d < 1e-5, "the same in blocks of " + std::to_string(k), d); }
    { auto i = make(all, {{"voices", 50}}); Out o; double b = 0; const auto t = std::chrono::steady_clock::now(); run(*i, o, 10, b); const double c = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count() / 10 * 100; check(c < 6, "everything at once, % of one core", c); }
    {   // a click: the loudest step between two samples against the loudest sample, going round a loop
        auto i = make({{"drone", "ison"}, {"sacred", "cathedral"}}, {{"voices", 60}}); Out o; double b = 6.3; run(*i, o, 2, b); b = 2.1; run(*i, o, 2, b); double st = 0; for (size_t k = 95000; k < 97000; k++) st = std::max(st, (double)std::fabs(o.L[k] - o.L[k - 1])); check(st < .25 * peak(o.L, 48000, 144000), "no click where a loop goes round", st / peak(o.L, 48000, 144000));
    }
    {   // the effect: the same things with nothing going in
        al::RenderContext c; c.sampleRate = SR; c.bpm = 120; al::RenderContext::rolling() = true; al::gaiafx::Gaia g(c); g.init(js(R"({"cere":"on","sacred":"temple","drone":"organ","kr":9,"bell":"bowl","mix":0})")); g.ready();
        std::vector<float> z(128, 0.f), l(128), r(128), all; double pk = 0; for (int k = 0; k < 1500; k++) { g.winStart = k * 128; g.process(z.data(), z.data(), l.data(), r.data(), 128); all.insert(all.end(), l.begin(), l.end()); }
        pk = peak(all, 0, all.size()); check(pk > .02 && pk < .7, "the effect sounds by itself too, peak", pk); const double a = tone(all, 96000, 90000, 110), h = tone(all, 96000, 90000, 116.54); check(a > 8 * h, "on the song's key, A", a / h);
        al::gaiafx::Gaia off(c); off.init(js(R"({"mix":0})")); off.ready(); std::vector<float> in(128); double d = 0; for (int k = 0; k < 400; k++) { for (int q = 0; q < 128; q++) in[(size_t)q] = .3f * (float)std::sin((k * 128 + q) * .05); off.winStart = k * 128; off.process(in.data(), in.data(), l.data(), r.data(), 128); for (int q = 0; q < 128; q++) d = std::max(d, (double)std::fabs(l[(size_t)q] - in[(size_t)q])); } check(d < 1e-6, "off, it adds nothing", d);
    }
    for (const auto& t : al::earth::kTones) { const double w = t.from * std::exp2(t.octaves); check(std::fabs(w / t.hz - 1) < 2e-4, std::string(t.name) + " from its period, Hz", w); }
    printf("%d good, %d bad\n", good, bad); return bad ? 1 : 0;
}
