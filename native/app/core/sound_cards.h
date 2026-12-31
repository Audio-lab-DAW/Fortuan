// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: several sound cards at once (Ilja, 27 Dec 2026: "have a framework that you can sync them up, and have multiple
// speakers with multiple sound cards", "a little bit more hidden, because it's an advanced feature"): Settings > Audio >
// "Several sound cards…"; docs/native-ui/several-sound-cards.md. The output of Settings > Audio leads, the cards switched on here
// play along; the engine keeps them in step (engine/mix/np_cards.h). Kept in sound-cards.json in the settings folder.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace fn {
class AppCore;
namespace frame { struct Json; }

class SoundCards {
 public:
  explicit SoundCards(AppCore& app);
  std::function<void()> onChanged;      // anything the window shows
  struct Card { std::string uid, name; bool on = false; double ms = 0; };       // ms: plays this much later
  struct State { std::string uid, state, error; double ppm = 0; int gaps = 0; };  // state: waiting, finding, in step, off
  static constexpr int kMost = 4;       // beside the leader

  std::vector<Card> cards() const;      // every output of this computer, the leader first
  std::string leader() const;
  const State* state(const std::string& uid) const;
  int along() const;                    // how many are switched on beside the leader
  void setOn(const std::string& uid, bool on);
  void setMs(const std::string& uid, double ms);
  void lead(const std::string& uid);
  double later() const { return fLater; }  // how much later everything sounds, so that no card is late, ms

  void lineUp();                        // a chirp from each card in turn, a microphone hears when each arrives
  void stopLineUp();
  bool lining() const { return fLining; }
  double lineSeconds() const { return fSeconds; }
  const std::string& note() const { return fNote; }

  void ask();                           // each card's state (the window, twice a second)
  void apply();                         // to the engine, if the list, the leader or the computer's cards changed
  void event(const frame::Json& j);     // {"ev":"cardline"}

 private:
  Card& kept(const std::string& uid);
  void take(const std::string& answer);
  void save() const;
  void changed() { apply(); if (onChanged) onChanged(); }
  AppCore& fA;
  std::vector<Card> fKept;
  std::vector<State> fStates;
  std::vector<std::string> fLined;      // the cards of the line-up that runs, the leader first
  std::string fKey, fNote;
  double fLater = 0, fSeconds = 0;
  bool fLining = false, fAny = false;
};

void openCardsWindow(AppCore& app);     // open = it closes
}  // namespace fn
