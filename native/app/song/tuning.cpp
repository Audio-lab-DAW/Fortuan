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

const std::vector<ReadyTuning>& readyTunings() {
  static const std::vector<ReadyTuning> l = {
      {"Equal 12", "Usual tuning", [] { return Tuning::equal(); }},
      {"Pure major", "Clean thirds and fifths in one key", [] { return named("Pure major", ratios({{16, 15}, {9, 8}, {6, 5}, {5, 4}, {4, 3}, {45, 32}, {3, 2}, {8, 5}, {5, 3}, {9, 5}, {15, 8}, {2, 1}})); }},
      {"Pythagorean", "Clean fifths, sharp thirds", [] { return named("Pythagorean", fifths(5, ratio(3, 2))); }},
      {"Quarter-comma meantone", "Renaissance: clean major thirds", [] { return named("Quarter-comma meantone", fifths(3, 300 * std::log2(5.0))); }},
      {"Werckmeister III", "Bach's time: every key its own colour", [] {
         return named("Werckmeister III", {90.225, 192.18, 294.135, 390.225, 498.045, 588.27, 696.09, 792.18, 888.27, 996.09, 1092.18, 1200});
       }},
      {"Slendro", "Five nearly equal steps, as in gamelan", [] { return Tuning(named("Slendro", {240, 480, 720, 960, 1200})); }},
      {"Equal 19", "19 steps an octave", [] { return Tuning::equal(19); }},
      {"Equal 24", "Quarter tones", [] { return Tuning::equal(24); }},
      {"Equal 31", "31 steps, near-pure thirds", [] { return Tuning::equal(31); }},
      {"Bohlen-Pierce", "13 steps, no octave", [] { Tuning t = Tuning::equal(13, ratio(3, 1)); t.name = "Bohlen-Pierce"; return t; }},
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
