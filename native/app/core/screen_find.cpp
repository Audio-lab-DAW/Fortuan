#include "core/screen_find.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string_view>

#include "core/ui/resources.h"

namespace fn {
namespace {
using ui::Dots;

uint32_t wordOf(const std::string& k) {  // as in res/screens/lcd.bin
  if (k.size() != 7) return 0;
  uint32_t m = 0;
  for (int i = 0; i < 3; ++i) { if (k[(size_t)i] < 'A' || k[(size_t)i] > 'Z') return 0; m = m << 5 | uint32_t(k[(size_t)i] - 64); }
  unsigned model = 0;
  return std::sscanf(k.c_str() + 3, "%4x", &model) == 1 ? m << 16 | model : 0;
}
struct Lists {
  std::map<std::string, std::pair<char, std::string>, std::less<>> oled;
  const unsigned char* lcd = nullptr;
  size_t n = 0;
  Lists() {
    if (const res::Blob* b = res::find("screens/lcd.bin")) lcd = reinterpret_cast<const unsigned char*>(b->data), n = b->size / 4;
    if (const res::Blob* b = res::find("screens/oled.txt")) {
      std::string_view t(reinterpret_cast<const char*>(b->data), b->size);
      while (!t.empty()) {
        const size_t e = std::min(t.find('\n'), t.size());
        if (const std::string_view l = t.substr(0, e); l.size() > 9) oled.emplace(l.substr(0, 7), std::pair{l[8], std::string(l.substr(l.size() > 10 ? 10 : l.size()))});
        t.remove_prefix(std::min(e + 1, t.size()));
      }
    }
  }
  bool isLcd(uint32_t w) const {
    size_t a = 0, b = n;
    while (a < b) {
      const size_t m = (a + b) / 2;
      const unsigned char* p = lcd + m * 4;
      const uint32_t v = p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24;
      if (v == w) return true;
      v < w ? a = m + 1 : b = m;
    }
    return false;
  }
};
const Lists& lists() { static const Lists l; return l; }

// models newer than the collection, and the same model under another country's code: by a part of the name
struct Named { const char* part; Dots dots; };
constexpr Named kNamed[] = {
    // QD-OLED with stripes (2026) before the older ones whose names begin alike
    {"PG34WCDN", Dots::Stripe}, {"XG34WCDMS", Dots::Stripe}, {"341CQR", Dots::Stripe}, {"PG32UCWM", Dots::Stripe}, {"PG27UCWM", Dots::Stripe},
    {"G80SD", Dots::Triangle}, {"G81SF", Dots::Triangle}, {"G80SF", Dots::Triangle}, {"G85SB", Dots::Triangle}, {"G85SD", Dots::Triangle}, {"G60SD", Dots::Triangle}, {"G61SD", Dots::Triangle},
    {"G60SF", Dots::Triangle}, {"G91SD", Dots::Triangle}, {"G93SC", Dots::Triangle}, {"G93SD", Dots::Triangle}, {"G95SC", Dots::Triangle}, {"G95SD", Dots::Triangle},
    {"AW3423DW", Dots::Triangle}, {"AW3425DW", Dots::Triangle}, {"AW3225QF", Dots::Triangle}, {"AW2725DF", Dots::Triangle}, {"AW2725Q", Dots::Triangle},
    {"PG32UCDM", Dots::Triangle}, {"PG27UCDM", Dots::Triangle}, {"PG27AQDPR", Dots::Triangle}, {"XG27AQDMES", Dots::Triangle}, {"XG27UQDMS", Dots::Triangle}, {"PG49WCD", Dots::Triangle},
    {"272URX", Dots::Triangle}, {"322URX", Dots::Triangle}, {"321URX", Dots::Triangle}, {"FO27Q", Dots::Triangle}, {"FO32U", Dots::Triangle},
    {"PG27AQWP", Dots::White}, {"XG27AQWMG", Dots::White}, {"PG32UCDP", Dots::White}, {"XG32UCWMG", Dots::White}, {"PG27AQDM", Dots::White}, {"PG34WCDM", Dots::White},
    {"PG42UQ", Dots::White}, {"PG48UQ", Dots::White}};

// "AW2725Q" is OLED, "AW2725QF" is not: what follows a part must not go on with a letter or a figure, but for the ends makers add
bool hasModel(const std::string& name, const char* part) {
  const size_t at = name.find(part), n = std::strlen(part);
  if (at == std::string::npos) return false;
  const std::string rest = name.substr(at + n, name.find(' ', at + n) - std::min(name.size(), at + n));
  if (rest.empty()) return true;
  for (const char* e : {"R", "F", "2", "3", "2P", "G", "X"})
    if (rest == e) return std::strcmp(part, "AW2725Q") != 0 && std::strcmp(part, "PG27AQDM") != 0;
  return false;
}
}  // namespace

std::string codeOf(uint32_t maker, uint32_t model) {
  if (!maker || maker > 0x7fff) return {};
  char b[8];
  std::snprintf(b, sizeof b, "%c%c%c%04X", char(64 + (maker >> 10 & 31)), char(64 + (maker >> 5 & 31)), char(64 + (maker & 31)), unsigned(model & 0xffff));
  return wordOf(b) ? b : std::string();
}

Readout readEdid(const std::vector<uint8_t>& e) {
  Readout r;
  static constexpr uint8_t kHead[8] = {0, 255, 255, 255, 255, 255, 255, 0};
  if (e.size() < 128 || !std::equal(kHead, kHead + 8, e.begin())) return r;
  uint8_t sum = 0;
  for (int i = 0; i < 128; ++i) sum = uint8_t(sum + e[(size_t)i]);
  if (sum) return r;
  r.ok = true;
  r.code = codeOf(uint32_t(e[8] << 8 | e[9]), uint32_t(e[11] << 8 | e[10]));
  r.mmW = e[21] * 10.f; r.mmH = e[22] * 10.f;
  auto xy = [&](int hi, int lo, int shift) { return float(e[(size_t)hi] << 2 | (e[(size_t)lo] >> shift & 3)) / 1024; };
  r.rx = xy(27, 25, 6); r.ry = xy(28, 25, 4); r.gx = xy(29, 25, 2); r.gy = xy(30, 25, 0); r.bx = xy(31, 26, 6); r.by = xy(32, 26, 4);
  for (size_t d = 54; d < 126; d += 18) {
    if (e[d] || e[d + 1]) {  // the first timing is the screen's own
      if (r.px) continue;
      r.px = e[d + 2] | (e[d + 4] & 0xf0) << 4; r.py = e[d + 5] | (e[d + 7] & 0xf0) << 4;
      const float w = float(e[d + 12] | (e[d + 14] & 0xf0) << 4), h = float(e[d + 13] | (e[d + 14] & 15) << 8);
      if (w > 50 && h > 30) r.mmW = w, r.mmH = h;  // some say 16 x 9, the shape and not the size
    } else if (e[d + 3] == 0xfc) {
      for (size_t i = d + 5; i < d + 18 && e[i] != 10; ++i) if (e[i] >= 32 && e[i] < 127) r.name += char(e[i]);
      while (!r.name.empty() && r.name.back() == ' ') r.name.pop_back();
    }
  }
  for (size_t x = 128; x + 128 <= e.size(); x += 128) {  // DisplayID 2: "display parameters" may name the technology
    if (e[x] != 0x70 || e[x + 1] >> 4 != 2) continue;
    const size_t end = std::min(x + 5 + e[x + 2], x + 127);
    for (size_t b = x + 5; b + 3 <= end;) {
      const size_t n = e[b + 2];
      if (!e[b] && !n) break;
      if (e[b] == 0x21 && n >= 29 && b + 3 + 28 <= end) if (const int t = e[b + 3 + 27] >> 4 & 7; t == 1 || t == 2) r.tech = t;
      b += 3 + n;
    }
  }
  return r;
}

int knownScreens() { return int(lists().n + lists().oled.size()); }

ScreenKind screenKind(const ScreenInfo& s) {
  const Readout r = readEdid(s.edid);
  const std::string code = r.ok && !r.code.empty() ? r.code : s.code, name = !s.name.empty() ? s.name : r.name;
  const Lists& l = lists();
  if (const auto it = l.oled.find(code); it != l.oled.end()) {
    const char d = it->second.first;
    return {d == 'T' ? Dots::Triangle : d == 'W' ? Dots::White : d == 'D' ? Dots::Diamond : Dots::Stripe, Sure::Yes, name.empty() ? it->second.second : name};
  }
  for (const Named& n : kNamed) if (hasModel(name, n.part) || hasModel(r.name, n.part)) return {n.dots, Sure::Yes, name};
  if (s.lcd || r.tech == 1 || l.isLcd(wordOf(code))) return {Dots::Stripe, Sure::Yes, name};
  // the colours of QD-OLED are its own but for a few LCD screens with quantum dots, so this alone is not certain
  const bool qd = r.ok && r.rx >= 0.682f && r.ry <= 0.308f && r.gx >= 0.22f && r.gx <= 0.252f && r.gy >= 0.705f;
  if (qd) return {Dots::Triangle, r.tech == 2 ? Sure::Yes : Sure::Likely, name};
  return {Dots::Unknown, Sure::No, name};
}

}  // namespace fn
