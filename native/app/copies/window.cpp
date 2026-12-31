// Fortuan Native: the window "Keep dials" (Ilja's pick VR3 DN4 ST5 MV3, 28 Dec 2026): which dials of the instrument go on turning
// after the freeze, in how many steps each (a row of dots; drag it), other versions of the sound, and how large the copy gets.
#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "copies/copies.h"
#include "core/app_core.h"
#include "core/ui/face_button.h"
#include "devices/plug_face.h"
#include "devices/song_link.h"
#include "frame/frame.h"
#include "rest/rest_util.h"
#include "song/song.h"

namespace fn::copies {
using fm::Value;
using rest::Sheet;
using ui::Ctx;
using ui::Label;
using ui::View;

namespace {
constexpr const char* kId = "keep-dials";

// what the copy is for, and the closeness that suits it (★). Fortuan picks one by the track; any can be chosen
struct For { const char *name, *does; int detail; };  // detail -1: only the notes of this song
constexpr For kFor[] = {{"This song", "Records only notes this song plays. Smallest and quickest.", -1},
                        {"Instrument", "Play it on any key. Suits most sounds.", kStandard},
                        {"Live", "For stage: more strengths of touch, so it follows your hands closer.", 2},
                        {"Sending", "For someone without this plug-in: whole keyboard, smallest to send.", 0}};
constexpr int kForCount = 4;

// the steps of one dial: a dot each, the one where the dial stands now ringed. Drag, scroll or the arrow keys: more or fewer
class Dots : public View {
 public:
  Dots(const Dial& d, std::function<void(int)> to) : fD(d), fTo(std::move(to)) {
    width(190).height(24);
    cursor = Cursor::SizeH;
    tip = "Steps: drag for more or fewer. More steps follow the dial more exactly, and need more space and time";
  }
  std::string describe() const override { return fD.d.label + ", " + std::to_string(fD.steps) + " steps"; }
  void paint(SkCanvas* c, const Ctx& x) override {
    const float a = 10, z = bounds().width() - 10, y = bounds().height() / 2;
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(x.th.line);
    p.setStrokeWidth(2);
    c->drawLine(a, y, z, y, p);
    p.setColor(x.th.accent);
    for (int i = 0; i < fD.steps; ++i) c->drawCircle(a + (z - a) * (float)i / (float)(fD.steps - 1), y, 4, p);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(1.5f);
    p.setColor(x.th.ink);
    c->drawCircle(a + (z - a) * (float)fD.place(fD.d.def), y, 7, p);
  }
  bool pointer(const PointerEvent& e, SkPoint at) override {
    if (e.kind == PointerEvent::Down && e.button == 0) { fDown = true; fX = at.x(); fWas = fD.steps; return true; }
    if (e.kind == PointerEvent::Up) fDown = false;
    if (e.kind == PointerEvent::Move && fDown) set(fWas + (int)std::lround((at.x() - fX) / 16));
    return fDown;
  }
  bool scroll(const ScrollEvent& e, SkPoint) override {
    fRoll += e.dy;
    if (std::fabs(fRoll) >= 20) { set(fD.steps + (fRoll > 0 ? 1 : -1)); fRoll = 0; }
    return true;
  }

 private:
  void set(int n) {
    n = std::clamp(n, 2, kMostSteps);
    if (n == fD.steps) return;
    fD.steps = n;
    invalidate();
    fTo(n);
  }
  Dial fD;
  std::function<void(int)> fTo;
  bool fDown = false;
  float fX = 0, fRoll = 0;
  int fWas = 0;
};

class KeepSheet : public Sheet {
 public:
  KeepSheet(AppCore& app, int ti) : Sheet("Freeze and keep dials", 500), fA(app) {
    song::Song& S = *rest::songOf(app);
    fAll = dialsOf(S, ti);
    fP = planFor(S, ti, app.frame().prefs.text("copies.size") == "full", !hasNotes(S, ti));
    body->gap(8);
    body->add<Label>(fP.name + " is recorded, then needs almost no computer power. Clips and effects stay as they are.", 2, Label::Mut);
    View* k = body->add<View>();
    k->row().alignItems(1).gap(6);
    k->add<Label>("Kind", 2, Label::Ink, 600)->oneLine();
    fStill = k->add<ui::FaceButton>(ui::FaceButton::Choice, "", "Snapshot", [this] { kind(true); });
    fStill->tip = "Samples only: plays back as recorded. Smallest";
    fMoves = k->add<ui::FaceButton>(ui::FaceButton::Choice, "", "Dynamic snapshot", [this] { kind(false); });
    fMoves->tip = "Recorded in steps: up to eight dials still turn";
    fRows = body->add<View>();
    fRows->gap(4);
    fVers = body->add<View>();
    fVers->row().alignItems(1).gap(6);
    View* n = body->add<View>();
    n->row().alignItems(1).gap(6);
    n->add<Label>("For", 2, Label::Ink, 600)->oneLine();
    for (int i = 0; i < kForCount; ++i) {
      fFor[i] = n->add<ui::FaceButton>(ui::FaceButton::Choice, "", kFor[i].name, [this, i] { purpose(i); });
      fFor[i]->tip = kFor[i].does;
    }
    fClose = body->add<View>();
    fClose->row().alignItems(1).gap(6);
    fDoes = body->add<Label>("", 2, Label::Mut);
    View* q = body->add<View>();
    q->row().alignItems(1).gap(6);
    fSmall = q->add<ui::FaceButton>(ui::FaceButton::Choice, "", "Small", [this] { fP.full = false; show(); });
    fSmall->tip = "Keeps the sound of each dial's ends and works out what is between";
    fFull = q->add<ui::FaceButton>(ui::FaceButton::Choice, "", "Full", [this] { fP.full = true; show(); });
    fFull->tip = "Keeps the sound of every step. A little closer when several dials are turned";
    q->add<View>()->grow();
    fSize = q->add<Label>("", 2, Label::Ink, 600);
    fSize->oneLine();
    fEveryRow = body->add<View>();
    fEveryRow->row().alignItems(1).gap(6);
    fEvery = fEveryRow->add<ui::FaceButton>(ui::FaceButton::Choice, "", "Every plug-in track", [this] { fEach = !fEach; show(); });
    fEvery->tip = "Records each plug-in track, one after other, with same kind and closeness";
    View* act = body->add<View>();
    act->row().alignItems(1).gap(8);
    fSay = act->add<Label>("", 1, Label::Mut);
    fSay->oneLine().grow().shrink(1);
    fGo = act->add<ui::FaceButton>(ui::FaceButton::Main, "", "Record copy", [this] { go(); });
    fPurpose = fP.whole ? 1 : 0;  // notes there: this song; an empty track: an instrument
    show();
  }
  ~KeepSheet() override { *fAlive = false; }
  std::string describe() const override { return "Keep dials window"; }

 private:
  void kind(bool still) {
    if (still == fOnly) return;
    fOnly = still;
    if (still) { fAsideD = std::move(fP.dials); fAsideV = std::move(fP.versions); fP.dials.clear(); fP.versions.clear(); }
    else { fP.dials = std::move(fAsideD); fP.versions = std::move(fAsideV); }
    show();
  }
  void show() {
    fStill->setOn(fOnly);
    fMoves->setOn(!fOnly);
    fStill->setEnabled(!fWork);
    fMoves->setEnabled(!fWork);
    fRows->setHidden(fOnly);
    fVers->setHidden(fOnly);
    fSmall->setHidden(fOnly);
    fFull->setHidden(fOnly);
    fRows->clearChildren();
    for (size_t i = 0; i < fP.dials.size(); ++i) {
      const Dial& d = fP.dials[i];
      View* r = fRows->add<View>();
      r->row().alignItems(1).gap(8);
      auto* b = r->add<ui::FaceButton>(ui::FaceButton::Drop, "", d.d.label, [this, i] { pick(i); });
      b->width(170);
      b->tip = "Another dial";
      b->setEnabled(!fWork);
      auto* dots = r->add<Dots>(d, [this, i](int n) { fP.dials[i].steps = n; size(); });
      dots->setEnabled(!fWork);
      r->add<View>()->grow();
      auto* x = r->add<ui::Button>("Remove", [this, i] { fP.dials.erase(fP.dials.begin() + (long)i); for (Version& v : fP.versions) v.at = placesOf(v.inst); show(); });
      x->setEnabled(!fWork && fP.dials.size() + fP.versions.size() > 1);
    }
    if (fP.dials.size() < kDials && fAll.size() > fP.dials.size()) {
      auto* b = fRows->add<ui::Button>("Add dial…", [this] { pick(fP.dials.size()); });
      b->tip = "Up to eight";
      b->setEnabled(!fWork);
      fMore = b;
    } else fMore = nullptr;
    fVers->clearChildren();
    fVers->add<Label>("Versions", 2, Label::Ink, 600)->oneLine();
    for (size_t i = 0; i < fP.versions.size(); ++i) {
      auto* b = fVers->add<ui::Button>(fP.versions[i].name + "  ×", [this, i] { fP.versions.erase(fP.versions.begin() + (long)i); show(); });
      b->tip = "Take it out";
      b->setEnabled(!fWork);
    }
    if ((int)fP.versions.size() < kVersions) {
      auto* b = fVers->add<ui::Button>("Add sound as it is now", [this] { version(); });
      b->tip = "Set the instrument differently first. Each version gets a dial that blends it in";
      b->setEnabled(!fWork);
    }
    song::Song* S = rest::songOf(fA);
    for (int i = 0; i < kForCount; ++i) {
      fFor[i]->setOn(fPurpose == i);
      fFor[i]->setEnabled(!fWork && (i > 0 || (S && hasNotes(*S, S->trackIndex(fP.track)))));
    }
    const Detail& t = kDetails[fP.detail];
    fDoes->setText(std::string(kFor[fPurpose].does) + (!fP.whole ? "" : std::string(" ") + t.name + ": " + (t.every == 1 ? "every key" : "every " + std::to_string(t.every) + " keys") + ", " + std::to_string(t.touches) + " strengths of touch."));
    fClose->clearChildren();
    for (int i = 0; fP.whole && i < kDetailCount; ++i) {  // how closely, each with what it costs
      Plan q = fP;
      q.detail = i;
      q.notes = S ? notesOf(*S, S->trackIndex(fP.track), true, i) : fP.notes;
      auto* b = fClose->add<ui::FaceButton>(ui::FaceButton::Choice, "", std::string(i == kFor[fPurpose].detail ? "★ " : "") + kDetails[i].name + " · " + sizeText(sizeOf(q).bytes), [this, i] { fP.detail = i; keys(true); });
      b->tip = (i == kFor[fPurpose].detail ? "Recommended. " : "") + std::string(i == 3 ? "Every key" : "Every " + std::to_string(kDetails[i].every) + " keys") + ", " + std::to_string(kDetails[i].touches) + " strengths of touch";
      b->setOn(fP.detail == i);
      b->setEnabled(!fWork);
    }
    fSmall->setOn(!fP.full);
    fFull->setOn(fP.full);
    fSmall->setEnabled(!fWork);
    fFull->setEnabled(!fWork);
    fEveryRow->setHidden(others().empty());
    fEvery->setOn(fEach);
    fEvery->setEnabled(!fWork);
    fGo->setText(fWork ? "Stop" : "Record copy");
    size();
    relayout();
  }
  void purpose(int i) {
    fPurpose = i;
    if (kFor[i].detail >= 0) fP.detail = kFor[i].detail;
    keys(kFor[i].detail >= 0);
  }
  void keys(bool whole) {
    song::Song* S = rest::songOf(fA);
    if (!S) return;
    fP.whole = whole;
    fP.notes = notesOf(*S, S->trackIndex(fP.track), whole, fP.detail);
    show();
  }
  // the other plug-in tracks, and what each would record: the same kind, purpose and closeness as here
  std::vector<int> others() const {
    song::Song* S = rest::songOf(fA);
    std::vector<int> v;
    if (S) for (int i : plugTracks(*S)) if (S->tracks[(size_t)i].id != fP.track) v.push_back(i);
    return v;
  }
  std::vector<Plan> plans() const {
    std::vector<Plan> v{fP};
    song::Song* S = rest::songOf(fA);
    if (!S || !fEach) return v;
    for (int i : others()) {
      Plan p = planFor(*S, i, fP.full, fP.whole || !hasNotes(*S, i));
      p.detail = fP.detail;
      if (p.whole) p.notes = notesOf(*S, i, true, p.detail);
      if (fOnly) p.dials.clear();
      v.push_back(std::move(p));
    }
    return v;
  }
  void size() {
    const Size s = sizeOf(fP);
    double bytes = s.bytes;
    const std::vector<Plan> all = plans();
    for (size_t i = 1; i < all.size(); ++i) bytes += sizeOf(all[i]).bytes;
    fSize->setText("About " + sizeText(bytes) + (all.size() > 1 ? " for " + std::to_string(all.size()) + " tracks" : ""));
    if (!fWork) fSay->setText(std::to_string(s.runs) + " recordings of " + std::to_string(fP.notes.size()) + (fP.notes.size() == 1 ? " note" : " notes"));
  }
  void pick(size_t i) {
    std::vector<ui::MenuItem> m;
    for (const Dial& d : fAll) {
      const bool used = std::any_of(fP.dials.begin(), fP.dials.end(), [&](const Dial& o) { return o.d.k == d.d.k; });
      if (used && !(i < fP.dials.size() && fP.dials[i].d.k == d.d.k)) continue;
      ui::MenuItem it;
      it.label = d.d.label;
      it.check = i < fP.dials.size();
      it.checked = it.check && fP.dials[i].d.k == d.d.k;
      it.run = [this, alive = fAlive, i, d] {
        if (!*alive) return;
        if (i < fP.dials.size()) fP.dials[i] = d; else fP.dials.push_back(d);
        for (Version& v : fP.versions) v.at = placesOf(v.inst);
        show();
      };
      m.push_back(std::move(it));
      if (m.size() >= 200) break;
    }
    const SkRect r = (i < fP.dials.size() ? fRows->children()[i].get() : (View*)fMore)->winRect();
    if (window()) ui::openMenu(*window(), std::move(m), {r.left(), r.bottom() + 2});
  }
  // where the kept dials stand in another setting of the instrument
  std::vector<double> placesOf(const Value& inst) const {
    std::vector<double> v;
    const auto at = fPlugAt.find(std::string(inst.get("cpat").str()));
    for (const Dial& d : fP.dials) {
      double x = d.d.def;
      if (fP.plug.empty()) { if (const Value n = inst.get(d.d.k); n.isNum()) x = n.num(); }
      else if (at != fPlugAt.end()) if (const auto it = at->second.find(d.d.k); it != at->second.end()) x = it->second * 100;
      v.push_back(d.place(x));
    }
    return v;
  }
  void add(Value inst) {
    Version v;
    v.name = "Version " + std::to_string(fP.versions.size() + 2);
    v.at = placesOf(inst);
    v.inst = std::move(inst);
    fP.versions.push_back(std::move(v));
    show();
  }
  void version() {
    song::Song* S = rest::songOf(fA);
    const int ti = S ? S->trackIndex(fP.track) : -1;
    if (ti < 0) return;
    const Value I = S->trackValue(ti).get("inst");
    if (fP.plug.empty()) {
      if (I.sameNode(fP.inst) || (!fP.versions.empty() && I.sameNode(fP.versions.back().inst))) { note->setText("Change instrument first, then add it"); return; }
      note->setText("");
      add(I);
      return;
    }
    if (!dev::plugSettings) return;
    std::map<std::string, double> at;
    if (const dev::PlugFace* f = dev::plugFace(fP.plug)) at = f->v;
    dev::plugSettings(fP.plug, [this, alive = fAlive, I, at](std::string st) {  // a plug-in of its own for the recording, with these settings
      if (!*alive || st.empty()) return;
      const std::string key = "cpv" + std::to_string(++fNo);
      fPlugAt[key] = at;
      Value p = fm::objWith(fm::objWith(dev::songPlug(I), fm::key("key"), Value::str(fP.plug + key)), fm::key("state"), Value::str(st));
      add(fm::objWith(fm::objWith(I, fm::key("vst3"), p), fm::key("cpat"), Value::str(key)));
    });
  }
  void go() {
    if (fWork) { stop(fA, fWork); return; }
    song::Song* S = rest::songOf(fA);
    const int ti = S ? S->trackIndex(fP.track) : -1;
    if (ti < 0) { close(); return; }
    const Value I = S->trackValue(ti).get("inst");
    if (fP.plug.empty() && !I.sameNode(fP.inst)) {  // set differently since (for a version): the copy starts from how it stands now
      const Plan now = planFor(*S, ti, fP.full);
      for (Dial& d : fP.dials) if (const Value n = I.get(d.d.k); n.isNum()) d.d.def = std::clamp(n.num(), d.d.lo, d.d.hi);
      fP.inst = now.inst;
    }
    if (!fP.plug.empty())
      if (const dev::PlugFace* f = dev::plugFace(fP.plug))
        for (Dial& d : fP.dials) if (const auto it = f->v.find(d.d.k); it != f->v.end()) d.d.def = std::clamp(it->second * 100, 0.0, 100.0);
    AppCore* ap = &fA;
    note->setText("");
    const std::vector<Plan> all = plans();
    const std::string name = fP.name;
    const bool still = fOnly;
    const int n = (int)all.size();
    auto w = makeAll(fA, all, [this, alive = fAlive, n](int i, double done, double left) {
      if (!*alive) return;
      const int m = (int)std::ceil(left / 60);
      fSay->setText((n > 1 ? "Track " + std::to_string(i + 1) + " of " + std::to_string(n) + " · " : std::string()) + std::to_string((int)std::lround(done * 100)) + "% · " + (left < 50 ? "less than a minute" : "about " + std::to_string(m) + (m == 1 ? " minute" : " minutes")) + " left");
    }, [this, ap, alive = fAlive, name, still, n](int made, std::string why) {
      if (made > 0) ap->ui().notify((n > 1 ? std::to_string(made) + (made == 1 ? " track is frozen" : " tracks are frozen") : name + (still ? " is frozen as a snapshot" : " is frozen, its dials still turn")) + ". Unfreeze brings the real one back", 1);
      const bool failed = !why.empty() && why != "stopped";
      if (!*alive) { if (failed) ap->ui().notify("Copy did not work: " + why, 3); return; }
      if (why.empty()) { close(); return; }
      fWork = nullptr;
      if (made > 0) { if (failed) ap->ui().notify("Copy did not work: " + why, 3); close(); return; }  // this track may be frozen now
      show();
      note->setText(failed ? "Did not work: " + why + ". Nothing was changed" : "Stopped. Nothing was changed");
    });
    if (!*fAlive || !busy()) return;
    fWork = w;
    show();
    fSay->setText("Recording…");
  }

  AppCore& fA;
  Plan fP;
  std::vector<Dial> fAll;
  std::shared_ptr<Batch> fWork;
  std::shared_ptr<bool> fAlive = std::make_shared<bool>(true);
  std::map<std::string, std::map<std::string, double>> fPlugAt;  // a plug-in's dials when a version was added
  int fNo = 0;
  View *fRows, *fVers, *fClose, *fMore = nullptr;
  ui::FaceButton *fEvery, *fStill, *fMoves, *fFor[kForCount], *fSmall, *fFull, *fGo;
  int fPurpose = 0;
  View* fEveryRow = nullptr;
  bool fEach = false;
  bool fOnly = false;  // a snapshot of samples only: no dials, no versions
  std::vector<Dial> fAsideD;
  std::vector<Version> fAsideV;
  Label *fSize, *fSay, *fDoes;
};
}  // namespace

void open(AppCore& app, int ti) {
  song::Song* S = rest::songOf(app);
  if (!S) { rest::needSong(app); return; }
  std::string why;
  if (!canCopy(*S, ti, &why)) { app.ui().notify(why, 0); return; }
  if (dialsOf(*S, ti).empty()) {
    const Value p = dev::songPlug(S->trackValue(ti).get("inst"));
    if (p.isObj() && dev::plugWanted) dev::plugWanted(std::string(p.get("key").str()));
    app.ui().notify(p.isObj() ? "Plug-in is still being read. Try again in a moment" : "This instrument has no dials to keep", 0);
    return;
  }
  rest::openSheet(app, kId, std::make_unique<KeepSheet>(app, ti));
}

}  // namespace fn::copies
