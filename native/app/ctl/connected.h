// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: everything connected that can be played or used as a control, in one list (Ilja, 30 Dec 2026): MIDI
// controllers, macro devices, the computer's keyboard, trackpad and mice, gaming keypads and game controllers. Nothing to set
// up: each works as soon as it is seen, and a list beside it holds the other ready layouts (none for the Push: it has ours).
// It stands in the Controllers window and under the audio devices of the setup. docs/native-ui/controllers.md
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/ui/widgets.h"
#include "ctl/templates.h"
#include "decks/decks.h"

namespace fn { class AppCore; }

namespace fn::ctl {

// ---- the ready layouts (pure, tested on their own)
struct Ready { const char *id, *name, *info; };
// of a keyboard with knobs and pads whose template is `t`: only those that change something on it
std::vector<Ready> keyboardLayouts(const Template& t);
Template laidOut(const Template& t, const std::string& id);  // the same messages, moved to what the layout says
// of a macro device: its starter set, and the same keys with another page in front
std::vector<Ready> deckLayouts(const decks::Model& m);
decks::Layout deckLayout(const decks::Model& m, const std::string& id);

bool isKeypad(const MouseDevice& d);   // a gaming keypad: it types keys, like a keyboard
bool isTrackpad(const MouseDevice& d);

class Connected : public ui::View {
 public:
  // grown: its height changed (a card around it may have to follow)
  explicit Connected(AppCore& app, std::function<void()> grown = {});
  ~Connected() override;
  std::string describe() const override { return "Connected controllers"; }
  void wake(double now) override;
  void changed();  // built again on the next frame
  std::vector<std::string> names() const { return fNames; }  // what is listed, top to bottom (tests)
  // picks a ready layout of a device by the names shown (tests and the menus); false = no such thing
  bool choose(const std::string& device, const std::string& layout);

 private:
  struct Pick { std::string name; bool on = false; std::function<void()> run; };
  struct Row {
    std::string name, info, button;  // button: what the list's button says, "" = no list
    std::vector<Pick> picks;
    std::function<bool()> used;      // its switch, where it has one
    std::function<void(bool)> use;
    bool live = true;
    std::string soon;                // planned for this device, not built yet
  };
  std::vector<Row> midiRows();
  std::vector<Row> deckRows();
  std::vector<Row> otherRows();
  std::string signature(const std::vector<Row>& a, const std::vector<Row>& b) const;
  void build();
  void addRow(const Row& r);
  void useKeyboardLayout(const std::string& device, const std::string& templateId, const std::string& layout);
  void useDeckLayout(const decks::Model& m, const std::string& layout);
  void playKeys(int mode);  // the computer's keys: -1 shortcuts, else the keyboard piano's mode
  AppCore& fApp;
  std::function<void()> fGrown;
  std::shared_ptr<bool> fHere = std::make_shared<bool>(true);
  std::vector<MouseDevice> fMice, fKeyboards, fPads;
  bool fAsked = false, fStale = false;
  std::string fSig;
  std::vector<std::string> fNames;
  std::map<std::string, std::vector<Pick>> fPicks;
  std::map<std::string, ui::View*> fDots;
  std::map<std::string, double> fHeard;
};

}  // namespace fn::ctl
