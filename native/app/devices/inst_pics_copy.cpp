// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the picture of a changeable copy that has versions (docs/native-ui/changeable-copies.md): a pad with a corner for
// each sound, the first as it was frozen, the others as they were added. The dot between them says how much of each is heard. Its
// place and the versions' dials are the same thing: mean value coordinates of the corners, so either moves the other exactly.
#include <algorithm>
#include <array>

#include "devices/copy_def.h"
#include "devices/inst_pics_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
constexpr SkColor kGround = 0xff101319;  // colour: the ground of every device picture
constexpr SkColor kSounds[5] = {0xff8a93a6, 0xff63c5e6, 0xfff08a50, 0xff8fd17a, 0xffc792ea};  // colour: one for each sound, the same picture in every theme
using Shares = std::array<double, 5>;  // how much of each sound, together 1

int soundsOf(const DeviceDef& d) {  // the first and its versions
  int n = 1;
  while (n < 5 && d.param(("cpv" + std::to_string(n)).c_str())) ++n;
  return n;
}
SkPoint corner(int i, int n, SkSize z) {
  const float w = z.width(), h = z.height(), cx = w / 2, cy = h / 2 + (n == 3 || n == 5 ? h * .05f : 0);
  if (n == 2) return {i ? w - 44 : 44, cy};
  if (n == 4) { const float x = std::min(w / 2 - 40, h * .62f), y = h / 2 - 38; return {cx + (i == 1 || i == 2 ? x : -x), cy + (i >= 2 ? y : -y)}; }
  const double t = -1.5707963 + 6.2831853 * i / n;
  const float y = h / 2 - (n == 3 ? 24 : 30), x = std::min(w / 2 - 36, y * 1.35f);
  return {cx + x * (float)std::cos(t), cy + y * (float)std::sin(t)};
}
Shares sharesOf(const V& v, int n) {
  Shares s{};
  double all = 0;
  for (int i = 1; i < n; ++i) all += s[(size_t)i] = clampd(v(("cpv" + std::to_string(i)).c_str()) / 100, 0, 1);
  if (all > 1) for (int i = 1; i < n; ++i) s[(size_t)i] /= all;
  s[0] = std::max(0., 1 - all);
  return s;
}
SkPoint placeOf(const Shares& s, int n, SkSize z) {
  SkPoint p{0, 0};
  for (int i = 0; i < n; ++i) { const SkPoint c = corner(i, n, z); p += {c.x() * (float)s[(size_t)i], c.y() * (float)s[(size_t)i]}; }
  return p;
}
Shares sharesAt(SkPoint p, int n, SkSize z) {
  Shares s{};
  SkPoint c[5];
  for (int i = 0; i < n; ++i) c[i] = corner(i, n, z);
  auto between = [&](int a, int b) {  // on the line from a to b
    const SkPoint d = c[b] - c[a], q = p - c[a];
    s = {};
    s[(size_t)b] = clampd((q.x() * d.x() + q.y() * d.y()) / std::max(1e-6f, d.x() * d.x() + d.y() * d.y()), 0, 1);
    s[(size_t)a] = 1 - s[(size_t)b];
  };
  if (n == 2) { between(0, 1); return s; }
  int edge = -1;  // outside, or on the edge: the nearest place on it
  double least = 1e18;
  bool out = false;
  for (int i = 0; i < n; ++i) {
    const int k = (i + 1) % n;
    const SkPoint d = c[k] - c[i], q = p - c[i];
    if (d.x() * q.y() - d.y() * q.x() <= .5f * d.length()) out = true;
    between(i, k);
    const SkPoint at = placeOf(s, n, z);
    if (const double far_ = SkPoint::Distance(at, p); far_ < least) { least = far_; edge = i; }
  }
  if (out) { between(edge, (edge + 1) % n); return s; }
  double t[5], all = 0;  // the tangent of half the angle that each side is seen under
  s = {};
  for (int i = 0; i < n; ++i) {
    const SkPoint a = c[i] - p, b = c[(i + 1) % n] - p;
    const double cross = a.x() * b.y() - a.y() * b.x(), dot = a.x() * b.x() + a.y() * b.y();
    t[i] = std::tan(std::atan2(cross, dot) / 2);
  }
  for (int i = 0; i < n; ++i) all += s[(size_t)i] = (t[(i + n - 1) % n] + t[i]) / std::max(1e-6f, (c[i] - p).length());
  for (int i = 0; i < n; ++i) s[(size_t)i] /= all;
  return s;
}
std::string nameOf(const DeviceDef& d, int i) {
  if (!i) return "As frozen";
  const ParamDef* p = d.param(("cpv" + std::to_string(i)).c_str());
  return p ? p->label : "";
}
void put(DeviceState& st, const Shares& s, int n) {
  int left = 100;  // whole percents that never pass 100 together
  for (int i = 1; i < n; ++i) { const int v = std::min(left, (int)std::lround(s[(size_t)i] * 100)); st.v["cpv" + std::to_string(i)] = v; left -= v; }
}

void padPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const V v{a.d, a.s};
  const int n = soundsOf(a.d);
  c->drawRect(SkRect::MakeSize(z), fill(wellGround(kGround)));
  const Shares s = sharesOf(v, n);
  const SkPoint at = placeOf(s, n, z);
  SkPathBuilder b;
  for (int i = 0; i < n; ++i) { const SkPoint q = corner(i, n, z); if (i) b.lineTo(q); else b.moveTo(q); }
  if (n > 2) b.close();
  const SkPath shape = b.detach();
  if (n > 2) c->drawPath(shape, fill(white(.04f)));
  c->drawPath(shape, stroke(white(.16f), 1.2f));
  for (int i = 0; i < n; ++i) {
    const SkPoint q = corner(i, n, z);
    const float share = (float)s[(size_t)i];
    if (share > .005f) c->drawLine(q, at, stroke(withAlpha(kSounds[i], .2f + .7f * share), 1 + 2.5f * share));
    c->drawCircle(q, 5 + 6 * share, fill(withAlpha(kSounds[i], .35f + .65f * share)));
    if (a.thumb) continue;
    const bool top = n > 2 && q.y() < z.height() / 2;
    text(c, a, nameOf(a.d, i), std::clamp(q.x(), 34.f, z.width() - 34), top && n == 4 ? q.y() - 14 : n == 2 || q.y() > z.height() / 2 ? q.y() + 24 : q.y() + 26, kSounds[i], 10.5f, 1, true);
  }
}
void padHandles(const DeviceDef& d, const DeviceState& st, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const V v{d, st};
  const int n = soundsOf(d);
  if (n < 2) return;
  const Shares s = sharesOf(v, n);
  const SkPoint at = placeOf(s, n, z);
  std::vector<std::string> keys;
  std::string say;
  for (int i = 0; i < n; ++i) {
    if (i) keys.push_back("cpv" + std::to_string(i));
    if (s[(size_t)i] >= .005) say += (say.empty() ? "" : ", ") + nameOf(d, i) + " " + pct(s[(size_t)i] * 100);
  }
  o.push_back(handle("versions", at.x(), at.y(), SK_ColorWHITE, say, keys, [=](DeviceState& to, SkPoint p, SkPoint) { put(to, sharesAt(p, n, z), n); }));
}
}  // namespace

const InstPic* copyPic(const std::string& type) {
  CopyFace f;
  if (!readCopyType(type, f) || f.versions.empty()) return nullptr;
  static const InstPic pad = [] {
    InstPic p;
    p.width = 230;
    p.paint = padPaint;
    p.handles = padHandles;
    p.jump = InstPic::There;
    p.during = true;
    return p;
  }();
  return &pad;
}

}  // namespace fn::dev
