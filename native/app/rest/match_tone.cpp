// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Pro EQ's Match (30 Dec 2026). The track (or the mix, on the Master) is rendered up to the EQ over the loop or
// the whole song, the reference is read from its file; both are measured on a job thread, devices/eq_match.h makes the bands.
#include <filesystem>
#include <memory>

#include "ai/measure.h"
#include "arrange/arrange.h"
#include "devices/dock.h"
#include "devices/eq_match.h"
#include "files/audio.h"
#include "rest/analysis.h"
#include "rest/rest_util.h"

namespace fn::rest {
namespace {
using fm::Value;
using Done = std::function<void(const std::vector<dev::Band>&, const std::string& say)>;  // no bands: `say` tells why

// the song so that only what goes into this effect sounds: its track with the effects before it, no Master chain. "" = cannot
std::string sceneInto(const song::Song& S, const std::string& track, const std::string& fx) {
  const Value root = S.value(), T = root.get("tracks");
  auto before = [&](const Value& F) {
    std::vector<Value> keep;
    for (size_t i = 0; i < F.size() && F.at(i).get("id").str() != fx; ++i) keep.push_back(F.at(i));
    return fm::makeArr(std::move(keep));
  };
  const int at = S.trackIndex(track);
  if (at < 0) return S.sceneJsonOf(fm::objWith(root, fm::key("mfx"), before(root.get("mfx"))), 48000, S.audioDir());
  const std::string kind = T.at((size_t)at).get("kind").isStr() ? std::string(T.at((size_t)at).get("kind").str()) : "";
  if (kind == "return") return "";
  // a group: every track that ends up in it
  auto under = [&](size_t i) {
    std::string up = T.at(i).get("grp").isStr() ? std::string(T.at(i).get("grp").str()) : "";
    for (int n = 0; n < 16 && !up.empty(); ++n) {
      if (up == track) return true;
      const int g = S.trackIndex(up);
      up = g >= 0 && T.at((size_t)g).get("grp").isStr() ? std::string(T.at((size_t)g).get("grp").str()) : "";
    }
    return false;
  };
  std::vector<Value> out;
  std::vector<std::string> ids;
  for (size_t i = 0; i < T.size(); ++i) {
    Value t = T.at(i);
    const bool own = (int)i == at, in = kind == "group" && under(i), bus = t.get("kind").isStr() && (t.get("kind").str() == "group" || t.get("kind").str() == "return");
    if (own) t = fm::objWith(fm::objWith(t, fm::key("fx"), before(t.get("fx"))), fm::key("mute"), Value::boolean(false));
    else if (bus && !in) t = fm::objWith(t, fm::key("fx"), fm::makeArr({}));  // what stands behind it adds nothing
    if (own || (in && !bus)) { ids.push_back(std::string(t.get("id").str())); t = fm::objWithout(t, fm::key("sends")); }
    out.push_back(t);
  }
  if (ids.empty()) return "";
  return S.sceneJsonOf(fm::objWith(fm::objWith(root, fm::key("tracks"), fm::makeArr(std::move(out))), fm::key("mfx"), fm::makeArr({})), 48000, S.audioDir(), ids);
}

bool toneDb(const ai::Audio& a, dev::MatchTone& out) {
  if (!a.frames()) return false;
  const ai::Tone t = ai::toneOf(a);
  if (!t.ok) return false;
  static_assert(ai::kThirds == dev::kMatchThirds);
  for (int k = 0; k < ai::kThirds; ++k) out[(size_t)k] = ai::dbPow(t.mid[k] + t.side[k]);
  return true;
}

void match(AppCore& app, const std::string& track, const std::string& fx, const std::string& path, Done done) {
  song::Song* S = songOf(app);
  if (!S) return done({}, "Open a song first");
  static bool busy = false;
  if (busy) return done({}, "Another EQ is listening. Try again in a moment.");
  const std::string scene = sceneInto(*S, track, fx);
  if (scene.empty()) return done({}, "Match works on tracks, groups and Master, not on a return.");
  busy = true;
  RenderReq r;
  r.scene = scene;
  r.out = (std::filesystem::path(renderDir()) / "eq-match.wav").string();
  analysisRange(*S, r.from, r.to);
  if (S->trackIndex(track) >= 0) r.track = track;
  AppCore* ap = &app;
  renderAll(app, {r}, [ap, path, done = std::move(done)](std::vector<std::string> got) {
    const std::string wav = got.empty() ? "" : got[0];
    background(*ap, [wav, path, done]() -> std::function<void()> {
      dev::MatchTone now{}, to{};
      std::string say;
      std::vector<dev::Band> bands;
      ai::Audio mine;
      if (!loadWav(wav, mine) || !toneDb(mine, now)) say = "Nothing sounds here in this part of the song, so there is nothing to match.";
      else {
        files::Pcm p;
        std::string err;
        ai::Audio ref;
        if (files::readAudio(path, p, err)) {
          ref.sr = p.sr;
          const bool mono = p.R.empty();
          ref.ch.push_back(std::move(p.L));
          if (!mono) ref.ch.push_back(std::move(p.R));
        }
        if (!err.empty()) say = "Could not read that file: " + err;
        else if (!toneDb(ref, to)) say = "That file is silent.";
        else {
          bands = dev::matchBands(dev::matchWant(now, to));
          if (bands.empty()) say = "The tone is the same already.";
        }
      }
      return [bands, say, done] { busy = false; done(bands, say); };
    });
  });
}
}  // namespace

void installMatchTone(AppCore& app) {
  dev::DevicesDock* D = app.devicesDock();
  if (!D) return;
  AppCore* ap = &app;
  D->toneSongs = [ap] {
    std::vector<std::pair<std::string, std::string>> v;  // path, name
    if (song::Song* S = songOf(*ap)) {
      const Value R = S->value().get("refs");
      for (size_t i = 0; i < R.size(); ++i)
        if (R.at(i).get("path").isStr()) v.push_back({std::string(R.at(i).get("path").str()), R.at(i).get("name").isStr() ? std::string(R.at(i).get("name").str()) : std::filesystem::path(std::string(R.at(i).get("path").str())).stem().string()});
    }
    return v;
  };
  D->toneMatch = [ap](const std::string& track, const std::string& fx, const std::string& path, Done done) {
    if (!path.empty()) return match(*ap, track, fx, path, std::move(done));
    ap->host().openFileDialog([ap, track, fx, done = std::move(done)](std::vector<std::string> paths) {
      if (paths.empty()) return done({}, "");
      match(*ap, track, fx, paths[0], done);
    });
  };
}

}  // namespace fn::rest
