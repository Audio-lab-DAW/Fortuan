// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Sound seal (docs/sound-seal.md). After a save it renders the song once in the background, while nothing
// plays, and keeps the fingerprint of every device in the song's file. A song that was sealed on another computer or by another
// version is rendered once after it is opened, and Fortuan says whether it sounds the same, or which device differs.
// Settings > Project, "Sound seal"; "Check sound" does it at once.
#pragma once
#include <map>
#include <memory>
#include <string>

#include "../../dsp/al_seal.h"
#include "core/ui/view.h"

namespace fn {
class AppCore;
namespace song { class Song; }
}

namespace fn::rest {

struct SealWord {                    // two seals of one song, in words
  enum Kind { Exact, Close, Plugin, Other, Unlike };  // the same bits; differs by nothing one can hear; only plug-ins differ; a device differs; not comparable
  Kind kind = Unlike;
  std::string text;
};
SealWord sealWord(const al::seal::Seal& was, const al::seal::Seal& is, const song::Song& s);

class Sealer : public ui::View {     // a hidden view of the window's root, as Standby: a clock only while there is something to do
 public:
  static inline double quietSec = 20, openSec = 3;
  static inline std::string asVersion, asComputer;  // tests: another version, another computer
  explicit Sealer(AppCore& app);
  ~Sealer() override { *fAlive = false; }
  void look();                       // saved, opened, stopped, edited, selected
  void check();                      // asked for
  int made() const { return fMade; }
  int checked() const { return fChecked; }
  const std::string& said() const { return fSaid; }  // what the last comparison found
  bool busy() const { return fRunning; }
  void timeUp();  // AppCore::timeUp

 private:
  enum Want { Nothing, Make, Compare };
  Want want(song::Song& s);
  void render(song::Song& s, Want w, bool asked);
  void done(const std::string& bytes, Want w, bool asked, uint64_t mark, const std::string& path, const std::string& sig);
  bool known(const std::string& key) const;
  void remember(const std::string& key);
  void readNotes();
  std::string version() const;
  std::string computer() const;
  AppCore& fApp;
  std::shared_ptr<bool> fAlive = std::make_shared<bool>(true);
  std::string fSign;                 // this computer: a random number made once, never its name
  std::map<std::string, bool> fNotes;  // seals that were compared here already, by this version
  bool fRead = false, fRunning = false;
  std::string fSig, fBytes;          // the last seal made here, and of what: an edit that was undone needs no new one
  std::string fNo;                   // what could not be rendered: not tried again
  std::string fSaid;
  void waitFor(double seconds);
  void next();
  double fQuietAt = 0, fDue = -1;  // steady clock
  int fMade = 0, fChecked = 0;
};

}  // namespace fn::rest
