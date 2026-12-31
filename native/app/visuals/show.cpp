// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "visuals/show.h"

#include <algorithm>
#include <cmath>

#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/effects/SkGradientShader.h"

namespace fn::visuals {
namespace {
// the four sounds in the Push's pad colours
constexpr SkColor kInk[4] = {0xffe0a13c, 0xffe0713c, 0xff5b8df0, 0xffa98bff};  // colour: the Push's pads; the audience's screen is the same in every theme

// a soft round light, added to what is there
void light(SkCanvas* c, float x, float y, float r, SkColor color, float a) {
  if (a <= 0 || r <= 0) return;
  const SkColor cs[2] = {color, SK_ColorBLACK};
  SkPaint p;
  p.setShader(SkGradientShader::MakeRadial({x, y}, r, cs, nullptr, 2, SkTileMode::kClamp));
  p.setAlphaf(std::min(1.f, a));
  p.setBlendMode(SkBlendMode::kPlus);
  c->drawRect(SkRect::MakeLTRB(x - r, y - r, x + r, y + r), p);
}

// the picture over the whole screen, cut at its sides or at top and bottom, never stretched
void cover(SkCanvas* c, const SkImage* m, float w, float h, float zoom, float a) {
  const float s = std::max(w / m->width(), h / m->height()) * zoom, sw = w / s, sh = h / s;
  SkPaint p;
  p.setAlphaf(a);
  c->drawImageRect(m, SkRect::MakeXYWH((m->width() - sw) / 2, (m->height() - sh) * .35f, sw, sh), SkRect::MakeWH(w, h),
                   SkSamplingOptions(SkFilterMode::kLinear), &p, SkCanvas::kFast_SrcRectConstraint);
}

float falls(double now, double at, double s) {
  const double u = 1 - (now - at) / s;
  return u > 0 && u <= 1 ? (float)u : 0.f;
}
}  // namespace

Sound soundOf(int pitch, bool drum) {
  if (!drum) return Sound::Note;
  // the General MIDI places, which Fortuan's kits follow from 36 up
  if (pitch == 35 || pitch == 36) return Sound::Kick;
  if (pitch >= 37 && pitch <= 40) return Sound::Snare;
  if (pitch == 42 || pitch == 44 || pitch == 46) return Sound::Hat;
  return Sound::Note;
}

void Show::hit(int pitch, float vel, bool drum, double at) {
  const Sound k = soundOf(pitch, drum);
  if (fNotes.size() >= 32) fNotes.erase(fNotes.begin());
  fNotes.push_back({at, pitch, std::clamp(vel, 0.f, 1.f), k});
  fLast = std::max(fLast, at);
  if (k == Sound::Snare && at - fFlash >= kFlashGap) fFlash = at, fFlashVel = vel;
  if (k == Sound::Hat) ++fSparks;
}

int Show::scene(const Moment& m) const { return m.part >= 0 ? m.part : (int)std::floor(std::max(0.0, m.beat) / 32); }

void Show::draw(SkCanvas* c, float w, float h, const Moment& m) {
  c->save();
  c->clipRect(SkRect::MakeWH(w, h));
  c->clear(SK_ColorBLACK);
  const float strength = calm ? .35f : 1.f;
  float env[4] = {0, 0, 0, 0};
  for (const Note& n : fNotes) env[(int)n.kind] = std::max(env[(int)n.kind], falls(m.now, n.at, .45) * n.vel * strength);

  const int want = scene(m);
  if (want != fScene) fBefore = fScene, fScene = want, fChanged = m.now;
  if (!pictures.empty()) {
    const float zoom = 1.04f + .012f * (float)std::sin(m.now * .8) + .12f * env[(int)Sound::Kick];
    const float in = std::min(1.f, (float)((m.now - fChanged) / .6));
    if (in < 1 && fBefore >= 0) cover(c, pictures[(size_t)fBefore % pictures.size()].get(), w, h, zoom, 1);
    cover(c, pictures[(size_t)fScene % pictures.size()].get(), w, h, zoom, fBefore >= 0 ? in : 1);
  } else {
    light(c, w / 2, h / 2, h * (.5f + .3f * env[(int)Sound::Kick]), kInk[0], .18f + .06f * (float)std::sin(m.now * .8));
  }

  // kick: light from below. snare: a flash from above. hats: sparks. notes: a light each, left to right by pitch
  light(c, w / 2, h * 1.05f, h * .8f, kInk[0], env[0] * 1.2f);
  light(c, w / 2, 0, w * .6f, kInk[1], falls(m.now, fFlash, .3) * fFlashVel * strength * .95f);
  for (const Note& n : fNotes) {
    if (n.kind != Sound::Note) continue;
    const float x = w * (.08f + .84f * std::clamp((n.pitch - 36) / 48.f, 0.f, 1.f));
    light(c, x, h * (.62f - .3f * n.vel), h * .32f, kInk[3], falls(m.now, n.at, 1.2) * strength);
  }
  if (env[2] > 0) {
    SkPaint p;
    p.setColor(kInk[2]);
    p.setAlphaf(env[2]);
    p.setBlendMode(SkBlendMode::kPlus);
    const float side = std::max(2.f, h / 180);
    for (int i = 0; i < 44; ++i) {
      const float a = (i + fSparks * 7) * 2.4f, r = h * (.1f + .5f * (1 - env[2])) * (.4f + (i * 37 % 10) / 12.f);
      c->drawRect(SkRect::MakeXYWH(w / 2 + std::cos(a) * r * 1.5f, h / 2 + std::sin(a) * r * .8f, side, side), p);
    }
  }
  c->restore();
}

}  // namespace fn::visuals
