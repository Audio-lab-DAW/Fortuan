// Fortuan Native: room correction in the normal version (Ilja, 27 Dec 2026: "connect a microphone and start doing room correction
// for the location that you're in or a venue"; docs/native-ui/room-correction.md). A place is what was heard at one to five spots
// and what is made of it: up to ten bells behind the master, on the output it was measured with and only there. The engine plays
// and hears the sweep (engine/mix/np_room.h), dsp/al_roomfit.h works out the bells, core/room_window.cpp shows it.
// Never in an export, a recording or the song's file; places are kept in rooms.json in the settings folder.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "../dsp/al_roomfit.h"

namespace fn {
class AppCore;
namespace frame { struct Json; }

struct RoomPlace {
  std::string name, output;               // the output's name
  std::vector<al::room::Spot> spots;
  int target = 1;                         // 0 even, 1 warm, 2 more bass
  double amount = 1;                      // 0..1
  al::room::Fit fit;                      // made of the above, never kept
};

class RoomFix {
 public:
  explicit RoomFix(AppCore& app);
  std::function<void()> onChanged;        // anything the window shows
  static constexpr int kMostSpots = 5;

  const std::vector<RoomPlace>& places() const { return fPlaces; }
  int now() const { return fNow; }        // -1 = none
  const RoomPlace* place() const { return fNow >= 0 ? &fPlaces[(size_t)fNow] : nullptr; }
  void pick(int i);
  void rename(const std::string& name);
  void remove();
  void setTarget(int t);
  void setAmount(double a, bool keep = true);
  bool on() const;
  void setOn(bool on);
  bool heard() const { return !fSent.empty() && fSent != kNone; }  // it changes the sound now
  std::string why() const;                // on, and yet not heard: the reason in a few words; else ""

  // ---- measuring: begin(), then one sweep() a spot, then finish()
  void begin();                           // a new place; the one in use stays until finish()
  void sweep();
  void stop();                            // the sweep that runs
  bool finish();                          // false = no spot was heard
  bool sweeping() const { return fSweeping; }
  int spots() const { return (int)fNew.size(); }
  const std::string& trouble() const { return fTrouble; }  // why the last sweep did not count
  double level = -20;                     // dB, how loud the sweep is

  void apply(bool again = false);         // to the engine, if it differs from what that has
  void event(const frame::Json& j);       // {"ev":"roomsweep"}

 private:
  static constexpr const char* kNone = "none";
  void refit(RoomPlace& p) const;
  void changed();
  void load();
  void save() const;
  AppCore& fA;
  std::vector<RoomPlace> fPlaces;
  int fNow = -1;
  std::vector<al::room::Spot> fNew;
  std::string fNewOut, fTrouble, fSent;
  bool fSweeping = false;
};

void openRoomWindow(AppCore& app);        // open = it closes
}  // namespace fn
