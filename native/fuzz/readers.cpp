// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// One program, a reader each run: fortuan_fuzz -reader=<name> <folders>. See CMakeLists.txt here.
// A reader may say no to a file, but not crash, not read past its end, not run for ever, and not ask for memory without end.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

#include "files/audio.h"
#include "imports/als_read.h"
#include "imports/daw_read.h"
#if __has_include("imports/bitwig_read.h")
#include "imports/bitwig_read.h"
#include "imports/rpp_read.h"
#define HAVE_BITWIG_REAPER
#endif
#include "imports/flp_read.h"
#include "imports/s1_read.h"
#include "loops/sampled.h"
#include "edit_log.h"
#include "json.h"
#include "pf421.h"
#include "pianoroll/midi_file.h"
#include "zip.h"
#include "../common/wav.h"

namespace {
std::string gFile;
const std::string& asFile(const std::string& b, const char* ext) {   // readers that take a path
  gFile = "/dev/shm/fortuan-fuzz-" + std::to_string(getpid()) + ext;
  if (FILE* f = std::fopen(gFile.c_str(), "wb")) { std::fwrite(b.data(), 1, b.size(), f); std::fclose(f); }
  return gFile;
}
using Fn = void (*)(const std::string&);
const struct { const char* name; Fn run; } kReaders[] = {
  {"song", [](const std::string& b) { fm::pf::Song s; std::string e; fm::pf::open421(b, s, e); fm::pf::History h; if (e.empty()) fm::pf::readHistory(s, h); }},
  {"audiolab", [](const std::string& b) { fm::pf::Song s; std::string e; fm::pf::openAudiolab(b, s, e); }},
  {"json", [](const std::string& b) { fm::Value v; std::string e; if (fm::json::read(b, v, e, fm::pf::fileJson())) { const std::string t = fm::json::toText(v); fm::Value w; if (!fm::json::read(t, w, e)) std::abort(); } }},
  {"edits", [](const std::string& b) {  // the text of an entry; its checksum is right, or nothing after it would ever be read
    fm::elog::Read r; std::string e;
    fm::elog::read(b, r, e);
    fm::elog::read(fm::elog::kMagic + fm::elog::entry(0, R"({"all":{"song":{"bpm":120,"tracks":[{"id":"t1","clips":[]}]}}})") + fm::elog::entry(1, b), r, e); }},
  {"zip", [](const std::string& b) { fm::zip::Reader z; std::string e, o; if (z.open(b, e)) for (const char* n : {"mimetype", "manifest.json", "project.xml", "a"}) z.get(n, 1 << 20, o, e); }},
  {"midi", [](const std::string& b) { double bpm = 0; fn::pr::MidiTime t; fn::pr::readMidi(b, &bpm, &t); }},
  {"sound", [](const std::string& b) { fn::files::Pcm p; std::string e; fn::files::readAudioBytes(b, p, e); }},
  {"soundfont", [](const std::string& b) { fn::loops::Sampled s; std::string e; fn::loops::readSoundFont(asFile(b, ".sf2"), 0, s, e); }},
  {"sfz", [](const std::string& b) { fn::loops::Sampled s; std::string e; fn::loops::readSfz(asFile(b, ".sfz"), s, e); }},
  {"ableton", [](const std::string& b) { fn::imports::Project p; std::string e; fn::imports::readAbleton(asFile(b, ".als"), p, e); }},
  {"dawproject", [](const std::string& b) { fn::imports::Project p; std::string e; fn::imports::readDawproject(asFile(b, ".dawproject"), p, e); }},
  {"flstudio", [](const std::string& b) { fn::imports::Project p; std::string e; fn::imports::readFlStudio(asFile(b, ".flp"), p, e); }},
  {"studioone", [](const std::string& b) { fn::imports::Project p; std::string e; fn::imports::readStudioOne(asFile(b, ".song"), p, e); }},
#ifdef HAVE_BITWIG_REAPER
  {"bitwig", [](const std::string& b) { fn::imports::Project p; std::string e; fn::imports::readBitwig(asFile(b, ".bwproject"), p, e); }},
  {"reaper", [](const std::string& b) { fn::imports::Project p; std::string e; fn::imports::readReaper(asFile(b, ".rpp"), p, e); }},
#endif
};
Fn gRun = nullptr;
}  // namespace

extern "C" int LLVMFuzzerInitialize(int* argc, char*** argv) {
  for (int i = 1; i < *argc; ++i) {
    const char* a = (*argv)[i];
    if (!std::strncmp(a, "-reader=", 8)) for (auto& r : kReaders) if (!std::strcmp(r.name, a + 8)) gRun = r.run;
    if (!std::strcmp(a, "-reader=list")) { for (auto& r : kReaders) std::puts(r.name); std::exit(0); }
  }
  if (!gRun) { std::fprintf(stderr, "-reader=<name>, or -reader=list\n"); std::exit(2); }
  return 0;
}
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* d, size_t n) {
  gRun(std::string((const char*)d, n));
  return 0;
}
