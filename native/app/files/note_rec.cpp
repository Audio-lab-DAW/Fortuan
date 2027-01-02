// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task RECB): see note_rec.h.
#include "files/note_rec.h"

#include <algorithm>
#include <cmath>

#include "arrange/takes.h"
#include "song/engine.h"
#include "song/knobs.h"

namespace fn::files {

void NoteRec::begin(double from, bool loop, double a, double b) {
  fNotes.clear();
  fReadPitches.clear();
  fClip.clear();
  fFrom = from;
  fA = a;
  fB = b;
  fLoop = loop && b > a && from < b;
  fPunch = false;
  fWritten = fTakes = 0;
  fMine = false;
  fStyleTrack.clear();
}

void NoteRec::punch(double a, double b) {
  fPunch = b > a;
  fIn = a;
  fOut = b;
}

void NoteRec::noteOn(const std::string& track, int p, double v, double beat, int pass, uint64_t attack, int heard, uint64_t owner) {
  if (!std::isfinite(beat)) return;
  // a key pressed a little before the start (at the end of the count-in) belongs to the first beat
  if (pass == 0 && beat < fFrom) { if (beat < fFrom - 0.25) return; beat = fFrom; }
  if (fPunch) {
    if (beat < fIn - 0.25 || beat >= fOut) return;
    beat = std::max(beat, fIn);
  }
  noteOff(track, p, beat, pass, owner);  // a repeated press closes this input's previous note
  RecNote n;
  n.track = track; n.p = p; n.v = v; n.s = n.e = beat; n.pass = pass;
  n.attack = attack;
  n.owner = owner;
  n.magnetPitch = heard;
  if (attack) fReadPitches.push_back(fNotes.size());
  fNotes.push_back(n);
}

void NoteRec::readPitches(const song::Engine& engine) {
  size_t pending = 0;
  for (const size_t index : fReadPitches) {
    auto& n = fNotes[index];
    const int pitch = engine.recordedPitch(n.attack);
    if (pitch == -1) fReadPitches[pending++] = index;
    else { n.magnetPitch = pitch; n.attack = 0; }
  }
  fReadPitches.resize(pending);
}

void NoteRec::noteOff(const std::string& track, int p, double beat, int pass, uint64_t owner) {
  for (auto it = fNotes.rbegin(); it != fNotes.rend(); ++it)
    if (it->open && it->p == p && it->track == track && it->owner == owner) {
      it->open = false;
      const bool wrapped = fLoop && (pass > it->pass || beat < it->s);  // held over the loop's end: it ends there
      it->e = wrapped || !std::isfinite(beat) ? (fLoop ? fB : it->s + 0.25) : beat;
      if (fPunch) it->e = std::min(it->e, fOut);
      it->e = std::max(it->e, it->s + 1 / 64.0);
      return;
    }
}

void NoteRec::expr(const std::string& track, int p, char kind, double v, double beat, int pass) {
  if (!std::isfinite(beat)) return;
  for (auto it = fNotes.rbegin(); it != fNotes.rend(); ++it) {
    if (!it->open || it->p != p || it->track != track) continue;
    if (fLoop && pass > it->pass) return;  // held over the loop's end: the note ends there
    auto& L = kind == 'b' ? it->bend : kind == 's' ? it->slide : it->press;
    beat = std::max(beat, it->s);
    if (!L.empty() && beat - L.back().first < 0.01) L.back().second = (float)v;  // finer than anyone hears or sees
    else L.emplace_back(beat, (float)v);
    return;
  }
}

// What a finger did over its note as the note's own slide and pressure (nex: ps semitones, pp 0..1, pt its place on the pad 0..1, each [part of the note,
// value]), with only the points that matter: a straight stretch keeps its two ends (Douglas-Peucker).
fm::Value exprOf(const RecNote& r) {
  auto list = [&](const std::vector<std::pair<double, float>>& in, float tolerance, double still) {
    std::vector<std::pair<double, double>> P;
    const double len = std::max(1e-6, r.e - r.s);
    for (auto& [b, v] : in) {
      const double t = std::clamp((b - r.s) / len, 0.0, 1.0);
      if (P.empty() && t > 0.01) {  // not bent until now; a press counts from the start, as it is heard
        P.push_back({0, still < 0 ? v : still});
        if (still >= 0) P.push_back({t - 0.002, still});
      }
      if (!P.empty() && t <= P.back().first) P.back().second = v;
      else P.push_back({t, v});
    }
    if (P.empty()) return fm::Value();
    if (P.back().first < 1) P.push_back({1, P.back().second});
    std::vector<char> keep(P.size(), 0);
    keep.front() = keep.back() = 1;
    std::vector<std::pair<size_t, size_t>> todo{{0, P.size() - 1}};
    while (!todo.empty()) {
      const auto [a, b] = todo.back();
      todo.pop_back();
      double worst = tolerance;
      size_t at = 0;
      for (size_t i = a + 1; i < b; ++i) {
        const double w = P[a].second + (P[b].second - P[a].second) * (P[i].first - P[a].first) / std::max(1e-9, P[b].first - P[a].first);
        if (std::fabs(P[i].second - w) > worst) { worst = std::fabs(P[i].second - w); at = i; }
      }
      if (at) { keep[at] = 1; todo.push_back({a, at}); todo.push_back({at, b}); }
    }
    std::vector<fm::Value> out;
    for (size_t i = 0; i < P.size(); ++i)
      if (keep[i]) out.push_back(fm::makeArr({fm::Value::num(std::round(P[i].first * 1e4) / 1e4), fm::Value::num(std::round(P[i].second * 1e3) / 1e3)}));
    return fm::makeArr(std::move(out));
  };
  fm::Value x = fm::emptyObj();
  bool any = false;
  if (std::any_of(r.bend.begin(), r.bend.end(), [](auto& q) { return std::fabs(q.second) > 0.02f; })) { x = fm::objWith(x, fm::key("ps"), list(r.bend, 0.03f, 0)); any = true; }
  if (!r.press.empty()) { x = fm::objWith(x, fm::key("pp"), list(r.press, 0.02f, -1)); any = true; }
  if (std::any_of(r.slide.begin(), r.slide.end(), [](auto& q) { return std::fabs(q.second - .5f) > 0.01f; })) { x = fm::objWith(x, fm::key("pt"), list(r.slide, 0.015f, -1)); any = true; }
  return any ? fm::objWith(fm::emptyObj(), fm::key("nex"), x) : fm::Value();
}

bool NoteRec::pending() const {
  for (auto& n : fNotes) if (!n.open) return true;
  return false;
}

static fm::Value recordedNote(const RecNote& note) {
  fm::Value raw = exprOf(note);
  if (note.magnetPitch >= 0)
    raw = fm::objWith(raw.isObj() ? raw : fm::emptyObj(), fm::key("kmPlayed"),
                      fm::makeArr({fm::Value::num(note.p), fm::Value::num(note.magnetPitch)}));
  return raw;
}

// The group a play style is written to (task PS1). A slow line stays on its own track.
static const char* groupOf(style::Style st) {
  switch (st) {
    case style::Style::Run:
    case style::Style::Repeat: return "Runs";
    case style::Style::Chord:
    case style::Style::Stab: return "Chords";
    case style::Style::Pad: return "Pads";
    case style::Style::Line: break;
  }
  return "";
}

std::string NoteRec::styleTrack(song::Song& s, const std::string& from, const char* group) {
  const std::string key = from + "/" + group;
  if (auto it = fStyleTrack.find(key); it != fStyleTrack.end() && s.trackIndex(it->second) >= 0) return it->second;
  // the mark on the track, not its name: a track of yours that happens to be called "... Pads" is never written to
  for (int i = 0; i < (int)s.tracks.size(); ++i) {
    const fm::Value m = s.trackValue(i).get("styleOf");
    if (m.isStr() && m.str() == key) return fStyleTrack[key] = s.tracks[(size_t)i].id;
  }
  const int ti = s.trackIndex(from);
  if (ti < 0 || !styleMake) return "";
  const std::string base = s.tracks[(size_t)ti].name;
  const std::string name = (base.empty() ? "" : base + " ") + group;
  joinUndo(s);
  const auto ids = s.duplicateTracks({ti});  // a copy with the instrument; its clips go, the new notes are its own
  if (ids.empty()) return "";
  const int ni = s.trackIndex(ids[0]);
  if (ni < 0) return "";
  s.editTracks({ni}, "Split by play style", [&key](fm::Value& t) {
    t = fm::objWith(fm::objWith(t, fm::key("clips"), fm::makeArr({})), fm::key("styleOf"), fm::Value::str(key));
  });
  s.renameTrack(ni, name);
  wrote(s);
  fStyleTrack[key] = ids[0];
  return ids[0];
}

// Each finished note goes to the track of its play style. The player's limits are read from the same notes.
void NoteRec::splitByStyle(song::Song& s, std::map<std::string, std::vector<RecNote>>& by) {
  std::map<std::string, std::vector<RecNote>> out;
  for (auto& [id, list] : by) {
    const int from = s.trackIndex(id);
    // a drum kit stays whole: hits struck together and rolls are how drums are played, not other sounds
    if (from < 0 || list.empty() || song::playsAsKit(std::string(s.trackValue(from).get("inst").get("preset").str()), s.tracks[(size_t)from].name)) {
      out[id].insert(out[id].end(), list.begin(), list.end());
      continue;
    }
    std::vector<style::Hit> hits;
    for (auto& r : list) hits.push_back({r.s, r.e, r.p, r.v});
    const std::vector<style::Style> st = style::classify(hits, styles.profile());
    styles.add(hits);
    for (size_t i = 0; i < list.size(); ++i) {
      const char* g = groupOf(st[i]);
      const std::string target = *g ? styleTrack(s, id, g) : std::string();
      out[target.empty() ? id : target].push_back(list[i]);
    }
  }
  by = std::move(out);
}

std::string NoteRec::clipFor(song::Song& s, int ti, double beat) {
  const song::Track& t = s.tracks[(size_t)ti];
  const song::Clip* at = nullptr;
  for (auto& c : t.clips)
    if (c.midi && beat >= c.start - 1e-6 && beat < c.start + c.len - 1e-6 && (!at || at->mute)) at = &c;
  if (at) return at->id;
  // this recording's clip goes on when nothing lies between it and the note
  auto mine = fClip.find(t.id);
  if (mine != fClip.end())
    for (auto& c : t.clips) {
      if (c.id != mine->second || c.start > beat) continue;
      bool clear = true;
      for (auto& o : t.clips) if (o.id != c.id && o.start > c.start && o.start <= beat) clear = false;
      if (clear) return c.id;
    }
  const song::SigMap::Pos bar = s.sigs.pos(std::max(0.0, beat));
  double a = bar.start, b = a + bar.len;
  if (fLoop && beat >= fA && beat < fB) { a = fA; b = fB; }
  for (auto& c : t.clips) {
    if (c.start + c.len <= beat + 1e-6) a = std::max(a, c.start + c.len);
    else if (c.start > beat) b = std::min(b, c.start);
  }
  joinUndo(s);
  const std::string id = s.addMidiClip(ti, a, b - a, "Record notes");
  if (id.empty()) return "";
  wrote(s);
  fClip[t.id] = id;
  return id;
}

void NoteRec::fitClips(song::Song& s, double a, double b) {
  for (auto& [track, id] : fClip) {
    int t, ci;
    if (!s.findClip(id, t, ci)) continue;
    const song::Clip c = s.tracks[(size_t)t].clips[(size_t)ci];
    double from = std::min(a, c.start), to = std::max(b, c.start + c.len);
    for (auto& o : s.tracks[(size_t)t].clips) {
      if (o.id == id) continue;
      if (o.start + o.len <= c.start + 1e-6) from = std::max(from, o.start + o.len);
      if (o.start >= c.start + c.len - 1e-6) to = std::min(to, o.start);
    }
    if (from > c.start - 1e-6 && to < c.start + c.len + 1e-6) continue;
    joinUndo(s);
    s.setClipEdges(id, from, to - from, false);
    wrote(s);
  }
}

void NoteRec::joinUndo(song::Song& s) {
  if (fMine && s.store().seq() == fSeq) { s.amendNext(); return; }
  fMine = false;
  fUndo0 = s.history().undoSteps().size();
}
void NoteRec::wrote(song::Song& s) {
  s.amendNext(false);  // when nothing was written after joinUndo, the next change is a step of its own
  fMine = true;
  fSeq = s.store().seq();
}
void NoteRec::finish(song::Song& s, const std::string& label) {
  if (fMine && s.store().seq() == fSeq && !s.squashSince(fUndo0, label) && s.undoLabel() != label) {
    const fm::Value after = s.value();  // one step already, under another name
    s.undo();
    s.restore(after, label);
  }
  fMine = false;
  fNotes.clear();
  fReadPitches.clear();
}

// the notes of one track as takes; the ones that are none (before the loop, one recording over nothing) stay in `list`
bool NoteRec::writeTakes(song::Song& s, int ti, std::vector<RecNote>& list, double end, int endPass) {
  auto notes = [&](std::vector<RecNote>& ns, double a) {  // as a clip's notes, from song beat a
    std::vector<pr::Note> v;
    for (auto& r : ns) { pr::Note n; n.s = r.s; n.l = r.e - r.s; n.p = r.p; n.v = r.v; n.raw = recordedNote(r); v.push_back(n); }
    if (quantize) {
      pr::QOpts o = q;
      o.base = 0;
      if (o.src == 2) o.src = 0;
      v = pr::quantize(v, {}, o, snap);
    }
    for (auto& n : v) n.s -= a;
    return v;
  };
  auto clip = [](double a, double b, std::vector<pr::Note> ns) {
    for (auto& n : ns) { n.s = std::max(0.0, n.s); n.l = std::max(1 / 64.0, std::min(n.l, b - a - n.s)); }
    auto w = [](const fm::Value& o, const char* k, fm::Value v) { return fm::objWith(o, fm::key(k), std::move(v)); };
    fm::Value c = w(w(w(fm::emptyObj(), "start", fm::Value::num(a)), "len", fm::Value::num(b - a)), "off", fm::Value::num(0));
    return w(c, "notes", song::Song::notesValue(ns, nullptr));
  };
  std::vector<takes::NewTake> in;
  size_t n = 0;
  if (fLoop) {
    std::map<int, std::vector<pr::Note>> by;
    std::vector<RecNote> rest, mine;
    for (auto& r : list) (r.s >= fA - 1e-6 && r.s < fB - 1e-6 ? mine : rest).push_back(r);
    for (auto& r : mine) {
      std::vector<RecNote> one{r};
      pr::Note x = notes(one, fA)[0];
      int k = r.pass;
      if (x.s >= fB - fA - 1e-6) { x.s = 0; x.l = std::max(1 / 64.0, x.l); if (k < endPass) ++k; }  // snapped onto the loop's end: the next pass's first beat
      by[k].push_back(x);
    }
    for (auto& [k, ns] : by) {
      const double a = k == 0 ? std::max(fA, std::floor(fFrom)) : fA, b = k == endPass && std::isfinite(end) ? std::clamp(std::ceil(end), a + 1, std::max(a + 1, fB)) : fB;
      for (auto& x : ns) x.s -= a - fA;
      in.push_back({a, b, {clip(a, b, ns)}});
      n += ns.size();
    }
    if (in.empty() || (in.size() == 1 && !takes::stacks(s, ti, in[0].a, in[0].b, true))) return false;
    list = std::move(rest);
  } else {
    double last = end;
    for (auto& r : list) last = std::isfinite(last) ? std::max(last, r.e) : r.e;
    const double a = fPunch ? fIn : std::floor(fFrom + 1e-6), b = fPunch ? fOut : std::max(a + 1, std::ceil(last - 1e-6));
    if (!takes::stacks(s, ti, a, b, true)) return false;
    in.push_back({a, b, {clip(a, b, notes(list, a))}});
    n = list.size();
    list.clear();
  }
  joinUndo(s);
  const int made = takes::add(s, ti, in, "Record notes");
  wrote(s);
  fTakes = std::max(fTakes, made);
  fWritten += (int)n;
  return true;
}

std::vector<std::string> NoteRec::write(song::Song& s, bool final, double beat, int pass) {
  if (lanes && !final) return {};  // the takes are made at the end
  if (final)
    for (auto& n : fNotes)
      if (n.open) {
        n.open = false;
        n.e = fLoop && (pass > n.pass || !(beat >= n.s)) ? fB : std::isfinite(beat) ? beat : n.s + 0.25;
        if (fPunch) n.e = std::min(n.e, fOut);
        n.e = std::max(n.e, n.s + 1 / 64.0);
      }
  std::map<std::string, std::vector<RecNote>> by;
  std::vector<RecNote> keep;
  for (auto& n : fNotes) (n.open || (!final && n.attack) ? keep : by[n.track]).push_back(n);
  fNotes = std::move(keep);
  fReadPitches.clear();
  for (size_t i = 0; i < fNotes.size(); ++i) if (fNotes[i].attack) fReadPitches.push_back(i);
  if (splitStyles) splitByStyle(s, by);
  std::vector<std::string> changed;
  for (auto& [id, list] : by) {
    const int ti = s.trackIndex(id);
    if (ti < 0) continue;
    if (lanes && writeTakes(s, ti, list, beat, pass)) {
      changed.push_back(id);
      if (list.empty()) continue;
    }
    std::vector<pr::Note> ns;
    for (auto& r : list) {
      pr::Note n;
      n.s = r.s; n.l = r.e - r.s; n.p = r.p; n.v = r.v;
      n.raw = recordedNote(r);
      ns.push_back(n);
    }
    if (quantize) {
      pr::QOpts o = q;
      o.base = 0;            // the notes are in song beats here
      if (o.src == 2) o.src = 0;
      ns = pr::quantize(ns, {}, o, snap);
    }
    std::map<std::string, std::vector<pr::Note>> into;
    for (pr::Note n : ns) {
      n.s = std::max(0.0, n.s);
      if (fLoop && n.s >= fB - 1e-6) {  // played just before the loop's end and snapped onto it: the first beat of the loop
        n.s -= fB - fA;
        n.l = std::max(n.l, 1 / 64.0);
      }
      const std::string c = clipFor(s, ti, n.s);
      if (c.empty()) continue;
      into[c].push_back(n);
    }
    for (auto& [cid, add] : into) {
      int t, ci;
      if (!s.findClip(cid, t, ci)) continue;
      const song::Clip clip = s.tracks[(size_t)t].clips[(size_t)ci];
      double limit = 1e12;  // the next clip on the track: notes and the clip end there
      for (auto& o : s.tracks[(size_t)t].clips) if (o.id != cid && o.start > clip.start + 1e-6) limit = std::min(limit, o.start);
      std::vector<pr::Note> all = s.clipNotes(cid);
      for (pr::Note n : add) {
        const double end = std::min({n.s + n.l, limit, fLoop && n.s < fB ? fB : 1e12});
        n.l = std::max(1 / 64.0, end - n.s);
        n.s = n.s - clip.start + clip.off;
        // the same key at the same place (overdub over itself): the new one takes its place
        all.erase(std::remove_if(all.begin(), all.end(), [&](const pr::Note& o) { return o.p == n.p && std::fabs(o.s - n.s) < 0.02; }), all.end());
        all.push_back(n);
        ++fWritten;
      }
      joinUndo(s);
      if (!s.setClipNotes(cid, all, false, "Record notes")) continue;
      wrote(s);
      if (s.findClip(cid, t, ci)) {
        const song::Clip& now = s.tracks[(size_t)t].clips[(size_t)ci];
        if (now.start + now.len > limit + 1e-6) {
          joinUndo(s);
          s.setClipEdges(cid, now.start, limit - now.start, false);
          wrote(s);
        }
      }
      if (std::find(changed.begin(), changed.end(), id) == changed.end()) changed.push_back(id);
    }
  }
  return changed;
}

}  // namespace fn::files
