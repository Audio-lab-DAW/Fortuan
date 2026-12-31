// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NGP7 part C): writes a song as a DAWproject 1.0 (the open exchange format of Bitwig Studio, Cubase,
// Studio One and others): a ZIP with project.xml, metadata.xml, the sounds and the settings of the plug-ins. In it: tempo
// (changes too) and time signatures, tracks, groups, returns and sends, volume, pan, mute, solo, colour, output, sections as
// markers, clips with their notes (slides, pressure, timbre), controllers, recordings (offset, warp markers, fades, gain,
// transpose), the clip launcher, VST3, CLAP and Audio Unit plug-ins with their settings, the Pro EQ, Compressor, Gate and
// Limiter as the format's own simple ones, and the automation of all of that. Fortuan's other devices exist nowhere else:
// `left` says so in plain sentences, and DawExtra can bring what each track sounds like as audio.
// Reading one: imports/daw_read.h.
#pragma once
#include <string>
#include <vector>

namespace fn::song {
class Song;
}

namespace fn::rest {

struct DawStem { int track = 0; std::string wav; double secs = 0, rate = 48000; int channels = 2; double vol = 1; bool mute = false; };  // a track as it sounds, from the song's start
struct DawExtra {
  std::vector<DawStem> stems;  // in a group of their own; the tracks they come from are muted
  bool beforeMaster = false;   // the stems were made before the Master (imports/unbuild.h), so it works on them here
};
bool exportDawproject(const song::Song& s, const std::string& path, std::string& err, std::vector<std::string>* left = nullptr, const DawExtra& extra = {});

// the same in two steps: what is read of the song, then the file, which any thread can write. The sounds need not be there before
struct DawPack {
  struct Sound { std::string name, disk, bytes; };
  std::string xml, title;
  std::vector<Sound> sounds;
};
DawPack buildDawproject(const song::Song& s, std::vector<std::string>* left = nullptr, const DawExtra& extra = {});
bool packDawproject(const DawPack& p, const std::string& path, std::string& err);

// a minimal XML reader (elements, attributes, text; comments, <?...?> and <!DOCTYPE> skipped), also for tests
struct XmlNode {
  std::string name, text;
  std::vector<std::pair<std::string, std::string>> attrs;
  std::vector<XmlNode> kids;
  std::string attr(const std::string& k, const std::string& def = "") const;
  double num(const std::string& k, double def = 0) const;
  const XmlNode* child(const std::string& n) const;
};
bool parseXml(const std::string& text, XmlNode& root, std::string& err);
std::string xmlEsc(const std::string& s);

}  // namespace fn::rest
