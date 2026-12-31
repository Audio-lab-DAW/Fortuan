// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "setup/example.h"

#include <string>

#include "devices/catalog.h"
#include "devices/song_link.h"
#include "json.h"

namespace fn::setup {

namespace {
std::string note(double at, double len, int pitch, double vel) {
  return "{\"s\":" + std::to_string(at) + ",\"l\":" + std::to_string(len) + ",\"p\":" + std::to_string(pitch) + ",\"v\":" + std::to_string(vel) + "}";
}
std::string clip(const std::string& id, const std::string& name, int start, int len, const std::string& notes) {
  return "{\"id\":\"" + id + "\",\"name\":\"" + name + "\",\"start\":" + std::to_string(start) + ",\"len\":" + std::to_string(len) + ",\"off\":0,\"notes\":[" + notes + "]}";
}
std::string track(const std::string& id, const char* name, const char* color, const char* inst, const std::string& clips) {
  const dev::DeviceDef* d = dev::Catalog::get().inst(inst);
  return "{\"id\":\"" + id + "\",\"kind\":\"inst\",\"name\":\"" + name + "\",\"color\":\"" + color + "\",\"vol\":0.8,\"pan\":0,\"fx\":[],\"clips\":[" + clips + "]" +
         (d ? ",\"inst\":" + fm::json::toText(dev::newInst(*d)) : "") + "}";
}
}  // namespace

std::unique_ptr<song::Song> exampleSong() {
  std::string beat, bass, keys, lead;
  auto put = [](std::string& to, const std::string& n) { if (!to.empty()) to += ","; to += n; };
  for (int b = 0; b < 16; ++b) {
    if (b % 2 == 0) put(beat, note(b, .25, 36, .9)); else put(beat, note(b, .25, 38, .8));
    put(beat, note(b + .5, .25, 42, .6));
    put(bass, note(b + (b % 4 == 3 ? .5 : 0), .5, (b / 4) % 2 ? 41 : 36, .8));
  }
  const int chords[4][3] = {{60, 64, 67}, {65, 69, 72}, {57, 60, 64}, {67, 71, 74}};
  for (int c = 0; c < 4; ++c) for (int p : chords[c]) put(keys, note(c * 4, 3.5, p, .7));
  const int tune[8] = {72, 76, 74, 79, 77, 76, 72, 74};
  for (int i = 0; i < 8; ++i) put(lead, note(i * 2, i % 3 ? 1 : 1.5, tune[i], .75));
  const std::string text = "{\"bpm\":120,\"tracks\":[" + track("setup1", "Drums", "#ff6b6b", "drums", clip("setup-drums", "Beat", 0, 16, beat) + "," + clip("setup-drums2", "Beat", 16, 16, beat)) + "," +
                           track("setup2", "Bass", "#ff9a3c", "bass", clip("setup-bass", "Bass", 0, 16, bass) + "," + clip("setup-bass2", "Bass", 16, 16, bass)) + "," +
                           track("setup3", "Keys", "#3ecf8e", "keys", clip(kExampleClip, "Chords", 0, 16, keys)) + "," +
                           track("setup4", "Lead", "#4cc9f0", "pluck", clip("setup-lead", "Tune", 16, 16, lead)) + "]}";
  fm::Value v;
  std::string err;
  auto s = std::make_unique<song::Song>();
  if (fm::json::read(text, v, err)) s->openValue(v, "Example");
  return s;
}

}  // namespace fn::setup
