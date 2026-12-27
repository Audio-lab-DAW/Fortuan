// The whole sound engine in numbers (27 Dec 2026): every effect and instrument of the catalog, as a new one starts and at every
// preset, one tab-separated row each, so the same numbers can be taken again after a change and two runs laid side by side.
// sound_gate.cpp judges one device against limits; this reads them all and judges nothing. Its test sounds and players are the
// ones of sound_gate.cpp, taken in whole, so both measure the same way.
//
//   ninja -C BUILD sound_audit
//   BUILD/sound_audit native/app/devices/catalog.json native/app/devices/inst_presets.json OUT.tsv [--threads N] [--start] [TYPE ...]
//   python3 tools/native-lab/sound_audit_report.py OUT.tsv            (the worst first)
//
// Effects (48 kHz, blocks of 128, as the engine runs a device)
//   peak     dBFS out, a plucked chord and a bass at about -5 dBFS in
//   lufs     loudness out minus loudness in: the jump heard when the preset is switched in
//   bal      dB the right side gains on the left, beyond what the input already had
//   mono     dB the sum of both sides loses against the sides, beyond what the input already loses
//   fold1    what is no harmonic of a 997 Hz tone at -6 dBFS, dB under the whole (fold-back and noise)
//   fold2    the same for a hot 6311 Hz tone at -1 dBFS
//   thd      the harmonics 2 and up of the 997 Hz tone, dB under its fundamental
//   noise    dBFS out with silence in from the start (hiss, drone, self-oscillation)
//   dc       dBFS of the mean of the output
//   ms       ms of one core per second of sound while sound runs (best of two, one at a time)
//   idle     the same from 10 s to 12 s, the input silent since 2 s
//   rest     dBFS from 11 s to 12 s
//   after    dBFS of the mean in the 30th second, the input silent since 2 s: an offset that stays
// Instruments
//   peak, lufs (the loudest 400 ms of a four-note chord, to set presets side by side), bal, mono, dc, ms, idle, rest, noise (no key)
//   fold1, fold2, fold3    C6, C7, C8 held: what is no harmonic of the note (1.2 % of room around each, for detuned voices)
//   low1, low2, low3       the same notes: what sounds below 0.7 of the fundamental. On a plain tone this is fold-back alone;
//                          a sub oscillator, noise or a drum puts energy there by design.
//   low1_96, low2_96       the same at 96 kHz: under the note at 48 kHz and much less here means fold-back
#define main sound_gate_main
#include "sound_gate.cpp"
#undef main

namespace {
struct R2 { double peak = NAN, lufs = NAN, bal = NAN, mono = NAN, f1 = NAN, f2 = NAN, f3 = NAN, l1 = NAN, l2 = NAN, l3 = NAN, thd = NAN, noise = NAN, dc = NAN, ms = NAN, idle = NAN, rest = NAN, w1 = NAN, w2 = NAN, after = NAN; };

static double balance(const Snd& s, size_t n) { return db(rms(s.R, 0, n)) - db(rms(s.L, 0, n)); }
static double meanOf(const Snd& s) { double a = 0, b = 0; for (size_t i = 0; i < s.n(); i++) { a += s.L[i]; b += s.R[i]; } return db(std::max(std::fabs(a), std::fabs(b)) / s.n()); }
static double level(const Snd& s, size_t from, size_t to) { return db(std::max(rms(s.L, from, to), rms(s.R, from, to))); }
// the fundamental near f, then: the harmonics above it against it, and what sits under 0.7 of it against the whole
static void tones(const Snd& s, double sr, double f, double* thd, double* low, size_t N = 65536) {
    if (s.n() < N) return; const auto p = power(s.L, s.n() - N, N); const double bin = sr / N;
    size_t b = (size_t)(f * .97 / bin); for (size_t i = b; i < (size_t)(f * 1.03 / bin) + 1 && i < p.size(); i++) if (p[i] > p[b]) b = i;
    f = b * bin;
    double fund = 0, harm = 0, all = 0, under = 0;
    for (size_t i = (size_t)(20 / bin) + 1; i < p.size() && i * bin < 20000; i++) {
        const double at = i * bin, h = std::round(at / f); all += p[i]; if (at < .7 * f) under += p[i];
        if (std::fabs(at - h * f) <= 6 * bin) { if (h == 1) fund += p[i]; else if (h > 1) harm += p[i]; }
    }
    if (thd && fund > 1e-20) *thd = 10 * std::log10(harm / fund + 1e-20);
    if (low && all > 1e-20) *low = 10 * std::log10(under / all + 1e-20);
}

// fold() of sound_gate.cpp with room around each harmonic, for voices detuned against each other (unison, two oscillators)
static double foldWide(const Snd& s, double sr, double guess) {
    const size_t N = 65536; if (s.n() < N) return NAN; const auto p = power(s.L, s.n() - N, N); const double bin = sr / N;
    size_t b = (size_t)(guess * .97 / bin); for (size_t i = b; i < (size_t)(guess * 1.03 / bin) + 1; i++) if (p[i] > p[b]) b = i;
    const double f = b * bin; double all = 0, bad = 0;
    for (size_t i = (size_t)(20 / bin) + 1; i < p.size(); i++) { const double at = i * bin, h = std::round(at / f); all += p[i]; if (h < 1 || std::fabs(at - h * f) > std::max(6 * bin, .012 * h * f)) bad += p[i]; }
    return all < 1e-20 ? NAN : 10 * std::log10(bad / all + 1e-20);
}

// the loudest 400 ms: presets set side by side, whether they ring on or are over at once
static double loudest(const Snd& s, double sr) {
    dsp::Biquad a[2], h[2]; dsp::kWeighting(sr, a[0], h[0]); dsp::kWeighting(sr, a[1], h[1]); const size_t hop = (size_t)(.1 * sr);
    std::vector<double> e;
    for (size_t at = 0; at + hop <= s.n(); at += hop) { double q = 0; for (size_t i = at; i < at + hop; i++) { const double x = h[0].run(a[0].run((double)s.L[i])), y = h[1].run(a[1].run((double)s.R[i])); q += x * x + y * y; } e.push_back(q / hop); }
    double top = 0; for (size_t i = 0; i + 4 <= e.size(); i++) top = std::max(top, (e[i] + e[i + 1] + e[i + 2] + e[i + 3]) / 4);
    return dsp::energyToLufs(top);
}

// ---- cost: a run cut into two timed stretches
static void effectCost(const Case& c, double* ms, double* idle, double* rest) {
    const double sr = 48000; const int B = 128; const Snd in = plucked(sr, 12, 2);
    RenderContext x; x.sampleRate = sr; x.bpm = 120; x.quantum = B; AppRandom rnd; x.appRandom = &rnd;
    auto proc = deviceRegistry()[c.type](x); proc->init(c.p); proc->ready(); WorkletShell d(std::move(proc), x);
    Snd o(in.n() - in.n() % (size_t)B); double run = 0, still = 0;
    for (size_t f = 0; f < o.n(); f += (size_t)B) {
        x.currentFrame = (double)f;
        const auto a = std::chrono::steady_clock::now();
        d.process(&in.L[f], &in.R[f], &o.L[f], &o.R[f], B);
        const double t = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
        if (f >= (size_t)(.5 * sr) && f < (size_t)(2 * sr)) run += t; else if (f >= (size_t)(10 * sr)) still += t;
    }
    *ms = run / 1.5; *idle = still / ((o.n() - 10 * sr) / sr); if (rest) *rest = level(o, (size_t)(11 * sr), o.n());
}
static void instCost(const Case& c, double* ms, double* idle, double* rest) {
    const double sr = 48000; const int B = 128; auto I = inst::makeInstrument(c.type); I->prepare(sr); I->setJson(c.p); I->setTempo(120);
    Snd o((size_t)(12 * sr) / B * B); double run = 0, still = 0; const long off = (long)(2 * sr);
    for (size_t f = 0; f < o.n(); f += (size_t)B) {
        if (!f) for (int k : {48, 55, 60, 64}) I->noteOn(0, k, .8);
        if (off >= (long)f && off < (long)f + B) for (int k : {48, 55, 60, 64}) I->noteOff((int)(off - (long)f), k);
        I->songPos((long)f, 0); I->songBeat(f / sr * 2, 2 / sr, true);
        const auto a = std::chrono::steady_clock::now();
        I->process(&o.L[f], &o.R[f], B);
        const double t = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
        if (f < (size_t)(2 * sr)) run += t; else if (f >= (size_t)(10 * sr)) still += t;
    }
    *ms = run / 2; *idle = still / ((o.n() - 10 * sr) / sr); if (rest) *rest = level(o, (size_t)(11 * sr), o.n());
}

static R2 ofEffect(const Case& c) {
    R2 r; const double sr = 48000; const Snd in = plucked(sr, 5, 4); int late = 0;
    const Snd o = effect(c, c.p, in, sr, 128, nullptr, &late);
    r.peak = peak(o); if (std::isnan(r.peak)) return r;
    const size_t n = (size_t)(4 * sr);
    r.lufs = lufs(o, sr, n) - lufs(in, sr, n); r.bal = balance(o, n) - balance(in, n); r.mono = monoLoss(o) - monoLoss(in); r.dc = meanOf(o);
    const Snd t1 = effect(c, c.p, tone(sr, 2.5, 997, .5), sr, 128); r.f1 = fold(t1, sr, 997); tones(t1, sr, 997, &r.thd, nullptr);
    r.f2 = fold(effect(c, c.p, tone(sr, 2.5, 6311, .891), sr, 128), sr, 6311);
    const Snd z = effect(c, c.p, Snd((size_t)(3 * sr)), sr, 128); r.noise = level(z, (size_t)(2 * sr), z.n());
    const Snd e = effect(c, c.p, plucked(sr, 30, 2), sr, 128); double a = 0, b = 0; for (size_t i = e.n() - (size_t)sr; i < e.n(); i++) { a += e.L[i]; b += e.R[i]; }
    r.after = db(std::max(std::fabs(a), std::fabs(b)) / sr);
    return r;
}
static R2 ofInst(const Case& c) {
    R2 r; const double sr = 48000; const Play y{{48, 55, 60, 64}, 2.5, 4}; const Snd o = play(c, c.p, y, sr, 128);
    r.peak = peak(o); if (std::isnan(r.peak)) return r;
    r.lufs = loudest(o, sr); r.bal = balance(o, (size_t)(3 * sr)); r.mono = monoLoss(o); r.dc = meanOf(o);
    const int key[3] = {84, 96, 108}; double* f[3] = {&r.f1, &r.f2, &r.f3}; double* l[3] = {&r.l1, &r.l2, &r.l3};
    for (int i = 0; i < 3; i++) {
        const Snd t = play(c, c.p, {{key[i]}, 3, 2.5}, sr, 128); const double hz = 440 * std::pow(2, (key[i] - 69) / 12.0);
        if (level(t, t.n() - 65536, t.n()) <= -70) continue;   // gone by then: nothing to read
        *f[i] = foldWide(t, sr, hz); tones(t, sr, hz, nullptr, l[i]);
        // the same note at 96 kHz: what is under the note at 48 kHz and gone here was fold-back, not something the preset puts there
        if (i < 2) { const Snd u = play(c, c.p, {{key[i]}, 3, 2.5}, 96000, 128); tones(u, 96000, hz, nullptr, i ? &r.w2 : &r.w1, 131072); }
    }
    const Snd z = play(c, c.p, {{}, 1, 3}, sr, 128); r.noise = level(z, (size_t)(2 * sr), z.n());
    return r;
}
}  // namespace

int main(int argc, char** argv) {
    std::string cat, pres, out; std::set<std::string> want; int threads = (int)std::max(1u, std::thread::hardware_concurrency()); bool startOnly = false;
    for (int i = 1; i < argc; i++) { const std::string a = argv[i]; if (a == "--threads" && i + 1 < argc) threads = std::atoi(argv[++i]); else if (a == "--start") startOnly = true; else if (cat.empty()) cat = a; else if (pres.empty()) pres = a; else if (out.empty()) out = a; else want.insert(a); }
    auto load = [](const std::string& path, JValue& v) { std::ifstream f(path); std::stringstream ss; ss << f.rdbuf(); std::string err; return f && parseJson(ss.str(), v, err); };
    JValue C, P;
    if (out.empty() || !load(cat, C) || !load(pres, P)) { std::fprintf(stderr, "usage: sound_audit catalog.json inst_presets.json OUT.tsv [--threads N] [--start] [TYPE ...]\n"); return 2; }
    registerCoreDevices(); std::vector<Case> cases; std::vector<std::string> left;
    for (const char* part : {"fx", "inst"}) for (auto& d : C[part].a) {
        const std::string type = d["type"].str(); const bool in = !std::strcmp(part, "inst"); if (!want.empty() && !want.count(type)) continue;
        if (in ? !inst::instrumentRegistry().count(type) : !deviceRegistry().count(type)) { left.push_back(type); continue; }
        Case c; c.type = type; c.inst = in; c.p.t = JValue::Object;
        for (const FxDefault& q : kFxDefaults) if (!in && q.type && type == q.type) put(c.p, q.key, number(q.v));
        for (auto& q : d["p"].a) { const auto& s = q["s"].a; if (s.size() < 3) continue; put(c.p, q["k"].str(), s[2]); c.dials.push_back({q["k"].str(), {s[0].num(), s[1].num()}}); }
        for (auto& q : d["sel"].a) { JValue v = q["def"]; if (v.t == JValue::Undefined && !q["o"].a.empty()) v = q["o"].a[0].a[0]; if (v.t != JValue::Undefined) put(c.p, q["k"].str(), v); }
        if (in) for (auto& v : P[type]["new"].o) put(c.p, v.first, v.second);
        // "(new)": what a fresh device in the app starts with (devices/song_link.cpp newFx: the dials' own values, then its start preset)
        Case fresh = c;
        if (!in) for (auto& q : d["presets"].a) if (q["id"].str() == d["start"].str()) { for (auto& v : q["v"].o) put(fresh.p, v.first, v.second); break; }
        fresh.name = "(new)"; cases.push_back(fresh);
        if (startOnly) continue;
        if (in) for (auto& q : P[type]["list"].a) { Case k = c; k.name = q["name"].str(); for (auto& v : q["p"].o) put(k.p, v.first, v.second); cases.push_back(k); }
        else for (auto& q : d["presets"].a) { Case k = c; k.name = q["name"].str(); for (auto& v : q["v"].o) put(k.p, v.first, v.second); cases.push_back(k); }
    }
    std::fprintf(stderr, "%zu cases on %d threads; not in the engine:", cases.size(), threads); for (auto& s : left) std::fprintf(stderr, " %s", s.c_str()); std::fprintf(stderr, "\n");
    std::vector<R2> rows(cases.size()); std::atomic<size_t> next{0}, done{0}; std::vector<std::thread> pool;
    for (int t = 0; t < threads; t++) pool.emplace_back([&] { for (size_t i; (i = next++) < cases.size();) { rows[i] = cases[i].inst ? ofInst(cases[i]) : ofEffect(cases[i]); const size_t k = ++done; if (k % 200 == 0) std::fprintf(stderr, "  sound %zu/%zu\n", k, cases.size()); } });
    for (auto& t : pool) t.join();
    for (size_t i = 0; i < cases.size(); i++) {   // cost, one at a time
        R2& r = rows[i]; if (std::isnan(r.peak)) continue; r.ms = 1e9; r.idle = 1e9;
        for (int k = 0; k < 2; k++) { double ms = 0, idle = 0; if (cases[i].inst) instCost(cases[i], &ms, &idle, &r.rest); else effectCost(cases[i], &ms, &idle, &r.rest); r.ms = std::min(r.ms, ms); r.idle = std::min(r.idle, idle); if (ms > 40) break; }
        if (i % 200 == 199) std::fprintf(stderr, "  cost %zu/%zu\n", i + 1, cases.size());
    }
    std::FILE* f = std::fopen(out.c_str(), "w"); if (!f) return 2;
    std::fprintf(f, "kind\ttype\tpreset\tpeak\tlufs\tbal\tmono\tfold1\tfold2\tfold3\tlow1\tlow2\tlow3\tthd\tnoise\tdc\tms\tidle\trest\tlow1_96\tlow2_96\tafter\n");
    for (size_t i = 0; i < cases.size(); i++) {
        const R2& r = rows[i]; std::fprintf(f, "%s\t%s\t%s", cases[i].inst ? "inst" : "fx", cases[i].type.c_str(), cases[i].name.c_str());
        for (double v : {r.peak, r.lufs, r.bal, r.mono, r.f1, r.f2, r.f3, r.l1, r.l2, r.l3, r.thd, r.noise, r.dc, r.ms, r.idle, r.rest, r.w1, r.w2, r.after}) { if (std::isnan(v)) std::fprintf(f, "\t"); else std::fprintf(f, "\t%.3f", v); }
        std::fprintf(f, "\n");
    }
    std::fclose(f); std::fprintf(stderr, "wrote %s\n", out.c_str()); return 0;
}
