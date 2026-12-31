// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: for those who build devices, see device_maker.h.
#include "rest/device_maker.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "ai/train.h"
#include "core/app_core.h"
#include "devices/song_link.h"
#include "edits.h"
#include "files/audio.h"
#include "files/files.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkJpegEncoder.h"
#include "rest/analysis.h"
#include "rest/preset_listen.h"
#include "song/song.h"

namespace fn::rest {
using fm::Value;
using dev::grid::Make;

namespace {
constexpr double kSeconds = 10;
const void* gHeard = nullptr;  // the sound that was played last
int gPlayed = -1;
}  // namespace

void renderDevice(AppCore& app, const Value& g, Make make, std::function<void(std::shared_ptr<dev::DeviceSound>)> done) {
  auto out = std::make_shared<dev::DeviceSound>();
  auto no = [&](const char* why) { out->why = why; done(out); };
  ui::ArrangeScreen* A = app.arrangement();
  song::Song* S = A ? A->song() : nullptr;
  if (!S || !g.isObj()) return no("Open a song first");
  if (A->playing()) return no("Stop playback, then press Listen to render it");
  const dev::DeviceDef* grid = dev::Catalog::get().inst("grid");
  const dev::DeviceDef* fx = make == Make::Instrument ? nullptr : dev::Catalog::get().fx(make == Make::Notes ? "grnt" : "grfx");
  if (!grid || (make != Make::Instrument && !fx)) return no("Could not render sound");
  Value inst = fm::objWith(grid->start, fm::key("preset"), Value::str("grid"));
  std::vector<Value> chain;
  if (fx) {  // heard on the Grid's own first sound
    const Value f = dev::newFx(*fx, "x");
    chain.push_back(fm::objWith(f, fm::key("p"), fm::objWith(f.get("p"), fm::key("g"), g)));
  } else {
    inst = fm::objWith(inst, fm::key("g"), g);
  }
  const double beats = S->tempo.first() * kSeconds / 60;
  const Phrase f = phraseFor(*grid, "");
  std::vector<song::Song::ENote> notes;
  for (double at = 0; at < beats - .5; at += f.beats)
    for (auto n : f.notes) if (n.s += at; n.s < beats - .25) { n.l = std::min(n.l, beats - n.s); notes.push_back(n); }
  fm::ObjBuilder c, t;
  c.set(fm::key("id"), Value::str("listen"));
  c.set(fm::key("name"), Value::str("Listen"));
  c.set(fm::key("start"), Value::num(0));
  c.set(fm::key("len"), Value::num(beats));
  c.set(fm::key("off"), Value::num(0));
  c.set(fm::key("notes"), song::Song::notesValue(notes));
  t.set(fm::key("id"), Value::str("listen"));
  t.set(fm::key("kind"), Value::str("inst"));
  t.set(fm::key("name"), Value::str("Listen"));
  t.set(fm::key("vol"), Value::num(1));
  t.set(fm::key("pan"), Value::num(0));
  t.set(fm::key("mute"), Value::boolean(false));
  t.set(fm::key("solo"), Value::boolean(false));
  t.set(fm::key("fx"), fm::makeArr(std::move(chain)));
  t.set(fm::key("inst"), inst);
  t.set(fm::key("clips"), fm::makeArr({c.build()}));
  Value s = fm::objWith(S->value(), fm::key("tracks"), fm::makeArr({t.build()}));
  s = fm::objWith(s, fm::key("mfx"), fm::makeArr({}));
  s = fm::objWith(s, fm::key("master"), Value::num(1));
  song::Engine::BounceJob j;
  j.scene = S->sceneJsonOf(s, 48000, S->audioDir());
  j.autoList = "[]";
  j.out = renderDir() + "/device-" + fm::edits::newId() + ".wav";
  j.to = beats;
  j.background = true;
  A->engine().bounce(j, renderDir(), [out, path = j.out, done = std::move(done)](bool ok, std::string) {
    files::Pcm a;
    std::string err;
    const bool read = ok && files::readAudio(path, a, err) && !a.L.empty();
    std::error_code ec;
    std::filesystem::remove(path, ec);
    if (!read) { out->why = "Could not render sound. Press Listen to try again"; done(out); return; }
    if (a.R.empty()) a.R = a.L;
    const size_t n = std::min(a.L.size(), (size_t)(a.sr * kSeconds)), fade = std::min(n, (size_t)(a.sr * .03));
    a.L.resize(n);
    a.R.resize(n);
    for (size_t i = 0; i < fade; ++i) { const float k = (float)i / (float)fade; a.L[n - 1 - i] *= k; a.R[n - 1 - i] *= k; }
    const files::Loudness l = files::measure(a);
    out->lufs = l.integrated;
    out->peak = l.truePeak;
    files::Pcm b = a;  // the file's sound keeps under full scale; what was measured stays what it is
    if (l.samplePeak > -.1) { const float k = (float)std::pow(10, (-.1 - l.samplePeak) / 20); for (auto* ch : {&b.L, &b.R}) for (float& v : *ch) v *= k; }
    out->flac = ai::toBase64(files::encodeFlac(b, 16));
    out->L = std::move(b.L);
    out->R = std::move(b.R);
    out->sr = a.sr;
    done(out);
  });
}

std::string devicePhoto(const std::string& bytes) {
  sk_sp<SkImage> im = files::decodePicture(bytes);
  if (!im) return {};
  const float k = std::min(1.f, 900.f / (float)std::max(im->width(), im->height()));
  sk_sp<SkSurface> s = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(std::max(1, (int)std::lround(im->width() * k)), std::max(1, (int)std::lround(im->height() * k))));
  SkPixmap pm;
  if (!s) return {};
  s->getCanvas()->clear(SK_ColorBLACK);
  s->getCanvas()->drawImageRect(im, SkRect::MakeWH((float)s->width(), (float)s->height()), SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear));
  if (!s->peekPixels(&pm)) return {};
  for (int q : {88, 75, 55, 35}) {
    SkDynamicMemoryWStream out;
    SkJpegEncoder::Options o;
    o.fQuality = q;
    if (!SkJpegEncoder::Encode(&out, pm, o)) return {};
    const sk_sp<SkData> d = out.detachAsData();
    const std::string text = ai::toBase64(std::string((const char*)d->data(), d->size()));
    if (text.size() <= dev::kPhotoText) return text;
  }
  return {};
}

void installDeviceMaker(AppCore& app) {
  AppCore* a = &app;
  frame::Prefs& P = app.frame().prefs;
  P.define("grid.firstSteps", frame::Json(""));  // building a device: the first steps that are done
  P.define("grid.maker", frame::Json(""));       // the name on this producer's devices
  dev::DeviceMaker& m = dev::deviceMaker();
  m.learned = [a] { return a->frame().prefs.text("grid.firstSteps"); };
  m.setLearned = [a](const std::string& s) { a->frame().prefs.set("grid.firstSteps", frame::Json(s)); };
  m.name = [a] { return a->frame().prefs.text("grid.maker"); };
  m.setName = [a](const std::string& s) { a->frame().prefs.set("grid.maker", frame::Json(s)); };
  m.loadPhoto = [a](std::function<void(const std::string&)> done) {
    a->host().openFileDialog([a, done = std::move(done)](std::vector<std::string> paths) {
      if (paths.empty()) return;
      std::string bytes;
      frame::readFile(paths[0], &bytes);
      const std::string jpeg = devicePhoto(bytes);
      if (jpeg.empty()) a->ui().notify("Could not read that picture: PNG and JPEG work", 3); else done(jpeg);
    });
  };
  m.sound = [a](const Value& g, Make make, std::function<void(std::shared_ptr<dev::DeviceSound>)> done) { renderDevice(*a, g, make, std::move(done)); };
  m.listen = [a](const dev::DeviceSound& s) {
    if (!a->arrangement()) return;
    song::Engine& e = a->arrangement()->engine();
    const bool same = gHeard == &s && e.soundingPreview() == gPlayed;
    e.previewStop();
    if (same) { gHeard = nullptr; return; }
    e.preview(s.L, s.R, s.sr, .8f);
    gHeard = &s;
    gPlayed = e.soundingPreview();
  };
}

}  // namespace fn::rest
