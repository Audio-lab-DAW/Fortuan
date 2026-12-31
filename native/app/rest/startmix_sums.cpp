// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Start my mix, the proposals (startmix.h). Pure: measurements in, a list out.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "rest/startmix.h"

namespace fn::rest {

namespace {
std::string db1(double v) { char b[24]; std::snprintf(b, sizeof b, "%+.1f dB", v); return b; }
std::string n0(double v) { return std::to_string((int)std::lround(v)); }
// how loud a part stands against the anchor (LU): a song around its voice, or a track around its kick (as balance_mix)
double place(const std::string& r, bool voice) {
  struct P { const char* role; double club, song; };
  static const P all[] = {{"kick", 0, -1}, {"drums", 0, -1}, {"snare", -2, -2}, {"bass", -2, -3}, {"sub", -2, -3}, {"vocal", -3, 0}, {"lead", -5, -6}, {"chords", -8, -9},
                          {"keys", -8, -9}, {"pluck", -8, -9}, {"synth", -8, -9}, {"other", -9, -10}, {"hats", -9, -10}, {"pad", -11, -12}, {"perc", -11, -12}, {"fx", -14, -14}};
  for (auto& p : all) if (r == p.role) return voice ? p.song : p.club;
  return -9;
}
}  // namespace

std::vector<Proposal> startProposals(const MixSnap& m, const std::vector<TrackInfo>& tracks, const std::vector<StartTrack>& about, const std::vector<Finding>& findings) {
  std::vector<Proposal> out;
  auto per = [&](size_t i) -> const MixSnap::Per* {
    const int k = m.find(tracks[i].id);
    return k >= 0 && !m.per[k].silent && !tracks[i].bus && m.per[k].outLufs > -70 ? &m.per[k] : nullptr;
  };
  auto nameOf = [&](const std::string& id) { for (auto& t : tracks) if (t.id == id) return t.name; return std::string(); };

  // ---- levels: every part against the voice, else the kick, else the loudest
  int anchor = -1;
  auto first = [&](const char* role) { for (size_t i = 0; i < tracks.size() && i < about.size(); ++i) if (anchor < 0 && about[i].role == role && per(i)) anchor = (int)i; };
  first("vocal");
  const bool voice = anchor >= 0;
  for (const char* r : {"kick", "drums", "bass", "sub"}) first(r);
  if (anchor < 0) for (size_t i = 0; i < tracks.size(); ++i) if (per(i) && (anchor < 0 || per(i)->outLufs > per((size_t)anchor)->outLufs)) anchor = (int)i;
  if (anchor >= 0) {
    const double ref = per((size_t)anchor)->outLufs - place(about[(size_t)anchor].role, voice);
    for (size_t i = 0; i < tracks.size() && i < about.size(); ++i) {
      const MixSnap::Per* p = per(i);
      if (!p || (int)i == anchor || tracks[i].volLane || tracks[i].vol < 1e-4) continue;
      const double want = ref + place(about[i].role, voice) - p->outLufs;
      // at most 6 dB, and never past the fader's top
      const double by = std::round(std::min(std::clamp(want, -6.0, 6.0), 20 * std::log10(1.25 / tracks[i].vol)) * 2) / 2;
      if (std::fabs(by) < 1.5) continue;
      Proposal q;
      q.what = Proposal::Level;
      q.track = tracks[i].id;
      q.amount = by;
      q.title = tracks[i].name + ": fader " + db1(by);
      q.why = (by > 0 ? "Sits low against " : "Sits loud against ") + tracks[(size_t)anchor].name + ".";
      out.push_back(std::move(q));
    }
  }
  // ---- EQ: what Check my mix would cut
  for (auto& f : findings) {
    if ((f.fix != Finding::LowCut && f.fix != Finding::Dip) || f.tracks.empty()) continue;
    Proposal q;
    q.what = f.fix == Finding::LowCut ? Proposal::LowCut : Proposal::Dip;
    q.track = f.tracks[0];
    q.hz = f.hz;
    q.amount = f.amount;
    q.title = nameOf(q.track) + (q.what == Proposal::LowCut ? ": low cut at " + n0(f.hz) + " Hz" : ": " + n0(f.amount) + " dB dip at " + n0(f.hz) + " Hz");
    q.why = f.title + ".";
    out.push_back(std::move(q));
  }
  // ---- dynamics: parts whose peaks stand far over their loudness, drums left alone
  for (size_t i = 0; i < tracks.size() && i < about.size(); ++i) {
    const MixSnap::Per* p = per(i);
    const std::string& r = about[i].role;
    if (!p || about[i].compressed || (r != "vocal" && r != "bass" && r != "sub" && r != "keys" && r != "chords" && r != "lead" && r != "synth" && r != "pluck")) continue;
    const double crest = p->peakDb - p->lufs;
    if (crest < (r == "vocal" || r == "bass" ? 14 : 17)) continue;
    Proposal q;
    q.what = Proposal::Comp;
    q.track = tracks[i].id;
    q.amount = std::round(std::clamp(p->peakDb - 8, -40.0, -6.0));
    q.ratio = r == "vocal" ? 3 : 2.5;
    q.attack = r == "vocal" ? 10 : 20;
    q.release = 160;
    q.style = r == "vocal" || r == "bass" || r == "sub" ? "opto" : "clean";
    q.title = tracks[i].name + ": compressor, " + (q.style == "opto" ? "Optical, " : "") + (r == "vocal" ? "3:1" : "2.5:1");
    q.why = "Its peaks stand " + n0(crest) + " dB over its loudness.";
    out.push_back(std::move(q));
  }
  return out;
}

}  // namespace fn::rest
