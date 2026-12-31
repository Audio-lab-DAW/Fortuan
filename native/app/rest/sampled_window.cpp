// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a SoundFont or an SFZ file as a new track with a Sampler. A SoundFont with several sounds first shows its list.
#include <algorithm>
#include <filesystem>
#include <memory>

#include "arrange/arrange.h"
#include "cmds/more_commands.h"
#include "core/app_core.h"
#include "include/core/SkCanvas.h"
#include "json.h"
#include "loops/sampled.h"
#include "rest/analysis.h"
#include "rest/rest.h"
#include "rest/rest_util.h"

namespace fn::song { std::string flacBytes(const std::vector<float>& L, const std::vector<float>& R, double sr, int bits = 24); }

namespace fn::rest {
using fm::Value;
using ui::Label;

namespace {
std::string lowered(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }

struct Ready {
  loops::Sampled s;
  std::vector<std::string> flac;
  std::string err;
};

void addTrack(AppCore& app, Ready& r, int under) {
  song::Song* S = songOf(app);
  if (!S) return;
  std::vector<std::string> bufs;
  std::string err;
  for (size_t i = 0; i < r.s.sounds.size(); ++i) {
    const auto& a = r.s.sounds[i];
    bufs.push_back(S->addAudio(a.L, a.R, a.sr, err, std::move(r.flac[i])));
    if (bufs.back().empty()) { app.ui().notify("Could not add its sounds: " + err, 3); return; }
  }
  std::vector<Value> zones;
  bool filter = false;
  for (const auto& z : r.s.zones) {
    zones.push_back(loops::zoneValue(z, bufs[(size_t)z.sound], r.s.sounds[(size_t)z.sound].name));
    filter |= z.fc > 0;
  }
  if (under >= 0 && under < (int)S->tracks.size()) app.arrangement()->selTrack = under;
  const int t = cmds::addInstrumentTrack(app, "sampler", "Add sampled instrument", [&](Value& v) {
    Value inst = v.get("inst");
    // the knobs where they add nothing: the zones bring their own envelopes, levels and filters
    for (auto [k, x] : {std::pair{"tune", 0.0}, {"start", 0.0}, {"end", 1.0}, {"a", .001}, {"d", .3}, {"s", 1.0}, {"r", .01}, {"cut", 18000.0}, {"res", .7}, {"fenv", 0.0}, {"lfoa", 0.0}, {"gain", .7}})
      inst = fm::objWith(inst, fm::key(k), Value::num(x));
    for (auto [k, x] : {std::pair{"mode", "classic"}, {"ftype", filter ? "lowpass" : "off"}, {"zrr", r.s.random ? "rand" : "turn"}}) inst = fm::objWith(inst, fm::key(k), Value::str(x));
    inst = fm::objWith(fm::objWith(inst, fm::key("rev"), Value::boolean(false)), fm::key("loop"), Value());
    inst = fm::objWith(inst, fm::key("npz"), fm::makeArr(std::move(zones)));
    v = fm::objWith(fm::objWith(v, fm::key("name"), Value::str(r.s.name.empty() ? "Sampler" : r.s.name)), fm::key("inst"), inst);
  });
  if (t < 0) return;
  ensureZoneFiles(*S);
  app.arrangement()->edited(true);
  app.arrangement()->selectTrack(t);
  std::string say = r.s.name + " is on a new Sampler track";
  if (r.s.thinned) say += ". It is very large, so some loudness steps were left out";
  if (r.s.missing) say += ". " + std::to_string(r.s.missing) + (r.s.missing == 1 ? " sample was" : " samples were") + " not found";
  app.ui().notify(say, r.s.missing ? 2 : 1);
}

void load(AppCore& app, const std::string& path, size_t preset, int under) {
  app.ui().notify("Reading its sounds…", 0);
  AppCore* ap = &app;
  const song::Song* S = songOf(app);
  background(app, [ap, path, preset, under, S]() -> std::function<void()> {
    auto r = std::make_shared<Ready>();
    const bool font = loops::isSoundFont(path);
    if (font ? loops::readSoundFont(path, preset, r->s, r->err) : loops::readSfz(path, r->s, r->err))
      for (const auto& a : r->s.sounds) r->flac.push_back(song::flacBytes(a.L, a.R, a.sr, font ? 16 : 24));  // here, not on the app's own thread
    return [ap, r, under, S] {
      if (songOf(*ap) != S) return;  // another song came to the front meanwhile
      if (r->s.zones.empty()) ap->ui().notify("Could not open it: " + r->err, 3);
      else addTrack(*ap, *r, under);
    };
  });
}

class Row : public View {
 public:
  Row(const std::string& name, const std::string& num, std::function<void()> pick) : fPick(std::move(pick)), fName(name) {
    row().alignItems(1).gap(10).padding(4, 10);
    add<Label>(num, 1, Label::Mut)->width(62);
    add<Label>(name, 2, Label::Ink)->lines(1).shrink(1);
  }
  std::string describe() const override { return fName; }
  bool pointer(const PointerEvent& e, SkPoint) override {
    if (e.kind == PointerEvent::Down && e.button == 0) { auto f = fPick; f(); return true; }
    return false;
  }
  void paint(SkCanvas* c, const Ctx& x) override {
    if (!hovered()) return;
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(ui::withAlpha(x.th.ink, .08f));
    c->drawRoundRect(bounds(), x.th.radius, x.th.radius, p);
  }

 private:
  std::function<void()> fPick;
  std::string fName;
};

class PresetList : public Sheet {
 public:
  PresetList(AppCore& app, const std::string& path, const std::string& name, std::vector<loops::SampledPreset> p, int under)
      : Sheet(name, 420), fApp(app), fPath(path), fP(std::move(p)), fUnder(under) {
    auto* find = body->add<ui::TextField>("", "Search " + std::to_string(fP.size()) + " sounds", 392);
    find->onChange = [this](const std::string& t) { fill(t); };
    find->onEnter = [this](const std::string&) { if (!fShown.empty()) pick(fShown[0]); };
    fList = body->add<ui::ScrollView>();
    fList->height(340);
    fill("");
  }
  std::string describe() const override { return "SoundFont sounds"; }

 private:
  void fill(const std::string& text) {
    fList->content()->clearChildren();
    fShown.clear();
    const std::string want = lowered(text);
    for (size_t i = 0; i < fP.size() && fShown.size() < 1000; ++i) {
      if (lowered(fP[i].name).find(want) == std::string::npos) continue;
      fShown.push_back(i);
      fList->content()->add<Row>(fP[i].name, std::to_string(fP[i].bank) + " : " + std::to_string(fP[i].program + 1), [this, i] { pick(i); });
    }
    if (fShown.empty()) fList->content()->add<Label>("No sound with that name", 2, Label::Mut);
    fList->scrollTo(0);
    relayout();
  }
  void pick(size_t i) {
    AppCore& app = fApp;
    const std::string path = fPath;
    const int under = fUnder;
    close();
    load(app, path, i, under);
  }
  AppCore& fApp;
  std::string fPath;
  std::vector<loops::SampledPreset> fP;
  std::vector<size_t> fShown;
  int fUnder;
  ui::ScrollView* fList = nullptr;
};
}  // namespace

void openSampled(AppCore& app, const std::string& path, int under) {
  if (!songOf(app)) return needSong(app);
  if (!loops::isSampled(path)) { app.ui().notify("Not a SoundFont (.sf2, .sf3) or SFZ file", 2); return; }
  if (!loops::isSoundFont(path)) return load(app, path, 0, under);
  std::string err;
  auto p = loops::soundFontPresets(path, err);
  if (p.empty()) { app.ui().notify("Could not open it: " + err, 3); return; }
  if (p.size() == 1) return load(app, path, 0, under);
  const auto n8 = std::filesystem::u8path(path).stem().u8string();
  openSheet(app, "soundfont", std::make_unique<PresetList>(app, path, std::string(n8.begin(), n8.end()), std::move(p), under));
}

void installSampled(AppCore& app, Reg& C) {
  AppCore* ap = &app;
  C("file.importSampled", "Open SoundFont or SFZ…", "File", "soundfont sf2 sf3 sfz sampled instrument multisample import sampler", [ap] {
    if (!songOf(*ap)) return needSong(*ap);
    ap->host().openFileDialog([ap](std::vector<std::string> paths) { if (!paths.empty()) openSampled(*ap, paths[0], ap->arrangement()->selTrack); });
  });
}

}  // namespace fn::rest
