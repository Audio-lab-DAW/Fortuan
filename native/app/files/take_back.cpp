// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a recording that a crash or a power cut left behind goes back into its song (take_safe.h).
#include <algorithm>
#include <cmath>
#include <map>

#include "arrange/arrange.h"
#include "arrange/takes.h"
#include "files/files.h"
#include "song/song.h"

namespace fn::files {

// Each take becomes a clip where it was recorded, on its own track, as if Record had just ended; what lies there now stays
// as a take. One undo step. How many came back.
int FileServices::putBack(const LostTakes& l, std::string& err) {
  song::Song* s = fArr ? fArr->song() : nullptr;
  if (!s) return 0;
  NoteRec one;
  std::map<std::string, std::string> made;  // a track that is not in the song (any more) -> the new one for it
  int n = 0, first = -1;
  for (const LostTakes::Take& t : l.takes) {
    Pcm p;
    if (!readAudio(t.wav, p, err) || p.L.empty()) continue;
    const std::string buf = s->addRecording(p.L, p.R, p.sr, err);
    if (buf.empty()) continue;
    double at = std::isfinite(t.beat) ? s->tempo.unline(t.beat) : 0, pre = t.pre;  // the engine counts in even beats
    if (at < 0) { pre += -s->tempo.secOf(at); at = 0; }
    if (pre > p.frames() / p.sr - 0.05) continue;
    auto m = made.find(t.track);
    int track = s->trackIndex(m == made.end() ? t.track : m->second);
    if (track >= 0 && (!s->tracks[(size_t)track].sound() || s->tracks[(size_t)track].frozen)) track = -1;
    const std::string name = "Take " + std::to_string(std::max(1, t.n));
    std::string clip;
    one.joinUndo(*s);
    if (track < 0) {
      clip = s->addAudioTrack((int)s->tracks.size() - 1, t.name.empty() || t.track == "new" ? "Recording" : t.name, buf, at, name, "Bring back recording", &track);
      if (track >= 0) made[t.track] = s->tracks[(size_t)track].id;
    } else clip = s->addAudioClip(track, buf, at, name);
    one.wrote(*s);
    if (clip.empty()) continue;
    if (pre > 0) { one.joinUndo(*s); hideEarly(clip, pre); one.wrote(*s); }
    one.joinUndo(*s);
    takes::recorded(*s, track, clip, false, 0, 0, "Bring back recording");
    one.wrote(*s);
    ++n;
    if (first < 0) first = track;
  }
  if (!n) return 0;
  one.finish(*s, "Bring back recording");
  fArr->edited(true);
  fArr->selectTrack(first);
  return n;
}

}  // namespace fn::files
