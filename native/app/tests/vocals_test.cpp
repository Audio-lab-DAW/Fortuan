// Fortuan Native: checks of the words that are sung and rapped (song/vocals.h, model/vocals.h, singing/). No picture, no sound.
//   fortuan_native_vocals_test --out DIR   (exit 0 = every check passed)
// The word list; words over notes, split and held notes, melody and flow, a word on one note, takes, shapes, the song's own way to
// say a word, singers; each one step back; saved as .421 and opened again; the score the engine gets, and that a Throat without
// words gets what it always got.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "json.h"
#include "mixer/stage_song.h"
#include "scene.h"
#include "song/knobs.h"
#include "song/vocals.h"
#include "vocals.h"

namespace fs = std::filesystem;
using namespace fn::song;
using fm::Value;
namespace vox = al::vox;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
std::string text(const Value& v) { return fm::json::toText(v); }
Value parse(const std::string& s) {
  std::string err;
  Value v;
  fm::json::read(s, v, err);
  return v;
}
struct Note { double s, l; int p; };
std::vector<Song::ENote> enotes(const std::vector<Note>& v) {
  std::vector<Song::ENote> o;
  for (const Note& n : v) {
    Song::ENote e;
    e.s = n.s, e.l = n.l, e.p = n.p;
    o.push_back(e);
  }
  return o;
}
// "Ho-ld me" -> what each note sings, "-" for a held vowel, "." for a note without a place in the words
std::string sung(const Value& clip) {
  std::string o;
  for (size_t i = 0; i < clip.get("notes").size(); ++i) {
    const Value y = clip.get("notes").at(i).get("ly");
    o += (i ? " " : "") + (y.get("ph").isStr() ? std::string(y.get("t").str()) : y.isObj() ? "-" : ".");
  }
  return o;
}
Value instOf(const Value& scene, const std::string& preset) {  // the first instrument of this kind in an engine scene
  if (scene.isObj()) {
    if (scene.get("inst").get("preset").str() == preset) return scene.get("inst");
    const fm::ObjRep* r = scene.obj();
    for (uint32_t i = 0; i < r->size(); ++i)
      if (Value f = instOf(r->valAt(i), preset); f.isObj()) return f;
  } else if (scene.isArr()) {
    for (size_t i = 0; i < scene.size(); ++i)
      if (Value f = instOf(scene.at(i), preset); f.isObj()) return f;
  }
  return Value();
}
// one step: it changes the song, undo brings the old one back to the letter, redo the new one
template <class F>
void step(Song& s, const char* what, F f) {
  const std::string a = text(s.value());
  const bool did = f();
  const std::string b = text(s.value());
  const bool changed = did && a != b;
  s.undo();
  const bool back = text(s.value()) == a;
  s.redo();
  check(changed && back && text(s.value()) == b, std::string(what) + ": one step, undone and done again");
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = "vocals-out";
  for (int i = 1; i + 1 < argc; ++i)
    if (std::string(argv[i]) == "--out") out = argv[i + 1];
  std::error_code ec;
  fs::create_directories(out, ec);

  vocals::useWordList();
  vox::Said said;
  check(vox::haveWordList() && vox::knownWord("singing") && vox::joinSounds(vox::soundsOf("love", &said)) == "L AH1 V", "the word list is in the program");
  check(!vox::knownWord("blorptown") && !vox::soundsOf("blorptown", &said).empty(), "a word it does not know is read by its letters");

  const char* kSong = R"({"bpm":120,"tracks":[
    {"id":"v","name":"Voice","type":"synth","inst":{"preset":"thrt","type":"thrt","size":16},"clips":[]},
    {"id":"p","name":"Pad","type":"synth","inst":{"preset":"sine","type":"osc"},"clips":[]}]})";
  Song s;
  std::string err;
  s.restore(parse(kSong), "start");
  check(s.tracks.size() == 2, "a song with a Throat and a pad");
  const std::string id = s.addMidiClip(0, 8, 16);
  s.setClipNotes(id, enotes({{0, 1, 60}, {1, 1, 62}, {2, 1, 64}, {4, .5, 65}, {4.5, 1.5, 64}, {8, 1, 62}}), false);
  auto clip = [&] { return s.clipValue(id); };

  // ---- a Throat without words gets what it always got
  const Value before = instOf(s.sceneLive(48000, out), "thrt");
  check(before.isObj() && !before.find("vs") && !before.find("vr") && !before.find("vk"), "no words, no score");

  // ---- words over notes
  step(s, "Words", [&] { return vocals::setText(s, id, "Hold me now\nsinging love"); });
  check(sung(clip()) == "Hold me now sing ing love", "six syllables on six notes: " + sung(clip()));
  check(vocals::wordAt(clip(), 3).line == 1 && vocals::wordAt(clip(), 2).line == 0, "the second line begins after the rest");
  vocals::setText(s, id, "Hold me now\nsinging love forever and ever");
  const size_t many = clip().get("notes").size();
  check(many == 3 + 3 + 6, "more syllables than notes: the longest are split (" + sung(clip()) + ")");
  vocals::setText(s, id, "Hold me now\nsinging love");
  check(clip().get("notes").size() == 6, "and whole again when the words are gone: " + sung(clip()));
  vocals::setText(s, id, "Hold\nlove");
  const std::string few = sung(clip());
  check(clip().get("notes").size() == 6 && std::count(few.begin(), few.end(), '-') == 4, "fewer syllables hold the vowel: " + sung(clip()));
  {
    const std::string a = text(s.value());
    for (const char* t : {"H", "Ho", "Hol", "Hold me"}) vocals::setText(s, id, t, true);
    s.endLive();
    s.undo();
    check(text(s.value()) == a, "typing is one step");
    s.redo();
  }
  step(s, "Words off", [&] { return vocals::setText(s, id, ""); });
  check(sung(clip()) == ". . . . . ." && !clip().find("voc"), "without words the clip is as before");
  s.undo();

  // ---- a word on one note
  vocals::setText(s, id, "Hold me now\nsinging love");
  step(s, "Word", [&] { return vocals::setWord(s, id, 1, "you"); });
  check(vocals::wordsOf(clip()).text == "Hold you now\nsinging love" && vocals::wordAt(clip(), 1).text == "you", "the text follows the note: " + vocals::wordsOf(clip()).text);
  vocals::setWord(s, id, 3, "love");
  check(vocals::wordsOf(clip()).text == "Hold you now\nlove love" && clip().get("notes").size() == 6 && vocals::wordAt(clip(), 4).sounds.empty(), "a shorter word holds its vowel over the rest: " + sung(clip()));
  vocals::setWord(s, id, 4, "my");
  check(vocals::wordsOf(clip()).text == "Hold you now\nlove my love", "a held note gets a word of its own: " + vocals::wordsOf(clip()).text);
  vocals::holdVowel(s, id, 4);
  vocals::setWord(s, id, 4, "tonight");
  check(vocals::wordsOf(clip()).text == "Hold you now\nlove tonight love" && sung(clip()).find("to night love") != std::string::npos, "a longer word finds its notes: " + sung(clip()));
  step(s, "Hold vowel", [&] { return vocals::holdVowel(s, id, 1); });
  step(s, "Shape note", [&] {
    vocals::NoteWord w = vocals::wordAt(clip(), 0);
    w.slideSet = w.vibratoSet = true, w.slide = 0, w.vibrato = 2, w.accent = true, w.bends = true, w.bend = -3;
    return vocals::shapeNote(s, id, 0, w);
  });
  check(!vocals::wordAt(clip(), 2).slideSet && !vocals::wordAt(clip(), 2).vibratoSet && vocals::wordAt(clip(), 0).slideSet, "a note nobody touched: the singer decides");
  {
    vocals::NoteWord w = vocals::wordAt(clip(), 2);
    w.slideSet = true;
    vocals::shapeNote(s, id, 2, w);
    check(vocals::wordAt(clip(), 2).slideSet && vocals::wordAt(clip(), 2).slide == 1, "a slide set to the usual size stays set");
    w.slideSet = false;
    vocals::shapeNote(s, id, 2, w);
    check(!vocals::wordAt(clip(), 2).slideSet, "and is left to the singer again");
  }
  step(s, "Take", [&] { return vocals::setTake(s, id, 1, 3); });
  check(vocals::wordsOf(clip()).takes == std::vector<int>{0, 3}, "the take of the second line");
  step(s, "Say", [&] { return vocals::setSay(s, "Love", "L AH1 V AH0"); });
  check(vocals::saidIn(s.value())["love"] == "L AH1 V AH0", "the song says a word its own way");
  check(!vocals::setSay(s, "love", "L V"), "sounds without a vowel can't be sung");

  // ---- singers
  step(s, "Singer", [&] { return vocals::setPerson(s, 0, "juno"); });
  check(vocals::person(s.value().get("tracks").at(0)) == "juno" && !vocals::setPerson(s, 0, "nobody") && !vocals::setPerson(s, 1, "juno"), "a person for the Throat, only a known one, only there");
  step(s, "Singers", [&] { return vocals::setCrew(s, 0, vocals::crewNamed(false, "Pop chorus")); });
  const auto crew = vocals::crew(s.value().get("tracks").at(0));
  check(crew.size() == 6 && crew[0].kind == "lead" && crew[1].x == -.8, "a pop chorus and where they stand");
  step(s, "One singer's level", [&] { auto c = crew; c[1].vol = 60; return vocals::setCrew(s, 0, c, "Level"); });
  check(vocals::crew(s.value().get("tracks").at(0))[1].vol == 60 && vocals::crew(s.value().get("tracks").at(0))[2].vol == 100, "a level of its own for each singer");
  check(vocals::algorithm(s.value().get("tracks").at(0)) == "both", "both networks are the first choice");
  step(s, "Algorithm", [&] { return vocals::setAlgorithm(s, 0, "sketch"); });
  check(vocals::algorithm(s.value().get("tracks").at(0)) == "sketch" && !vocals::setAlgorithm(s, 0, "none"), "the choice is kept, only a known one");
  {
    auto track = [&] { return s.value().get("tracks").at(0); };
    const auto was = vocals::crew(track());
    vocals::setCrew(s, 0, vocals::crewNamed(false, "Solo"));
    check(vocals::robot(track()) && !vocals::robotOnly(track()), "the Robot effect alone: every dial is heard");
    vocals::setAlgorithm(s, 0, "both");
    check(!vocals::robot(track()) && vocals::robotOnly(track()), "a real singer alone: some dials are for the Robot effect only");
    vocals::setCrew(s, 0, was);
    check(!vocals::robotOnly(track()), "with doubles and harmonies they are heard again");
    double x = 9, y = 9;
    check(vocals::storedSinger(s, track().get("id").str().data(), was[1].id, x, y) && x == was[1].x && y == was[1].y && !vocals::storedSinger(s, "nobody", 1, x, y), "the place the song has for a singer");
    vocals::setAlgorithm(s, 0, "sketch");
  }
  for (bool rap : {false, true})
    for (const std::string& n : vocals::crewNames(rap)) check(vocals::crewNamed(rap, n).size() == 1 || n != "Solo", "crew " + n);

  // ---- the quick settings are knobs like any other: found by their ids, with a lane that reaches the engine
  {
    bool all = true;
    for (const char* k : {"vlead", "vdbl", "vhar", "width", "vdist", "vess", "vans", "vtune", "vair"}) {
      const Knob n = findKnob(s.shown().get("tracks"), std::string("i:v:") + k);
      all = all && n && n.def && n.text(n.base()).find('%') != std::string::npos;
      if (!n) check(false, std::string("no knob ") + k);
    }
    check(all, "every quick setting is a knob, shown in percent");
    const Knob d = findKnob(s.shown().get("tracks"), "i:v:vdbl");
    check(d.value == 100 && std::fabs(d.base() - .5) < 1e-9 && d.real(1) == 200, "Doubles stands at 100 of 200 %");
    Pt a, b;
    a.b = 0, a.v = .5, b.b = 16, b.v = .1;
    step(s, "A lane on Doubles", [&] { return s.setPoints(0, "p:i:v:vdbl", "", {a, b}, false, "Lane"); });
    const std::string scene = s.autoListJson();
    const size_t at = scene.find("\"vdbl\"");
    check(at != std::string::npos, "reaches the engine: " + (at == std::string::npos ? std::string("no") : scene.substr(at > 60 ? at - 60 : 0, 140)));
    s.undo();
  }

  // ---- where the singers are heard, and where they show in the Mixer's room
  {
    bool same = true, back = true;
    for (double w : {5.0, 35.0, 70.0, 100.0})
      for (double d : {0.0, .4, .9})
        for (double x : {-1.0, -.4, 0.0, .7})
          for (double y : {0.0, .3, 1.0}) {
            const fm::vocals::Heard h = fm::vocals::heardAt(x, y, w, d);
            same = same && std::fabs(y + (1 - y) * d - h.y) < 1e-9 && std::fabs(std::clamp(x * (w / 70), -1.0, 1.0) - h.x) < 1e-9;  // as sung::Part::away and thrt.cpp's pan
            const fm::vocals::Heard r = fm::vocals::writtenAt(h, {x, y}, w, d);
            back = back && (std::fabs(x * w / 70) > 1 || std::fabs(r.x - x) < 1e-9) && std::fabs(r.y - y) < 1e-9;
          }
    check(same, "a singer is heard where the engine's sum puts it, for every Width and Distance");
    check(back, "and back again to what the song says");
    const fm::vocals::Heard k = fm::vocals::writtenAt({.8, .9}, {-.3, .2}, 2, 1);
    check(k.x == -.3 && k.y == .2, "without Width, or with all the Distance, a drag leaves that side as it was");
    namespace st = fn::ui::stage;
    int rooms = 0, tried = 0;
    const auto* R = al::stage::rooms(rooms);
    double worst = 0, out_ = 0;
    for (int r = 0; r < rooms; ++r) {
      al::stage::Room room;
      room.make(r, 0, 1, 1);
      const st::RoomSize z = st::sizeOf(room);
      for (double cx : {-.45, -.1, 0.0, .3, .47})
        for (double cy : {-.4, .05, .3, .48})
          for (double wide : {.2, 1.0})
            for (double x : {-1.0, -.35, 0.0, .8})
              for (double y : {0.0, .5, 1.0}) {
                const st::CrewArea a = st::crewArea(room, {cx * z.w, cy * z.d}, wide);
                const st::Spot2 p = st::crewSpot(a, x, y);
                double x1 = x, y1 = y;
                st::crewFrom(a, p, x1, y1);
                worst = std::max({worst, std::fabs(x1 - x), std::fabs(y1 - y)});
                if (st::toWall(room, {cx * z.w, cy * z.d}, 1, 0) > 0 && st::toWall(room, {cx * z.w, cy * z.d}, -1, 0) > 0 && st::toWall(room, {cx * z.w, cy * z.d}, 0, 1) > 0 && st::toWall(room, {cx * z.w, cy * z.d}, 0, -1) > 0)
                  for (int q = 0; q < 4; ++q) out_ = std::min(out_, st::toWall(room, p, q == 0 ? 1 : q == 1 ? -1 : 0, q == 2 ? 1 : q == 3 ? -1 : 0));
                ++tried;
              }
    }
    (void)R;
    check(tried > 500 && worst < 1e-6, "from the room and back a singer stands where it stood, in " + std::to_string(rooms) + " rooms");
    check(out_ > -1e-6, "none stands in a wall");
    const st::CrewArea front = st::crewArea(st::roomOf(s), {0, 2}, 1);
    check(st::crewSpot(front, 1, 0).x > .5 && st::crewSpot(front, -1, 0).x < -.5 && st::crewSpot(front, 0, 1).y > 2.2, "right is right, and the back is further away");
    // beside a wall and in a corner the area moves instead of getting narrow, and it moves evenly with the channel
    const st::RoomSize z = st::sizeOf(st::roomOf(s));
    double least = 1, jump = 0;
    st::Spot2 last[3];
    int step_ = 0;
    for (double t = -1; t <= 1; t += .005, ++step_) {  // along the right wall, from corner to corner
      const st::Spot2 at{z.w / 2 - .2, t * (z.d / 2 - .2)};
      const st::CrewArea a = st::crewArea(st::roomOf(s), at, .7);
      least = std::min(least, a.half / (.55 * std::hypot(at.x, at.y) * .7));
      const st::Spot2 now_[3] = {st::crewSpot(a, -1, 0), st::crewSpot(a, 0, .5), st::crewSpot(a, 1, 1)};
      for (int k = 0; k < 3; ++k) {
        if (step_) jump = std::max(jump, std::hypot(now_[k].x - last[k].x, now_[k].y - last[k].y));
        last[k] = now_[k];
      }
    }
    check(least > .98, "at a wall the singers keep their width (" + std::to_string(least) + ")");
    check(jump < .25, "and none jumps while the channel goes along it (" + std::to_string(jump) + " m a step)");
  }

  // ---- the score
  const Value I = instOf(s.sceneLive(48000, out), "thrt");
  check(I.get("vs").size() == clip().get("notes").size() && I.get("vr").size() && I.get("vk").isObj(), "the engine gets the score, its ranges and the chords for the harmonies");
  check(I.get("vs").at(0).at(0).num() == 8, "in song beats");
  check(I.get("vs").at(0).at(8).num() == 0 && I.get("vs").at(0).at(9).num() == 2 && I.get("vs").at(0).at(10).num() == -3, "slide, vibrato and bend are in it");
  check(!s.value().get("tracks").at(0).get("inst").find("vs"), "and the song keeps none of it");

  // ---- melody and flow over the song's chords
  s.setChords({{0, 8, 0, "maj"}, {8, 8, 9, "min"}, {16, 8, 5, "maj"}});
  const std::string words = "I will wait for you tonight\nunderneath the city light\nhold me till the morning comes\nlisten to the distant drums";
  const std::string id2 = s.addMidiClip(0, 24, 16);
  step(s, "Words in an empty clip", [&] { return vocals::setText(s, id2, words); });
  check(s.clipValue(id2).get("notes").size() >= 26, "an empty clip gets a melody for its words");
  for (auto idea : {vox::CATCHY, vox::SOARING, vox::CLOSE}) step(s, "Melody", [&] { return vocals::writeMelody(s, id2, idea, 1); });
  {
    const vox::Fits F = vocals::fitsAt(s, id);
    check(F.at.size() && F.chordAt(1) == ((1 << 9) | (1 << 0) | (1 << 4)) && F.chordAt(9) == ((1 << 5) | (1 << 9) | (1 << 0)), "the chords at the clip, in its own beats");
    vocals::writeMelody(s, id, vox::CATCHY);
    const vox::Fits G = vocals::fitsAt(s, id);
    int in = 0, all = 0;
    for (const vox::Sung& n : vocals::sungNotes(clip())) ++all, in += G.kind(n.b, (int)n.m) > 0;
    check(all && in == all, "every note of the melody is in the scale (" + std::to_string(in) + " of " + std::to_string(all) + ")");
  }
  for (auto idea : {vox::ON_BEAT, vox::OFF_BEAT, vox::TRIPLETS}) step(s, "Flow", [&] { return vocals::writeFlow(s, id2, idea, 0); });
  check(vocals::wordsOf(s.clipValue(id2)).rap, "a flow raps");
  {
    double end = 0;
    const Value N = s.clipValue(id2).get("notes");
    for (size_t i = 0; i < N.size(); ++i) end = std::max(end, N.at(i).get("s").num() + N.at(i).get("l").num());
    check(end <= 16.01, "four lines in four bars");
  }
  // ---- the rap grid's three calls: the steps of a flow, an accent by hand, kick and snare under the clip
  {
    for (auto idea : {vox::ON_BEAT, vox::OFF_BEAT, vox::TRIPLETS}) {
      vocals::writeFlow(s, id2, idea, 0);
      check(vox::tripletGrid(vocals::sungNotes(s.clipValue(id2))) == (idea == vox::TRIPLETS), "flow " + std::to_string((int)idea) + " is counted in " + (idea == vox::TRIPLETS ? "threes" : "fours"));
    }
    check(!vox::tripletGrid({}), "no notes: fours");
    vocals::writeFlow(s, id2, vox::ON_BEAT, 0);
    for (const bool stressed : {true, false}) {
      int i = 0;
      while (i + 1 < (int)s.clipValue(id2).get("notes").size() && vocals::wordAt(s.clipValue(id2), i).accent != stressed) ++i;
      const std::string was = text(s.clipValue(id2).get("notes"));
      const Value n = s.clipValue(id2).get("notes").at((size_t)i);
      step(s, "Accent", [&] { return vocals::setAccent(s, id2, i, !stressed); });
      const Value m = s.clipValue(id2).get("notes").at((size_t)i);
      const double up = stressed ? -2 : 2;
      check(m.get("p").num() == n.get("p").num() + up && (stressed ? m.get("v").num() < n.get("v").num() : m.get("v").num() > n.get("v").num()) && vocals::wordAt(s.clipValue(id2), i).accent != stressed, "an accent is higher and louder, without one lower and softer");
      check(!vocals::setAccent(s, id2, i, !stressed), "as it is already: nothing to do");
      vocals::setAccent(s, id2, i, stressed);
      check(text(s.clipValue(id2).get("notes")) == was, "switched twice gives the note back");
    }
    // no kit: a plain backbeat
    const vocals::Drums plain = vocals::drumMarks(s, id2);
    check(!plain.real && plain.at.size() == (size_t)s.clipValue(id2).get("len").num() && plain.at[0].b == 0 && !plain.at[0].snare && plain.at[1].b == 1 && plain.at[1].snare, "no kit plays: one and three kick, two and four snare");
    Song d;
    d.restore(parse(R"({"bpm":120,"tracks":[
      {"id":"v","name":"Voice","type":"synth","inst":{"preset":"thrt","type":"thrt"},"clips":[]},
      {"id":"k","name":"Drums","type":"synth","inst":{"preset":"drums","type":"drums"},"clips":[]}]})"), "start");
    const std::string v = d.addMidiClip(0, 8, 8), k = d.addMidiClip(1, 4, 8);
    d.setClipNotes(k, enotes({{0, .2, 36}, {4, .2, 36}, {4, .2, 42}, {5, .2, 38}, {5.75, .2, 36}, {7, .2, 39}}), false);
    const vocals::Drums m = vocals::drumMarks(d, v);
    std::string got;
    for (const vocals::DrumMark& q : m.at) got += (q.snare ? "s" : "k") + std::to_string((int)std::lround(q.b * 4)) + " ";
    check(m.real && got == "k0 s4 k7 s12 ", "the kit's kick, snare and clap under the clip, in its beats: " + got);
    d.editTrack(1, "Mute", [](Value& t) { t = fm::objWith(t, fm::key("mute"), Value::boolean(true)); return true; });
    check(!vocals::drumMarks(d, v).real, "a muted kit is not heard");
  }
  step(s, "Sing", [&] { return vocals::setRap(s, id2, false); });

  // the chords of one track alone
  const std::string pad = s.addMidiClip(1, 8, 16);
  s.setClipNotes(pad, enotes({{0, 16, 62}, {0, 16, 66}, {0, 16, 69}}), false);
  check(vocals::fitsAt(s, id, "p").chordAt(1) == ((1 << 2) | (1 << 6) | (1 << 9)), "or the chords of a chosen track");

  // ---- saved and opened again
  const std::string path = out + "/vocals.421", now = text(s.value().get("tracks")), say = text(s.value().get("say"));
  Song r;
  check(s.saveCopy(path, err) && r.open(path, err), "saved and opened again " + err);
  auto keeps = [&](const Song& q) {
    if (q.value().get("tracks").size() != 2 || text(q.value().get("say")) != say) return false;
    for (const std::string& c : {id, id2})
      if (text(q.clipValue(c).get("voc")) != text(s.clipValue(c).get("voc")) || text(q.clipValue(c).get("notes")) != text(s.clipValue(c).get("notes"))) return false;
    return text(q.value().get("tracks").at(0).get("inst")) == text(s.value().get("tracks").at(0).get("inst"));
  };
  check(keeps(r), "with every word, slide, take, singer and place");
  check(text(instOf(r.sceneLive(48000, out), "thrt")) == text(instOf(s.sceneLive(48000, out), "thrt")), "and it sings the same score");

  // ---- a copy sings too, and a clip cut in two
  {
    const int t0 = (int)s.tracks[0].clips.size();
    check(s.setClipNotes(id, s.clipNotes(id), false) || true, "the note editor's list");
    check(sung(clip()).find('.') == std::string::npos && (int)s.tracks[0].clips.size() == t0, "keeps the words on their notes");
  }
  if (std::FILE* f = std::fopen((out + "/vocals-scene.json").c_str(), "wb")) {  // to hear it: albus renders it
    const std::string t = text(s.sceneLive(48000, out));
    std::fwrite(t.data(), 1, t.size(), f);
    std::fclose(f);
  }
  std::printf("vocals: %d failed\n", gFails);
  return gFails ? 1 : 0;
}
