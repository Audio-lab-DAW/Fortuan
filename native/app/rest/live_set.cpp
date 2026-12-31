// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: File > Export > Ableton Live Set…, and "Save for Live (.als)" in Save As… (docs/native-ui/together.md, section 8).
// The tracks that need it are rendered (files/), the sounds go into "<Set> Sounds/" beside the set, then imports/als_write.h
// writes it, and a window says what stays behind.
#include <filesystem>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "files/audio.h"
#include "files/files.h"
#include "imports/als_write.h"
#include "imports/unbuild.h"
#include "rest/analysis.h"
#include "rest/rest.h"
#include "rest/rest_util.h"

namespace fn::rest {
namespace fs = std::filesystem;
namespace {
std::string U(const fs::path& p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }
bool there(const fs::path& p) { std::error_code ec; return fs::exists(fs::symlink_status(p, ec)); }

struct Going {
  fs::path set, sounds;
  imports::Unbuilt out;
  std::vector<std::pair<std::string, std::string>> copies;  // recordings: from, to
};
}  // namespace

std::vector<std::string> liveNote() { return {"Tried in Live 13, not in 11 or 12"}; }  // docs/imports/README.md has the table

void exportLive(AppCore& app) {
  song::Song* S = songOf(app);
  if (!S) return needSong(app);
  AppCore* ap = &app;
  app.host().saveFileDialog((S->name.empty() ? std::string("Song") : S->name) + ".als", [ap](std::string path) { if (!path.empty()) saveForLive(*ap, path); });
}

void saveForLive(AppCore& app, const std::string& path) {
  song::Song* S = songOf(app);
  if (!S) return needSong(app);
  if (S->tracks.empty()) return app.ui().notify("Song has no tracks yet", 2);
  auto g = std::make_shared<Going>();
  fs::path base = fs::u8path(path);
  if (const std::string e = U(base.extension()); e == ".als" || e == ".ALS") base.replace_extension();
  const std::string stem = U(base.filename());
  for (int i = 1;; ++i) {
    const std::string n = i == 1 ? stem : stem + " " + std::to_string(i);
    g->set = base.parent_path() / fs::u8path(n + ".als");
    g->sounds = base.parent_path() / fs::u8path(n + " Sounds");
    if (!there(g->set) && !there(g->sounds)) break;
  }
  AppCore* ap = &app;
  auto write = [ap, S, g, stem](const std::vector<files::Exporter::Stem>& files) {
    std::error_code ec;
    imports::GoingOut how;
    for (auto& f : files) if (files::WavInfo w; files::wavInfo(f.file, w)) how.sounds[f.track] = {f.file, w.secs};
    how.recording = [&](const std::string& buf) {
      const std::string from = S->wavPath(buf);
      if (from.empty() || !fs::exists(fs::u8path(from), ec)) return std::string();
      const std::string to = U(g->sounds / "Recordings" / fs::u8path(imports::recordingName(*S, buf)));
      if (std::none_of(g->copies.begin(), g->copies.end(), [&](auto& c) { return c.second == to; })) g->copies.push_back({from, to});
      return to;
    };
    g->out = imports::unbuild(*S, how);
    background(*ap, [ap, g, stem]() -> std::function<void()> {
      std::error_code ec;
      std::string err;
      if (!g->copies.empty()) fs::create_directories(g->sounds / "Recordings", ec);
      for (auto& [from, to] : g->copies)
        if (!fs::copy_file(fs::u8path(from), fs::u8path(to), ec) || ec) { err = "sounds cannot be copied"; break; }
      auto notes = std::make_shared<imports::AlsNotes>();
      if (err.empty()) imports::writeAbleton(g->out.project, U(g->set), err, notes.get());
      if (!err.empty()) fs::remove_all(g->sounds, ec);  // it was not there before
      return [ap, g, err, notes, stem] {
        const std::string name = U(g->set.filename());
        if (!err.empty()) return ap->ui().notify(name + " " + err, 3);
        const bool other = name != stem + ".als";
        ap->ui().notify(other ? "Saved " + name + ". " + stem + ".als stays as it was" : "Saved " + name, 1);
        std::vector<std::string> left = g->out.left;
        for (auto& n : notes->left) left.push_back("No sound file: " + n);
        for (auto& n : liveNote()) left.push_back(n);
        showLeftOut(*ap, "What Live Gets", left);
      };
    });
  };
  files::FileServices::TrackRender how;
  how.only = imports::soundsFor(*S);
  how.returns = imports::returnsFor(*S);
  if (how.only.empty() && how.returns.empty()) return write({});
  how.preFader = how.level = true;
  std::error_code ec;
  fs::create_directories(g->sounds, ec);
  if (ec) return app.ui().notify("Folder cannot be written", 3);
  how.dir = U(g->sounds);
  app.fileServices().renderTracks(how, [ap, S, g, write](const std::vector<files::Exporter::Stem>& files) {
    if (files.empty() || songOf(*ap) != S) {
      std::error_code ec;
      fs::remove_all(g->sounds, ec);  // made a moment ago, for this alone
      if (!files.empty()) ap->ui().notify("Export stopped: another song is open", 2);
      return;
    }
    write(files);
  });
}

}  // namespace fn::rest
