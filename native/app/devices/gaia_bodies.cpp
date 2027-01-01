// Fortuan Native: the bodies of Gaia's picture (gaia_bodies.h). Worked out pixel by pixel, only when the view has moved.
#include "devices/gaia_bodies.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <tuple>

#include "core/ui/resources.h"
#include "include/codec/SkCodec.h"
#include "include/codec/SkJpegDecoder.h"
#include "include/codec/SkPngDecoder.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkColor.h"
#include "include/core/SkData.h"

namespace fn::dev {
namespace {
constexpr double kPi = 3.14159265358979, kRad = kPi / 180;
constexpr float kRingIn = 1.239f, kRingOut = 2.27f;  // Saturn's rings, in its own radii (C ring to the A ring's edge)

struct RGB { float r = 0, g = 0, b = 0; };
inline RGB operator*(RGB a, float k) { return {a.r * k, a.g * k, a.b * k}; }
inline RGB operator+(RGB a, RGB b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
inline RGB mix(RGB a, RGB b, float t) { return a * (1 - t) + b * t; }
inline float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
inline int down(float v) { const int i = (int)v; return i - (v < (float)i); }  // floor, without a call
// v to the power of one of the few exponents used below, 0 .. 1.3, from a table: pow for every pixel would cost as much as the rest
struct Pow {
  std::array<float, 1025> t;
  explicit Pow(double e) { for (int i = 0; i <= 1024; ++i) t[(size_t)i] = (float)std::pow(i / 1024.0 * 1.3, e); }
  float operator()(float v) const { return t[(size_t)std::clamp((int)(v * (1024 / 1.3f) + .5f), 0, 1024)]; }
};
inline float smooth(float a, float b, float v) { const float t = clamp01((v - a) / (b - a)); return t * t * (3 - 2 * t); }

struct Map {
  int w = 0, h = 0;
  std::vector<uint8_t> px;  // r g b a
  RGB at(float u, float v, float* alpha = nullptr) const {  // u 0..1 round (goes on at the edge), v 0..1 from the north down
    if (!w) return {128, 128, 128};
    const float x = (u - (float)down(u)) * (float)w - .5f, y = std::clamp(v * (float)h - .5f, 0.f, (float)h - 1.001f);
    const int xi = down(x), x0 = (xi + w) % w, x1 = (x0 + 1) % w, y0 = std::max(0, (int)y), y1 = std::min(h - 1, y0 + 1);
    const float fx = x - (float)xi, fy = y - (float)y0;
    const uint8_t *a = &px[((size_t)y0 * w + x0) * 4], *b = &px[((size_t)y0 * w + x1) * 4], *c = &px[((size_t)y1 * w + x0) * 4], *d = &px[((size_t)y1 * w + x1) * 4];
    const float ka = (1 - fx) * (1 - fy), kb = fx * (1 - fy), kc = (1 - fx) * fy, kd = fx * fy;
    if (alpha) *alpha = (a[3] * ka + b[3] * kb + c[3] * kc + d[3] * kd) / 255;
    return {a[0] * ka + b[0] * kb + c[0] * kc + d[0] * kd, a[1] * ka + b[1] * kb + c[1] * kc + d[1] * kd, a[2] * ka + b[2] * kb + c[2] * kc + d[2] * kd};
  }
};

const Map& map(const std::string& name) {
  static std::map<std::string, std::unique_ptr<Map>> all;
  auto& m = all[name];
  if (m) return *m;
  m = std::make_unique<Map>();
  if (const res::Blob* b = res::find(("bodies/" + name).c_str())) {
    SkCodec::Result r;
    auto data = SkData::MakeWithoutCopy(b->data, b->size);
    auto codec = SkPngDecoder::IsPng(b->data, b->size) ? SkPngDecoder::Decode(data, &r) : SkJpegDecoder::Decode(data, &r);
    if (codec) {
      const SkISize z = codec->dimensions();
      std::vector<uint8_t> px((size_t)z.width() * z.height() * 4);
      if (codec->getPixels(SkImageInfo::Make(z, kRGBA_8888_SkColorType, kUnpremul_SkAlphaType), px.data(), (size_t)z.width() * 4) == SkCodec::kSuccess) m->w = z.width(), m->h = z.height(), m->px = std::move(px);
    }
  }
  return *m;
}

// ------------------------------------------------------------------------------------------------- rocks
struct Rock { int w = 0, h = 0; std::vector<std::array<float, 9>> v; };  // place, normal, colour
const Rock& rock(const std::string& name) {
  static std::map<std::string, std::unique_ptr<Rock>> all;
  auto& m = all[name];
  if (m) return *m;
  m = std::make_unique<Rock>();
  const res::Blob* b = res::find(("bodies/" + name + ".rock").c_str());
  if (!b || b->size < 4) return *m;
  uint16_t wh[2];
  std::memcpy(wh, b->data, 4);
  const int w = wh[0], h = wh[1];
  if (b->size < 4 + (size_t)w * h * 10) return *m;
  m->v.resize((size_t)w * h);
  for (size_t i = 0; i < m->v.size(); ++i) {
    int16_t p[3];
    const uint8_t* at = (const uint8_t*)b->data + 4 + i * 10;
    std::memcpy(p, at, 6);
    for (int k = 0; k < 3; ++k) m->v[i][k] = (float)p[k] / 32767.f, m->v[i][6 + k] = at[6 + k];
  }
  // the way out at each point, from its neighbours
  double turned = 0;
  for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) {
    auto& o = m->v[(size_t)j * w + i];
    const auto &l = m->v[(size_t)j * w + (i + w - 1) % w], &r = m->v[(size_t)j * w + (i + 1) % w], &u = m->v[(size_t)std::max(0, j - 1) * w + i], &d = m->v[(size_t)std::min(h - 1, j + 1) * w + i];
    const float a[3] = {r[0] - l[0], r[1] - l[1], r[2] - l[2]}, c[3] = {d[0] - u[0], d[1] - u[1], d[2] - u[2]};
    float n[3] = {a[1] * c[2] - a[2] * c[1], a[2] * c[0] - a[0] * c[2], a[0] * c[1] - a[1] * c[0]};
    float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (len < 1e-9f || j == 0 || j == h - 1) { std::copy(o.begin(), o.begin() + 3, n); len = 0; }  // the two ends: straight out
    else turned += n[0] * o[0] + n[1] * o[1] + n[2] * o[2];
    if (len == 0) { len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-9f; o[3] = n[0] / len, o[4] = n[1] / len, o[5] = n[2] / len; }
    else for (int k = 0; k < 3; ++k) o[3 + k] = n[k] / len;
  }
  if (turned < 0) for (int j = 1; j < h - 1; ++j) for (int i = 0; i < w; ++i) for (int k = 3; k < 6; ++k) m->v[(size_t)j * w + i][k] *= -1;
  m->w = w, m->h = h;
  return *m;
}

struct Vec { float x, y, z; };
// where the sun of a body stands for the eye: it goes round with the hour, a little above. 12: behind the eye, 6 and 18: from the sides, midnight: a crescent
Vec sunAt(double hour) {
  const double off = std::clamp(12 - hour, -12.0, 12.0), h = std::fabs(off), a = std::copysign(h < 6 ? h / 6 * 58 : 58 + (h - 6) / 6 * 92, off) * kRad, up = 14 * kRad;
  return {(float)(std::sin(a) * std::cos(up)), (float)std::sin(up), (float)(std::cos(a) * std::cos(up))};
}
// how bright dark dust looks (Lommel and Seeliger): a full Moon is as bright at its edge as in the middle
inline float dust(float lit, float mu) { return lit <= 0 ? 0 : 1.75f * lit / (lit + std::max(.02f, mu)) * (.62f + .38f * lit); }

SkPMColor pack(RGB c, float a) { return SkPreMultiplyARGB((U8CPU)(clamp01(a) * 255 + .5f), (U8CPU)std::clamp(c.r, 0.f, 255.f), (U8CPU)std::clamp(c.g, 0.f, 255.f), (U8CPU)std::clamp(c.b, 0.f, 255.f)); }

void paintRock(SkBitmap& bm, const Rock& R, int px, double clon, double clat, double hour, bool tumbles) {
  // turning about its shortest way; ʻOumuamua also rolls about its length, slower: it tumbles
  const double a = -clon * kRad, t = clat * kRad, roll = tumbles ? clon * .37 * kRad : 0;
  const float ca = (float)std::cos(a), sa = (float)std::sin(a), ct = (float)std::cos(t), st = (float)std::sin(t), cr = (float)std::cos(roll), sr = (float)std::sin(roll);
  const auto turn = [&](float x, float y, float z) {
    const float y1 = y * cr - z * sr, z1 = y * sr + z * cr, x2 = x * ca + z1 * sa, z2 = z1 * ca - x * sa;
    return Vec{x2, y1 * ct - z2 * st, y1 * st + z2 * ct};
  };
  // two pictures' worth of points a side, then halved: clean edges
  const int S = 2, n = px * S;
  std::vector<float> depth((size_t)n * n, -9);
  std::vector<float> col((size_t)n * n * 3, 0);
  Vec s = sunAt(std::clamp(hour, 5.0, 19.0));  // a rock is never quite dark: its shape is what there is to see
  struct P { float x, y, z, r, g, b; };
  std::vector<P> q(R.v.size());
  std::vector<char> away(R.v.size());
  const float k = (float)n / 2 - 2 * S;
  for (size_t i = 0; i < q.size(); ++i) {
    const auto& v = R.v[i];
    const Vec p = turn(v[0], v[1], v[2]), o = turn(v[3], v[4], v[5]);
    const float lit = o.x * s.x + o.y * s.y + o.z * s.z, l = dust(lit, o.z) + .035f;
    away[i] = o.z < -.15f;
    q[i] = {n / 2.f + p.x * k, n / 2.f - p.y * k, p.z, v[6] * l * 1.35f, v[7] * l * 1.35f, v[8] * l * 1.35f};
  }
  const auto tri = [&](const P& A, const P& B, const P& C) {
    const float area = (B.x - A.x) * (C.y - A.y) - (C.x - A.x) * (B.y - A.y);
    if (std::fabs(area) < 1e-6f) return;
    const int x0 = std::max(0, (int)std::floor(std::min({A.x, B.x, C.x}))), x1 = std::min(n - 1, (int)std::ceil(std::max({A.x, B.x, C.x})));
    const int y0 = std::max(0, (int)std::floor(std::min({A.y, B.y, C.y}))), y1 = std::min(n - 1, (int)std::ceil(std::max({A.y, B.y, C.y})));
    for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
      const float X = x + .5f, Y = y + .5f, u = ((C.x - B.x) * (Y - B.y) - (C.y - B.y) * (X - B.x)) / area, v = ((A.x - C.x) * (Y - C.y) - (A.y - C.y) * (X - C.x)) / area, w = 1 - u - v;
      if (u < -1e-4f || v < -1e-4f || w < -1e-4f) continue;
      const float z = u * A.z + v * B.z + w * C.z;
      const size_t at = (size_t)y * n + x;
      if (z <= depth[at]) continue;
      depth[at] = z, col[at * 3] = u * A.r + v * B.r + w * C.r, col[at * 3 + 1] = u * A.g + v * B.g + w * C.g, col[at * 3 + 2] = u * A.b + v * B.b + w * C.b;
    }
  };
  for (int j = 0; j + 1 < R.h; ++j) for (int i = 0; i < R.w; ++i) {
    const size_t a0 = (size_t)j * R.w + i, b0 = (size_t)j * R.w + (i + 1) % R.w, c0 = a0 + R.w, d0 = b0 + R.w;
    if (away[a0] && away[b0] && away[c0] && away[d0]) continue;
    tri(q[a0], q[b0], q[c0]);
    tri(q[b0], q[d0], q[c0]);
  }
  for (int y = 0; y < px; ++y) for (int x = 0; x < px; ++x) {
    RGB c;
    int in = 0;
    for (int j = 0; j < S; ++j) for (int i = 0; i < S; ++i) {
      const size_t at = (size_t)(y * S + j) * n + x * S + i;
      if (depth[at] > -8) ++in, c = c + RGB{col[at * 3], col[at * 3 + 1], col[at * 3 + 2]};
    }
    *bm.getAddr32(x, y) = in ? pack(c * (1.f / in), (float)in / (S * S)) : 0;
  }
}

// where each pixel of a ball lies. One table per size and tilt: turning only adds to the longitude
// how much lower than wide it looks from latitude clat: Saturn and Jupiter turn so fast that they are flattened
float flatness(const std::string& id, double clat) {
  const double b = id == "saturn" ? .902 : id == "jupiter" ? .935 : id == "uranus" ? .977 : id == "neptune" ? .983 : 1, s = std::sin(clat * kRad), c = std::cos(clat * kRad);
  return (float)std::sqrt(b * b * c * c + s * s);
}
struct At { float u, v, x, y, z, a; };
const std::vector<At>& ball(int px, double clat, float share, float squash) {
  struct Key { int px; double lat; float share, squash; bool operator<(const Key& o) const { return std::tie(px, lat, share, squash) < std::tie(o.px, o.lat, o.share, o.squash); } };
  static std::map<Key, std::vector<At>> all;
  const Key key{px, clat, share, squash};
  if (auto it = all.find(key); it != all.end()) return it->second;
  if (all.size() > 3) all.clear();
  std::vector<At>& t = all[key];
  t.assign((size_t)px * px, At{0, 0, 0, 0, 0, -1});
  const double r = (px / 2.0 - 1) * share, sl = std::sin(clat * kRad), cl = std::cos(clat * kRad);
  for (int j = 0; j < px; ++j) for (int i = 0; i < px; ++i) {
    double x = (i - px / 2.0 + .5) / r, y = (px / 2.0 - j - .5) / r / squash;
    const double d = std::sqrt(x * x + y * y), a = std::min(1.0, (1 - d) * r + .5);
    At& q = t[(size_t)j * px + i];
    q.x = (float)x, q.y = (float)y;
    if (a <= 0) continue;
    if (d > .9999) x *= .9999 / d, y *= .9999 / d;
    const double z = std::sqrt(std::max(0.0, 1 - x * x - y * y)), up = y * cl + z * sl, out = z * cl - y * sl;
    q = {(float)(std::atan2(x, out) / (2 * kPi) + .5), (float)(.5 - std::asin(std::clamp(up, -1.0, 1.0)) / kPi), (float)x, (float)y, (float)z, (float)a};
  }
  return t;
}
}  // namespace

const std::vector<std::string>& bodyIds() {
  static const std::vector<std::string> v = {"earth", "sun", "moon", "mercury", "venus", "mars", "jupiter", "saturn", "uranus", "neptune", "pluto", "oumua", "bennu"};
  return v;
}
bool bodyIs(const std::string& id) { return std::find(bodyIds().begin(), bodyIds().end(), id) != bodyIds().end(); }
float bodyRadius(const std::string& id) { return id == "saturn" ? 1 / (kRingOut + .03f) : id == "sun" ? .86f : 1.f; }

sk_sp<SkImage> bodyImage(const std::string& id, int px, double clon, double clat, al::earth::Sun sp, double hour) {
  SkBitmap bm;
  bm.allocPixels(SkImageInfo::MakeN32Premul(px, px));
  if (id == "oumua" || id == "bennu") {
    const Rock& R = rock(id);
    if (R.w) paintRock(bm, R, px, clon, clat, hour, id == "oumua");
    else bm.eraseColor(0);
    bm.setImmutable();
    return bm.asImage();
  }
  const bool earth = id == "earth", sun = id == "sun", moon = id == "moon", gas = id == "jupiter" || id == "saturn" || id == "uranus" || id == "neptune" || id == "venus", ringed = id == "saturn";
  const float share = bodyRadius(id);
  const Map &M = map(id + ".jpg"), *night = earth ? &map("night.jpg") : nullptr, *clouds = earth ? &map("clouds.jpg") : nullptr, *H = moon ? &map("moonh.jpg") : nullptr, *rings = ringed ? &map("rings.png") : nullptr;
  const std::vector<At>& T = ball(px, clat, share, flatness(id, clat));
  Vec s;
  if (earth) {  // the sun as the eye sees it
    const double d = (sp.lon - clon) * kRad, p = sp.lat * kRad, t = clat * kRad;
    s = {(float)(std::cos(p) * std::sin(d)), (float)(std::cos(t) * std::sin(p) - std::sin(t) * std::cos(p) * std::cos(d)), (float)(std::sin(t) * std::sin(p) + std::cos(t) * std::cos(p) * std::cos(d))};
  } else s = sunAt(hour);
  const float turn = (float)(clon / 360), st = (float)std::sin(clat * kRad), ct = (float)std::cos(clat * kRad);
  static const Pow p8(.8), p5(.5);
  const float hx = s.x, hy = s.y, hz = s.z + 1, hl = std::sqrt(hx * hx + hy * hy + hz * hz) + 1e-6f;  // half way between the eye and the sun
  const float squash = flatness(id, clat);
  // Saturn: its axis for the eye, and how far along it the sun stands
  const Vec axis{0, ct, st};
  const float sunUp = s.x * axis.x + s.y * axis.y + s.z * axis.z;
  const auto ringAt = [&](float r, float* a) { *a = 0; if (r < kRingIn || r > kRingOut) return RGB{}; return rings->at((r - kRingIn) / (kRingOut - kRingIn) * .996f + .002f, .5f, a); };
  // east and north on the ball, for the Moon's mountains
  const float unit = 1.f / 1024, pixel = 1 / (((float)px / 2 - 1) * share);
  for (int j = 0; j < px; ++j) {
    uint32_t* row = bm.getAddr32(0, j);
    for (int i = 0; i < px; ++i) {
      const At& q = T[(size_t)j * px + i];
      RGB c;
      float a = q.a < 0 ? 0 : q.a;
      if (a > 0) {
        const float u = q.u + turn, lit = q.x * s.x + q.y * s.y + q.z * s.z;
        c = M.at(u, q.v);
        if (earth) {
          const float day = smooth(-.12f, .16f, lit), k = .1f + 1.08f * p8(lit);
          const float wool = clouds->at(u + .004f, q.v).r / 255;
          // the sea throws the sun back in one place
          const float sea = clamp01((c.b - c.r) / 60.f), sp1 = std::max(0.f, (q.x * hx + q.y * hy + q.z * hz) / hl), sp4 = sp1 * sp1 * sp1 * sp1, sp16 = sp4 * sp4 * sp4 * sp4, spec = sp16 * sp16 * sp16 * sp16;
          RGB d = mix(c * 1.12f + RGB{4, 8, 14}, RGB{250, 252, 255}, wool * .88f) * k + RGB{210, 205, 185} * (spec * sea * (1 - wool) * .55f * day);
          RGB n = night->at(u, q.v);
          n = n * (n.r > 34 ? 1.5f : .75f) * (1 - .6f * wool);
          c = mix(n, d, day);
          const float edge = 1 - q.z, air = edge * edge * edge * (.15f + .85f * smooth(-.25f, .4f, lit));
          c = mix(c, RGB{118, 176, 255}, clamp01(air * .95f));
        } else if (sun) {
          const float mu = q.z;
          c = mix(c, RGB{255, 214, 120}, .22f) * (.52f + .58f * p5(mu));
          c = c + RGB{70, 26, 0} * (1 - mu);
        } else if (gas) {
          const float day = smooth(-.08f, .14f, lit), limb = .42f + .58f * p5(q.z);
          c = c * (day * (.1f + 1.02f * p8(lit)) * limb * 1.12f + .012f);
          if (ringed && lit > 0 && sunUp != 0) {  // the rings' shadow on the clouds
            const float up = q.x * axis.x + q.y * axis.y + q.z * axis.z, k = -up / sunUp;
            if (k > 0) {
              const float x = q.x + s.x * k, y = q.y + s.y * k, z = q.z + s.z * k;
              float ra;
              ringAt(std::sqrt(x * x + y * y + z * z), &ra);
              c = c * (1 - .72f * ra);
            }
          }
        } else {
          float l = lit;
          if (moon) {  // the slope of the ground turns the light: seen where the sun stands low
            const float e = H->at(u + 2 * unit, q.v).r - H->at(u - 2 * unit, q.v).r, nn = H->at(u, q.v - 4 * unit).r - H->at(u, q.v + 4 * unit).r;
            c = (c + RGB{-26, -26, -26}) * 1.24f;
            const float up = q.y * ct + q.z * st, w = std::sqrt(std::max(.02f, 1 - up * up));
            const Vec E{(q.z * ct - q.y * st) / w, q.x * st / w, -q.x * ct / w};  // east here, for the eye
            const Vec N{q.y * E.z - q.z * E.y, q.z * E.x - q.x * E.z, q.x * E.y - q.y * E.x};
            const float calm = smooth(.05f, .5f, q.z), ge = -e * .0105f / w * calm, gn = -nn * .0105f * calm;
            const float nx = q.x + E.x * ge + N.x * gn, ny = q.y + E.y * ge + N.y * gn, nz = q.z + E.z * ge + N.z * gn, len = std::sqrt(nx * nx + ny * ny + nz * nz);
            l = ((nx * s.x + ny * s.y + nz * s.z) / len) * smooth(-.06f, .05f, lit);
          }
          const float air = id == "mars" ? (1 - q.z) * (1 - q.z) * smooth(-.1f, .4f, lit) : 0;
          c = c * ((id == "mars" ? .08f + 1.12f * p8(l) : dust(l, q.z) * 1.02f) * smooth(-.1f, .1f, lit) + .014f) + RGB{96, 78, 66} * (air * .5f);
        }
      } else if (sun) {  // its glow
        const float d = std::sqrt(q.x * q.x + q.y * q.y), g = clamp01((1 / share - d) / (1 / share - 1));
        c = RGB{255, 150, 40}, a = g * g * .5f;
      }
      if (sun && q.a > 0 && q.a < 1) { c = mix(RGB{255, 150, 40} * .8f, c, q.a), a = 1; }
      if (ringed && st != 0) {
        // the ring's plane under this pixel: the point (x, y, z) with nothing along the axis
        const float Y = q.y * squash, z = -Y * axis.y / axis.z, r = std::sqrt(q.x * q.x + Y * Y + z * z);
        float ra = 0;
        RGB rc;
        if (r > kRingIn - .3f && r < kRingOut + .3f) {
          constexpr int kSub = 4;  // seen this flat, a pixel covers many of them
          for (int e = 0; e < kSub; ++e) {
            const float ye = Y + ((float)e + .5f - kSub / 2.f) / kSub * pixel, ze = -ye * axis.y / axis.z;
            float a1;
            const RGB c1 = ringAt(std::sqrt(q.x * q.x + ye * ye + ze * ze), &a1);
            rc = rc + c1 * a1, ra += a1;
          }
          if (ra > 0) rc = rc * (1.3f / ra), ra /= kSub;
        }
        if (ra > 0 && !(q.a > 0 && z < q.z)) {
          // in Saturn's shadow: the way to the sun goes through it
          const float along = q.x * s.x + Y * s.y + z * s.z, off = r * r - along * along;
          const float dark = along < 0 ? smooth(.97f, 1.02f, std::sqrt(std::max(0.f, off))) : 1;
          const float k = (sunUp * st > 0 ? 1.f : .42f) * (.05f + .95f * dark);  // lit from the other side it is dimmer
          rc = rc * k;
          const float left = a * (1 - ra), sum = ra + left;
          c = (rc * ra + c * left) * (1 / sum), a = sum;
        }
      }
      row[i] = a > 0 ? pack(c, a) : 0;
    }
  }
  bm.setImmutable();
  return bm.asImage();
}

sk_sp<SkImage> bodyKept(const std::string& id, int px, double clon, double clat, al::earth::Sun sp, double hour) {
  // a pixel of turning in the middle of the ball
  const double r = px / 2.0 * bodyRadius(id), step = std::max(.2, 1 / r / kRad);
  const auto cell = [](double v, double s) { return (int)std::lround(v / s); };
  const double lon = clon - 360 * std::floor(clon / 360);
  const bool earth = id == "earth";
  const std::array<int, 6> key = {px, cell(lon, step), cell(clat, step), earth ? cell(sp.lon, step) : 0, earth ? cell(sp.lat, .5) : 0, earth || id == "sun" ? 0 : cell(hour, step / 15)};
  struct Kept { std::string id; std::array<int, 6> key; sk_sp<SkImage> img; unsigned long at; };
  static std::vector<Kept> all;
  static unsigned long now = 0;
  ++now;
  for (Kept& k : all) if (k.id == id && k.key == key) { k.at = now; return k.img; }
  Kept* to = nullptr;
  if (all.size() < 6) to = &all.emplace_back();
  else to = &*std::min_element(all.begin(), all.end(), [](const Kept& a, const Kept& b) { return a.at < b.at; });
  // ʻOumuamua's roll goes on past one turn: the longitude as it came
  *to = {id, key, bodyImage(id, px, id == "oumua" ? clon : lon, clat, sp, hour), now};
  return to->img;
}
}  // namespace fn::dev
