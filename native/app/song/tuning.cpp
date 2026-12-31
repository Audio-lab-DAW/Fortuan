// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "song/tuning.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "song/song.h"
#include "song_tuning.h"

namespace fn::song {
using fm::Value;

namespace {
double ratio(double a, double b) { return 1200 * std::log2(a / b); }
Tuning named(const char* name, std::vector<double> c) {
  Tuning t;
  t.name = name;
  t.c = std::move(c);
  return t;
}
std::vector<double> ratios(std::initializer_list<std::pair<int, int>> l) {
  std::vector<double> c;
  for (auto& [a, b] : l) c.push_back(ratio(a, b));
  return c;
}
// twelve keys as a chain of fifths, `down` of them below the first note, each so many cents wide, folded into one octave
std::vector<double> fifths(int down, double wide) {
  std::vector<double> c(12, 1200);
  for (int k = -down; k < 12 - down; ++k) {
    if (!k) continue;
    double v = std::fmod(k * wide, 1200);
    if (v < 0) v += 1200;
    c[(size_t)(((k * 7) % 12 + 12) % 12) - 1] = v;
  }
  return c;
}
std::string trimmed(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r\xC2\xA0"), b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
// one pitch line: "701.955" (with a point: cents), "3/2" or "2" (a ratio); what stands behind it is a remark
bool pitchOf(const std::string& line, double& cents) {
  size_t i = 0;
  const bool neg = line[0] == '-';
  if (neg || line[0] == '+') ++i;
  auto digits = [&](double& v) {
    const size_t a = i;
    v = 0;
    while (i < line.size() && line[i] >= '0' && line[i] <= '9') v = v * 10 + (line[i++] - '0');
    return i > a;
  };
  double a = 0, b = 1;
  const bool whole = digits(a);
  if (i < line.size() && line[i] == '.') {  // cents (read here: a computer set to decimal commas reads the same)
    ++i;
    double part = 0, unit = 1;
    bool more = false;
    while (i < line.size() && line[i] >= '0' && line[i] <= '9') { unit /= 10; part += unit * (line[i++] - '0'); more = true; }
    if (!whole && !more) return false;
    cents = (neg ? -1 : 1) * (a + part);
    return std::isfinite(cents);
  }
  if (!whole) return false;
  if (i < line.size() && line[i] == '/') { ++i; if (!digits(b)) return false; }
  if (neg || a <= 0 || b <= 0) return false;
  cents = ratio(a, b);
  return std::isfinite(cents);
}
double num(const Value& v, double d) { return fm::tuning::numberOr(v, d); }
}  // namespace

Tuning Tuning::equal(int steps, double round) {
  Tuning t;
  t.name = "Equal " + std::to_string(steps);
  for (int i = 1; i <= steps; ++i) t.c.push_back(round * i / steps);
  return t;
}
bool Tuning::usual() const {
  if (steps() != 12 || a4 != 440 || c0 != 0) return false;
  for (int i = 0; i < 12; ++i) if (std::fabs(c[(size_t)i] - 100 * (i + 1)) > 5e-4) return false;
  return true;
}
Tuning Tuning::of(const Value& v) {
  Tuning t = equal();
  if (!v.isObj()) return t;
  t.root = (((int)std::lround(num(v.get("root"), 0))) % 12 + 12) % 12;
  t.a4 = std::clamp(num(v.get("a4"), 440), fm::tuning::kA4Low, fm::tuning::kA4High);
  const Value c = v.get("c");
  if (const size_t n = c.size(); n && n <= (size_t)fm::tuning::kMostSteps && num(c.at(n - 1), 0) > 0) {
    t.name = v.get("name").isStr() ? std::string(v.get("name").str()) : "";
    t.c0 = num(v.get("c0"), 0);
    t.c.clear();
    for (size_t i = 0; i < n; ++i) t.c.push_back(num(c.at(i), 0));
  }
  return t;
}
Value Tuning::value() const {
  if (usual()) return Value();
  fm::ObjBuilder o;
  o.set(fm::key("name"), Value::str(name));
  o.set(fm::key("root"), Value::num(root));
  if (a4 != 440) o.set(fm::key("a4"), Value::num(a4));
  if (c0 != 0) o.set(fm::key("c0"), Value::num(c0));
  std::vector<Value> l;
  for (double x : c) l.push_back(Value::num(x));
  o.set(fm::key("c"), fm::makeArr(std::move(l)));
  return o.build();
}

bool Tuning::readScala(const std::string& text, const std::string& fileName, std::string& err) {
  std::vector<double> got;
  std::string title;
  int want = -1, stage = 0;
  for (size_t at = 0; at <= text.size() && stage < 3;) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string raw = text.substr(at, end - at), line = trimmed(raw);
    at = end + 1;
    if (!raw.empty() && raw[0] == '!') continue;
    if (stage == 0) {  // the description, which may be empty
      for (char ch : line) if ((unsigned char)ch >= 32 && (unsigned char)ch < 127 && title.size() < 60) title += ch;
      stage = 1;
    } else if (line.empty()) {
      continue;
    } else if (stage == 1) {
      if (line[0] < '0' || line[0] > '9') { err = "Not a Scala scale file"; return false; }
      want = std::atoi(line.c_str());
      if (want < 1) { err = "This scale has no notes"; return false; }
      if (want > fm::tuning::kMostSteps) { err = "Too many notes: " + std::to_string(want) + ", at most " + std::to_string(fm::tuning::kMostSteps); return false; }
      stage = 2;
    } else {
      double c;
      if (!pitchOf(line, c) || std::fabs(c) > 12000) { err = "Note " + std::to_string(got.size() + 1) + " cannot be read: " + line.substr(0, 24); return false; }
      got.push_back(c);
      if ((int)got.size() == want) stage = 3;
    }
  }
  if (stage < 2) { err = "Not a Scala scale file"; return false; }
  if (stage < 3) { err = "File ends too early: " + std::to_string(got.size()) + " of " + std::to_string(want) + " notes"; return false; }
  if (got.back() <= 0) { err = "The last note must be higher than the first"; return false; }
  c = std::move(got);
  c0 = 0;
  name = !trimmed(title).empty() ? trimmed(title) : fileName;
  return true;
}
std::string Tuning::scala() const {
  std::string o = "! Made with Fortuan\n!\n" + (name.empty() ? std::string("Own tuning") : name) + "\n " + std::to_string(steps()) + "\n!\n";
  for (int i = 1; i <= steps(); ++i) {
    const long long v = std::llround((c[(size_t)i - 1] - (i < steps() ? c0 : 0)) * 1e5), a = v < 0 ? -v : v;
    char b[48];
    std::snprintf(b, sizeof b, " %s%lld.%05lld\n", v < 0 ? "-" : "", a / 100000, a % 100000);
    o += b;
  }
  return o;
}

double Tuning::hz(int key) const {
  const int d = key - 60 - root, n = steps(), round_ = (int)std::floor((double)d / n);
  return a4 * std::pow(2.0, (100.0 * (60 + root - 69) + round_ * round() + at(d - round_ * n)) / 1200);
}
int Tuning::hear(double f) {
  if (!(f >= 20 && f <= 20000)) return -1;
  int best = -1;
  double off = 1e9;
  Tuning t = *this;
  t.a4 = 440;
  for (int k = 0; k < 128; ++k)
    if (const double d = std::fabs(std::log2(f / t.hz(k))); d < off) { off = d; best = k; }
  const double a = 440 * f / t.hz(best);
  if (a < fm::tuning::kA4Low || a > fm::tuning::kA4High) return -1;
  a4 = std::round(a * 1e6) / 1e6;
  return best;
}

namespace {
// eleven keys above the first note, in cents; the twelfth is the octave
Tuning keys12(const char* name, std::vector<double> c, double first = 0) { c.push_back(1200); Tuning t = named(name, std::move(c)); t.c0 = first; return t; }
Tuning commas(const char* name, std::vector<double> c) { for (double& x : c) x *= 1200 / 53.0; return keys12(name, std::move(c)); }  // Turkish theory: 53 to the octave
}  // namespace

const std::vector<ReadyTuning>& readyTunings() {
  // What is played there differs from town to town and from player to player: these are the theory or measured averages, a place to start.
  static const char *kArab = "Arabic", *kTurk = "Turkish", *kPers = "Persian", *kAsia = "Asia", *kPure = "Pure and Historic", *kMore = "More Notes", *kMood = "Moods";
  static const std::vector<ReadyTuning> l = {
      {"Equal 12", "Usual tuning", "", -1, "standard normal", [] { return Tuning::equal(); }},
      // Arabic: 24 quarter tones, the modern theory. Persian: Farhat's measured averages. Turkish: Arel and Ezgi's commas
      {"Rast (Arabic)", "Third and seventh a quarter tone low", kArab, 0, "maqam egypt oud qanun quarter tone",
       [] { return keys12("Rast (Arabic)", {100, 200, 300, 350, 500, 600, 700, 800, 900, 1000, 1050}); }, "0 2 4 5 7 9 11 12"},
      {"Suznak", "Third a quarter tone low, Hijaz on the fifth", kArab, 0, "maqam arabic rast oud quarter tone suzinak",
       [] { return keys12("Suznak", {100, 200, 300, 350, 500, 600, 700, 800, 900, 1000, 1100}); }, "0 2 4 5 7 8 11 12"},
      {"Nairuz", "Third and sixth a quarter tone low", kArab, 0, "maqam arabic rast oud quarter tone nayruz yakah",
       [] { return keys12("Nairuz", {100, 200, 300, 350, 500, 600, 700, 800, 850, 1000, 1100}); }, "0 2 4 5 7 9 10 12"},
      {"Bayati (Arabic)", "Second a quarter tone low. Also Saba", kArab, 2, "maqam egypt oud ney quarter tone saba",
       [] { return keys12("Bayati (Arabic)", {100, 150, 300, 400, 500, 600, 700, 800, 900, 1000, 1100}); }, "0 2 3 5 7 8 10 12"},
      {"Husayni", "Second and sixth a quarter tone low", kArab, 2, "maqam arabic bayati oud ney folk quarter tone husseini",
       [] { return keys12("Husayni", {100, 150, 300, 400, 500, 600, 700, 800, 850, 1000, 1100}); }, "0 2 3 5 7 9 10 12"},
      {"Hijaz (Arabic)", "Sixth a quarter tone low", kArab, 2, "maqam egypt oud desert quarter tone",
       [] { return keys12("Hijaz (Arabic)", {100, 200, 300, 400, 500, 600, 700, 800, 850, 1000, 1100}); }, "0 1 4 5 7 9 10 12"},
      // these start between two keys: always on E or B, whatever key the song is in
      {"Sikah", "Starts on E, a quarter tone low. B low too", kArab, 16, "maqam arabic oud quarter tone segah",
       [] { return keys12("Sikah", {100, 200, 300, 400, 500, 600, 650, 800, 900, 1000, 1100}, -50); }, "0 1 3 5 7 8 10 12"},
      {"Huzam", "Starts on E, a quarter tone low. Hijaz on G", kArab, 16, "maqam arabic sikah oud quarter tone",
       [] { return keys12("Huzam", {100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 1100}, -50); }, "0 1 3 4 7 8 10 12"},
      {"Iraq", "Starts on B, a quarter tone low. E low too", kArab, 23, "maqam arabic sikah oud quarter tone bastanikar",
       [] { return keys12("Iraq", {100, 200, 300, 400, 450, 600, 700, 800, 900, 1000, 1100}, -50); }, "0 1 3 5 6 8 10 12"},
      {"Hicaz (Turkish)", "Second raised, third lowered a little", kTurk, 2, "makam turkey ottoman comma hijaz klezmer",
       [] { return commas("Hicaz (Turkish)", {5, 9, 13, 17, 22, 27, 31, 35, 40, 44, 49}); }, "0 1 4 5 7 8 10 12"},
      {"Rast (Turkish)", "Third and seventh a comma low", kTurk, 0, "makam turkey ottoman comma ney tanbur",
       [] { return commas("Rast (Turkish)", {5, 9, 13, 17, 22, 26, 31, 35, 40, 44, 48}); }, "0 2 4 5 7 9 11 12"},
      {"U\xC5\x9F\xC5\x9F" "ak (Turkish)", "Second a comma low", kTurk, 9, "makam turkey ottoman comma ussak ushshaq huseyni saz",
       [] { return commas("U\xC5\x9F\xC5\x9F" "ak (Turkish)", {4, 8, 13, 18, 22, 27, 31, 35, 40, 44, 49}); }, "0 2 3 5 7 8 10 12"},
      {"Shur (Persian)", "Second 135 cents", kPers, 2, "dastgah iran persia tar setar santur koron",
       [] { return keys12("Shur (Persian)", {90, 135, 295, 390, 500, 590, 700, 795, 890, 995, 1090}); }, "0 2 3 5 7 8 10 12"},
      {"Chahargah (Persian)", "Second and sixth between two keys", kPers, 0, "dastgah iran persia tar setar santur koron",
       [] { return keys12("Chahargah (Persian)", {135, 200, 295, 390, 500, 600, 700, 835, 900, 995, 1090}); }, "0 1 4 5 7 8 11 12"},
      {"Pure swaras (India)", "Twelve notes, pure over a Sa drone", kAsia, 0, "raga indian hindustani carnatic sitar tanpura harmonium just",
       [] { return named("Pure swaras (India)", ratios({{16, 15}, {9, 8}, {6, 5}, {5, 4}, {4, 3}, {45, 32}, {3, 2}, {8, 5}, {27, 16}, {16, 9}, {15, 8}, {2, 1}})); }},
      {"22 shruti (India)", "All 22, one per key", kAsia, 0, "raga indian hindustani carnatic sitar sruti microtonal",
       [] { return named("22 shruti (India)", ratios({{256, 243}, {16, 15}, {10, 9}, {9, 8}, {32, 27}, {6, 5}, {5, 4}, {81, 64}, {4, 3}, {27, 20}, {45, 32}, {729, 512}, {3, 2}, {128, 81}, {8, 5}, {5, 3}, {27, 16}, {16, 9}, {9, 5}, {15, 8}, {243, 128}, {2, 1}})); }},
      {"Twelve l\xC3\xBC (China)", "Eleven pure fifths upward", kAsia, 0, "chinese shi'er lu guqin gagaku japan pythagorean",
       [] { return named("Twelve l\xC3\xBC (China)", fifths(0, ratio(3, 2))); }},
      // five and seven notes lie on the keys one after the other, no gaps (Ilja's pick, 31 Dec 2026)
      {"Slendro (gamelan)", "Five near-equal steps", kAsia, 0, "java bali indonesia gong pentatonic",
       [] { return named("Slendro (gamelan)", {240, 480, 720, 960, 1200}); }},
      {"Pelog (gamelan)", "Seven uneven steps", kAsia, 0, "java bali indonesia gong",
       [] { return named("Pelog (gamelan)", {120, 258, 539, 675, 785, 943, 1200}); }},
      {"Thai 7", "Seven equal steps", kAsia, 0, "thailand piphat ranat equal", [] { Tuning t = Tuning::equal(7); t.name = "Thai 7"; return t; }},
      {"Pure major", "Clean thirds and fifths in one key", kPure, 0, "just intonation ptolemy drone",
       [] { return named("Pure major", ratios({{16, 15}, {9, 8}, {6, 5}, {5, 4}, {4, 3}, {45, 32}, {3, 2}, {8, 5}, {5, 3}, {9, 5}, {15, 8}, {2, 1}})); }},
      {"Blue notes", "Minor third and seventh from overtones", kPure, 0, "blues 7-limit just septimal barbershop soul",
       [] { return named("Blue notes", ratios({{16, 15}, {9, 8}, {7, 6}, {5, 4}, {4, 3}, {7, 5}, {3, 2}, {8, 5}, {5, 3}, {7, 4}, {15, 8}, {2, 1}})); }},
      {"Pythagorean", "Clean fifths, sharp thirds", kPure, 0, "greek medieval fifths", [] { return named("Pythagorean", fifths(5, ratio(3, 2))); }},
      {"Quarter-comma meantone", "Renaissance: clean major thirds", kPure, 0, "organ harpsichord early",
       [] { return named("Quarter-comma meantone", fifths(3, 300 * std::log2(5.0))); }},
      {"Werckmeister III", "Bach's time: every key its own colour", kPure, 0, "baroque organ harpsichord well temperament",
       [] { return named("Werckmeister III", {90.225, 192.18, 294.135, 390.225, 498.045, 588.27, 696.09, 792.18, 888.27, 996.09, 1092.18, 1200}); }},
      {"Equal 19", "19 steps an octave", kMore, -1, "microtonal edo", [] { return Tuning::equal(19); }},
      {"Equal 24", "Quarter tones", kMore, -1, "microtonal edo arabic", [] { return Tuning::equal(24); }},
      {"Equal 31", "31 steps, near-pure thirds", kMore, -1, "microtonal edo", [] { return Tuning::equal(31); }},
      {"Equal 53", "53 steps: Turkish commas", kMore, -1, "microtonal edo makam holdrian", [] { return Tuning::equal(53); }},
      {"Bohlen-Pierce", "13 steps, no octave", kMore, -1, "microtonal tritave", [] { Tuning t = Tuning::equal(13, ratio(3, 1)); t.name = "Bohlen-Pierce"; return t; }},
      {"Unease", "Narrow seconds, wide tritone, clean fifth", kMood, 0, "horror dark tension creepy scary film",
       [] { return keys12("Unease", {70, 200, 280, 400, 480, 620, 700, 770, 900, 980, 1120}); }, "0 3 7 6 8 7 12"},
      {"Alien", "11 equal steps, no fifth or third fits", kMood, 0, "sci-fi space strange ufo microtonal", [] { Tuning t = Tuning::equal(11); t.name = "Alien"; return t; }},
      {"Deep space", "Overtones 16 to 32: glassy drones", kMood, 0, "harmonic series ambient sci-fi pad",
       [] { return named("Deep space", ratios({{17, 16}, {18, 16}, {19, 16}, {20, 16}, {21, 16}, {22, 16}, {24, 16}, {26, 16}, {27, 16}, {28, 16}, {30, 16}, {2, 1}})); }},
      {"Old piano", "Every key a few cents out", kMood, 0, "honky tonk lofi detuned broken nostalgic",
       [] { return keys12("Old piano", {107, 195, 309, 388, 504, 592, 703, 811, 894, 1008, 1090}); }},
      {"Stretched", "Octaves 15 cents wide", kMood, 0, "bell tension horror metallic wide", [] { Tuning t = Tuning::equal(12, 1215); t.name = "Stretched"; return t; }},
      {"Sunken", "Octaves 15 cents narrow", kMood, 0, "underwater seasick dark narrow", [] { Tuning t = Tuning::equal(12, 1185); t.name = "Sunken"; return t; }},
  };
  return l;
}
const ReadyTuning* readyTuning(const std::string& name) {
  for (auto& r : readyTunings()) if (name == r.name) return &r;
  return nullptr;
}
std::vector<int> previewOf(const Tuning& t) {
  std::string p;
  if (const ReadyTuning* r = readyTuning(t.name)) p = r->play;  // a changed one is called "Own ..."
  if (p.empty() && t.steps() == 12) p = "0 2 4 5 7 9 11 12";
  std::vector<int> l;
  for (const char* c = p.c_str(); *c;) { char* end; const long v = std::strtol(c, &end, 10); if (end == c) break; l.push_back((int)v); c = end; }
  for (int i = 0; p.empty() && i <= std::min(t.steps(), 24); ++i) l.push_back(i);
  return l;
}
// Names say what the number is, never what it does to people: that is for everyone to decide.
const std::vector<ReadyPitch>& readyPitches() {
  static const std::vector<ReadyPitch> l = {
      {"440 Hz", "Usual", 440, 0},
      {"432 Hz", "Verdi pitch", 432, 0},
      {"C = 256 Hz", "Scientific pitch", 0, 256},
      {"C = 528 Hz", "Solfeggio", 0, 528},
      {"Om 136.1 Hz", "Earth year as a tone, C#", 0, 136.10},
      {"Earth day 194.2 Hz", "One turn of Earth as a tone, G", 0, 194.18},
      {"Earth resonance 7.83 Hz", "Schumann, five octaves up: B", 0, 7.83 * 32},
      {"Moon 210.4 Hz", "New moon to new moon as a tone, G#", 0, 210.42},
      {"415 Hz", "Baroque", 415, 0},
      {"430 Hz", "Mozart's time", 430, 0},
      {"442 Hz", "Orchestras today", 442, 0},
  };
  return l;
}

bool Song::setTuning(const Value& v, bool live) {
  fm::Tx t = tx("Tuning", live);
  const bool had = !t.root().get("tun").isNull();
  if (v.isNull() ? !had : had && fm::equal(t.root().get("tun"), v)) return false;
  if (v.isNull()) t.erase({}, fm::key("tun"));
  else t.set({fm::Seg::key(fm::key("tun"))}, v);
  const bool ok = t.commit();
  if (live && ok) fLive = true;
  return ok;
}

}  // namespace fn::song
