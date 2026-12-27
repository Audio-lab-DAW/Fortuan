// Room correction (dsp/al_roomfit.h) in made-up rooms: the measuring finds what the room does, the bells put it right, and
// it keeps its hands off what they can't put right.   build/alroomfitcheck
#include "../dsp/al_roomfit.h"
#include <cstdio>
#include <random>
using namespace al::room;
static int fails = 0;
static void check(const char* n, bool ok, double v) { fails += !ok; printf("%s %-86s %.4g\n", ok ? "ok  " : "FAIL", n, v); }
struct Cut { double hz, db, q; };
// a room: bells for its resonances, a low end, a delay, a reflection, noise
static std::vector<float> hear(double rate, std::vector<Cut> bells, double endHz, double lateMs, double gain, double noise, unsigned seed) {
    std::vector<float> s = sweep(rate); s.resize(s.size() + (size_t)(kTail * rate)); std::vector<double> x(s.begin(), s.end());
    const auto run = [&](double b0, double b1, double b2, double a0, double a1, double a2) { double u = 0, v = 0; for (double& i : x) { const double y = (b0 * i + u) / a0; u = b1 * i - a1 * y + v; v = b2 * i - a2 * y; i = y; } };
    for (const Cut& c : bells) { const double w = 2 * kPi * c.hz / rate, k = std::cos(w), al = std::sin(w) / 2 / c.q, A = std::pow(10, c.db / 40); run(1 + al * A, -2 * k, 1 - al * A, 1 + al / A, -2 * k, 1 - al / A); }
    for (int i = 0; i < 2; i++) { const double w = 2 * kPi * endHz / rate, k = std::cos(w), al = std::sin(w) / 1.414; run((1 + k) / 2, -(1 + k), (1 + k) / 2, 1 + al, -2 * k, 1 - al); }
    std::mt19937 r(seed); std::normal_distribution<double> n(0, noise); const size_t d = (size_t)(lateMs * rate / 1000), e = d + (size_t)(0.013 * rate); std::vector<float> o(x.size());
    for (size_t i = 0; i < x.size(); i++) o[i] = (float)(gain * ((i >= d ? x[i - d] : 0) + (i >= e ? 0.15 * x[i - e] : 0)) + n(r));
    return o;
}
static double off(const Fit& f, const std::vector<double>& c, double a, double b) { double s = 0; int n = 0; for (int k = 0; k < kPoints; k++) if (pointHz(k) > a && pointHz(k) < b) s += std::pow(c[(size_t)k] - f.target[(size_t)k], 2), n++; return std::sqrt(s / n); }
static double at(const Fit& f, double hz, double rate) { double e = 0; for (const Bell& b : f.bells) e += bellDb(b, hz, rate); return e; }

int main() {
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        Spot s = measure(hear(rate, {{100, 8, 4}}, 25, 12, 0.5, 1e-4, 1), rate); const auto near = [&](double hz) { int b = 0; for (int k = 0; k < kPoints; k++) if (std::fabs(pointHz(k) - hz) < std::fabs(pointHz(b) - hz)) b = k; return s.db[(size_t)b]; };
        printf("     %g Hz\n", rate); check("the measuring works", s.fault == Fault::none, s.clear); check("it finds when the sound arrives (ms)", std::fabs(s.lateMs - 12) < 1, s.lateMs);
        check("it finds the resonance (dB over its neighbours)", std::fabs(near(100) - near(500) - 7.6) < 1.7, near(100) - near(500));
    }
    const double R = 48000; std::vector<Spot> spots;
    // four spots: two resonances everywhere, a hole that wanders, a hole at one spot only, small speakers that end at 60 Hz
    const double hole[] = {150, 175, 205, 240};
    for (int i = 0; i < 4; i++) spots.push_back(measure(hear(R, {{72, 9 - i * 0.5, 5}, {118, 7, 4}, {hole[i], -14, 6}, {900, -3, 1}}, 60, 5 + i * 3, 0.4 + 0.2 * i, 2e-4, 10 + (unsigned)i), R));
    Options flat; flat.bass = 0; flat.tilt = 0; const Fit f = fit(spots, R, flat);
    for (const Bell& b : f.bells) printf("     %.0f Hz %.1f dB Q %.1f\n", b.hz, b.db, b.q);
    check("the bass is much nearer to the target than before", f.ok && off(f, f.after, 65, 140) < 0.45 * off(f, f.before, 65, 140), off(f, f.after, 65, 140) / off(f, f.before, 65, 140));
    check("the resonance is pulled down", at(f, 72, R) < -5, at(f, 72, R)); check("the speaker's end is seen (Hz)", f.low > 35 && f.low < 65, f.low);
    double most = -99; for (int k = 0; k < kPoints; k++) if (pointHz(k) < f.low * 0.8 || (pointHz(k) > 140 && pointHz(k) < 260)) most = std::max(most, at(f, pointHz(k), R));
    check("nothing is lifted below that, nor in a hole that is not everywhere", most < 1.5, most);
    double top = -99; for (int k = 0; k < kPoints; k++) top = std::max(top, at(f, pointHz(k), R)); check("the trim takes back every boost", top + f.trim < 0.01 && f.trim >= -4.6, f.trim);
    check("at most ten bells", f.bells.size() <= 10, (double)f.bells.size());
    const Fit warm = fit(spots, R); check("the usual target keeps more bass", at(warm, 90, R) > at(f, 90, R) + 1, at(warm, 90, R) - at(f, 90, R));
    std::vector<Spot> good{measure(hear(R, {}, 20, 5, 0.5, 1e-4, 3), R)}; const Fit none = fit(good, R, flat); double bent = 0; for (int k = 0; k < kPoints; k++) if (pointHz(k) > 60) bent = std::max(bent, std::fabs(at(none, pointHz(k), R)));
    check("a room that is fine stays as it is", none.ok && bent < 1.5, bent);
    check("too much noise is said", measure(hear(R, {}, 40, 5, 0.002, 2e-2, 4), R).fault == Fault::quiet, 0); check("no microphone is said", measure(std::vector<float>((size_t)(R * 9)), R).fault == Fault::silent, 0);
    std::vector<float> loud = hear(R, {}, 40, 5, 20, 0, 5); for (float& v : loud) v = std::clamp(v, -1.f, 1.f); check("too loud is said", measure(loud, R).fault == Fault::clipped, 0);
    check("nothing usable gives nothing", !fit({Spot{}}, R).ok && !fit({}, R).ok, 0);
    printf("%d failed\n", fails); return fails > 0;
}
