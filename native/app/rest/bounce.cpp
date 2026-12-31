// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: clips as audio. Bounce puts audio in front of what a clip was made from, and the clip turns around again
// (bounceClips, turnClipsTo; rules in song/turn.cpp). Consolidate, Join on audio and Paste as audio render the picked clips
// track by track (renderPart), then lay everything down as one undo step (placeAudio). Bounce (bounceSelected) is the one
// command that picks the right one for what is selected; whole tracks and groups go through cmds::bounceTrack.
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>

#include "arrange/arrange.h"
#include "arrange/audio_bar.h"
#include "cmds/track_menu.h"
#include "files/audio.h"
#include "frame/frame.h"
#include "pianoroll/piano_roll.h"
#include "rest/clip_menu.h"
#include "rest/rest.h"
#include "rest/rest_util.h"

namespace fn::rest {
namespace {

struct Span {  // the picked clips of one track
  std::string track, name, clipName;
  double a = 1e300, b = -1e300;
  std::vector<std::string> ids;    // all of them
  std::vector<std::string> heard;  // Join: without the muted ones, whose place stays silent
  files::Pcm pcm;
};
using Spans = std::vector<Span>;

enum Kind { kAudio = 1, kMidi = 2 };
Spans spansOf(const song::Song& S, const std::vector<std::string>& ids, int kinds) {  // in the order of the tracks
  Spans out;
  for (const song::Track& t : S.tracks) {
    Span s;
    s.track = t.id;
    s.name = t.name;
    for (const song::Clip& c : t.clips) {
      if (!(kinds & (c.midi ? kMidi : kAudio)) || std::find(ids.begin(), ids.end(), c.id) == ids.end()) continue;
      if (c.start < s.a) s.clipName = c.name.empty() ? t.name : c.name;
      s.a = std::min(s.a, c.start);
      s.b = std::max(s.b, c.start + c.len);
      s.ids.push_back(c.id);
    }
    if (!s.ids.empty()) out.push_back(std::move(s));
  }
  return out;
}

double tailOf(const song::Song& S, const std::string& track) {  // seconds: echoes and reverbs ring on
  const fm::Value F = S.trackValue(S.trackIndex(track)).get("fx");
  for (size_t i = 0; i < F.size(); ++i) {
    const std::string ty(F.at(i).get("type").str());
    for (const char* k : {"reverb", "hall", "conv", "blur", "clouds", "bhole", "delay", "echo", "dly"}) if (ty.find(k) != std::string::npos) return 6;
  }
  return 1;
}

bool gBusy = false;
void over(AppCore& app) {
  gBusy = false;
  if (app.arrangement()) app.arrangement()->making("");
}

// renders each span, then `land` for each and one undo step of all of it; nothing is changed when one fails
void renderAll(AppCore& app, std::shared_ptr<Spans> L, size_t i, bool fx, bool level, const char* label, std::function<bool(const Span&)> land, std::function<void(int)> done,
               std::function<bool()> also = {}) {  // also: an edit that belongs to the same undo step
  AppCore* ap = &app;
  song::Song* S = songOf(app);
  if (!S) { over(app); return; }
  if (i == L->size()) {
    over(app);
    ui::ArrangeScreen* A = app.arrangement();
    const size_t steps = S->history().undoSteps().size();
    std::vector<std::string> made;
    int n = 0;
    for (const Span& s : *L)
      if (land(s)) { ++n; for (auto& id : A->selected()) made.push_back(id); }
    if (n && also && also()) for (auto& id : A->selected()) if (std::find(made.begin(), made.end(), id) == made.end()) made.push_back(id);
    if (n && S->history().undoSteps().size() > steps + 1) S->squashSince(steps, label);
    if (n) A->select(made, false);
    if (n) done(n);
    return;
  }
  gBusy = true;
  Span& s = (*L)[i];
  if (S->trackIndex(s.track) < 0) { over(app); return; }  // deleted meanwhile
  app.arrangement()->making(s.track, ui::Sign::Press);
  song::Song::BouncePart part;
  part.tracks = {s.track};
  part.clips = s.heard.empty() ? s.ids : s.heard;
  part.fx = fx;
  part.level = level;
  renderPart(app, part, s.a, s.b, fx ? tailOf(*S, s.track) : 0, [=](files::Pcm a) {
    (*L)[i].pcm = std::move(a);
    renderAll(*ap, L, i + 1, fx, level, label, land, done, also);
  }, [ap] { over(*ap); });
}

bool start(AppCore& app, Spans L, bool fx, bool level, const char* label, std::function<bool(const Span&)> land, std::function<void(int)> done, std::function<bool()> also = {}) {
  if (gBusy) { app.ui().notify("A bounce is still running", 0); return false; }
  app.ui().notify("Bouncing…", 0);
  renderAll(app, std::make_shared<Spans>(std::move(L)), 0, fx, level, label, std::move(land), std::move(done), std::move(also));
  return true;
}

}  // namespace

// ---------------------------------------------------------------- Bounce: the clip turns around (song/turn.cpp)
namespace {
struct Job {  // one clip, or a repeated clip with all its repeats
  std::string id, track, key, as;  // as: a job before it that sounds the same
  BounceHow how;
  double a = 0, b = 0;
  std::string buf;
  double gain = 0;
};
using Jobs = std::vector<Job>;

double endOf(const std::vector<fm::Value>& G) { return G.back().get("start").num() + G.back().get("len").num(); }
std::vector<std::string> idsOf(const std::vector<fm::Value>& G) {
  std::vector<std::string> o;
  for (const fm::Value& c : G) o.push_back(std::string(c.get("id").str()));
  return o;
}

Jobs jobsOf(const song::Song& S, const std::vector<std::string>& ids, const std::function<BounceHow(const std::string&)>& how) {  // in the order of the tracks
  Jobs out;
  std::set<std::string> did;
  std::map<std::string, std::string> same;
  for (size_t t = 0; t < S.tracks.size(); ++t)
    for (const song::Clip& c : S.tracks[t].clips) {
      if (did.count(c.id) || S.tracks[t].frozen || std::find(ids.begin(), ids.end(), c.id) == ids.end()) continue;
      const std::vector<fm::Value> G = S.turnGroup(c.id);
      const std::vector<std::string> all = idsOf(G);
      did.insert(all.begin(), all.end());
      if (std::any_of(all.begin(), all.end(), [&](const std::string& id) { return S.held(id); })) continue;
      Job j;
      j.id = all[0];
      j.track = S.tracks[t].id;
      j.how = how(c.id);
      j.a = G[0].get("start").num();
      j.b = endOf(G);
      j.key = S.turnKey((int)t, G, j.how.sound);
      if (S.turnAnywhere((int)t)) {  // linked copies are recorded once
        std::string k = j.track + j.key + (j.how.tail ? "t" : "");
        for (const fm::Value& v : G) for (double x : {v.get("start").num() - j.a, v.get("len").num(), v.get("off").num()}) k += "|" + std::to_string(x);
        auto [it, fresh] = same.try_emplace(k, j.id);
        if (!fresh) j.as = it->second;
      }
      out.push_back(std::move(j));
    }
  return out;
}

bool store(AppCore& app, const files::Pcm& a, Job& j) {
  float top = 1;
  for (auto* c : {&a.L, &a.R}) for (float v : *c) top = std::max(top, std::fabs(v));
  std::string err;
  if (top > 1) {  // the song file keeps 24 bits up to full scale: louder goes in lower, with the clip's gain up
    std::vector<float> L = a.L, R = a.R;
    for (auto* c : {&L, &R}) for (float& v : *c) v /= top;
    j.buf = songOf(app)->addAudio(L, R, a.sr, err);
    j.gain = 20 * std::log10((double)top);
  } else j.buf = songOf(app)->addAudio(a.L, a.R, a.sr, err);
  if (j.buf.empty()) app.ui().notify("Could not add audio: " + err, 3);
  return !j.buf.empty();
}

// The editor that is open on one of these clips goes on with the side that is in front then. Asked before the edit: one whose notes
// or audio are gone closes by itself
std::string openEditor(AppCore& app) {
  ui::ArrangeScreen* A = app.arrangement();
  if (ui::PianoRoll* R = A->pianoRoll(); R && R->isOpen() && !R->slotClip) return R->clipId;
  return A->editingAudio() ? A->audioBar()->clipId() : "";
}
void editorFollows(AppCore& app, const std::string& id) {
  ui::ArrangeScreen* A = app.arrangement();
  song::Song* S = songOf(app);
  ui::PianoRoll* R = A->pianoRoll();
  int t, c;
  if (id.empty() || !R || !S->findClip(id, t, c)) return;
  if (S->tracks[(size_t)t].clips[(size_t)c].midi) {
    if (A->editingAudio()) A->audioBar()->close();
    if (!R->isOpen()) R->openClip(id);
  } else {
    if (R->isOpen()) R->close();
    if (!A->editingAudio()) A->audioBar()->open(id);
  }
}

void bounceNext(AppCore& app, std::shared_ptr<Jobs> L, size_t i, std::function<void(int)> done) {
  AppCore* ap = &app;
  song::Song* S = songOf(app);
  if (!S) { over(app); return; }
  while (i < L->size() && !(*L)[i].as.empty()) {
    const Job& o = *std::find_if(L->begin(), L->end(), [&](const Job& q) { return q.id == (*L)[i].as; });
    (*L)[i].buf = o.buf;
    (*L)[i].gain = o.gain;
    ++i;
  }
  if (i == L->size()) {
    over(app);
    std::vector<song::Song::Turned> put;
    for (const Job& j : *L) {
      int t, c;
      if (!S->findClip(j.id, t, c)) continue;
      song::Song::Turned q;
      q.from = S->turnGroup(j.id);
      // edited while it was recorded: what is there now is something else
      if (std::fabs(q.from[0].get("start").num() - j.a) > 1e-6 || std::fabs(endOf(q.from) - j.b) > 1e-6 || S->turnKey(t, q.from, j.how.sound) != j.key) continue;
      q.buf = j.buf;
      q.gain = j.gain;
      q.snd = j.how.sound;
      q.tail = j.how.tail;
      put.push_back(std::move(q));
    }
    std::vector<std::string> now;
    const std::string seen = openEditor(app);
    if (put.empty() || !S->placeTurned(put, put.size() > 1 ? "Bounce clips" : "Bounce", &now)) { app.ui().notify("The clip was changed meanwhile. Bounce it again.", 2); return; }
    app.arrangement()->select(now, false);
    app.arrangement()->edited(true);
    if (std::find(now.begin(), now.end(), seen) != now.end()) editorFollows(app, seen);
    done((int)now.size());
    return;
  }
  gBusy = true;
  Job& j = (*L)[i];
  const int t = S->trackIndex(j.track);
  std::vector<fm::Value> G;
  if (int a, b; S->findClip(j.id, a, b)) G = S->turnGroup(j.id);
  if (t < 0 || G.empty()) { L->erase(L->begin() + (long)i); return bounceNext(app, L, i, done); }  // deleted meanwhile
  app.arrangement()->making(j.track, ui::Sign::Press);
  song::Song::BouncePart part;
  part.tracks = {j.track};
  part.clips = idsOf(G);
  part.fx = j.how.sound > 0;
  part.level = j.how.sound > 1;
  part.back = true;
  part.sends = false;  // the clip goes on through the track's sends when it plays
  const double tail = !j.how.tail ? 0 : S->trackTail(t, part.fx ? song::Song::Render::Post : song::Song::Render::Pre);
  renderPart(app, part, j.a, j.b, tail, [=](files::Pcm a) {
    if (!songOf(*ap) || !store(*ap, a, (*L)[i])) { over(*ap); return; }
    bounceNext(*ap, L, i + 1, done);
  }, [ap] { over(*ap); });
}

}  // namespace

BounceHow bounceHow(AppCore& app) {
  const auto& P = app.frame().prefs;
  BounceHow h;
  const std::string s = P.text("bounce.sound");
  h.sound = s == "fx" ? 1 : s == "fader" ? 2 : 0;
  h.tail = P.isDefault("bounce.tail") || P.flag("bounce.tail");
  return h;
}
void setBounceHow(AppCore& app, const BounceHow& h) {
  auto& P = app.frame().prefs;
  P.set("bounce.sound", frame::Json(std::string(h.sound == 1 ? "fx" : h.sound == 2 ? "fader" : "dry")));
  P.set("bounce.tail", frame::Json(h.tail));
}
const char* bounceSound(int s, bool notes) { return s == 1 ? "With effects" : s == 2 ? "With fader" : notes ? "Instrument only" : "Clip only"; }

bool bounceClips(AppCore& app, const std::vector<std::string>& ids) {
  song::Song* S = songOf(app);
  if (!S) return false;
  if (gBusy) { app.ui().notify("A bounce is still running", 0); return false; }
  const BounceHow how = bounceHow(app);
  Jobs L = jobsOf(*S, ids, [&](const std::string&) { return how; });
  if (L.empty()) { app.ui().notify("Locked clips and frozen tracks can't be bounced", 0); return false; }
  int t, c;
  S->findClip(L[0].id, t, c);
  const song::Clip& k = S->tracks[(size_t)t].clips[(size_t)c];
  const bool notes = k.midi;
  const std::string name = k.name.empty() ? S->tracks[(size_t)t].name : k.name;
  AppCore* ap = &app;
  bounceNext(app, std::make_shared<Jobs>(std::move(L)), 0, [ap, how, notes, name](int n) {
    ap->ui().notify(n > 1 ? "Bounced " + std::to_string(n) + " clips. \xE2\x87\x84 on a clip turns it back."
                          : "Bounced \"" + name + "\", " + (how.sound == 1 ? "with effects" : how.sound == 2 ? "with fader" : notes ? "instrument only" : "clip only") +
                                (notes ? ". Its notes are behind it: \xE2\x87\x84 on the clip turns it back." : ". The editable clip is behind it: \xE2\x87\x84 turns it back."), 1);
  });
  return true;
}

// ---- the other side of clips: notes or audio
bool turnClipsTo(AppCore& app, const std::vector<std::string>& ids, int level) {
  song::Song* S = songOf(app);
  if (!S) return false;
  std::vector<song::Song::TurnTo> L;
  int want = level;  // several clips go the same way: the first one says which
  for (const std::string& id : ids) {
    const song::Song::Sides s = S->sidesOf(id);
    if (s.levels < 2) continue;
    if (want == kTurnOver) want = s.at ? 0 : kTurnFront;
    const int to = want == kTurnFront ? s.levels - 1 : std::min(want, s.levels - 1);
    if (to != s.at) L.push_back({id, to});
  }
  if (L.empty()) return false;
  std::vector<std::string> now;
  std::vector<song::Song::TurnTo> anew;
  const std::string seen = openEditor(app);
  if (S->turnClips(L, want == 0 ? "Turn clip back" : "Turn clip", &now, &anew)) {
    app.arrangement()->select(now, false);
    app.arrangement()->edited(true);
    if (std::find(now.begin(), now.end(), seen) != now.end()) editorFollows(app, seen);
  }
  if (anew.empty()) return !now.empty();
  // what is behind the audio was changed: it is made again, as it was made before
  if (gBusy) { app.ui().notify("A bounce is still running", 0); return true; }
  std::vector<std::string> redo;
  for (auto& w : anew) redo.push_back(w.id);
  Jobs J = jobsOf(*S, redo, [&](const std::string& id) {
    const fm::Value T = S->clipValue(id).get("fwd").get("c").get("turn");
    BounceHow h;
    h.sound = T.get("snd").isNum() ? (int)T.get("snd").num() : 0;
    h.tail = T.get("tail").boolean();
    return h;
  });
  if (J.empty()) return !now.empty();
  AppCore* ap = &app;
  app.ui().notify("Changed since: bouncing again…", 0);
  bounceNext(app, std::make_shared<Jobs>(std::move(J)), 0, [ap](int) { ap->ui().notify("Bounced again with what was changed", 1); });
  return true;
}

bool consolidateClips(AppCore& app, const std::vector<std::string>& ids) {
  song::Song* S = songOf(app);
  if (!S) return false;
  Spans L = spansOf(*S, ids, kAudio);
  L.erase(std::remove_if(L.begin(), L.end(), [](const Span& s) { return s.ids.size() < 2; }), L.end());
  if (L.empty()) { app.ui().notify("Select two or more audio clips on one track to consolidate", 0); return false; }
  size_t clips = 0;
  for (auto& s : L) clips += s.ids.size();
  AppCore* ap = &app;
  return start(app, std::move(L), false, true, "Consolidate", [ap](const Span& s) {
    Placed p;
    p.name = s.clipName + " (consolidated)";
    p.src = p.dst = s.track;
    p.at = s.a;
    p.len = s.b - s.a;
    p.remove = s.ids;
    return placeAudio(*ap, s.pcm, p, "Consolidate");
  }, [ap, clips](int n) { ap->ui().notify("Consolidated " + std::to_string(clips) + " clips into " + (n == 1 ? "one" : "one on each of " + std::to_string(n) + " tracks"), 1); });
}

// Join (ArrangeScreen::glueIds): the audio in `render` becomes one new recording per track, the gaps and muted clips silent;
// the notes and uncut recordings among `all` are joined in the same undo step
bool joinAudio(AppCore& app, const std::vector<std::string>& render, const std::vector<std::string>& all) {
  song::Song* S = songOf(app);
  if (!S) return false;
  Spans L = spansOf(*S, render, kAudio);
  if (L.empty()) return false;
  for (Span& s : L)
    for (const std::string& id : s.ids) if (int t, c; S->findClip(id, t, c) && !S->tracks[t].clips[c].mute) s.heard.push_back(id);
  AppCore* ap = &app;
  std::vector<std::string> rest;
  for (const std::string& id : all) if (std::find(render.begin(), render.end(), id) == render.end()) rest.push_back(id);
  return start(app, std::move(L), false, true, "Join clips", [ap](const Span& s) {
    Placed p;
    p.name = s.clipName;
    p.src = p.dst = s.track;
    p.at = s.a;
    p.len = s.b - s.a;
    p.remove = s.ids;
    if (!placeAudio(*ap, s.pcm, p, "Join clips")) return false;
    if (s.heard.empty() && songOf(*ap)->muteClips(ap->arrangement()->selected())) ap->arrangement()->edited();  // they were all muted
    return true;
  }, [ap, clips = all.size()](int) { ap->ui().notify("Joined " + std::to_string(clips) + " clips", 1); }, [ap, rest] {
    song::Song* S = songOf(*ap);
    if (rest.size() < 2 || !S->glueClips(rest)) return false;
    std::vector<std::string> left;
    int t, c;
    for (auto& id : rest) if (S->findClip(id, t, c)) left.push_back(id);
    ap->arrangement()->select(left, false);
    ap->arrangement()->edited();
    return true;
  });
}

bool pasteAsAudio(AppCore& app) {
  song::Song* S = songOf(app);
  ui::ArrangeScreen* A = app.arrangement();
  if (!S) { needSong(app); return false; }
  if (A->clipboard().empty()) { app.ui().notify("Copy one or more clips first", 0); return false; }
  std::vector<std::string> ids;
  for (const fm::Value& v : A->clipboard()) ids.push_back(std::string(v.get("id").str()));
  Spans L = spansOf(*S, ids, kAudio | kMidi);
  if (L.empty()) { app.ui().notify("The copied clips are no longer in the song. Copy them instead of cutting them, then paste as audio.", 2); return false; }
  double first = 1e300;
  for (auto& s : L) first = std::min(first, s.a);
  const double at = A->snapBeat(A->cursor(), false) - first;
  // one track's clips land on the selected track; else each on a new track below its own
  std::string dst;
  if (L.size() == 1 && A->selTrack >= 0 && A->selTrack < (int)S->tracks.size() && S->tracks[A->selTrack].sound() && !S->tracks[A->selTrack].frozen) dst = S->tracks[A->selTrack].id;
  if (dst == L[0].track) dst.clear();  // its own track's effects would run twice
  AppCore* ap = &app;
  return start(app, std::move(L), true, true, "Paste as audio", [ap, at, dst](const Span& s) {
    Placed p;
    p.name = s.clipName + " (audio)";
    p.src = s.track;
    p.dst = dst;
    p.trackName = s.name + " (audio)";
    p.at = s.a + at;
    return placeAudio(*ap, s.pcm, p, "Paste as audio");
  }, [ap](int) { ap->ui().notify("Pasted as audio", 1); });
}

bool bounceSelected(AppCore& app) {
  song::Song* S = songOf(app);
  ui::ArrangeScreen* A = app.arrangement();
  if (!S) { needSong(app); return false; }
  if (const auto sel = A->selected(); !sel.empty()) {
    return bounceClips(app, sel);
  }
  if (A->selTrack >= 0 && A->selTrack < (int)S->tracks.size()) {
    const song::Track& t = S->tracks[(size_t)A->selTrack];
    if (t.frozen) { app.ui().notify("Unfreeze first", 0); return false; }
    std::vector<std::string> all;  // a track: all its clips turn around. A group has none: its sound goes onto a new track
    for (const song::Clip& c : t.clips) all.push_back(c.id);
    if (!all.empty()) return bounceClips(app, all);
    return cmds::bounceTrack(app, A->selTrack);
  }
  app.ui().notify("Select clips, a track or a group to bounce", 0);
  return false;
}

void installBounce(AppCore& app, Reg& C) {
  AppCore* ap = &app;
  C("edit.bounce", "Bounce", "Edit", "bounce render audio clips track group in place freeze", [ap] { bounceSelected(*ap); });
  C("clip.bounce", "Bounce options…", "Edit", "bounce render sound tail effects fader instrument only ring out", [ap] { openBounceBox(*ap); });
  C("clip.turn", "Turn clip around", "Edit", "turn flip notes audio bounce back behind editable front", [ap] {
    if (!turnClipsTo(*ap, ap->arrangement()->selected(), kTurnOver)) ap->ui().notify("Only a bounced clip turns around. Bounce it first.", 0);
  });
  C("edit.pasteAudio", "Paste as audio", "Edit", "paste bounce render midi audio copy", [ap] { pasteAsAudio(*ap); });
  ui::ArrangeScreen* A = app.arrangement();
  A->turnClip = [ap](const std::string& id, int side) { turnClipsTo(*ap, {id}, side); };
  A->bounceClip = [ap](const std::string& id) { bounceClips(*ap, {id}); };
  A->bounceOptions = [ap, A](const std::string& id, SkPoint at) { if (!A->sel.count(id)) A->select({id}, false); openBounceBox(*ap, at); };
  app.arrangement()->glueAudio = [ap](const std::vector<std::string>& render, const std::vector<std::string>& all) { return joinAudio(*ap, render, all); };
}

}  // namespace fn::rest
