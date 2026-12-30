// Fortuan Native: a song played from the Push 1's pads (docs/native-ui/controllers.md, "Play a song"). Shift + User opens and leaves it.
// Play starts and stops the loop, Record switches between learning (you play along) and playing, Delete forgets, the arrows choose
// the song, the strip and the first dial share the speed between you and the song. A hit goes to the sound on the MIDI thread
// (ctl/direct.h); here it is only shown.
#include <algorithm>
#include <cmath>

#include "ctl/push1.h"
#include "ctl/push_song_light.h"
#include "ctl/song_pads.h"

namespace fn::ctl {
using namespace p1;

bool Push1::songOn() const { return fHub.songPads().on(); }

void Push1::showSong(bool on) {
  SongPads& s = fHub.songPads();
  if (on == s.on()) return;
  if (on) {
    releasePads();
    closeBrowser();
    closeView();
    endMotion();
    fArp.setOn(false, fHub.now());
    fHitT.fill(-100);
  }
  s.show(on);
  paint();
  fHub.rewake();
}

void Push1::songPad(int i, bool on, int vel) {
  if (!on || !fHub.songPads().ready()) return;
  if (!midiSounded()) fHub.songPads().deck().hit(i, vel / 127.f, midiNowNs());  // the Push window's pads
}

void Push1::songButton(int cc, bool down) {
  if (!down) return;
  SongPads& s = fHub.songPads();
  switch (cc) {
    case User: showSong(false); break;
    case Left: case Right: if (s.songs().size() > 1) s.choose(s.at() + (cc == Right ? 1 : -1)); break;
    case Play:
      if (!s.ready()) break;
      if (!s.deck().playing() && fM.playing()) fM.stop();
      s.deck().play(!s.deck().playing());
      break;
    case Rec: if (s.ready() && (!s.deck().learning() || !s.deck().learned().links.empty())) s.deck().learn(!s.deck().learning()); break;
    case Delete: if (s.ready()) { s.deck().forget(); s.relearn(); } break;
    default: break;
  }
}

void Push1::wantSongPads(Want& w) {
  SongPads& s = fHub.songPads();
  const auto& loop = s.deck().loop();
  for (int i = 0; i < 64; i++) {
    const auto p = s.pad(i, fHub.now() - fHitT[(size_t)i]);
    const PadLight l = songLight(p, songColour(loop && p.stem >= 0 ? loop->stemNames[(size_t)p.stem] : "", p.stem), fLv);
    lit(w, i, l.rgb, l.step);
  }
  wantButtons(w);
  for (int cc = 0; cc < 128; cc++) if (w.btn[cc] != 255) w.btn[cc] = kOff;
  w.glow.clear();
  const bool ready = s.ready();
  w.btn[User] = kFull;
  if (ready) w.btn[Play] = kFull;
  if (ready) w.btn[Rec] = s.deck().learning() ? kFull : kDim;
  if (ready && s.deck().hits()) w.btn[Delete] = kFull;
  if (s.songs().size() > 1) w.btn[Left] = w.btn[Right] = kFull;

  std::vector<std::string> names, values;
  for (int i = 0; i < SongPads::DIALS; i++) { names.push_back(SongPads::dialName(i)); values.push_back(s.dialText(i)); }
  auto& L = w.line;
  if (!ready) {
    L = {cells4({"Play a song", s.loading() ? "Reading" : "", "", ""}), "", s.loading() ? "" : "  " + (s.error().empty() ? "No song yet" : s.error()), "  User: back"};
  } else {
    auto& d = s.deck();
    const int bars = std::max(1, (int)std::lround(loop->song.len / 4)), bar = (int)std::floor(d.beat() / 4) % bars + 1;
    L[0] = cells4({loop->name, d.learning() ? "Learning" : "You play", d.playing() ? std::to_string((int)std::lround(d.bpm())) + " bpm" : std::to_string((int)std::lround(loop->song.bpm)) + " bpm",
                   d.playing() ? "Bar " + std::to_string(bar) + " of " + std::to_string(bars) : "Stopped"});
    L[1] = cells8(names);
    L[2] = cells8(values);
    const auto n = std::to_string(d.learned().links.size());
    L[3] = !d.playing() ? (d.learning() ? "  Play, then play along on any pads" : "  Play, then play your pads. Record: learn more")
           : !d.learning() ? "  Play your pads, then others. Record: learn more. Delete: forget"
           : d.learned().links.empty() ? "  Play along on any pads" : "  " + n + (n == "1" ? " pad" : " pads") + " known. Record: now you play the song";
  }
  for (auto& l : L) { l.resize(68, ' '); for (auto& c : l) if ((unsigned char)c > 127) c = '?'; }
}

}  // namespace fn::ctl
