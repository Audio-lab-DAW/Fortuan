// Fortuan Native: the assistant says what it hears (ears.h): the selected or named track, or the song, rendered and listened to.
// It never changes anything.
#include <atomic>

#include "ai/ai.h"
#include "ai/ear.h"
#include "ai/ears.h"
#include "ai/rx.h"
#include "ai/studio.h"
#include "samples/sound_model.h"
#include "song/song.h"

namespace fn::ai {
namespace {

// id "" = the whole song
std::string tell(Studio& S, const std::string& id) {
  if (!S.song()) return "Open a song first, then I can listen to it.";
  const std::string models = S.ai.dir + "/models", platform = S.ai.platform;
  return S.listen("Listening…", [id, models, platform](Ear& ear) -> Studio::Then {
    std::vector<std::string> ids;
    if (!id.empty()) ids = {id};
    const Ear::Span w = ear.busiest(16, ids);
    const Audio a = ear.render(ear.song, ids, w.from, w.to, id.empty());
    if (ear.off()) return nullptr;
    std::string name = "the song";
    if (!id.empty()) { const Edit e(ear.song); name = e.name(e.track(id)); }
    Ears e = listenTo(a, id.empty() ? "" : name);
    std::string note;
    if (!e.level.silent()) {
      auto m = smp::testSoundModel ? smp::testSoundModel() : std::make_shared<smp::SoundModel>(models, platform, nullptr);
      if (!m->installed()) note = "\nSwitch on Search by sound in the Samples tab, then I can also say what it sounds like.";
      else {
        std::string err;
        const std::atomic<bool> go{false};
        if (!m->ready(nullptr, go, err) || !judgeSound(*m, a, [&ear] { return ear.off(); }, e, err)) note = "\nThe sound model did not answer: " + err + ".";
      }
    }
    if (ear.off()) return nullptr;
    const std::string said = "I listened to " + name + ", " + w.where + ".\n" + describeEars(e, id.empty(), ear.bpm) + note;
    return [said] { return said; };
  });
}

std::string selectedId(const Studio& S) {
  if (!S.song()) return "";
  const Edit e(S.song()->value());
  const int i = S.selectedTrack();
  return i >= 0 && i < (int)e.tracks.size() ? e.id(i) : std::string();
}

std::string rule(Studio& S, const std::string& text) {
  const std::string s = rxErase(trimText(lowerText(text)), "^please\\s+|[.?!]+$");
  if (!rx(s, "\\bwhat (do|can|are) you hear(ing)?\\b|\\bwhat does (this|it|the [\\w ]+) sound like\\b|^(listen to|describe) (this|the selected)( (track|sound))?$|^describe (the|this|my) (song|track|sound)$")) return "";
  if (rx(s, "\\bsong\\b|\\bmix\\b") || rx(s, "\\bwhat (do|can|are) you hear(ing)?$")) return tell(S, "");
  if (S.song()) {
    const std::vector<std::string> named = S.find(Edit(S.song()->value()), s);
    if (!named.empty()) return tell(S, named.front());
  }
  return tell(S, selectedId(S));
}

}  // namespace

void addHearSkills(Studio& st) {
  Studio* S = &st;
  Skill s;
  s.id = "hear";
  s.title = "What I hear";
  s.menu = {{"Mix", "Listen", "What do you hear?"}, {"Mix", "Listen", "Describe this track"}};
  s.local = [S](const std::string& t) { return rule(*S, t); };
  s.sys = [] { return std::string("Hearing: listen_to says what a track or the song sounds like (words from a model on this computer) and what was measured. It never changes anything."); };
  s.tools = {{"listen_to", "Listen to one track, or the whole song when no track is given: what it sounds like, style, feel, key, loudness, tone and width.", toolSchema({{"track", "string", "default the whole song"}}),
              [S](const Json& in) {
                if (!S->song()) return std::string("Open a song first.");
                if (in.get("track").empty()) return tell(*S, "");
                const Edit e(S->song()->value());
                return tell(*S, S->trackArg(e, Json(in.get("track"))));
              }}};
  st.ai.skills.add(std::move(s), true);
}

}  // namespace fn::ai
