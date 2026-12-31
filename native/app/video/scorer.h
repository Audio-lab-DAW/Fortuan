// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: music and sound to picture (docs/native-ui/video.md). The Scorer owns the open film and everything that is
// done with it; the film strip over the tracks (film_row.h), the picture (picture.h) and the six steps (steps.h) only show it.
// The song keeps it all in S.video (score.h). Nothing runs on a timer: the playhead and the film's own threads say when.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "value.h"
#include "video/film.h"
#include "video/fit.h"
#include "video/score.h"

namespace fn { class AppCore; }
namespace fn::ui { struct MenuItem; }

namespace fn::video {

class FilmRow;
class FilmHead;
class Picture;
class Steps;

enum class Step { Film, Moments, Tempo, Sounds, Level, Export };
constexpr int kSteps = 6;
enum class StepState { Todo, Done, Asks };  // Asks: something in it waits (a must off the beat, sounds still open)

class Scorer {
 public:
  explicit Scorer(AppCore& app);
  ~Scorer();

  Score sc;                                   // as the song has it, or as the hand moves it now
  Film* film() const { return fFilm.get(); }  // null: none, or its file is gone
  bool missing() const { return sc.on && !fFilm; }
  double now() const { return fNow; }         // the film's second at the playhead, may lie outside of it

  // ---- the film
  void choose();                              // asks for a file
  void practice();                            // the short film that comes with the app, for the tutorial and for a try
  static bool practiceFilm(const std::string& path);  // it is that one
  void open(const std::string& path);
  void close();                               // the song forgets it
  void addSound();                            // the film's own sound on a track of its own that stays with it
  void startHere();                           // the film begins at the playhead
  void searchCuts();
  void newCut();                              // another version of the film: everything moves to its new place
  void newCut(const std::string& path);
  bool comparing() const { return fNext != nullptr; }
  double compared() const;                    // 0..1

  // ---- the seconds of the film and the beats of the song
  double beatOf(double s) const;
  double secOf(double beat) const;
  void go(double s);                          // the playhead there
  double offBeat(const Moment& m) const;      // ms from the closest beat, or bar line for a must while mustsOnBars; < 0 = before it

  void write(const char* label);              // sc into the song, one undo step

  // ---- moments
  std::string picked;                         // the selected moment or sound, by id
  void pick(const std::string& id);
  std::string addMoment(Kind k, double s, bool must = false);
  void tap();                                 // one at the playhead, while it plays
  void momentsFromCuts();
  void setMoment(const Moment& m, const char* label);
  void remove(const std::string& id);         // a moment or a sound
  void riser(const std::string& id, double beats);  // a sound that grows until the moment
  std::vector<ui::MenuItem> menu(const std::string& id);
  bool drawMood = false;                      // the strip takes the mood line instead of the moments

  // ---- tempo
  FitAsk ask;                                 // lo, hi, bars as the user set them; the hits are filled in by hits()
  bool withCuts = false;                      // cuts count too, as nice ones
  std::vector<FitRow> fits;                   // the last search, best first
  std::vector<int> fitHits;                   // which moment a hit of it is, -1 = a cut
  FitAsk hits(std::vector<int>* which = nullptr) const;
  void search();
  void take(double bpm);                      // the song's tempo from here on, straight
  void bend();
  void straight();
  // for the editor of the film: cuts that nobody marked as a must and that miss a beat by a little
  struct EditNote { double s = 0; int frames = 0; bool earlier = false; };
  std::vector<EditNote> editNotes(size_t most = 3) const;
  std::string say(const EditNote& n) const;   // "Cut at 0:12:08: 2 frames earlier would land"
  void copyNotes();

  // ---- takes: other music for the same film (Song::useTake)
  int take() const;
  void useTake(int i);

  // ---- sounds
  std::string addNeed(Sound k, double a, double b);
  void setNeed(const Need& n, const char* label);
  void setRoom(bool on);                      // the music goes down under speech
  void makeTracks();                          // a track for each kind of sound, staying with the film

  // ---- level and export
  void setLufs(double v);
  void exportFilm();
  void exportFilm(const std::string& out);
  void cueSheet();
  std::string cueText() const;
  bool exporting() const { return fExport != nullptr; }
  double exported() const;

  // ---- the steps
  Step step = Step::Film;
  bool tools = true;                          // the tools of the step are open
  void setStep(Step s);
  StepState state(Step s) const;
  std::string count(Step s) const;            // "0:32", "5", "128.8"

  bool shown() const { return fShown; }       // the strip and the steps are there
  void show(bool on);
  void showPicture(bool on);
  bool pictureShown() const { return fPicture != nullptr; }
  Picture* picture() const { return fPicture; }
  Steps* steps() const { return fSteps; }

  void playhead(double beat);                 // from the arrangement, every frame while it plays
  void songChanged();
  void pump();                                // UI thread, after Host::wakeFromThread
  void dropped(const std::string& path) { open(path); }
  AppCore& app() const { return fApp; }
  void changed();                             // draw all of it again
  void pictureGone() { fPicture = nullptr; }
  bool playing() const;

 private:
  void load(const std::string& path);         // the file, for the song as it is
  void hook(Film* f);
  void installCommands();
  void newCutReady();
  void newCutDone();
  std::string find(const std::string& path) const;
  AppCore& fApp;
  std::unique_ptr<Film> fFilm;
  std::string fFilmPath;                      // of fFilm, or of the one that could not be opened
  std::string fAdding;                        // a film being added: it goes into the song when it is read
  fm::Value fSeen;                            // S.video as last read
  const void* fSong = nullptr;
  double fNow = 0;
  bool fShown = false;
  Picture* fPicture = nullptr;
  Steps* fSteps = nullptr;
  struct Export;
  std::unique_ptr<Export> fExport;
  struct Next;                                // a new cut being compared
  std::unique_ptr<Next> fNext;
};

}  // namespace fn::video
