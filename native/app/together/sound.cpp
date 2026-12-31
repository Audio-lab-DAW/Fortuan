// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: finished sounds of a shared song (together.h). A track whose plug-in or device is not here plays the sound that
// came with it, so does one that is set to it by hand, and an offer can be listened to. What the engine gets changes, the song
// never does (song/finished.cpp). Nothing runs for it: it is looked at after a look, a Stop, an edit or a plug-in scan.
#include <algorithm>
#include <filesystem>

#include "../../model/json.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "files/files.h"
#include "frame/store.h"
#include "together/together.h"

namespace fn::together {
namespace fs = std::filesystem;
using fm::Value;
namespace {
fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string shaOf(const std::string& s) { return ai::sha256(s.data(), s.size()); }
}  // namespace

std::string Together::cacheDir() const { return fA.host().settingsDir() + "/together"; }

// the best finished sound anybody has of a track: made of the version that is here, at this tempo
const Part* Together::soundFor(const std::string& id) const {
  const auto r = fT->s.recs.find(id);
  const std::string piece = r == fT->s.recs.end() ? "" : r->second.part.piece, tempo = tempoKey(fSong->value());
  const Part* best = nullptr;
  int most = -1;
  auto look = [&](const Part& p, bool own) {
    if (p.sound.empty()) return;
    const int n = (p.soundOf == piece ? 4 : 0) + (p.tempo == tempo ? 2 : 0) + own;
    if (n > most) { most = n; best = &p; }
  };
  if (r != fT->s.recs.end()) look(r->second.part, true);
  for (auto& [who, p] : fT->s.people) if (auto x = p.parts.find(id); x != p.parts.end()) look(x->second, false);
  return best;
}
bool Together::soundFits(const std::string& id) {
  const Part* p = soundFor(id);
  const auto r = fT->s.recs.find(id);
  const auto c = cuts().parts.find(id);
  return p && r != fT->s.recs.end() && c != cuts().parts.end() && p->soundOf == r->second.part.piece && r->second.tone == c->second.toneHash && p->tempo == tempoKey(fSong->value());
}

// a sound as a file the engine plays: from this computer's own copy (so it is there without the folder), else from the folder
void Together::getSound(const std::string& sha, bool keep, std::function<void()> then) {
  if (fGetting.count(sha) || fNoSound.count(sha)) return;
  const std::string dir = fSong->audioDir(), cache = cacheDir();
  if (dir.empty()) return;
  fGetting.insert(sha);
  ++fExtra;
  run([this, w = fW, sha, keep, dir, cache, then]() -> std::function<void()> {
    std::string bytes, err;
    std::error_code ec;
    const fs::path own = u8(cache) / sha;
    bool here = fs::exists(own, ec) && frame::readFile(cache + "/" + sha, &bytes) && shaOf(bytes) == sha;
    Answer a;
    if (!here) a = w->share->get(sha, bytes);
    Stand s;
    bool ok = false;
    if (a) {
      std::vector<float> L, R;
      double sr = 48000;
      song::Audio au;
      au.enc = "flac";
      ok = song::decodeSound(bytes, au, L, R, sr, err) && !L.empty() && sr > 0;
      if (ok) {
        fs::create_directories(u8(dir), ec);
        s.wav = dir + "/fin_" + sha.substr(0, 24) + ".wav";
        s.secs = (double)L.size() / sr;
        ok = song::writeSound(s.wav, L, R, (int)std::lround(sr));
      }
      if (ok && keep && !here) { fs::create_directories(u8(cache), ec); frame::writeFileAtomic(cache + "/" + sha, bytes); }
    }
    return [this, w, sha, dir, s, ok, a, then] {
      --fExtra;
      if (ok) fHeard[dir + "/" + sha] = s;
      if (w != fW) return;
      fGetting.erase(sha);
      if (!ok && a) fNoSound.insert(sha);  // it can't be played; one that is still on its way is asked for again with the next look
      if (ok && then) then();
    };
  });
}
const Together::Stand* Together::heard(const std::string& sha) const {
  const auto i = fHeard.find(fSong->audioDir() + "/" + sha);
  std::error_code ec;
  return i != fHeard.end() && fs::exists(u8(i->second.wav), ec) ? &i->second : nullptr;
}

// which tracks play their finished sound now
void Together::stand() {
  if (!fT || !fSong) return;
  if (quiet()) { fStandLate = true; return; }  // not while it records, and never in Live
  fStandLate = false;
  std::map<std::string, std::string> want;
  std::set<std::string> missing;
  for (size_t i = 0; i < fSong->tracks.size(); ++i) {
    const song::Track& t = fSong->tracks[i];
    if (t.bus || t.group || t.frozen) { if (fT->play.erase(t.id)) store(); continue; }
    const bool lacks = fSong->devicesMissing((int)i);
    if (auto p = fT->play.find(t.id); p != fT->play.end()) {
      const std::string tone = cuts().parts.count(t.id) ? cuts().parts.at(t.id).toneHash : "";
      if (!soundFits(t.id)) {  // it was changed here, or came anew without a sound
        fT->play.erase(p);
        fBase.erase(t.id);
        store();
        if (!lacks) fA.fUi.notify(t.name + " plays live again", 0);
      } else if (p->second != tone || !fBase.count(t.id)) {
        if (p->second != tone) { p->second = tone; store(); }
        fBase[t.id] = fSong->value();
      }
    }
    if (!lacks && !fT->play.count(t.id)) continue;
    if (const Part* p = soundFor(t.id)) { want[t.id] = p->sound; if (lacks) missing.insert(t.id); }
  }
  bool other = false;
  auto& F = fSong->finished;
  for (auto it = F.begin(); it != F.end();) if (!want.count(it->first)) { it = F.erase(it); other = true; } else ++it;
  for (auto& [id, sha] : want) {
    const Stand* s = heard(sha);
    if (!s) { getSound(sha, true, [this] { stand(); }); continue; }
    const bool always = missing.count(id) > 0;
    auto f = F.find(id);
    if (f != F.end() && f->second.wav == s->wav && !f->second.still == always) continue;
    song::Finished x{s->wav, s->secs, nullptr};
    if (!always)  // chosen by hand: an edit is heard at once, and what is launched too
      x.still = [this, me = fSong](const Value& song, const std::string& track) {
        const auto b = fBase.find(track);
        return me == fSong && !me->liveOn && b != fBase.end() && !song.get("ses").get("sl").get(track).size() && sameTone(b->second, song, track) && tempoKey(b->second) == tempoKey(song);
      };
    F[id] = std::move(x);
    other = true;
  }
  std::set<std::string> kept;
  for (auto& [id, sha] : want) kept.insert(sha);
  if (kept != fT->kept) { fT->kept = std::move(kept); store(); sweep(); }
  if (other) { fA.fArr->sendAgain(); changed(); }
}

void Together::sweep() {  // the copies no song needs any more
  std::set<std::string> all;
  for (auto& [id, k] : fSongs) all.insert(k.kept.begin(), k.kept.end());
  std::error_code ec;
  std::vector<fs::path> gone;
  for (auto& e : fs::directory_iterator(u8(cacheDir()), ec)) if (const std::string n = e.path().filename().string(); pieceName(n) && !all.count(n)) gone.push_back(e.path());
  for (auto& p : gone) fs::remove(p, ec);
}

// after Stop, an edit or a value
void Together::settled() {
  if (!fT || !fSong) return;
  if (fListen) {
    if (fA.fArr->playing()) fListenPlays = true;
    else if (fListenPlays) stopListening();
  }
  if (fStandLate) return stand();
  if (fT->play.empty()) return;
  for (auto& [id, tone] : fT->play)
    if (const int i = fSong->trackIndex(id); i < 0 || (fSong->finished.count(id) && !fSong->playsFinished(i) && !fSong->liveOn)) return stand();
}

bool Together::finishedOf(const std::string& id) const { return fSong && fSong->playsFinished(fSong->trackIndex(id)); }
bool Together::missingHere(const std::string& id) const { return fSong && fSong->devicesMissing(fSong->trackIndex(id)); }
bool Together::canPlayFinished(const std::string& id) {
  if (!fT || !fSong) return false;
  const int i = fSong->trackIndex(id);
  if (i < 0 || fSong->tracks[(size_t)i].frozen || fSong->devicesMissing(i)) return false;
  return fT->play.count(id) || (soundFits(id) && !fSong->value().get("ses").get("sl").get(id).size());
}
bool Together::hasSound(const std::string& id) const { return fT && fSong && soundFor(id); }
bool Together::playsFinished(const std::string& id) const { return fT && fT->play.count(id); }
void Together::playFinished(const std::string& id, bool on) {
  if (!fT || !fSong) return;
  if (!on) { if (!fT->play.erase(id)) return; fBase.erase(id); }
  else {
    if (fA.fDevices) fA.fDevices->flush();
    if (!canPlayFinished(id)) return fA.fUi.notify("No finished sound of this version yet", 0);
    fT->play[id] = cuts().parts.at(id).toneHash;
    fBase[id] = fSong->value();
  }
  store();
  stand();
  changed();
}

// ---------------------------------------------------------------- listening to an offer
void Together::listen(const Offer& o) {
  if (!fT || !fSong || o.gone || (o.what.sound.empty() && o.wav.empty())) return;
  const bool again = listens(o);
  if (fListen) stopListening();
  if (again) return;
  if (quiet()) return fA.fUi.notify("Stop recording or Live first", 2);
  if (fSong->liveOn) return fA.fUi.notify("Leave Live page first", 2);
  fListen = o;
  fListenPlays = false;
  if (!o.set.empty()) { listenWav(*fListen); return changed(); }
  auto go = [this, sha = o.what.sound] {
    const Stand* s = fListen && fListen->what.sound == sha && fSong ? heard(sha) : nullptr;
    if (!s) return;
    if (quiet()) return stopListening();
    song::Song::Listen l;
    l.track = fListen->part;
    l.sound = {s->wav, s->secs, nullptr};
    // as loud as it is here; a track that is not here: as its maker has it
    const int i = fSong->trackIndex(l.track);
    const Value t = i >= 0 ? fSong->trackValue(i) : fPieces.count(fListen->what.piece) ? fPieces.at(fListen->what.piece) : Value();
    if (t.get("vol").isNum()) l.vol = t.get("vol").num();
    if (t.get("pan").isNum()) l.pan = t.get("pan").num();
    fSong->listenTo = l;
    fA.fArr->sendAgain();
    if (!fA.fArr->playing()) fA.fArr->play(fA.fArr->cursor());
    fListenPlays = true;
    changed();
  };
  if (heard(o.what.sound)) go();
  else {
    fNoSound.erase(o.what.sound);
    getSound(o.what.sound, false, go);
  }
  changed();
}
void Together::stopListening() {
  if (!fListen) return;
  fListen.reset();
  fListenPlays = false;
  if (fSong && fSong->listenTo) { fSong->listenTo.reset(); fA.fArr->sendAgain(); }
  changed();
}

}  // namespace fn::together
