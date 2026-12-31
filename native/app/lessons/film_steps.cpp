// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the two tutorials on music to a film (docs/native-ui/video.md): what they check, say and do. A song without a
// film gets the practice film (Scorer::practice): 16 seconds in which a stone falls out of the sky, lands in the sand and wakes.
#include "arrange/arrange.h"
#include "lessons/runner.h"
#include "video/film_row.h"
#include "video/picture.h"
#include "video/scorer.h"
#include "video/steps.h"

namespace fn::lessons {
using video::Kind;
using video::Moment;
using video::Scorer;
using video::Step;

namespace {
constexpr double kLands = 6.32;  // the practice film: the stone meets the sand (make_practice_film.py, HIT)

Scorer* V(Runner& R) { return R.app.video(); }
bool filmOn(Runner& R) { return V(R) && V(R)->sc.on; }
void needFilm(Runner& R) { if (V(R) && !V(R)->sc.on) V(R)->practice(); }

// where the music has to meet the film: the stone, in a film of one's own its first cut
double hitAt(Runner& R) {
  const video::Score& sc = V(R)->sc;
  return Scorer::practiceFilm(sc.path) ? kLands : sc.cuts.empty() ? sc.dur / 3 : sc.cuts[0];
}
int hitOf(Runner& R) {  // the moment that marks it, -1 = none yet
  const auto& M = V(R)->sc.moments;
  int best = -1;
  for (int i = 0; i < (int)M.size(); ++i)
    if (!Scorer::practiceFilm(V(R)->sc.path) || std::fabs(M[(size_t)i].s - kLands) < 0.2)
      if (best < 0 || (M[(size_t)i].must && !M[(size_t)best].must)) best = i;
  return best;
}
void needHit(Runner& R) { needFilm(R); if (filmOn(R) && hitOf(R) < 0) V(R)->addMoment(Kind::Action, hitAt(R)); }
void needMust(Runner& R) {
  needHit(R);
  if (!filmOn(R) || hitOf(R) < 0) return;
  Moment m = V(R)->sc.moments[(size_t)hitOf(R)];
  if (!m.must) { m.must = true; V(R)->setMoment(m, "Must land"); }
}
bool loopStops(Runner& R) { return R.S()->loopOn && R.S()->loopB <= V(R)->beatOf(hitAt(R)); }  // it would turn back before the hit
bool lands(Runner& R) {
  if (!filmOn(R) || !V(R)->sc.musts()) return false;
  for (const Moment& m : V(R)->sc.moments) if (m.must && std::fabs(V(R)->offBeat(m)) > video::kLands) return false;
  return true;
}

// ---- where things are
Place buttonPlace(Runner& R, const char* name) {
  Place p;
  p.r = viewRect(R, findView(R.A()->filmBar, [name](ui::View* v) { return v->describe() == name && !v->asLabel(); }));
  return p;
}
Place filmPlace(Runner& R) { return buttonPlace(R, "Practice film"); }
// the tools of a step: its tab first, when they are not open
bool needStep(Runner& R, Step s, Place& p) {
  Scorer* v = V(R);
  if (v->step == s && v->tools) return false;
  p = Place{};
  p.r = v->steps()->tabRect((int)s);
  static const char* const say[] = {"First open Film", "First open Moments", "First open Tempo", "First open Sounds", "First open Level", "First open Export"};
  p.first = say[(int)s];
  p.go = [v, s] { v->setStep(s); };
  return true;
}
Place stripPlace(Runner& R, double s, const char* first) {  // the film at that second
  const video::FilmRow* f = R.A()->filmRow;
  const SkRect w = f->winRect();
  const float k = f->winScale(), x = w.left() + f->xOf(s) * k;
  Place p;
  p.r = SkRect::MakeLTRB(x - 8, w.top() + video::FilmRow::kFlag * k, x + 8, w.top() + video::FilmRow::kH * k);
  if (!p.r.intersect(w)) p.r = w;
  p.first = first;
  p.go = [v = V(R), s] { v->go(s); };
  return p;
}
void showHit(Runner& R) {  // the strip shows the place
  if (!V(R)) return;
  V(R)->show(true);
  V(R)->tools = true;
  if (!filmOn(R)) { V(R)->setStep(Step::Film); return; }
  const video::FilmRow* f = R.A()->filmRow;
  const float x = f->xOf(hitAt(R));
  if (x < 20 || x > f->bounds().width() - 20) R.A()->showBeats(0, V(R)->beatOf(V(R)->sc.dur));
  V(R)->changed();
}
Place hitPlace(Runner& R) {
  if (!filmOn(R)) return filmPlace(R);
  Place p;
  if (needStep(R, Step::Moments, p)) return p;
  if (std::fabs(V(R)->now() - hitAt(R)) > 0.08) return stripPlace(R, hitAt(R), Scorer::practiceFilm(V(R)->sc.path) ? "First click film where stone lands" : "First click film where music has to hit");
  return buttonPlace(R, "Action");
}
Place mustPlace(Runner& R) {
  if (!filmOn(R) || hitOf(R) < 0) return hitPlace(R);
  Place p;
  if (needStep(R, Step::Moments, p)) return p;
  Scorer* v = V(R);
  const int i = hitOf(R);
  if (v->picked != v->sc.moments[(size_t)i].id) {
    const video::FilmRow* f = R.A()->filmRow;
    const SkRect w = f->winRect(), q = f->flagAt(i);
    const float k = f->winScale();
    p.r = SkRect::MakeXYWH(w.left() + q.left() * k, w.top() + q.top() * k, q.width() * k, q.height() * k);
    p.first = "First click its flag on film";
    p.go = [v, id = v->sc.moments[(size_t)i].id] { v->pick(id); };
    return p;
  }
  return buttonPlace(R, "Must land");
}
const char* kNoFilm = "No film yet. Do it for me adds one.";
}  // namespace

void addFilmLessons(std::vector<LessonDef>& L) {
  L.push_back({"lm.musicToFilm", "Music to a film", 3, "Film", {
    {"Mark a hit", "pin", {
      {"fm.film", "Add a film", "Click Practice film. Later drop your own film on the song."},
      {"fm.mark", "Mark where it hits", "Go to where music has to hit in film and click Action. A flag stands there now."},
      {"fm.must", "Must land", "Tick Must land. Every other moment is only nice to have."}}},
    {"Fit music", "clock", {
      {"fm.tempo", "Take fitting tempo", "Open Tempo and click the first one: a beat falls on the hit. Film stays, music moves."},
      {"fm.watch", "Watch it land", "Press Play. A ring on the picture fills until the hit.", true, true}}}}});
  L.push_back({"lm.finishFilm", "Speech, takes and export", 2, "Film", {
    {"Speech and takes", "speaker", {
      {"fm.speech", "Room for speech", "Open Sounds and click Speech. Music goes down 4 dB in that shot."},
      {"fm.take", "Try other music", "Click B on the picture: same film, its own music and tempo. A brings yours back.", true, true}}},
    {"Level and export", "export", {
      {"fm.level", "Set loudness", "Open Level and pick where it will be seen. Export comes out as loud as it has to be.", true, true},
      {"fm.export", "Put mix into film", "Open Export. Put mix into film writes a copy with your music, picture as it was."}}}}});
}

void addFilmWorks(std::map<std::string, Work>& W) {
  auto add = [&](const char* id, std::function<bool(Runner&)> check, std::function<std::string(Runner&)> live, std::function<Place(Runner&)> place, std::function<bool(Runner&)> fix, std::function<void(Runner&)> prepare = needFilm) -> Work& {
    Work& w = W[id];
    w.check = [check](Runner& R) { return V(R) && check(R); };
    w.live = std::move(live);
    w.place = [place](Runner& R) { return V(R) && V(R)->steps() ? place(R) : Place{}; };
    w.fix = [fix](Runner& R) { return V(R) && fix(R); };
    w.prepare = std::move(prepare);
    w.enter = showHit;
    return w;
  };
  add("fm.film", filmOn, [](Runner& R) { return filmOn(R) ? V(R)->sc.name + " · " + V(R)->count(Step::Film) + (V(R)->missing() ? " · cannot be shown here" : " ✓") : std::string("No film in this song yet"); },
      [](Runner& R) { Place p; return needStep(R, Step::Film, p) ? p : filmPlace(R); }, [](Runner& R) { needFilm(R); return filmOn(R); }, nullptr);
  add("fm.mark", [](Runner& R) { return filmOn(R) && hitOf(R) >= 0; },
      [](Runner& R) {
        if (!filmOn(R)) return std::string(kNoFilm);
        if (const int i = hitOf(R); i >= 0) return "Marked at " + V(R)->sc.clock(V(R)->sc.moments[(size_t)i].s) + " ✓";
        return "Film is at " + V(R)->sc.clock(std::clamp(V(R)->now(), 0.0, V(R)->sc.dur)) + " · hit at " + V(R)->sc.clock(hitAt(R));
      },
      hitPlace, [](Runner& R) { needHit(R); return hitOf(R) >= 0; }).enter = [](Runner& R) { showHit(R); if (V(R)) V(R)->pick(""); };
  add("fm.must", [](Runner& R) { return filmOn(R) && hitOf(R) >= 0 && V(R)->sc.moments[(size_t)hitOf(R)].must; },
      [](Runner& R) { return !filmOn(R) ? std::string(kNoFilm) : hitOf(R) < 0 ? std::string("Nothing marked yet. Do it for me adds it.") : V(R)->sc.moments[(size_t)hitOf(R)].must ? std::string("It must land ✓") : std::string("Nice to have now"); },
      mustPlace, [](Runner& R) { needMust(R); return true; }, needHit);
  add("fm.tempo", lands,
      [](Runner& R) {
        if (!filmOn(R)) return std::string(kNoFilm);
        if (!V(R)->sc.musts()) return std::string("No must yet. Do it for me adds one.");
        double worst = 0;
        for (const Moment& m : V(R)->sc.moments) if (m.must) worst = std::max(worst, std::fabs(V(R)->offBeat(m)));
        return fmt("%.5g", R.S()->tempo.pts.back().bpm) + " BPM · " + (lands(R) ? "lands ✓" : "misses by " + fmt("%.0f", worst) + " ms");
      },
      [](Runner& R) {
        if (!filmOn(R) || !V(R)->sc.musts()) return mustPlace(R);
        Place p;
        if (needStep(R, Step::Tempo, p)) return p;
        const video::FitList* L = V(R)->steps()->list();
        if (!L || V(R)->fits.empty()) return buttonPlace(R, "Find tempo");
        const SkRect w = L->winRect(), q = L->chip(0);
        const float k = L->winScale();
        p.r = SkRect::MakeXYWH(w.left() + q.left() * k, w.top() + q.top() * k, q.width() * k, q.height() * k);
        return p;
      },
      [](Runner& R) {
        V(R)->setStep(Step::Tempo);
        V(R)->search();
        if (V(R)->fits.empty()) return false;
        V(R)->take(V(R)->fits[0].bpm);
        if (!lands(R)) V(R)->bend();  // several musts of one's own that no straight tempo meets
        return lands(R);
      }, needMust);
  Work& w = add("fm.watch", [](Runner& R) { return filmOn(R) && R.playing() && V(R)->now() > hitAt(R) - 0.02 && V(R)->now() < hitAt(R) + 2.5; },
      [](Runner& R) {
        if (!filmOn(R)) return std::string(kNoFilm);
        const double in = hitAt(R) - V(R)->now();
        return in > 0 ? fmt("%.1f", in) + (R.playing() ? " seconds to the hit" : " seconds before the hit") : std::string(R.playing() ? "There it was ✓" : "Playhead stands after hit");
      },
      [](Runner& R) {
        if (!filmOn(R)) return filmPlace(R);
        if (loopStops(R)) {
          Place p = barPlace(R, "transport.loop");
          p.first = "First switch Loop off";
          p.go = [&R] { if (R.S()->loopOn) R.A()->toggleLoop(); };
          return p;
        }
        if (R.playing()) return Place{};  // it runs: watch
        const double in = hitAt(R) - V(R)->now();
        if ((in < 0.3 || in > 5)) return stripPlace(R, std::max(0.0, hitAt(R) - 3), "First click film a little before the hit");
        return barPlace(R, "transport.play");
      },
      [](Runner& R) {
        if (loopStops(R)) R.A()->toggleLoop();
        V(R)->go(std::max(0.0, hitAt(R) - (R.hand.show ? 1.2 : 2.5)));
        if (!R.playing()) R.A()->play(R.A()->beatNow());
        return true;
      }, needMust);
  w.enter = [](Runner& R) { showHit(R); if (filmOn(R)) V(R)->showPicture(true); };
  w.leave = [](Runner& R) { if (R.playing()) R.A()->stop(); };

  auto spoken = [](Runner& R) { for (const video::Need& n : V(R)->sc.needs) if (n.kind == video::Sound::Speech) return true; return false; };
  add("fm.speech", [spoken](Runner& R) { return filmOn(R) && spoken(R) && V(R)->sc.room; },
      [spoken](Runner& R) { return !filmOn(R) ? std::string(kNoFilm) : !spoken(R) ? std::string("No speech marked yet") : V(R)->sc.room ? std::string("Music goes down there ✓") : std::string("Tick Room for speech, too"); },
      [spoken](Runner& R) {
        if (!filmOn(R)) return filmPlace(R);
        Place p;
        if (needStep(R, Step::Sounds, p)) return p;
        return buttonPlace(R, spoken(R) ? "Room for speech" : "Speech");
      },
      [spoken](Runner& R) {
        const double t = std::clamp(V(R)->now(), 0.0, V(R)->sc.dur);
        if (!spoken(R)) V(R)->addNeed(video::Sound::Speech, V(R)->sc.shotStart(t), V(R)->sc.shotEnd(t));
        if (!V(R)->sc.room) V(R)->setRoom(true);
        V(R)->pick("");
        return true;
      }).enter = [](Runner& R) { showHit(R); if (V(R)) V(R)->pick(""); };
  auto other = [](Runner& R) { return R.num["take0"] == 1 ? 0 : 1; };
  add("fm.take", [](Runner& R) { return filmOn(R) && R.num.count("take0") && V(R)->take() != (int)R.num["take0"]; },
      [](Runner& R) {
        if (!filmOn(R)) return std::string(kNoFilm);
        if (const char* no = R.S()->noTakes()) return std::string(no);
        return std::string("Take ") + (char)('A' + V(R)->take()) + " plays" + (V(R)->take() != (int)R.num["take0"] ? " ✓" : "");
      },
      [other](Runner& R) {
        if (!filmOn(R)) return filmPlace(R);
        Place p;
        if (!V(R)->picture()) {
          p.r = SkRect::MakeXYWH(R.A()->filmHead->winRect().right() - 32 * R.A()->filmHead->winScale(), R.A()->filmHead->winRect().top() + 6, 24, 24);
          p.first = "First open picture";
          p.go = [v = V(R)] { v->showPicture(true); };
          return p;
        }
        p.r = viewRect(R, V(R)->picture()->takeButton(other(R)));
        return p;
      },
      [other](Runner& R) { V(R)->useTake(other(R)); return V(R)->take() == other(R); }).enter = [](Runner& R) {
        showHit(R);
        if (filmOn(R)) V(R)->showPicture(true);
        R.num["take0"] = V(R) ? V(R)->take() : 0;
      };
  add("fm.level", [](Runner& R) { return filmOn(R) && R.num.count("lufs0") && V(R)->sc.lufs != R.num["lufs0"]; },
      [](Runner& R) { return !filmOn(R) ? std::string(kNoFilm) : V(R)->sc.lufs < 0 ? "Export will be " + fmt("%.0f", V(R)->sc.lufs) + " LUFS" : std::string("Export keeps your level"); },
      [](Runner& R) {
        if (!filmOn(R)) return filmPlace(R);
        Place p;
        if (needStep(R, Step::Level, p)) return p;
        return buttonPlace(R, R.num["lufs0"] == -23 ? "Web" : "TV");
      },
      [](Runner& R) { V(R)->setLufs(R.num["lufs0"] == -23 ? -14 : -23); return true; }).enter = [](Runner& R) { showHit(R); R.num["lufs0"] = V(R) ? V(R)->sc.lufs : 0; };
  add("fm.export", [](Runner& R) { return filmOn(R) && V(R)->step == Step::Export && V(R)->tools; },
      [](Runner& R) { return !filmOn(R) ? std::string(kNoFilm) : V(R)->step == Step::Export ? std::string("Export is open ✓") : std::string("Export is last tab"); },
      [](Runner& R) {
        if (!filmOn(R)) return filmPlace(R);
        Place p;
        needStep(R, Step::Export, p);
        p.first.clear();
        return p;
      },
      [](Runner& R) { V(R)->setStep(Step::Export); return true; }).enter = [](Runner& R) { showHit(R); if (V(R) && V(R)->step == Step::Export) V(R)->setStep(Step::Level); };
}

}  // namespace fn::lessons
