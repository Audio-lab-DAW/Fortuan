// Fortuan Native: a song played from the pads (the Push live performer, native/perform). It holds the deck that sounds beside the
// song, and the loops in "Push songs" in the settings folder: a folder each, with song.json, variations.json and their WAV files (32-bit
// float), as the song's own audio cut into parts. They are private files of whoever made them; the app brings none.
#pragma once
#include <array>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <vector>

#include "perform/deck.h"

namespace fn::ctl {

// null and `err` when it can't be used
std::shared_ptr<const perform::Loop> readPadSong(const std::string& folder, std::string& err);

inline constexpr const char* kSongPadsName = "Shapeshift";  // working name (Ilja, 30 Dec 2026), may change: written here only

class SongPads {
 public:
  explicit SongPads(std::string dir) : fDir(std::move(dir)) {}
  std::function<void(std::shared_ptr<perform::Deck>)> sounds;  // to the engine, once
  std::function<void()> routed;                                // the pads mean something else now

  bool on() const { return fOn; }
  void show(bool on);                 // on: the pads are the song's; off: it stops
  std::vector<std::string> songs() const;
  int at() const { return fAt; }
  void choose(int i);                 // reads it, on a thread of its own
  void open(const std::string& folder);
  bool loading() const { return fRead.valid(); }
  const std::string& error() const { return fErr; }
  const std::string& dir() const { return fDir; }
  void relearn() { learned(); }       // after forget()
  bool tick();                        // app's thread, now and then; true: something to show
  bool ready() const { return fDeck->loop() != nullptr; }
  perform::Deck& deck() { return *fDeck; }
  const std::shared_ptr<perform::Deck>& shared() const { return fDeck; }

  // the four dials
  static constexpr int DIALS = 4;
  static const char* dialName(int i);
  std::string dialText(int i) const;
  void turn(int i, int clicks);
  void follow(float f);
  float follow() const { return fFollow; }

  // what a pad is, for its light. Meaning only: the look is made in push_song_light.h
  enum class Says : uint8_t { Empty, Heard, Learning, Linked, Next, Now, Variation, OffSong };
  struct Pad { Says says = Says::Empty; float level = 0; int stem = -1; };  // Next: level .5 a beat before, 1 half a beat before
  Pad pad(int i, double sinceHit) const;

 private:
  void learned();
  std::string fDir, fErr;
  std::shared_ptr<perform::Deck> fDeck = std::make_shared<perform::Deck>();
  std::future<std::pair<std::shared_ptr<const perform::Loop>, std::string>> fRead;
  bool fOn = false, fTold = false;
  int fAt = 0;
  float fFollow = 1, fReach = .5f;
  bool fBand = true, fRescue = false;  // Ilja, 30 Dec 2026: a part you leave stays silent
  int fClicks = 0;
  struct Known { int stem = -1; float sure = 0; bool linked = false; int ring = 0; std::vector<double> at; };
  std::array<Known, 64> fKnown;
  std::array<perform::Deck::Heard, 64> fSaid;
};

}  // namespace fn::ctl
