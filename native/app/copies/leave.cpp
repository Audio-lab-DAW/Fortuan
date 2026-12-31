// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: before a song goes to somebody else, does it carry copies of plug-ins? Makers have rules about recordings of
// their sounds, so the user says yes once for each plug-in and song (docs/native-ui/changeable-copies.md, "To somebody else").
#include <algorithm>
#include <cctype>

#include "arrange/arrange.h"
#include "copies/copies.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "devices/song_link.h"
#include "json.h"
#include "rest/rest_util.h"
#include "song/song.h"

namespace fn::copies {
using fm::Value;
namespace {
constexpr const char* kSaid = "copiesGo";  // view value: the plug-ins whose copies may go along with this song
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }
bool strict(const Value& plug) {  // makers whose licence says no to passing on recorded sounds as an instrument
  std::string s = text(plug.get("maker")) + " " + text(plug.get("name"));
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  for (const char* w : {"native instruments", "spectrasonics", "kontakt", "omnisphere", "keyscape", "trilian", "massive", "fm8", "battery 4", "reaktor"}) if (s.find(w) != std::string::npos) return true;
  return false;
}
// tracks whose copy was made here: one that came from somebody else went along already
struct Part { int track; std::string fx; };  // fx "": its instrument
std::vector<Part> mine(const song::Song& S) {
  std::vector<Part> v;
  for (int i = 0; i < (int)S.tracks.size(); ++i) {
    if ((S.isCopy(i) || S.hasSpare(i)) && S.plugHere(i)) v.push_back({i, ""});
    if (S.tracks[(size_t)i].frozen) continue;  // takes of the track are its own sound
    for (const song::Fx& x : S.tracks[(size_t)i].fx) if ((S.isFxCopy(i, x.id) || S.hasFxSpare(i, x.id)) && S.fxPlugHere(i, x.id)) v.push_back({i, x.id});
  }
  return v;
}
Value plugOf(const song::Song& S, const Part& at) {
  if (!at.fx.empty()) return S.fxPlug(at.track, at.fx);
  const int i = at.track;
  const Value I = S.trackValue(i).get("inst"); return dev::songPlug(S.isCopy(i) ? I.get("orig") : I);
}
}  // namespace

void leave(AppCore& app, std::function<void(bool go)> then) {
  song::Song* S = rest::songOf(app);
  if (!S) { then(true); return; }
  const Value said = S->viewValue(kSaid);
  std::vector<std::string> names;
  bool no = false;
  for (const Part& i : mine(*S)) {
    const Value p = plugOf(*S, i);
    const std::string n = text(p.get("name"));
    if (!said.get(n).isNull() || std::find(names.begin(), names.end(), n) != names.end()) continue;
    names.push_back(n);
    no = no || strict(p);
  }
  if (names.empty()) { then(true); return; }
  std::string list;
  for (size_t i = 0; i < names.size(); ++i) list += (i ? i + 1 == names.size() ? " and " : ", " : "") + names[i];
  AppCore* ap = &app;
  ui::openDialog(app.ui(), "Send copies of " + list + "?",
                 std::string("With them others can turn dials without the plug-in. ") +
                     (no ? "Native Instruments and Spectrasonics do not allow passing on recordings of their sounds like this." : "Some makers do not allow passing on recordings of their sounds.") +
                     "\n\nWithout: copies are taken out of this song, and others hear the finished track.",
                 {"Cancel", "Without copies", "Send copies"}, [ap, names, then](int b) {
    song::Song* S = rest::songOf(*ap);
    if (!S || b <= 0) { then(false); return; }
    if (b == 2) {
      Value v = S->viewValue(kSaid);
      if (!v.isObj()) v = fm::emptyObj();
      for (const std::string& n : names) v = fm::objWith(v, fm::key(n), Value::boolean(true));
      S->setViewValue(kSaid, v, false);
    } else {
      bool played = false;
      for (const Part& i : mine(*S)) {
        if (std::find(names.begin(), names.end(), text(plugOf(*S, i).get("name"))) == names.end()) continue;
        if (i.fx.empty()) {
          if (S->isCopy(i.track)) played = unfreeze(*ap, i.track) || played;
          S->dropSpare(i.track);
        } else {
          if (S->isFxCopy(i.track, i.fx)) played = realFxBack(*ap, i.track, i.fx) || played;
          S->dropFxSpare(i.track, i.fx);
        }
      }
      ap->arrangement()->edited(true);
      if (played) {  // the plug-ins have to load and get their dials first
        ap->ui().notify("Copies are out, the plug-ins play again. Now send once more", 1);
        then(false);
        return;
      }
    }
    then(true);
  });
}

}  // namespace fn::copies
