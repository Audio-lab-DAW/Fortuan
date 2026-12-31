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
#include "song/song.h"

namespace fn::rebuild {

std::string build(AppCore& app, const Plan& P, double sr) {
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
    int t = -1;
    if (buf.empty() || s->addAudioClip(-1, buf, 0, p.name, &t).empty() || t < 0) { song::Song::edgeFades = fades; return err.empty() ? "no track for " + p.name : err; }
    s->setTrackNum(t, "vol", 1);
  }
  song::Song::edgeFades = fades;
  for (int t = had - 1; t >= 0; --t)
    if (t < (int)s->tracks.size() && s->tracks[(size_t)t].clips.empty()) s->deleteTrack(t);
  const double spb = 60 / P.bpm, len = (double)P.frames / sr / spb;
  for (auto& n : P.notes) {
    const int t = cmds::addInstrumentTrackAtEnd(app, n.inst);
    if (t < 0) continue;
    s->renameTrack(t, n.name);
    s->setTrackFlag(t, "mute", true);  // heard when you say so: the audio tracks already are the song
    std::vector<ai::GNote> g;
    for (auto& h : n.notes)
      if (h.s >= 0 && h.s < len) g.push_back({h.s, h.l, h.p, h.v});
    double at = 0;
    ai::writeNotesClip(*s, t, g, n.name, at);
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
      app.ui().notify(said, off == 0 ? 1 : 2);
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
}

}  // namespace fn::rebuild
