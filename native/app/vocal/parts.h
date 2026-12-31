// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the parts of the Vocal window (window.h). They draw what `Model` holds and say what the hand did through their
// callbacks; only the window (window.cpp) writes the song.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/safe_text.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "song/vocals.h"

namespace fn::vocal {

namespace vox = al::vox;
using song::vocals::Singer;

// what the parts show: read again after every change of the song
enum : uint8_t { kHeard = 0, kFirst, kRenewing, kNotSung, kNoVoice };  // kFirst: silent until it is sung; kRenewing: its last version is heard; kNoVoice: the network is not here
struct Model {
  std::string clip;                // "" = no clip yet
  bool rap = false;
  std::string text;                // the words as they are typed (not yet in the song while typing)
  std::vector<vox::Sung> notes;    // of the clip, in clip beats; `from` = place in its own list
  double len = 16, bar = 4;
  vox::Fits fits;
  const vox::Person* who = &vox::people()[0];
  std::string person;              // the picked one, "" = none
  bool robot = false;              // the Robot effect sings, not a singer
  std::vector<uint8_t> sung;       // per note: kHeard, or why the real singer's line of it is not heard as it stands
  struct At { double b; int cents; bool operator==(const At&) const = default; };
  std::vector<At> pitch;           // what the real singer sang, every 20 ms, in clip beats and MIDI cents; 0 = no pitch there. Lines not sung yet have none
  std::vector<uint8_t> byHand;     // per note: its pitch was changed by hand; As sung takes that away
  int sel = -1;                    // the picked note (place in `notes`)
  double beat = -1;                // clip beat heard now, -1 = not playing
  std::vector<vox::Sung> ghost;    // an idea under the pointer
  std::vector<Singer> crew;
  double width = 70, back = 0;     // its Width (percent) and Distance (0..1), as heard now
  std::vector<int> takes;
  vox::Said said;
  song::vocals::Drums drums;       // rap: kick and snare under the clip
};
// the colour of rhyme group `group` (words and the rap grid)
SkColor rhymeTint(int group);
// the whole word the note at `i` belongs to
std::string wordOf(const Model& m, int i);
// the note that sounds at this beat, -1 = none
int noteAt(const Model& m, double beat);

// ---- small drawing helpers
inline SkPaint fill(SkColor c) {
  SkPaint p;
  p.setAntiAlias(true);
  p.setColor(c);
  return p;
}
inline SkPaint stroke(SkColor c, float w) {
  SkPaint p = fill(c);
  p.setStyle(SkPaint::kStroke_Style);
  p.setStrokeWidth(w);
  return p;
}
// text with its left edge (align 0), middle (1) or right edge (2) at x, the baseline at y
void say(SkCanvas* c, const ui::Ctx& x, const std::string& s, float left, float base, float size, SkColor color, int weight = 400, int align = 0);
float saidWidth(const ui::Ctx& x, const std::string& s, float size, int weight = 400);

// the field a word is typed into, over its note: Enter or a click beside it keeps, Escape leaves
class WordField : public ui::TextField {
 public:
  WordField(const std::string& text) : TextField(text, "Word", 126) {}
  std::function<void(bool keep)> done;
  bool key(const KeyEvent& e) override;
  void focusChanged() override;
  bool had = false;
};

// ---- step 1: the six singers as cards with faces, and after them, set apart, the Robot effect
class Faces : public ui::View {
 public:
  explicit Faces(const Model& m) : M(m) {}
  std::function<void(const std::string& id)> onPick;
  std::function<void()> onRobot;
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool key(const KeyEvent& e) override;
  bool canFocus() const override { return true; }
  SkRect card(int i) const;
  std::string describe() const override { return "Singers to pick"; }
  Cursor cursorAt(SkPoint p, uint32_t) const override;

 private:
  int at(SkPoint p) const;
  const Model& M;
};

// ---- step 2: the words as they are sung, syllable by syllable; rhymes share a colour; a take per line
class Chips : public ui::View {
 public:
  explicit Chips(const Model& m) : M(m) { clips = true; scrolls = 2; }
  std::function<void(int line)> onTake;
  std::function<void(int line, int word, const std::string& to)> onSwap;
  void changed();  // the words or the takes are others
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool scroll(const ScrollEvent& e, SkPoint p) override;
  std::string describe() const override { return "Words as sung"; }
  // for tests: where a word, a take button or a rhyme stands (empty = not in sight)
  SkRect wordRect(int line, int word) const;
  SkRect takeRect(int line) const;
  SkRect rhymeRect(int i) const;
  const std::vector<std::string>& rhymes() const { return fRhymes; }

 private:
  struct Hit {
    SkRect r;
    int line = -1, word = -1, rhyme = -1;
    bool take = false;
  };
  void lay(const ui::Ctx& x);
  const Model& M;
  std::vector<vox::Line> fLines;
  std::vector<std::vector<int>> fGroups;
  std::vector<Hit> fHits;
  std::vector<std::string> fRhymes;
  int fSelLine = -1, fSelWord = -1;
  float fScroll = 0, fTall = 0;
  bool fLaid = false;
  std::string fLit;
};

// ---- step 3: the melody: notes, their words, the pitch as it was sung (for a line that is not sung yet, faintly, how it is meant)
class Roll : public ui::View {
 public:
  explicit Roll(Model& m) : M(m) { clips = true; scrolls = 7; }
  std::function<void(int note)> onSelect;
  std::function<void(double at, double len, int pitch)> onAdd;
  std::function<void(int note, double at, double len, int pitch)> onMove;  // live until onDone
  std::function<void(int note, bool vibrato, double v)> onShape;            // live until onDone
  // a stroke over a note (live until onDone): what was sung there before it, and the stroke; 0..1 of the note, semitones from it
  std::function<void(int note, const song::vocals::Path& sung, const song::vocals::Path& stroke)> onDraw;
  bool draws = false;                                                       // the hand draws the pitch, and moves no notes
  std::function<void()> onDone, onDelete;
  std::function<void(int note, const std::string& word)> onWord;
  void changed();
  void beatMoved(double was);  // the playhead went on: repaints only what lights up
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  void paintOverlay(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool key(const KeyEvent& e) override;
  bool scroll(const ScrollEvent& e, SkPoint p) override;
  bool canFocus() const override { return true; }
  Cursor cursorAt(SkPoint p, uint32_t) const override;
  std::string describe() const override { return "Melody grid"; }
  double firstBeat() const { return fView; }
  void viewTo(double beat);                     // the first beat in sight
  SkRect noteRect(int i) const;                // empty = no such note
  SkPoint handleAt(int i, bool vibrato) const;  // the dot of a picked note; {-1, -1} = it has none
  SkPoint pointAt(double beat, double pitch) const;
  void editWord(int i);                         // the field over a note
  void endWord(bool keep);
  ui::TextField* wordField() const { return fField; }

 private:
  SkRect grid() const;
  void range();
  float xOf(double b) const;
  float yOf(double p) const;  // the middle of a pitch's row
  float row() const;
  int pitchAt(float y) const;
  double beatAt(float x) const;
  double span() const;    // beats in sight
  SkRect thumb() const;   // the bar at the foot, empty when all is in sight
  int hit(SkPoint p) const;
  int scalePitch(double beat, int pitch) const;
  void drawTo(SkPoint p);
  void paintPitch(SkCanvas* c, std::vector<SkRect>& joins, std::vector<SkRect>& pieces);
  Model& M;
  int fLo = 55, fHi = 77;
  double fView = 0;
  enum class G { None, Move, Size, Slide, Vib, Bar, Draw } fG = G::None;
  int fAt = -1;
  double fDownB = 0, fB0 = 0, fL0 = 0;
  int fP0 = 0;
  bool fMoved = false;
  std::vector<Model::At> fSung;                       // the pitch as the stroke found it
  std::vector<std::pair<double, double>> fStroke;     // clip beats, semitones, in order of time
  double fLast = 0;
  ui::TextField* fField = nullptr;
  int fFieldNote = -1;
};

// ---- step 3 of a rap: one bar a row, four in sight, the syllables as blocks; rhymes share a colour, an accent stands tall
class FlowGrid : public ui::View {
 public:
  static constexpr int kRows = 4;
  explicit FlowGrid(Model& m) : M(m) { clips = true; scrolls = 2; }
  std::function<void(int note)> onSelect, onAccent;  // onAccent: switched over
  std::function<void()> onAccentBack;                // the click before was the first of two
  std::function<void(int note, double at, double len, int pitch)> onMove;  // live until onDone
  std::function<void()> onDone, onDelete;
  std::function<void(int note, const std::string& word)> onWord;
  void changed();
  void beatMoved(double was);
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  void paintOverlay(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool key(const KeyEvent& e) override;
  bool scroll(const ScrollEvent& e, SkPoint p) override;
  bool canFocus() const override { return true; }
  Cursor cursorAt(SkPoint p, uint32_t) const override;
  std::string describe() const override { return "Flow grid"; }
  int steps() const;                    // of one bar
  int firstBar() const { return fFirst; }
  void showBar(int first);              // the first bar in sight
  SkRect blockRect(int i) const;        // empty = no such note in sight
  float stepWide() const;
  void editWord(int i);
  void endWord(bool keep);
  ui::TextField* wordField() const { return fField; }

 private:
  struct Hold {  // a note in the hand, as it was when pressed
    int note = -1;
    double b = 0, l = 0, prevL = 0;
  };
  int bars() const;
  int barOf(double beat) const;
  float xOf(double inBar) const;
  float rowTall() const;
  float rowTop(int bar) const;
  int hit(SkPoint p) const;
  Hold hold(int i) const;
  bool slide(const Hold& h, int by);    // `by` steps from where it was, between its neighbours
  Model& M;
  std::vector<float> fWide;             // of each syllable, measured once
  std::vector<int> fGroup;              // its rhyme group, -1 = none
  bool fLaid = false, fTriplet = false, fMoved = false, fEdited = false;
  Hold fHold;
  float fDownX = 0, fWheel = 0;
  int fFirst = 0, fTapped = -1;
  ui::TextField* fField = nullptr;
  int fFieldNote = -1;
};

// ---- beside its name: which mark is the kick and which the snare
class DrumKey : public ui::View {
 public:
  explicit DrumKey(const Model& m) : M(m) {}
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  std::string describe() const override { return "Kick and snare marks"; }

 private:
  const Model& M;
};
// the two marks: a kick is round, a snare square
void drumMark(SkCanvas* c, bool snare, float left, float middle, float size, SkColor color);

// ---- the melody ideas beside the grid
class Ideas : public ui::View {
 public:
  struct Idea {
    std::string name, about;
    std::vector<vox::Sung> notes;
    int on = 0, of = 0;  // main notes on the chord; of 0: not counted
    bool used = false;   // the melody is this one now
  };
  Ideas() = default;
  std::function<void(int i)> onPick, onHover;  // -1 = none under the pointer
  std::function<void()> onAgain;
  void set(std::vector<Idea> ideas, bool chords);
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void hoverChanged() override;
  Cursor cursorAt(SkPoint p, uint32_t) const override;
  std::string describe() const override { return "Melody ideas"; }
  SkRect card(int i) const;
  SkRect againRect() const;

 private:
  int at(SkPoint p) const;
  std::vector<Idea> fIdeas;
  bool fChords = true;
  int fHot = -1;
};

// ---- step 4: where the singers stand
class Stage : public ui::View {
 public:
  explicit Stage(const Model& m) : M(m) {}
  std::function<void(int id, double x, double y)> onMove;  // live until onDone; as the song says it
  std::function<void()> onDone;
  std::function<void(int id)> onRemove;
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool key(const KeyEvent& e) override;
  bool canFocus() const override { return true; }
  Cursor cursorAt(SkPoint p, uint32_t) const override;
  std::string describe() const override { return "Stage of singers"; }
  SkPoint place(const Singer& s) const;
  int picked() const { return fPick; }
  bool holding() const { return fDrag >= 0; }
  void redraw(const Singer& s);  // where this one stands, and the names that make room for it
  void hoverChanged() override;
  // each singer's name and where it is written: clear of every singer and every other name, empty = no room (the pointer on it shows it)
  struct Name { std::string text; SkRect r = SkRect::MakeEmpty(); };
  std::vector<Name> names(const ui::Ctx& x) const;

 private:
  int at(SkPoint p) const;
  const Model& M;
  void rename();                 // the names again, drawn where one went
  std::vector<Name> fNames;      // as drawn
  int fPick = -1, fDrag = -1, fHot = -1;
};

}  // namespace fn::vocal
