// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "rebuild/rebuild_cmd.h"

#include <cmath>
#include <filesystem>

#include "ai/ai.h"
#include "arrange/arrange.h"
#include "cmds/more_commands.h"
#include "core/app_core.h"
#include "files/audio.h"
#include "frame/frame.h"
#include "platform/platform.h"
#include "similar/install.h"
#include "similar/sounds.h"
#include "song/song.h"

namespace fn::rebuild {

namespace {
constexpr const char* kKitTrack = "Drum Kit";
constexpr const char* kLeftTrack = "Drum Leftover";
constexpr const char* kDrumAudio = "Drums";

int trackNamed(const song::Song& s, const char* name) {
  for (size_t i = 0; i < s.tracks.size(); ++i)
    if (s.tracks[i].name == name) return (int)i;
  return -1;
}
// By id: -1 when the track is not in this song (another tab, or deleted).
int trackOf(const song::Song* s, const std::string& id) {
  for (size_t i = 0; s && !id.empty() && i < s->tracks.size(); ++i)
    if (s->tracks[i].id == id) return (int)i;
  return -1;
}
song::Song* shown(AppCore& app) { return app.arrangement() ? app.arrangement()->song() : nullptr; }
// Floating point, saved as such: what may go past full scale or below a 24-bit step must come back after save and reopen.
std::string addFloat(song::Song& s, const std::vector<float>& L, const std::vector<float>& R, double sr, std::string& err) {
  const int bits = song::Song::recordBits;
  song::Song::recordBits = 32;
  const std::string buf = s.addRecording(L, R, sr, err);
  song::Song::recordBits = bits;
  return buf;
}
// The sixteen pads of the track's Drum kit: the song's hits, the rest off.
bool setPads(song::Song& s, int t, const Kit& K, std::string& err) {
  std::vector<fm::Value> list;
  auto num = [](double v) { return fm::Value::num(v); };
  for (size_t i = 0; i < 16; ++i) {
    const bool on = i < K.pads.size();
    fm::ObjBuilder o;
    o.set(fm::key("type"), fm::Value::str(on ? "smp" : "off"));
    o.set(fm::key("name"), fm::Value::str(on ? K.pads[i].name : "Empty"));
    for (auto [k, v] : {std::pair{"tune", 0.0}, {"dec", 1.0}, {"tone", .5}, {"lvl", 1.0}, {"pan", 0.0}}) o.set(fm::key(k), num(v));
    o.set(fm::key("mute"), fm::Value::boolean(false));
    if (on) {
      // what the kit does to a centred pad (pan law, pad and kit level) is taken out of the sample beforehand
      const float undo = (float)(1 / (std::sqrt(.5) * .9));
      std::vector<float> L = K.pads[i].shot.ch[0], R = K.pads[i].shot.ch[1];
      for (auto* c : {&L, &R})
        for (float& v : *c) v *= undo;
      const std::string buf = addFloat(s, L, R, K.pads[i].shot.sr, err);
      if (buf.empty()) return false;
      o.set(fm::key("buf"), fm::Value::str(buf));
      o.set(fm::key("s"), num(0));
      o.set(fm::key("e"), num((double)L.size() / K.pads[i].shot.sr));
    }
    list.push_back(o.build());
  }
  s.editTrack(t, "Drum kit from song", [&](fm::Value& v) {
    fm::Value inst = fm::objWith(v.get("inst"), fm::key("pads"), fm::makeArr(std::move(list)));
    inst = fm::objWith(fm::objWith(inst, fm::key("psel"), num(0)), fm::key("gain"), num(.9));
    v = fm::objWith(fm::objWith(v, fm::key("inst"), inst), fm::key("vol"), num(1));
    return true;
  });
  return true;
}
}  // namespace

namespace {
// The song as `v` holds it with only these tracks sounding (by id), `more` added: a value of its own, so that nothing the
// user does meanwhile gets into the render, and no undo step comes of it.
fm::Value heard(const fm::Value& v, const std::function<bool(const std::string& id, bool mute)>& muted, const fm::Value* more = nullptr) {
  const fm::Value T = v.get("tracks");
  std::vector<fm::Value> out;
  for (size_t i = 0; i < T.size(); ++i) {
    const fm::Value t = T.at(i);
    const std::string id(t.get("id").str());
    out.push_back(fm::objWith(t, fm::key("mute"), fm::Value::boolean(muted(id, t.get("mute").boolean()))));
  }
  if (more) out.push_back(*more);
  return fm::objWith(v, fm::key("tracks"), fm::makeArr(std::move(out)));
}

// One render by the engine. The song must still be the one shown, known by its kit track.
void renderSong(AppCore& app, const std::string& kit, const fm::Value& v, size_t frames, double bpm, double sr,
                std::function<void(bool, std::string, ai::Audio)> done) {
  song::Song* s = shown(app);
  if (trackOf(s, kit) < 0) return done(false, "another song was opened", {});
  song::Engine::BounceJob j;
  j.scene = s->sceneJsonOf(v, sr, s->audioDir());
  j.autoList = s->autoListJson({});
  const std::string dir = app.host().settingsDir();
  j.out = dir + "/rebuild-" + fm::edits::newId() + ".wav";
  j.to = std::ceil((double)frames / sr * bpm / 60);
  j.rate = (int)sr;
  std::error_code ec;
  std::filesystem::remove(j.out, ec);
  app.arrangement()->engine().bounce(j, dir, [&app, kit, out = j.out, done](bool ok, std::string why) {
    ai::Audio got;
    std::string err;
    if (!ok || !ai::readWav(out, got, err)) return done(false, ok ? err : why, {});
    std::error_code ec;
    std::filesystem::remove(out, ec);
    if (trackOf(shown(app), kit) < 0) return done(false, "another song was opened", {});
    done(true, "", std::move(got));
  });
}

struct Leftover {
  ai::Audio left, file;  // the leftover as it is now; what the whole song has to be (the parts added up, on the 24-bit grid)
  std::string kit, audio, track;  // ids: the kit, the drum audio, the leftover
  fm::Value base;                 // the song as it was built
  size_t frames = 0;
  double bpm = 120, sr = 48000;
  int passes = 0;
  std::function<void(bool, std::string)> done;
};

// The leftover onto its track (muted), then the whole song rendered with the devices on: where a sample still misses the
// file (the engine adds in floating point, and a loud sample has no bits to spare), the leftover takes the difference and it
// is rendered again. The song goes over to the devices only once no sample differs, so it is the file at every moment.
void placeLeftover(AppCore& app, std::shared_ptr<Leftover> L) {
  song::Song* s = shown(app);
  if (trackOf(s, L->kit) < 0) return L->done(false, "another song was opened");
  const size_t steps = s->history().undoSteps().size();
  const bool fades = song::Song::edgeFades;
  song::Song::edgeFades = false;
  std::string err;
  const std::string buf = addFloat(*s, L->left.ch[0], L->left.ch.back(), L->sr, err);
  int t = -1;
  const bool placed = !buf.empty() && !s->addAudioClip(-1, buf, 0, kLeftTrack, &t).empty() && t >= 0;
  song::Song::edgeFades = fades;
  if (!placed) return L->done(false, err);
  s->setTrackNum(t, "vol", 1);
  s->renameTrack(t, kLeftTrack);
  s->setTrackFlag(t, "mute", true);
  s->squashSince(steps, "Drum leftover");
  L->track = s->tracks[(size_t)t].id;
  const fm::Value mine = fm::objWith(s->trackValue(t), fm::key("mute"), fm::Value::boolean(false));
  const fm::Value on = heard(L->base, [&L](const std::string& id, bool mute) { return id == L->kit ? false : id == L->audio ? true : mute; }, &mine);
  renderSong(app, L->kit, on, L->frames, L->bpm, L->sr, [&app, L](bool ok, std::string why, ai::Audio got) {
    song::Song* s = shown(app);
    if (!ok) {
      if (const int t = trackOf(s, L->track); t >= 0) s->deleteTrack(t);
      return L->done(false, why);
    }
    size_t off = 0;
    for (size_t c = 0; c < L->left.ch.size(); ++c) {
      const std::vector<float>& g = got.ch[std::min(c, got.ch.size() - 1)];
      const std::vector<float>& f = L->file.ch[c];
      for (size_t i = 0; i < f.size() && i < g.size(); ++i)
        if (std::nearbyint(g[i] * 8388608.f) != f[i] * 8388608.f) { L->left.ch[c][i] += f[i] - g[i]; ++off; }
    }
    if (!off) {
      const int kit = trackOf(s, L->kit), audio = trackOf(s, L->audio), left = trackOf(s, L->track);
      if (kit < 0 || audio < 0 || left < 0) return L->done(false, "the drum tracks were changed");
      s->setTrackFlags({{kit, false}, {left, false}, {audio, true}}, "mute", "Drums on kit", false);  // one Undo step
      app.arrangement()->edited(true);
      return L->done(true, "");
    }
    if (const int t = trackOf(s, L->track); t >= 0) s->deleteTrack(t);
    if (++L->passes > 4) return L->done(false, std::to_string(off) + " samples would differ");
    placeLeftover(app, L);
  });
}
}  // namespace

void playDevices(AppCore& app, const Plan& P, double sr, std::function<void(bool, std::string)> done) {
  song::Song* s = shown(app);
  const Part* drums = nullptr;
  for (auto& p : P.parts)
    if (p.key == "drums") drums = &p;
  if (trackOf(s, P.kitTrack) < 0 || !drums || trackOf(s, P.drumTrack) < 0) return done(false, "no drum kit to put on");
  auto L = std::make_shared<Leftover>();
  L->base = s->value();
  L->left = drums->audio;
  L->kit = P.kitTrack;
  L->audio = P.drumTrack;
  L->frames = P.frames;
  L->bpm = P.bpm;
  L->sr = sr;
  L->done = std::move(done);
  L->file = P.parts.front().audio;
  for (size_t p = 1; p < P.parts.size(); ++p)
    for (size_t c = 0; c < L->file.ch.size(); ++c)
      for (size_t i = 0; i < L->file.ch[c].size(); ++i) L->file.ch[c][i] += P.parts[p].audio.ch[c][i];
  // the kit plays its samples to their end, also past the file's: the leftover takes that away too
  size_t tail = 0;
  for (auto& p : P.kit.pads) tail = std::max(tail, p.shot.frames());
  for (auto* au : {&L->left, &L->file})
    for (auto& c : au->ch) c.resize(P.frames + tail, 0.f);
  L->frames = P.frames + tail;
  // the kit alone, as the engine plays it
  const fm::Value alone = heard(L->base, [&L](const std::string& id, bool) { return id != L->kit; });
  renderSong(app, L->kit, alone, L->frames, P.bpm, sr, [&app, L](bool ok, std::string why, ai::Audio got) {
    if (!ok) return L->done(false, why);
    for (size_t c = 0; c < L->left.ch.size(); ++c) {
      const std::vector<float>& g = got.ch[std::min(c, got.ch.size() - 1)];
      for (size_t i = 0; i < L->left.ch[c].size() && i < g.size(); ++i) L->left.ch[c][i] -= g[i];
    }
    placeLeftover(app, L);
  });
}

void matchPresets(AppCore& app, const Plan& P, double sr, std::function<void(int)> done) {
  song::Song* s = app.arrangement() ? app.arrangement()->song() : nullptr;
  sim::SimilarFeature* sim = app.similar();
  if (!s || !sim) return done(0);
  struct Track {
    std::string name, id;
    sim::Print want;
    std::vector<sim::Sound> sounds;
    std::vector<sim::PresetChoice> presets;
  };
  auto all = std::make_shared<std::vector<Track>>();
  std::vector<std::string> keys;
  std::vector<sim::Sound> wanted;
  static const std::pair<const char*, const char*> parts[] = {{"Bass notes", "bass"},    {"Piano notes", "piano"},
                                                              {"Guitar notes", "guitar"}, {"Vocal notes", "vocals"},
                                                              {"Horn notes", "horns"},   {"Other notes", "other"}};
  for (size_t ni = 0; ni < P.notes.size() && ni < P.noteTracks.size(); ++ni) {
    const Notes& n = P.notes[ni];
    const Part* part = nullptr;
    for (auto& [name, key] : parts)
      if (n.name == name)
        for (auto& p : P.parts)
          if (p.key == key) part = &p;
    const int t = trackOf(s, P.noteTracks[ni]);
    if (!part || t < 0) continue;
    // the note to go by: the loudest of those long enough to tell a sound by
    const rest::HeardNote* best = nullptr;
    const double spb = 60 / P.bpm;
    for (auto& h : n.notes)
      if (h.l * spb >= .1 && (!best || h.v > best->v)) best = &h;
    if (!best) continue;
    const size_t from = (size_t)(best->s * spb * sr), to = std::min(part->audio.frames(), from + (size_t)(std::min(2.0, best->l * spb) * sr));
    if (to <= from) continue;
    const fm::Value inst = s->trackValue(t).get("inst");
    const dev::DeviceDef* def = dev::Catalog::get().inst(dev::deviceType(inst));
    if (!def || !sim::canListen(*def)) continue;
    Track x;
    x.name = n.name;
    x.id = P.noteTracks[ni];
    x.want = sim::printOfAudio({part->audio.ch[0].begin() + (long)from, part->audio.ch[0].begin() + (long)to},
                               {part->audio.ch.back().begin() + (long)from, part->audio.ch.back().begin() + (long)to}, sr);
    if (!x.want.ok()) continue;
    for (auto& c : sim::presetChoices(*def, nullptr)) {
      sim::Sound snd = sim::soundOfInst(c.inst);
      if (snd.key.empty()) continue;
      snd.pitch = best->p;  // heard at the note's own pitch, and kept under it
      snd.hold = std::min(2.0, std::max(.2, best->l * spb));
      snd.key += "@" + std::to_string(best->p);
      keys.push_back(snd.key);
      wanted.push_back(snd);
      x.sounds.push_back(std::move(snd));
      x.presets.push_back(c);
    }
    if (!x.sounds.empty()) all->push_back(std::move(x));
  }
  if (all->empty()) return done(0);
  sim->listener.want(wanted, true);
  sim->listener.when(keys, [&app, sim, all, done = std::move(done)] {
    song::Song* s = shown(app);
    int got = 0;
    for (auto& x : *all) {
      std::vector<const sim::Print*> pool;
      static const sim::Print none;
      for (auto& snd : x.sounds) {
        const sim::Print* p = sim->book.find(snd.key);
        pool.push_back(p ? p : &none);
      }
      const auto order = sim::rank(x.want, pool);
      const int t = trackOf(s, x.id);
      if (order.empty() || t < 0) continue;
      const sim::PresetChoice& c = x.presets[(size_t)order.front().first];
      s->editTrack(t, "Closest preset", [&](fm::Value& v) {
        v = fm::objWith(v, fm::key("inst"), c.inst);
        return true;
      });
      s->renameTrack(t, x.name + ": " + c.name);
      ++got;
    }
    if (got) app.arrangement()->edited(true);
    done(got);
  });
}

bool swapDevices(AppCore& app) {
  song::Song* s = app.arrangement() ? app.arrangement()->song() : nullptr;
  if (!s) return false;
  const int kit = trackNamed(*s, kKitTrack), audio = trackNamed(*s, kDrumAudio), left = trackNamed(*s, kLeftTrack);
  if (kit < 0 || audio < 0 || left < 0) return false;
  const bool devices = s->tracks[(size_t)kit].mute;  // the audio now: over to the devices
  s->setTrackFlags({{kit, !devices}, {left, !devices}, {audio, devices}}, "mute", "Swap drums", false);  // one Undo step
  app.arrangement()->edited(true);
  return true;
}

std::string build(AppCore& app, const Plan& P, double sr) {
  P.drumTrack.clear();
  P.kitTrack.clear();
  P.noteTracks.assign(P.notes.size(), "");
  if (!app.newSong("empty", P.bpm)) return "a new song could not be made";
  song::Song* s = app.arrangement() ? app.arrangement()->song() : nullptr;
  if (!s) return "a new song could not be made";
  s->setBpm(P.bpm);
  const int had = (int)s->tracks.size();  // the empty template's own tracks give way
  s->setMasterDb(-song::headroomDb());  // unity on the master: the tracks must add up to the file
  const bool fades = song::Song::edgeFades;
  song::Song::edgeFades = false;
  std::string err;
  for (auto& p : P.parts) {
    const std::string buf = s->addAudio(p.audio.ch[0], p.audio.ch[1], sr, err);
    const std::string name = p.key == "drums" ? kDrumAudio : p.name;
    int t = -1;
    if (buf.empty() || s->addAudioClip(-1, buf, 0, name, &t).empty() || t < 0) { song::Song::edgeFades = fades; return err.empty() ? "no track for " + p.name : err; }
    s->setTrackNum(t, "vol", 1);
    if (p.key == "drums") P.drumTrack = s->tracks[(size_t)t].id;
  }
  song::Song::edgeFades = fades;
  for (int t = had - 1; t >= 0; --t)
    if (t < (int)s->tracks.size() && s->tracks[(size_t)t].clips.empty()) s->deleteTrack(t);
  const double spb = 60 / P.bpm, len = (double)P.frames / sr / spb;
  for (size_t ni = 0; ni < P.notes.size(); ++ni) {
    const Notes& n = P.notes[ni];
    const int t = cmds::addInstrumentTrackAtEnd(app, n.inst);
    if (t < 0) continue;
    const bool kit = n.inst == "drums" && !P.kit.pads.empty();  // the drum part's own hits on the pads
    const std::string name = kit ? kKitTrack : n.name;
    if (kit && !setPads(*s, t, P.kit, err)) return err.empty() ? "no drum kit" : err;
    s->renameTrack(t, name);
    s->setTrackFlag(t, "mute", true);  // heard when you say so: the audio tracks already are the song
    std::vector<ai::GNote> g;
    for (auto& h : kit ? P.kit.notes : n.notes)
      if (h.s >= 0 && h.s < len) g.push_back({h.s, h.l, h.p, h.v});
    double at = 0;
    ai::writeNotesClip(*s, t, g, name, at);
    P.noteTracks[ni] = s->tracks[(size_t)t].id;
    if (kit) P.kitTrack = s->tracks[(size_t)t].id;
  }
  for (auto& x : P.sections) s->addSection(x.name, x.bar * 4.0, x.bars * 4.0);
  app.arrangement()->edited(true);
  return "";
}

namespace {
// Heard off the UI thread: read, split when the models are here (the built-in sketch else), plan.
void run(AppCore& app, const std::string& path) {
  ai::AiServices* A = app.ai();
  app.ui().notify("Rebuild: listening to the song. This takes a while.", 1);
  A->work([&app, A, path](ai::Jobs::Cancel cancel) -> std::function<void()> {
    auto fail = [&app](std::string why) { return [&app, why] { app.ui().notify("Rebuild: " + why, 3); }; };
    files::Pcm pcm;
    std::string err;
    if (!files::readAudio(path, pcm, err)) return fail(err);
    ai::Audio in;
    in.sr = pcm.sr;
    in.ch = {pcm.L, pcm.R.empty() ? pcm.L : pcm.R};
    ai::SplitWant want;
    if (!A->splitter.ready(want)) want.key = "quick";  // Unmix only when its models are on this computer
    ai::SplitResult res;
    std::vector<Part> parts;
    if (A->splitter.split(want, in, res, [](const ai::SplitProgress&) {}, cancel, err)) {
      const ai::StemModel* m = ai::stemModel(want.key);
      for (size_t i = 0; i < res.stems.size(); ++i) {
        if (!res.stems[i].frames() || i >= res.names.size()) continue;
        std::string key = res.names[i];
        for (char& c : key) c = (char)std::tolower((unsigned char)c);
        if (key.rfind("sax", 0) == 0) key = "horns";
        parts.push_back({key, res.names[i], m && i < m->colors.size() ? m->colors[i] : 0xff4cc9f0u, std::move(res.stems[i])});  // colour: a track colour, the same in every theme
      }
    } else {
      return fail("the song could not be split. " + err);
    }
    const bool full = want.key != "quick";
    auto P = std::make_shared<Plan>(plan(in, std::move(parts)));
    const double sr = in.sr;
    const size_t off = differences(in, std::vector<Part>(P->parts.begin(), P->parts.end()), P->pad);
    return [&app, P, sr, off, full] {
      const std::string why = build(app, *P, sr);
      if (!why.empty()) { app.ui().notify("Rebuild: " + why, 3); return; }
      size_t notes = 0;
      for (auto& n : P->notes) notes += n.notes.size();
      std::string said = "Rebuilt: " + std::to_string(P->parts.size()) + " audio tracks, " + std::to_string(P->sections.size()) + " sections, " +
                         std::to_string(notes) + " notes on muted tracks. ";
      said += off == 0 ? "Audio tracks add up to your file, sample for sample." : std::to_string(off) + " samples differ from your file.";
      if (!full) said += " Get Unmix's models (Split into Stems) for a split into instruments.";
      auto presets = [&app, P, sr](const std::string& so, int kind) {
        app.ui().notify(so, kind);
        matchPresets(app, *P, sr, [&app](int n) {
          if (n) app.ui().notify("Rebuild: closest presets on " + std::to_string(n) + " muted note tracks.", 1);
        });
      };
      if (P->kit.pads.empty()) return presets(said, off == 0 ? 1 : 2);
      playDevices(app, *P, sr, [presets, said, off](bool ok, std::string why) {
        presets(said + (ok ? " Drums play on a kit, with a leftover track." : " Drum kit stays muted: " + why), off == 0 && ok ? 1 : 2);
      });
    };
  });
}
}  // namespace

void install(AppCore& app) {
  frame::CommandDef d;
  d.id = "song.rebuild";
  d.title = "Rebuild Song from Audio…";
  d.group = "Developer";
  d.keywords = "remake deconstruct reverse engineer wav stems structure sections notes exact";
  d.run = [&app] {
    app.host().openFileDialog([&app](std::vector<std::string> paths) {
      if (!paths.empty() && app.ai()) run(app, paths.front());
    });
  };
  app.frame().cmds.add(std::move(d));
  frame::CommandDef w;
  w.id = "song.rebuildSwap";
  w.title = "Swap Drum Kit and Drum Audio";
  w.group = "Developer";
  w.keywords = "rebuild device stems compare drums";
  w.run = [&app] {
    if (!swapDevices(app)) app.ui().notify("No rebuilt drums in this song.", 2);
  };
  app.frame().cmds.add(std::move(w));
}

}  // namespace fn::rebuild
