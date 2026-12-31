// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: words that are sung or rapped (see vocals.h).
#include "song/vocals.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "core/ui/resources.h"
#include "scene.h"
#include "song/knobs.h"
#include "vocals.h"

namespace fn::song::vocals {
using fm::key;
using fm::Value;

namespace {
Value N(double x) { return Value::num(std::round(x * 1e6) / 1e6); }
double num(const Value& v, double d = 0) { return fm::vocals::numOr(v, d); }
Value with(const Value& o, const char* k, Value v) { return fm::objWith(o.isObj() ? o : fm::emptyObj(), key(k), std::move(v)); }
Value without(const Value& o, const char* k) { return o.find(k) ? fm::objWithout(o, key(k)) : o; }
std::string str(const Value& v) { return std::string(v.str()); }
std::vector<Value> items(const Value& a) {
  std::vector<Value> o;
  for (size_t i = 0; i < a.size(); ++i) o.push_back(a.at(i));
  return o;
}
bool isThroat(const Value& track) { return track.get("inst").get("preset").str() == "thrt"; }
int trackOf(const Song& s, const std::string& clip) {
  for (size_t t = 0; t < s.tracks.size(); ++t)
    for (const Clip& c : s.tracks[t].clips)
      if (c.id == clip) return (int)t;
  return -1;
}
double clipLen(const Value& c) { return std::max(1.0, num(c.get("len"), 4)); }

// the notes that sound, in time; of a chord the highest first. Places in the clip's own list
struct Spot {
  size_t at;
  double s, e;
  int p;
};
std::vector<Spot> spots(const std::vector<Value>& ns, double off, double len, bool topOnly) {
  std::vector<Spot> o;
  for (size_t i = 0; i < ns.size(); ++i) {
    const double s = num(ns[i].get("s")), l = num(ns[i].get("l"), .25);
    if (!fm::vocals::yes(ns[i].get("m")) && s >= off && s < off + len) o.push_back({i, s, s + l, (int)num(ns[i].get("p"), 60)});
  }
  std::stable_sort(o.begin(), o.end(), [](const Spot& a, const Spot& b) { return std::fabs(a.s - b.s) > .02 ? a.s < b.s : a.p > b.p; });
  if (topOnly) {
    std::vector<Spot> t;
    for (const Spot& x : o)
      if (t.empty() || x.s - t.back().s > .02) t.push_back(x);
    o = t;
  }
  return o;
}
Value lyOf(const vox::Syllable& y, int line, const Value& was) {
  Value v = was.isObj() ? was : fm::emptyObj();
  v = with(with(with(with(v, "t", Value::str(y.text)), "ph", Value::str(y.sounds())), "li", N(line)), "wi", N(y.wi));
  return y.stress ? with(v, "st", N(1)) : without(v, "st");
}
Value held(const Value& was, int line) {
  return with(without(without(without(was.isObj() ? was : fm::emptyObj(), "ph"), "t"), "st"), "li", N(line));
}

// which note begins each line: the lines go to phrases of about their own length, cut where the singer has most room to breathe
std::vector<size_t> phrases(const std::vector<Spot>& v, const std::vector<vox::Line>& lines) {
  const size_t n = v.size(), L = lines.size();
  std::vector<size_t> cut(L, 0);
  if (L < 2 || n < L) {
    for (size_t l = 0; l < L; ++l) cut[l] = std::min(l, n);
    return cut;
  }
  const double kNo = 1e18;
  std::vector<double> D((L + 1) * (n + 1), kNo);
  std::vector<size_t> B((L + 1) * (n + 1), 0);
  auto at = [&](size_t l, size_t i) { return l * (n + 1) + i; };
  auto rest = [&](size_t i) { return i == 0 || i >= n ? 0.0 : 2 * std::min(2.0, std::max(0.0, v[i].s - v[i - 1].e)) + .5 * std::min(2.0, v[i].s - v[i - 1].s); };
  D[at(0, 0)] = 0;
  for (size_t l = 1; l <= L; ++l) {
    const double want = (double)lines[l - 1].size();
    for (size_t i = l; i + (L - l) <= n; ++i)
      for (size_t j = l - 1; j < i; ++j) {
        if (D[at(l - 1, j)] >= kNo) continue;
        const double d = (double)(i - j) - want, c = D[at(l - 1, j)] + (d < 0 ? -d : .6 * d) - rest(i);
        if (c < D[at(l, i)]) D[at(l, i)] = c, B[at(l, i)] = j;
      }
  }
  size_t i = n;
  for (size_t l = L; l > 0; --l) cut[l - 1] = i = B[at(l, i)];
  return cut;
}

Value noteOf(const vox::Sung& q) {
  Value y = fm::emptyObj();
  if (q.sung) y = with(with(with(y, "t", Value::str(q.text)), "ph", Value::str(q.ph)), "wi", N(q.wi));
  y = with(y, "li", N(q.line));
  if (q.stress) y = with(y, "st", N(1));
  if (q.acc) y = with(y, "ac", N(1));
  if (q.bends) y = with(y, "bd", N(q.bend));
  const double whole = std::round(q.m);
  Value n = with(with(with(with(fm::emptyObj(), "s", N(q.b)), "l", N(q.l)), "p", N(std::clamp(whole, 0.0, 127.0))), "v", N(std::clamp((q.loud - .42) / .55, .1, 1.0)));
  return with(n, "ly", y);
}
Value notesValue(const std::vector<vox::Sung>& q, double off) {
  std::vector<Value> o;
  for (vox::Sung n : q) {
    n.b += off;
    o.push_back(noteOf(n));
  }
  return fm::makeArr(std::move(o));
}

// the syllables over the notes of a clip
Value spread(const Value& clip, const std::vector<vox::Line>& lines) {
  const double off = num(clip.get("off")), len = clipLen(clip);
  std::vector<Value> ns;
  for (const Value& n : items(clip.get("notes"))) {  // notes split for the text before this one are whole again
    if (!ns.empty() && fm::vocals::yes(n.get("ly").get("x"))) {
      Value& b = ns.back();
      const double end = num(b.get("s")) + num(b.get("l"), .25);
      if (std::fabs(end - num(n.get("s"))) < 1e-4 && num(b.get("p")) == num(n.get("p"))) {
        b = with(b, "l", N(num(b.get("l"), .25) + num(n.get("l"), .25)));
        continue;
      }
    }
    ns.push_back(n);
  }
  if (lines.empty()) {
    for (Value& n : ns) n = without(n, "ly");
    return with(clip, "notes", fm::makeArr(std::move(ns)));
  }
  std::vector<Spot> v = spots(ns, off, len, true);
  std::vector<size_t> cut = phrases(v, lines);
  for (size_t l = 0; l < lines.size() && !v.empty(); ++l) {
    const vox::Line& S = lines[l];
    size_t a = std::min(cut[l], v.size()), b = l + 1 < lines.size() ? std::min(cut[l + 1], v.size()) : v.size();
    if (a >= b) {  // no note left for this line: it shares the last ones
      if (l + 1 < lines.size() && cut[l + 1] >= v.size()) continue;
      a = b ? b - 1 : 0;
      if (l) continue;
    }
    while (b - a < S.size()) {  // the longest note gives half of itself
      size_t big = a;
      for (size_t i = a; i < b; ++i)
        if (v[i].e - v[i].s > v[big].e - v[big].s + 1e-6) big = i;
      Spot& g = v[big];
      if (g.e - g.s < 1. / 16) break;
      const double half = (g.e - g.s) / 2;
      Value n = with(with(ns[g.at], "l", N(half)), "s", N(g.s + half));
      n = without(with(n, "ly", with(without(n.get("ly"), "ph"), "x", N(1))), "id");
      ns[g.at] = with(ns[g.at], "l", N(half));
      ns.push_back(n);
      Spot h{ns.size() - 1, g.s + half, g.e, g.p};
      g.e = h.s;
      v.insert(v.begin() + (long)big + 1, h);
      ++b;
      for (size_t k = l + 1; k < cut.size(); ++k) ++cut[k];
    }
    for (size_t i = a; i < b; ++i) {
      const Value was = ns[v[i].at].get("ly");
      ns[v[i].at] = with(ns[v[i].at], "ly", i - a < S.size() ? lyOf(S[i - a], (int)l, was) : held(was, (int)l));
    }
  }
  std::stable_sort(ns.begin(), ns.end(), [](const Value& a, const Value& b) { return num(a.get("s")) != num(b.get("s")) ? num(a.get("s")) < num(b.get("s")) : num(a.get("p")) < num(b.get("p")); });
  return with(clip, "notes", fm::makeArr(std::move(ns)));
}

// the syllables over the notes in time, a phrase a line, none split: what is left over waits
Value relay(const Value& clip, const std::vector<vox::Line>& lines) {
  const double off = num(clip.get("off")), len = clipLen(clip);
  std::vector<Value> ns = items(clip.get("notes"));
  std::vector<Spot> v = spots(ns, off, len, true);
  std::vector<size_t> cut = phrases(v, lines);
  for (size_t l = 0; l < lines.size(); ++l) {
    const vox::Line& S = lines[l];
    const size_t a = std::min(cut[l], v.size()), b = l + 1 < lines.size() ? std::min(cut[l + 1], v.size()) : v.size();
    for (size_t i = a; i < b; ++i) {
      const Value was = ns[v[i].at].get("ly");
      ns[v[i].at] = with(ns[v[i].at], "ly", i - a < S.size() ? lyOf(S[i - a], (int)l, was) : held(was, (int)l));
    }
  }
  return with(clip, "notes", fm::makeArr(std::move(ns)));
}
void sortNotes(std::vector<Value>& ns) {
  std::stable_sort(ns.begin(), ns.end(), [](const Value& a, const Value& b) { return num(a.get("s")) != num(b.get("s")) ? num(a.get("s")) < num(b.get("s")) : num(a.get("p")) < num(b.get("p")); });
}
// the notes for these lines in clip beats, over `len` beats
std::vector<vox::Sung> compose(const Song& s, const std::string& id, double len, const std::vector<vox::Line>& lines, bool rap, int idea, int seed, const std::string& like) {
  const int ti = trackOf(s, id);
  const vox::Person& who = singerOf(ti < 0 ? Value() : s.value().get("tracks").at((size_t)ti));
  if (!rap) return vox::melody(lines, fitsAt(s, id, like), (vox::Idea)idea, who.lo, who.hi, 0, len, seed);
  std::vector<vox::Sung> q = vox::flow(lines, (vox::FlowIdea)idea, who.talk, 0, seed);
  if (const double room = len / 4 / (double)lines.size(); room < 1)  // more lines than bars: twice as fast, and again
    for (vox::Sung& n : q) n.b *= room, n.l *= room;
  return q;
}
Value write(const Song& s, const std::string& id, const Value& c, const std::vector<vox::Line>& lines, bool rap, int idea, int seed, const std::string& like) {
  return with(c, "notes", notesValue(compose(s, id, clipLen(c), lines, rap, idea, seed, like), num(c.get("off"))));
}
Value vocWith(const Value& clip, const char* k, Value v) { return with(clip, "voc", with(clip.get("voc"), k, std::move(v))); }
std::string label(bool rap) { return rap ? "Rap words" : "Words"; }

bool letterByte(char c) { return ((unsigned char)c | 32) >= 'a' && ((unsigned char)c | 32) <= 'z' ? true : (unsigned char)c >= 0x80 || c == '\'' || (c >= '0' && c <= '9'); }
// the text with word `wi` of line `li` exchanged
std::string swapped(const std::string& text, int li, int wi, const std::string& to, const vox::Said& own) {
  std::string out;
  int line = 0;
  for (size_t i = 0; i <= text.size();) {
    size_t e = text.find('\n', i);
    if (e == std::string::npos) e = text.size();
    std::string row = text.substr(i, e - i);
    const bool counts = !vox::linesOf(row, &own).empty();
    if (counts && line == li) {
      int w = 0;
      for (size_t a = 0; a < row.size();) {
        if (!letterByte(row[a])) { ++a; continue; }
        size_t b = a;
        while (b < row.size() && letterByte(row[b])) ++b;
        const std::vector<vox::Line> one = vox::linesOf(row.substr(a, b - a), &own);
        const int here = one.empty() ? 0 : one[0].back().wi + 1;  // a number is several words
        if (here && wi < w + here) {
          row.replace(a, b - a, to);
          break;
        }
        w += here;
        a = b;
      }
    }
    line += counts;
    out += row;
    if (e < text.size()) out += '\n';
    i = e + 1;
  }
  return out;
}
}  // namespace

void useWordList() {
  static const bool once = [] {
    const res::Blob* b = res::find("singing/words.bin");
    return b && vox::setWordList(b->data, b->size);
  }();
  (void)once;
}

Words wordsOf(const Value& clip) {
  Words w;
  const Value v = clip.get("voc");
  w.text = str(v.get("text"));
  w.rap = v.get("mode").str() == "rap";
  for (const Value& t : items(v.get("takes"))) w.takes.push_back((int)num(t));
  return w;
}
vox::Said saidIn(const Value& song) {
  vox::Said o;
  const Value v = song.get("say");
  if (const fm::ObjRep* r = v.obj())
    for (uint32_t i = 0; i < r->size(); ++i) o[fm::keyText(r->keyAt(i))] = str(r->valAt(i));
  return o;
}

bool setText(Song& s, const std::string& clip, const std::string& text, bool live) {
  useWordList();
  const vox::Said own = saidIn(s.value());
  const std::vector<vox::Line> lines = vox::linesOf(text, &own);
  const bool rap = wordsOf(s.clipValue(clip)).rap;
  return s.editClip(clip, label(rap).c_str(), [&](Value& c) {
    if (!c.get("notes").isArr()) return false;
    if (text.empty()) {
      c = without(spread(c, {}), "voc");
      return true;
    }
    c = vocWith(c, "text", Value::str(text));
    c = !lines.empty() && !c.get("notes").size() ? write(s, clip, c, lines, rap, 0, 0, "") : spread(c, lines);
    return true;
  }, live);
}
bool setRap(Song& s, const std::string& clip, bool on) {
  return s.editClip(clip, on ? "Rap" : "Sing", [&](Value& c) {
    if (!c.get("notes").isArr() || wordsOf(c).rap == on) return false;
    c = vocWith(c, "mode", Value::str(on ? "rap" : "sing"));
    return true;
  });
}
bool writeMelody(Song& s, const std::string& clip, vox::Idea idea, int seed, const std::string& like) {
  useWordList();
  const vox::Said own = saidIn(s.value());
  return s.editClip(clip, "Melody", [&](Value& c) {
    const std::vector<vox::Line> lines = vox::linesOf(wordsOf(c).text, &own);
    if (lines.empty()) return false;
    c = write(s, clip, vocWith(c, "mode", Value::str("sing")), lines, false, idea, seed, like);
    return true;
  });
}
bool writeFlow(Song& s, const std::string& clip, vox::FlowIdea idea, int seed) {
  useWordList();
  const vox::Said own = saidIn(s.value());
  return s.editClip(clip, "Flow", [&](Value& c) {
    const std::vector<vox::Line> lines = vox::linesOf(wordsOf(c).text, &own);
    if (lines.empty()) return false;
    c = write(s, clip, vocWith(c, "mode", Value::str("rap")), lines, true, idea, seed, "");
    return true;
  });
}
bool setTake(Song& s, const std::string& clip, int line, int take) {
  if (line < 0 || line > 999) return false;
  return s.editClip(clip, "Take", [&](Value& c) {
    if (!c.get("voc").isObj()) return false;
    std::vector<int> t = wordsOf(c).takes;
    if ((int)t.size() <= line) t.resize((size_t)line + 1, 0);
    if (t[(size_t)line] == take) return false;
    t[(size_t)line] = std::max(0, take);
    std::vector<Value> v;
    for (int x : t) v.push_back(N(x));
    c = vocWith(c, "takes", fm::makeArr(std::move(v)));
    return true;
  });
}

NoteWord wordAt(const Value& clip, int note) {
  NoteWord w;
  const Value y = note < 0 ? Value() : clip.get("notes").at((size_t)note).get("ly");
  w.text = str(y.get("t"));
  w.sounds = str(y.get("ph"));
  w.line = (int)num(y.get("li"));
  w.word = (int)num(y.get("wi"));
  w.stress = fm::vocals::yes(y.get("st"));
  w.accent = fm::vocals::yes(y.get("ac"));
  w.slideSet = y.get("sc").isNum();
  w.vibratoSet = y.get("vb").isNum();
  w.slide = num(y.get("sc"), 1);
  w.vibrato = num(y.get("vb"), 1);
  w.bends = y.get("bd").isNum();
  w.bend = num(y.get("bd"));
  return w;
}
bool setWord(Song& s, const std::string& clip, int note, const std::string& word) {
  useWordList();
  const vox::Said own = saidIn(s.value());
  std::string clean = word;
  for (char& c : clean)
    if (c == '\n' || c == '\r') c = ' ';
  const std::vector<vox::Line> to = vox::linesOf(clean, &own);
  if (to.empty() || note < 0) return false;
  return s.editClip(clip, "Word", [&](Value& c) {
    std::vector<Value> ns = items(c.get("notes"));
    if ((size_t)note >= ns.size()) return false;
    const NoteWord w = wordAt(c, note);
    const Words all = wordsOf(c);
    if (w.sounds.empty()) {  // a note without a word gets one of its own; the text has no place for it before the words are read again
      std::string text;
      const vox::Line& S = to[0];
      ns[(size_t)note] = with(ns[(size_t)note], "ly", lyOf(S[0], w.line, ns[(size_t)note].get("ly")));
      c = with(c, "notes", fm::makeArr(std::move(ns)));
      // the text again from the notes, line by line, so the box and the notes say the same
      std::vector<std::pair<int, std::string>> said;
      const std::vector<Value> now = items(c.get("notes"));
      int lastWi = -1, lastLi = -1, count = 0;
      std::vector<Value> out = now;
      for (const Spot& q : spots(now, num(c.get("off")), clipLen(c), true)) {
        const Value y = now[q.at].get("ly");
        if (!y.get("ph").isStr()) continue;
        const int li = (int)num(y.get("li")), wi = (int)num(y.get("wi"));
        const bool mine = q.at == (size_t)note, more = !mine && li == lastLi && wi == lastWi;
        if (li != lastLi) count = 0;
        else if (!more) ++count;
        if (!more) {
          if (!text.empty()) text += li == lastLi ? ' ' : '\n';
        }
        text += mine ? clean : str(y.get("t"));
        lastLi = li;
        lastWi = mine ? -2 : wi;
        out[q.at] = with(now[q.at], "ly", with(y, "wi", N(count)));
      }
      c = vocWith(with(c, "notes", fm::makeArr(std::move(out))), "text", Value::str(text));
      if (S.size() > 1 || to.size() > 1) c = spread(c, vox::linesOf(text, &own));  // the rest of it needs notes too
      return true;
    }
    // the notes of this word, and the new syllables over them; too many go on the notes behind, too few hold the vowel
    std::vector<size_t> mine;
    for (const Spot& q : spots(ns, num(c.get("off")), clipLen(c), true)) {
      const NoteWord x = wordAt(c, (int)q.at);
      if (!x.sounds.empty() && x.line == w.line && x.word == w.word) mine.push_back(q.at);
    }
    if (mine.empty()) mine.push_back((size_t)note);
    const vox::Line& S = to[0];
    const int words = S.back().wi + 1;
    if (words == 1 && S.size() <= mine.size()) {
      for (size_t i = 0; i < mine.size(); ++i) {
        const Value was = ns[mine[i]].get("ly");
        if (i >= S.size()) { ns[mine[i]] = with(ns[mine[i]], "ly", held(was, w.line)); continue; }
        vox::Syllable y = S[i];
        y.wi = w.word;
        ns[mine[i]] = with(ns[mine[i]], "ly", lyOf(y, w.line, was));
      }
      c = vocWith(with(c, "notes", fm::makeArr(std::move(ns))), "text", Value::str(swapped(all.text, w.line, w.word, clean, own)));
      return true;
    }
    const std::string text = swapped(all.text, w.line, w.word, clean, own);
    c = spread(vocWith(c, "text", Value::str(text)), vox::linesOf(text, &own));
    return true;
  });
}
bool setAccent(Song& s, const std::string& clip, int note, bool on) {
  return s.editClip(clip, "Accent", [&](Value& c) {
    std::vector<Value> ns = items(c.get("notes"));
    if (note < 0 || (size_t)note >= ns.size() || wordAt(c, note).accent == on) return false;
    const Value y = ns[(size_t)note].get("ly");
    Value n = with(ns[(size_t)note], "ly", on ? with(y.isObj() ? y : fm::emptyObj(), "ac", N(1)) : without(y, "ac"));
    n = with(n, "p", N(std::clamp(std::round(num(n.get("p"), 60) + (on ? 2.4 : -2.4)), 0.0, 127.0)));
    ns[(size_t)note] = with(n, "v", N(((on ? .95 : .72) - .42) / .55));  // the loudness of vox::flow's accented and plain syllables
    c = with(c, "notes", fm::makeArr(std::move(ns)));
    return true;
  });
}
bool holdVowel(Song& s, const std::string& clip, int note) {
  return s.editClip(clip, "Hold vowel", [&](Value& c) {
    std::vector<Value> ns = items(c.get("notes"));
    if (note < 0 || (size_t)note >= ns.size() || !ns[(size_t)note].get("ly").get("ph").isStr()) return false;
    const Value y = ns[(size_t)note].get("ly");
    ns[(size_t)note] = with(ns[(size_t)note], "ly", held(y, (int)num(y.get("li"))));
    c = with(c, "notes", fm::makeArr(std::move(ns)));
    return true;
  });
}
bool shapeNote(Song& s, const std::string& clip, int note, const NoteWord& to, bool live) {
  return s.editClip(clip, "Shape note", [&](Value& c) {
    std::vector<Value> ns = items(c.get("notes"));
    if (note < 0 || (size_t)note >= ns.size()) return false;
    Value y = ns[(size_t)note].get("ly");
    auto keep = [&](const char* k, bool set, double v) { y = set ? with(y, k, N(v)) : without(y, k); };
    if (!y.isObj()) y = fm::emptyObj();
    keep("sc", to.slideSet, std::clamp(to.slide, 0.0, 4.0));
    keep("vb", to.vibratoSet, std::clamp(to.vibrato, 0.0, 4.0));
    keep("ac", to.accent, 1);
    y = to.bends ? with(y, "bd", N(std::clamp(to.bend, -12.0, 12.0))) : without(y, "bd");
    ns[(size_t)note] = with(ns[(size_t)note], "ly", y);
    c = with(c, "notes", fm::makeArr(std::move(ns)));
    return true;
  }, live);
}
namespace {
Value freed(const Value& note) {
  Value n = note, x = n.get("nex");
  if (n.get("ly").isObj()) n = with(n, "ly", without(without(n.get("ly"), "sc"), "vb"));
  if (x.isObj()) {
    for (const char* k : {"ps", "sk", "sa"}) x = without(x, k);
    n = x.obj()->size() ? with(n, "nex", x) : without(n, "nex");
  }
  return n;
}
// the fewest points of p that stay within `off` of it
void fewest(const Path& p, size_t a, size_t b, double off, std::vector<char>& keep) {
  size_t at = 0;
  double most = off;
  for (size_t i = a + 1; i < b; ++i) {
    const double y = p[a].second + (p[b].second - p[a].second) * (p[i].first - p[a].first) / std::max(1e-9, p[b].first - p[a].first), d = std::fabs(p[i].second - y);
    if (d > most) most = d, at = i;
  }
  if (!at) return;
  keep[at] = 1;
  fewest(p, a, at, off, keep);
  fewest(p, at, b, off, keep);
}
}  // namespace
bool drawPitch(Song& s, const std::string& clip, int note, const Path& sung, const Path& stroke, bool live) {
  if (stroke.empty()) return false;
  Path q = stroke;
  std::sort(q.begin(), q.end());
  const double lo = q.front().first, hi = q.back().first;
  for (const auto& p : sung)
    if (p.first < lo || p.first > hi) q.push_back(p);
  std::sort(q.begin(), q.end());
  for (auto& [x, y] : q) x = std::clamp(x, 0.0, 1.0), y = std::clamp(y, -24.0, 24.0);
  std::vector<char> keep(q.size(), 0);
  keep.front() = keep.back() = 1;
  fewest(q, 0, q.size() - 1, .04, keep);
  return s.editClip(clip, "Draw pitch", [&](Value& c) {
    std::vector<Value> ns = items(c.get("notes")), pts;
    if (note < 0 || (size_t)note >= ns.size()) return false;
    for (size_t i = 0; i < q.size(); ++i)
      if (keep[i]) pts.push_back(fm::makeArr({N(q[i].first), N(q[i].second)}));
    const Value n = freed(ns[(size_t)note]);
    ns[(size_t)note] = with(n, "nex", with(n.get("nex"), "ps", fm::makeArr(std::move(pts))));
    c = with(c, "notes", fm::makeArr(std::move(ns)));
    return true;
  }, live);
}
bool changed(const Value& clip, int note) {
  const Value ns = clip.get("notes");
  for (size_t i = 0; i < ns.size(); ++i) {
    if (note >= 0 && (size_t)note != i) continue;
    const Value n = ns.at(i), y = n.get("ly");
    if (num(y.get("sc"), 1) != 1 || num(y.get("vb"), 1) != 1 || n.get("nex").get("ps").size()) return true;
  }
  return false;
}
bool asSung(Song& s, const std::string& clip, int note) {
  return s.editClip(clip, "As sung", [&](Value& c) {
    if (!changed(c, note)) return false;
    std::vector<Value> ns = items(c.get("notes"));
    for (size_t i = 0; i < ns.size(); ++i)
      if (note < 0 || (size_t)note == i) ns[i] = freed(ns[i]);
    c = with(c, "notes", fm::makeArr(std::move(ns)));
    return true;
  });
}
bool setSay(Song& s, const std::string& word, const std::string& sounds) {
  useWordList();
  const std::string w = vox::plainWord(word);
  const vox::Sounds p = vox::splitSounds(sounds);
  if (w.empty() || (!sounds.empty() && std::none_of(p.begin(), p.end(), [](const std::string& x) { return vox::isVowel(x); }))) return false;
  Value R = s.value(), say = R.get("say");
  if (sounds.empty() && !say.find(w.c_str())) return false;
  say = sounds.empty() ? fm::objWithout(say, key(w)) : fm::objWith(say.isObj() ? say : fm::emptyObj(), key(w), Value::str(vox::joinSounds(p)));
  R = say.obj() && say.obj()->size() ? with(R, "say", say) : without(R, "say");
  const vox::Said own = saidIn(R);
  std::vector<Value> T = items(R.get("tracks"));
  bool moved = false;
  for (Value& t : T) {
    std::vector<Value> C = items(t.get("clips"));
    bool any = false;
    for (Value& c : C) {
      const Words q = wordsOf(c);
      if (q.text.empty()) continue;
      const std::vector<vox::Line> lines = vox::linesOf(q.text, &own);
      if (std::none_of(lines.begin(), lines.end(), [&](const vox::Line& l) { return std::any_of(l.begin(), l.end(), [&](const vox::Syllable& y) { return vox::plainWord(y.word) == w; }); })) continue;
      c = spread(c, lines);
      any = moved = true;
    }
    if (any) t = with(t, "clips", fm::makeArr(std::move(C)));
  }
  if (moved) R = with(R, "tracks", fm::makeArr(std::move(T)));
  s.restore(R, "Say it like this");
  return true;
}

std::string person(const Value& track) { return str(track.get("inst").get("vox").get("who")); }
bool setPerson(Song& s, int track, const std::string& who) {
  const vox::Person* p = vox::personOf(who);
  if (!p) return false;
  return s.editTrack(track, "Singer", [&](Value& t) {
    if (!isThroat(t)) return false;
    Value I = t.get("inst");
    I = with(I, "vox", with(I.get("vox"), "who", Value::str(p->id)));
    I = with(with(with(I, "size", N(p->cm)), "press", N(p->press * 100)), "breath", N(p->breath * 100));
    I = with(with(with(I, "rasp", N(p->rasp * 100)), "vib", N(std::round(p->vib * 62))), "vrate", N(p->rate));
    t = with(t, "inst", I);
    return true;
  });
}
std::vector<Singer> crew(const Value& track) {
  std::vector<Singer> o;
  for (const Value& v : items(track.get("inst").get("vox").get("crew")))
    o.push_back({(int)num(v.get("id")), str(v.get("k")), str(v.get("who")), num(v.get("x")), num(v.get("y")), fm::vocals::yes(v.get("off")), num(v.get("vol"), 100)});
  if (o.empty()) o.push_back({1, "lead", "", 0, 0, false});
  return o;
}
bool setCrew(Song& s, int track, const std::vector<Singer>& to, const char* label, bool live) {
  if (track < 0 || track >= (int)s.tracks.size() || !isThroat(s.value().get("tracks").at((size_t)track))) return false;
  std::vector<Value> v;
  for (const Singer& q : to) {
    Value o = with(with(with(with(fm::emptyObj(), "id", N(q.id)), "k", Value::str(q.kind)), "x", N(std::clamp(q.x, -1.0, 1.0))), "y", N(std::clamp(q.y, 0.0, 1.0)));
    if (!q.who.empty()) o = with(o, "who", Value::str(q.who));
    if (q.off) o = with(o, "off", Value::boolean(true));
    if (std::fabs(q.vol - 100) > 1e-6) o = with(o, "vol", N(std::clamp(q.vol, 0.0, 200.0)));
    v.push_back(o);
  }
  auto f = [&](Value& t) {
    const Value I = t.get("inst");
    t = with(t, "inst", with(I, "vox", with(I.get("vox"), "crew", fm::makeArr(std::move(v)))));
    return true;
  };
  return s.editTrack(track, label, f, live);
}
std::string liveSinger(const std::string& track, int id, double x, double y) {
  char b[128];
  std::snprintf(b, sizeof b, "\",\"k\":\"inst\",\"p\":{\"vp.%d.x\":%.4f,\"vp.%d.y\":%.4f}}]", id, std::clamp(x, -1.0, 1.0), id, std::clamp(y, 0.0, 1.0));
  return "[{\"n\":\"" + track + b;
}
bool storedSinger(const Song& s, const std::string& track, int id, double& x, double& y) {
  const int t = s.trackIndex(track);
  if (t < 0) return false;
  for (const Singer& q : crew(s.value().get("tracks").at((size_t)t)))
    if (q.id == id) return x = q.x, y = q.y, true;
  return false;
}
std::vector<std::string> crewNames(bool rap) { return rap ? std::vector<std::string>{"Solo", "Rhymes doubled", "Double", "Hook"} : std::vector<std::string>{"Solo", "Double", "Pop chorus", "Choir"}; }
std::vector<Singer> crewNamed(bool rap, const std::string& n) {
  struct Q { const char* k; double x, y; };
  std::vector<Q> q;
  if (rap && n == "Rhymes doubled") q = {{"spot", -.6, .35}, {"spot", .6, .35}};
  else if (n == "Double") q = {{"dbl", -.75, .35}, {"dbl", .75, .35}};
  else if (rap && n == "Hook") q = {{"dbl", -.8, .3}, {"dbl", .8, .3}, {"oct", 0, .5}, {"adl", .5, .6}};
  else if (!rap && n == "Pop chorus") q = {{"dbl", -.8, .35}, {"dbl", .8, .35}, {"up", -.45, .5}, {"up", .45, .5}, {"dn", 0, .6}};
  else if (!rap && n == "Choir") q = {{"dbl", -.5, .5}, {"dbl", .5, .5}, {"up", -.9, .6}, {"up", .25, .7}, {"dn", .9, .6}, {"dn", -.25, .7}, {"oct", 0, .8}};
  std::vector<Singer> o{{1, "lead", "", 0, 0, false}};
  for (const Q& x : q) o.push_back({(int)o.size() + 1, x.k, "", x.x, x.y, false});
  return o;
}

const std::vector<Algorithm>& algorithms() {
  static const std::vector<Algorithm> a{{"soulx", "Real singer"}, {"sketch", "Robot effect"}};
  return a;
}
std::string algorithm(const Value& track) {
  const std::string id = str(track.get("inst").get("vox").get("alg"));
  for (const Algorithm& a : algorithms())
    if (id == a.id) return id;
  return algorithms()[0].id;
}
bool setAlgorithm(Song& s, int track, const std::string& id) {
  if (std::none_of(algorithms().begin(), algorithms().end(), [&](const Algorithm& a) { return id == a.id; })) return false;
  return s.editTrack(track, "Algorithm", [&](Value& t) {
    if (!isThroat(t) || algorithm(t) == id) return false;
    const Value I = t.get("inst");
    t = with(t, "inst", with(I, "vox", with(I.get("vox"), "alg", Value::str(id))));
    return true;
  });
}
bool robot(const Value& track) { return algorithm(track) == "sketch"; }

vox::Fits fitsAt(const Song& s, const std::string& clip, const std::string& like) {
  vox::Fits F;
  const int ti = trackOf(s, clip);
  Value S = s.value();
  const Value c = s.clipValue(clip);
  const double start = num(c.get("start"));
  if (!like.empty()) {  // only that track is listened to, whatever the chord lane says
    std::vector<Value> one;
    for (const Value& t : items(S.get("tracks")))
      if (str(t.get("id")) == like) one.push_back(t);
    if (!one.empty()) S = without(with(S, "tracks", fm::makeArr(std::move(one))), "chords");
  }
  const fm::scene::Builder b(S, fm::scene::Options());
  const Value k = b.fitNotes(ti < 0 ? "" : str(s.value().get("tracks").at((size_t)ti).get("id")));
  F.scale = (uint16_t)((int)num(k.get("kp"), 4095) & 0xFFF);
  F.root = (int)num(k.get("kr"), -1);
  const Value tl = k.get("tl");
  for (size_t i = 0; i + 1 < tl.size(); i += 2) {
    const int m = (int)num(tl.at(i + 1));
    F.at.push_back({num(tl.at(i)) - start, (uint16_t)(m & 0xFFF), (uint16_t)(m >> 12 & 0xFFF)});
  }
  return F;
}
bool addNote(Song& s, const std::string& clip, double at, double len, int pitch) {
  useWordList();
  const vox::Said own = saidIn(s.value());
  return s.editClip(clip, "Add note", [&](Value& c) {
    if (!c.get("notes").isArr()) return false;
    std::vector<Value> ns = items(c.get("notes"));
    const double off = num(c.get("off"));
    Value n = with(with(with(with(fm::emptyObj(), "s", N(off + std::max(0.0, at))), "l", N(std::max(1.0 / 16, len))), "p", N(std::clamp(pitch, 0, 127))), "v", N(.8));
    ns.push_back(n);
    sortNotes(ns);
    c = with(c, "notes", fm::makeArr(std::move(ns)));
    const std::vector<vox::Line> lines = vox::linesOf(wordsOf(c).text, &own);
    if (!lines.empty()) c = relay(c, lines);
    return true;
  });
}
bool removeNote(Song& s, const std::string& clip, int note) {
  useWordList();
  const vox::Said own = saidIn(s.value());
  return s.editClip(clip, "Delete note", [&](Value& c) {
    std::vector<Value> ns = items(c.get("notes"));
    if (note < 0 || (size_t)note >= ns.size()) return false;
    ns.erase(ns.begin() + note);
    c = with(c, "notes", fm::makeArr(std::move(ns)));
    const std::vector<vox::Line> lines = vox::linesOf(wordsOf(c).text, &own);
    if (!lines.empty()) c = relay(c, lines);
    return true;
  });
}
bool moveNote(Song& s, const std::string& clip, int note, double at, double len, int pitch, bool live) {
  return s.editClip(clip, "Move note", [&](Value& c) {
    std::vector<Value> ns = items(c.get("notes"));
    if (note < 0 || (size_t)note >= ns.size()) return false;
    const double off = num(c.get("off"));
    ns[(size_t)note] = with(with(with(ns[(size_t)note], "s", N(off + std::max(0.0, at))), "l", N(std::max(1.0 / 16, len))), "p", N(std::clamp(pitch, 0, 127)));
    c = with(c, "notes", fm::makeArr(std::move(ns)));  // the order stays while it is dragged, so the place in the list stays its own
    return true;
  }, live);
}
bool splitNote(Song& s, const std::string& clip, int note) {
  return s.editClip(clip, "Split note", [&](Value& c) {
    std::vector<Value> ns = items(c.get("notes"));
    if (note < 0 || (size_t)note >= ns.size()) return false;
    const double l = num(ns[(size_t)note].get("l"), .25);
    if (l < 1.0 / 8 - 1e-6) return false;
    const Value y = ns[(size_t)note].get("ly");
    ns[(size_t)note] = without(ns[(size_t)note], "nex");  // a drawn pitch does not fit a half
    Value second = with(with(ns[(size_t)note], "s", N(num(ns[(size_t)note].get("s")) + l / 2)), "l", N(l / 2));
    second = without(second, "id");
    if (y.isObj()) second = with(second, "ly", held(y, (int)num(y.get("li"))));
    ns[(size_t)note] = with(ns[(size_t)note], "l", N(l / 2));
    ns.insert(ns.begin() + note + 1, second);
    sortNotes(ns);
    c = with(c, "notes", fm::makeArr(std::move(ns)));
    return true;
  });
}
bool clearNotes(Song& s, const std::string& clip) {
  return s.editClip(clip, "Clear melody", [&](Value& c) {
    if (!c.get("notes").size()) return false;
    c = with(c, "notes", fm::makeArr({}));
    return true;
  });
}
int waiting(const Value& clip, const vox::Said& own) {
  useWordList();
  int want = 0, has = 0;
  for (const vox::Line& l : vox::linesOf(wordsOf(clip).text, &own)) want += (int)l.size();
  for (const Value& n : items(clip.get("notes")))
    if (n.get("ly").get("ph").isStr()) ++has;
  return std::max(0, want - has);
}

Drums drumMarks(const Song& s, const std::string& clip) {
  Drums D;
  const Value c = s.clipValue(clip);
  const double start = num(c.get("start")), len = clipLen(c);
  const Value T = s.value().get("tracks");
  for (size_t t = 0; t < s.tracks.size() && D.at.empty(); ++t) {
    const Value tv = T.at(t), inst = tv.get("inst");
    if (s.tracks[t].mute || !playsAsKit(str(inst.get("preset")), s.tracks[t].name)) continue;
    // what a note strikes: the kit's own pad kinds; without them the General MIDI places
    const Value pads = inst.get("pads");
    auto strikes = [&](int p) {  // 0 kick, 1 snare or clap, -1 something else
      if (pads.isArr() && pads.size()) {
        const std::string k = p >= 36 && (size_t)(p - 36) < pads.size() ? str(pads.at((size_t)(p - 36)).get("type")) : std::string();
        return k == "kick" ? 0 : k == "snare" || k == "clap" ? 1 : -1;
      }
      return p == 35 || p == 36 ? 0 : p >= 38 && p <= 40 ? 1 : -1;
    };
    for (const Value& d : items(tv.get("clips"))) {
      const double at = num(d.get("start")), off = num(d.get("off")), dl = clipLen(d);
      if (fm::vocals::yes(d.get("mute")) || at >= start + len || at + dl <= start) continue;
      for (const Value& n : items(d.get("notes"))) {
        const double in = num(n.get("s")) - off, b = at + in - start;
        const int what = strikes((int)num(n.get("p"), 60));
        if (what >= 0 && !fm::vocals::yes(n.get("m")) && in >= 0 && in < dl && b > -1e-6 && b < len - 1e-6) D.at.push_back({std::max(0.0, b), what == 1});
      }
    }
  }
  D.real = !D.at.empty();
  if (!D.real) {  // one and three, two and four
    const double bar = std::max(1.0, s.barBeats(0));
    for (double b = 0; b < len - 1e-6; b += 1) D.at.push_back({b, (std::lround(std::fmod(b, bar)) & 1) != 0});
  }
  std::sort(D.at.begin(), D.at.end(), [](const DrumMark& a, const DrumMark& b) { return std::fabs(a.b - b.b) > 1e-3 ? a.b < b.b : a.snare < b.snare; });
  D.at.erase(std::unique(D.at.begin(), D.at.end(), [](const DrumMark& a, const DrumMark& b) { return a.snare == b.snare && std::fabs(a.b - b.b) <= 1e-3; }), D.at.end());
  return D;
}

const vox::Person& singerOf(const Value& track) {
  if (const vox::Person* p = vox::personOf(person(track))) return *p;
  const double cm = num(track.get("inst").get("size"), 16);
  const vox::Person* best = &vox::people()[0];
  for (const vox::Person& p : vox::people())
    if (std::fabs(p.cm - cm) < std::fabs(best->cm - cm)) best = &p;
  return *best;
}
std::vector<vox::Sung> draft(const Song& s, const std::string& clip, bool rap, int idea, int seed, const std::string& like) {
  useWordList();
  const vox::Said own = saidIn(s.value());
  const Value c = s.clipValue(clip);
  const std::vector<vox::Line> lines = vox::linesOf(wordsOf(c).text, &own);
  if (lines.empty()) return {};
  return compose(s, clip, clipLen(c), lines, rap, idea, seed, like);
}

std::vector<vox::Sung> sungNotes(const Value& clip) {
  std::vector<vox::Sung> o;
  const std::vector<Value> ns = items(clip.get("notes"));
  const double off = num(clip.get("off"));
  for (const Spot& q : spots(ns, off, clipLen(clip), true)) {
    const NoteWord w = wordAt(clip, (int)q.at);
    vox::Sung n;
    n.b = q.s - off, n.l = q.e - q.s, n.m = q.p, n.ph = w.sounds, n.text = w.text, n.line = w.line, n.wi = w.word;
    n.stress = w.stress, n.sung = !w.sounds.empty(), n.acc = w.accent, n.loud = .42 + .55 * num(ns[q.at].get("v"), .8);
    n.scoop = w.slide, n.vib = w.vibrato, n.bends = w.bends, n.bend = w.bend, n.from = (int)q.at, n.rap = wordsOf(clip).rap;
    o.push_back(n);
  }
  return o;
}

}  // namespace fn::song::vocals
