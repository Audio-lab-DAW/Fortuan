// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: reads a Pro Tools session through libptformat (native/third_party/ptformat, LGPL-2.1-or-later, also in
// Ardour). It gives tracks, audio regions and MIDI notes at their places. It does not read tempo, levels or plug-ins.
#include "imports/ptx_read.h"

#include <memory>

#include "imports/common.h"
#include "ptformat/ptformat.h"

namespace fs = std::filesystem;

namespace fn::imports {
namespace {
constexpr double kTicks = 960000;  // a quarter note in a session's MIDI

// the two sides of a stereo track lie in two files, "name.L.wav" and "name.R.wav"
double sideOf(const std::string& file) {
  const std::string s = lowered(utf8(fs::u8path(file).stem()));
  return s.size() > 2 && s.compare(s.size() - 2, 2, ".l") == 0 ? -1 : s.size() > 2 && s.compare(s.size() - 2, 2, ".r") == 0 ? 1 : 0;
}
}  // namespace

bool isProToolsProject(const std::string& path) { return endsIn(path, ".ptx") || endsIn(path, ".ptf") || endsIn(path, ".pts"); }

namespace {
bool readSession(const std::string& path, Project& out, std::string& err, bool deep) {
  std::error_code ec;
  const auto size = fs::file_size(fs::u8path(path), ec);
  if (ec || size < 64 || size > (256u << 20)) { err = "cannot be read"; return false; }
  auto s = std::make_unique<PTFFormat>();
  if (s->load(path, 48000) != 0) { err = "is not a Pro Tools session that can be read"; return false; }
  if (const int64_t rate = s->sessionrate(); rate != 48000) {  // again at its own rate: MIDI places are scaled with it too
    s = std::make_unique<PTFFormat>();
    if (s->load(path, rate) != 0) { err = "is damaged"; return false; }
  }
  const double rate = (double)s->sessionrate();
  const fs::path file = fs::u8path(path);
  out.app = "Pro Tools";
  out.name = utf8(file.stem());
  out.file = path;
  out.folder = utf8(fs::absolute(file).parent_path());
  const double bps = out.bpm / 60;

  std::map<int, size_t> at;  // the session's track number -> ours
  for (const auto& r : s->tracks()) {
    if (r.reg.length <= 0 || r.reg.wave.filename.empty()) continue;
    auto i = at.find(r.index);
    if (i == at.end()) {
      FTrack t;
      t.kind = FTrack::Audio;
      t.id = "pt" + std::to_string(r.index);
      t.name = r.name;
      t.pan = sideOf(r.reg.wave.filename);
      i = at.emplace(r.index, out.tracks.size()).first;
      out.tracks.push_back(std::move(t));
    }
    FClip c;
    c.midi = false;
    c.name = r.reg.name;
    c.start = r.reg.startpos / rate * bps;
    c.len = r.reg.length / rate * bps;
    c.off = r.reg.sampleoffset / rate * bps;
    if (deep) c.file = findSound(out.folder, r.reg.wave.filename, c.fileName);
    else c.fileName = r.reg.wave.filename;
    out.tracks[i->second].clips.push_back(std::move(c));
  }
  // one stereo file can stand on two tracks of the same name: once is enough, or it plays twice as loud
  for (size_t i = 1; i < out.tracks.size();) {
    const FTrack &a = out.tracks[i - 1], &b = out.tracks[i];
    bool same = a.name == b.name && a.clips.size() == b.clips.size();
    for (size_t k = 0; same && k < a.clips.size(); ++k) same = a.clips[k].fileName == b.clips[k].fileName && a.clips[k].start == b.clips[k].start && a.clips[k].off == b.clips[k].off;
    if (same) out.tracks.erase(out.tracks.begin() + (long)i);
    else ++i;
  }
  std::map<int, size_t> midi;
  for (const auto& r : s->miditracks()) {
    auto i = midi.find(r.index);
    if (i == midi.end()) {
      FTrack t;
      t.kind = FTrack::Midi;
      t.id = "ptm" + std::to_string(r.index);
      t.name = r.name;
      i = midi.emplace(r.index, out.tracks.size()).first;
      out.tracks.push_back(std::move(t));
    }
    FClip c;
    c.name = r.reg.name;
    const double off = r.reg.sampleoffset / kTicks;
    double len = r.reg.length / kTicks;
    for (const auto& e : r.reg.midi) {
      FNote n;
      n.s = e.pos / kTicks;
      n.l = std::max(1 / 128.0, e.length / kTicks);
      n.p = std::min<int>(e.note, 127);
      n.v = std::min(1.0, e.velocity / 127.0);
      c.notes.push_back(n);
      if (r.reg.length <= 0) len = std::max(len, n.s + n.l - off);
    }
    c.start = r.reg.startpos / kTicks;
    c.off = off;
    c.len = len;
    if (c.len > 0 && c.start >= 0 && c.start < 1e6 && !c.notes.empty()) out.tracks[i->second].clips.push_back(std::move(c));
  }
  if (out.tracks.empty()) { err = "has no clips"; return false; }
  out.notes.push_back("tempo (120 here: set it to the session's), levels, pan, fades, automation, plug-ins");
  return true;
}
}  // namespace

bool readProTools(const std::string& path, Project& out, std::string& err, bool deep) {
  out = Project();
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)   // the browser build has none
  try {
    return readSession(path, out, err, deep);
  } catch (const std::exception&) {  // a damaged session asks for more than there is
    err = "is damaged";
    return false;
  }
#else
  return readSession(path, out, err, deep);
#endif
}

}  // namespace fn::imports
