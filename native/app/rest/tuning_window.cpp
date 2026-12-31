// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Tuning window (30 Dec 2026, the Roast Room: "own tunings: load a scale file, or drag a key up or down").
// One round of the scale as keys: each stands as far above or below its usual place (the dashed line) as it sounds. Drag a key
// and the song plays it there from its next note on; the key sounds on the selected track while the hand is on it. Drums, audio
// and sung words stay. What the song keeps: song/tuning.h.
#include "rest/tuning_window.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "arrange/arrange.h"
#include "core/note_name.h"
#include "include/core/SkCanvas.h"
#include "include/effects/SkDashPathEffect.h"
#include "../../model/song_tuning.h"
#include "song/tuning.h"

namespace fn::rest {
using fm::Value;
using song::Tuning;
using ui::Label;

namespace {
constexpr float kW = 560, kTall = 236, kPerCent = 0.6f, kReach = 60;  // points a cent; a key is drawn at most so far from its place
constexpr double kMost = 200;                                       // cents a key can be dragged from where equal steps would put it

std::string cents(double v, bool sign) {
  char b[32];
  const double r = std::round(v * 10) / 10;
  std::snprintf(b, sizeof b, std::fabs(r - std::round(r)) < 1e-6 ? "%.0f" : "%.1f", std::fabs(r));
  return (r < 0 ? "\xE2\x88\x92" : sign && r > 0 ? "+" : "") + std::string(b);
}

class Keys : public ui::View {
 public:
  Keys() { height(kTall).shrink(0); clips = true; tip = "Drag a key up or down \xC2\xB7 Double-click: usual place"; }
  Tuning t = Tuning::equal();
  int held = -1, at = 0, sounds = -1;  // sounds: the step Preview plays
                             // the key under the hand; the one the arrow keys move
  std::function<void(int, double, bool)> move;       // a key to so many cents, and whether the hand is still on it
  std::function<void(int)> down;                     // pressed
  std::function<void()> let;
  std::string describe() const override { return "tuning keys"; }
  std::string hintAt(SkPoint) const override { return "Drag: higher or lower \xC2\xB7 Shift: finer \xC2\xB7 Double-click: usual place \xC2\xB7 Arrow keys: 1 cent"; }
  Cursor cursorAt(SkPoint, uint32_t) const override { return Cursor::SizeV; }
  bool canFocus() const override { return true; }
  bool twelve() const { return t.steps() == 12 && std::fabs(t.round() - 1200) < 30; }  // the keys have their names and colours
  std::string name(int i) const { return twelve() ? noteClass(t.root + i) : std::to_string(i + 1); }
  SkRect keyRect(int i) const {
    const float w = (bounds().width() - 16) / (float)t.steps(), gap = w > 8 ? 2.f : w > 4 ? 1.f : 0.f;
    const float y = bounds().top() + kReach + 14 - std::clamp((float)t.off(i) * kPerCent, -kReach, kReach);
    const bool black = twelve() && noteClass(t.root + i)[1] == '#';
    return SkRect::MakeXYWH(bounds().left() + 8 + w * (float)i, y, w - gap, black ? 78 : 100);
  }
  int keyAt(float x) const { return std::clamp((int)std::floor((x - bounds().left() - 8) / (bounds().width() - 16) * (float)t.steps()), 0, t.steps() - 1); }
  void paint(SkCanvas* c, const Ctx& x) override {
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(ui::wellBody(x.th.display));
    c->drawRoundRect(bounds(), ui::ctlCorner(8), ui::ctlCorner(8), p);
    for (int i = 0; i < t.steps(); ++i) {
      const SkRect r = keyRect(i);
      const bool black = twelve() && noteClass(t.root + i)[1] == '#', off = std::fabs(t.off(i)) > 0.05, lit = i == held || i == sounds || (held < 0 && focused() && i == at);
      const SkColor face = lit ? x.th.accent : black ? x.th.btnBot : ui::withAlpha(x.th.ink, 0.86f);
      p.setColor(face);
      const float round = std::min(ui::ctlCorner(4), r.width() / 3);
      c->drawRoundRect(r, round, round, p);
      const SkColor ink = lit ? x.th.onAccent : black ? x.th.ink : x.th.display;
      if (r.width() >= 13) middle(c, x, name(i), r.centerX(), r.bottom() - 9, r.width() >= 24 ? 12 : 10, ink);
      if (r.width() >= 24 && off) middle(c, x, cents(t.off(i), true), r.centerX(), r.bottom() - 26, 11, ink);
    }
    // where the keys usually stand
    SkPaint l;
    l.setAntiAlias(true);
    l.setStyle(SkPaint::kStroke_Style);
    l.setStrokeWidth(1);
    l.setColor(x.th.accent);
    const SkScalar dash[2] = {4, 4};
    l.setPathEffect(SkDashPathEffect::Make(SkSpan<const SkScalar>(dash, 2), 0));
    const float y = std::round(bounds().top() + kReach + 14) + 0.5f;
    c->drawLine(bounds().left() + 8, y, bounds().right() - 8, y, l);
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (e.button != 0) return false;
    if (e.kind == PointerEvent::Down) {
      const int i = keyAt(p.x());
      at = i;
      if (e.clicks >= 2) { held = -1; if (move) move(i, t.even(i), false); return true; }
      held = i;
      fY = p.y();
      fFrom = fNow = t.at(i);
      if (down) down(i);
      invalidate();
      return true;
    }
    if (e.kind == PointerEvent::Move && held >= 0) {
      const bool fine = e.mods & fn::kShift;
      fNow += (fY - p.y()) / kPerCent * (fine ? 0.1f : 1.f);
      fY = p.y();
      const double unit = fine ? 0.1 : 1, to = std::round(fNow / unit) * unit;
      if (std::fabs(to - t.at(held)) > 1e-9 && std::fabs(fNow - fFrom) >= 1e-9 && move) move(held, to, true);
      return true;
    }
    if (e.kind == PointerEvent::Up && held >= 0) { held = -1; invalidate(); if (let) let(); return true; }
    return false;
  }
  bool key(const KeyEvent& e) override {
    if (!e.down) return false;
    if (e.key == Key::Left || e.key == Key::Right) { at = std::clamp(at + (e.key == Key::Right ? 1 : -1), 0, t.steps() - 1); invalidate(); if (looked) looked(at); return true; }
    if (e.key != Key::Up && e.key != Key::Down) return false;
    const double unit = e.mods & fn::kShift ? 0.1 : 1;
    if (move) move(at, t.at(at) + (e.key == Key::Up ? unit : -unit), false);
    return true;
  }
  std::function<void(int)> looked;

 private:
  void middle(SkCanvas* c, const Ctx& x, const std::string& s, float cx, float y, float size, SkColor col) {
    const SkFont f = x.text.inter(400, size);
    drawText(c, x, s, cx - f.measureText(s.data(), s.size(), SkTextEncoding::kUTF8) / 2, y, size, col);
  }
  float fY = 0;
  double fFrom = 0, fNow = 0;
};

class TuningSheet : public TuningWindow {
 public:
  TuningSheet(ui::ArrangeScreen* a, TuningHooks h) : TuningWindow("Tuning", kW), fA(a), fH(std::move(h)) {
    fSong = a->song()->plugsOpened();
    ui::View* top = body->add<View>();
    top->row().alignItems(1).gap(8);
    fScale = top->add<ui::Button>("Equal 12", [this] { menu(); });
    fScale->drop();
    fScale->tip = "Ready-made scales";
    fScale->grow().shrink(1);
    fPlay = top->add<ui::Button>("Preview", [this] { if (fAt >= 0) silence(); else preview(); });
    fPlay->tip = "Plays scale on selected track";
    fPlay->shrink(0);
    auto* load = top->add<ui::Button>("Load Scale File\xE2\x80\xA6", [this] { if (fH.load) fH.load(); });
    load->tip = "A Scala file (.scl)";
    load->shrink(0);
    fSave = top->add<ui::Button>("Save Scale File\xE2\x80\xA6", [this] { if (fH.save) fH.save(); });
    fSave->tip = "This scale as a Scala file (.scl)";
    fSave->shrink(0);
    fKeys = body->add<Keys>();
    fKeys->move = [this](int i, double c, bool live) { put(i, c, live); };
    fKeys->down = [this](int i) { silence(); fSaid = i; show(); strike(i); };
    fKeys->let = [this] { silence(); settle(); };
    fKeys->looked = [this](int i) { fSaid = i; show(); };
    fLine = body->add<Label>("", 2, Label::Ink, 600);
    fLine->center().oneLine();
    ui::View* foot = body->add<View>();
    foot->row().alignItems(1).gap(8);
    foot->add<Label>("First note", 1, Label::Lab)->shrink(0);
    fRoot = foot->add<ui::Button>("C", [this] { roots(); });
    fRoot->drop();
    fRoot->tip = "Key the scale starts on. It keeps its usual pitch";
    fRoot->width(64).shrink(0);
    fPitchB = foot->add<ui::Button>("Concert pitch A", [this] { pitches(); });
    fPitchB->drop();
    fPitchB->tip = "432 Hz, C = 528 Hz, Om and other pitches";
    fPitchB->shrink(0);
    fA4 = foot->add<ui::NumberField>(440, fm::tuning::kA4Low, fm::tuning::kA4High, "Hz", 1);
    fA4->tip = "440 Hz is usual. Moves every key";
    fA4->width(84).shrink(0);
    fA4->onChange = [this](double v) { Tuning t = fT; t.a4 = v; give(t, false); };
    foot->add<View>()->grow();
    fReset = foot->add<ui::Button>("Reset", [this] { Tuning t = Tuning::equal(); fSaid = -1; give(t, false); });
    fReset->tip = "Back to usual tuning";
    fReset->shrink(0);
    note->setText("Drums, audio and sung words stay. Plug-ins follow if they know MPE.");
    changed();
  }
  ~TuningSheet() override { silence(); settle(); }
  std::string describe() const override { return "Tuning"; }
  bool key(const KeyEvent& e) override {
    if (e.key == Key::Escape) { silence(); settle(); }
    return Sheet::key(e);
  }
  void changed() override {
    song::Song* S = song();
    if (!S || S->plugsOpened() != fSong) { fGone = true; wakeAt(now()); return; }
    fT = Tuning::of(S->value().get("tun"));
    show();
  }
  bool loadFile(const std::string& path) override {
    const std::filesystem::path p = std::filesystem::u8path(path);
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    std::ifstream f(p, std::ios::binary);
    const auto u = p.stem().u8string();
    const std::string name(u.begin(), u.end());
    std::string err;
    Tuning t = fT;
    if (ec || !f) err = "Cannot read this file";
    else if (size > 1 << 20) err = "Not a Scala scale file";
    else if (t.readScala(std::string((std::istreambuf_iterator<char>(f)), {}), name, err)) { fSaid = -1; give(t, false); return true; }
    if (fH.say) fH.say(err);
    return false;
  }
  bool saveFile(const std::string& path) override {
    std::filesystem::path p = std::filesystem::u8path(path);
    if (p.extension() != ".scl") p += ".scl";
    std::ofstream f(p, std::ios::binary);
    f << fT.scala();
    f.close();
    if (!f && fH.say) fH.say("Could not save there");
    return !!f;
  }

 private:
  song::Song* song() const { return fA->song() && !fA->song()->empty() ? fA->song() : nullptr; }
  void give(const Tuning& t, bool live) {
    song::Song* S = song();
    if (!S) return;
    fT = t;
    if (S->setTuning(t.value(), live)) { fLive = fLive || live; fA->edited(true); }
    show();
    if (!live) settle();
  }
  void settle() {
    if (!fLive) return;
    fLive = false;
    if (song::Song* S = song()) S->endGesture();
  }
  void put(int i, double c, bool live) {
    Tuning t = fT;
    // a key stays between its neighbours, so a scale never crosses itself by hand
    double lo = t.even(i) - kMost, hi = t.even(i) + kMost;
    if (i > 0) lo = std::max(lo, std::min(t.at(i - 1), t.at(i)));
    hi = std::min(hi, std::max(i + 1 < t.steps() ? t.at(i + 1) : t.round() + t.c0, t.at(i)));
    lo = std::min(lo, t.at(i));
    c = std::clamp(c, lo, std::max(lo, hi));
    if (std::fabs(c - t.at(i)) < 1e-9) return;
    if (t.name.empty() || t.name.compare(0, 4, "Own ") != 0) t.name = t.name.empty() || t.name == "Equal 12" ? "Own tuning" : "Own " + t.name;
    t.put(i, c);
    fSaid = i;
    give(t, live);
    if (live && fKeys->held == i) { fAgain = true; wakeAt(now() + 0.12); }  // heard anew when the hand rests a moment
  }
  // the key on the selected track
  bool playable() const { song::Song* S = song(); return S && fA->selTrack >= 0 && fA->selTrack < (int)S->tracks.size() && S->tracks[(size_t)fA->selTrack].kind == "inst"; }
  void strike(int i) {
    hush();
    if (!playable()) return;
    song::Song* S = song();
    fTrack = S->tracks[(size_t)fA->selTrack].id;
    fPitch = std::min(127, 60 + fT.root + i);
    fA->engine().note(fTrack, true, fPitch, 0.8f);
  }
  // the scale's own notes, one after the other
  void preview() {
    if (!playable()) { if (fH.say) fH.say("Select an instrument track"); return; }
    silence();
    fNotes = song::previewOf(fT);
    fAt = 0;
    fPlay->setText("Stop");
    step();
  }
  void step() {
    if (fAt >= (int)fNotes.size()) { silence(); return; }
    const int i = fNotes[(size_t)fAt++];
    strike(i);
    fKeys->sounds = i % std::max(1, fT.steps());
    fKeys->invalidate();
    fNextAt = now() + (fAt == (int)fNotes.size() ? 0.7 : 0.28);
    wakeAt(fNextAt);
  }
  void silence() {
    if (fAt >= 0) { fAt = -1; fKeys->sounds = -1; fKeys->invalidate(); fPlay->setText("Preview"); }
    hush();
  }
  void hush() {
    fAgain = false;
    if (fPitch < 0) return;
    fA->engine().note(fTrack, false, fPitch, 0);
    fPitch = -1;
  }
  void show() {
    fKeys->t = fT;
    fKeys->at = std::clamp(fKeys->at, 0, fT.steps() - 1);
    if (fKeys->held >= fT.steps()) fKeys->held = -1;
    fKeys->invalidate();
    fScale->setText(fT.name.empty() ? "Own tuning" : fT.name);
    fScale->setOn(!fT.usual());
    fReset->setEnabled(!fT.usual());
    fRoot->setText(noteClass(fT.root));
    if (!fA4->editing()) fA4->setValue(fT.a4);
    if (fSaid >= fT.steps()) fSaid = -1;
    const double off = fSaid < 0 ? 0 : fT.off(fSaid);
    fLine->setText(fSaid < 0 ? std::to_string(fT.steps()) + (fT.steps() == 1 ? " note" : " notes") + ", again after " + cents(fT.round(), false) + " cents"
                             : fKeys->name(fSaid) + ": " + (std::fabs(off) < 0.05 ? "usual place" : cents(std::fabs(off), false) + (off > 0 ? " cents higher" : " cents lower")) + ". " + tunedKey(fT, std::min(127, 60 + fT.root + fSaid)));
  }
  void menu() {
    std::vector<ui::MenuItem> m;
    addTunings(m, fA, fH.keep, [this] { fSaid = -1; changed(); });
    const SkRect r = fScale->winRect();
    ui::openMenu(*window(), std::move(m), {r.left(), r.bottom() + 2});
  }
  void pitches() {
    std::vector<ui::MenuItem> m;
    addPitches(m, fA, fH.keep, [this] { changed(); });
    const SkRect r = fPitchB->winRect();
    ui::openMenu(*window(), std::move(m), {r.left(), r.bottom() + 2});
  }
  void roots() {
    std::vector<ui::MenuItem> m;
    for (int k = 0; k < 12; ++k) {
      ui::MenuItem i;
      i.label = noteClass(k);
      i.check = true;
      i.checked = fT.root == k;
      i.run = [this, k] { Tuning t = fT; t.root = k; fSaid = -1; give(t, false); };
      m.push_back(std::move(i));
    }
    const SkRect r = fRoot->winRect();
    ui::openMenu(*window(), std::move(m), {r.left(), r.bottom() + 2});
  }
  void wake(double t) override {
    Sheet::wake(t);
    if (fGone) { close(); return; }
    if (fAgain && fKeys->held >= 0) strike(fKeys->held);
    if (fAt >= 0) { if (now() + 0.005 >= fNextAt) step(); else wakeAt(fNextAt); }
  }

  ui::ArrangeScreen* fA;
  TuningHooks fH;
  long fSong = 0;
  Tuning fT;
  Keys* fKeys;
  ui::Button *fScale, *fPlay, *fSave, *fRoot, *fReset, *fPitchB;
  ui::NumberField* fA4;
  Label* fLine;
  std::string fTrack;
  int fPitch = -1, fSaid = -1;
  std::vector<int> fNotes;   // what Preview plays, and which comes next (-1: none)
  int fAt = -1;
  double fNextAt = 0;
  bool fLive = false, fGone = false, fAgain = false;
};
}  // namespace

std::unique_ptr<TuningWindow> tuningWindow(ui::ArrangeScreen* a, TuningHooks h) { return std::make_unique<TuningSheet>(a, std::move(h)); }

void openTuning(AppCore& app, const std::string& scalaFile) {
  AppCore* ap = &app;
  if (!songOf(app)) { needSong(app); return; }
  auto* w = static_cast<TuningWindow*>(findSheet("tuning"));
  if (!w || scalaFile.empty()) {
    TuningHooks h;
    h.keep = tuningKeep(app);
    h.say = [ap](const std::string& s) { ap->ui().notify(s, 2); };
    h.load = [ap] {
      ap->host().openFileDialog([](std::vector<std::string> p) {  // the dialog can outlive the window
        if (auto* s = static_cast<TuningWindow*>(findSheet("tuning")); s && !p.empty()) s->loadFile(p[0]);
      });
    };
    h.save = [ap] {
      ap->host().saveFileDialog("Scale.scl", [](std::string p) {
        if (auto* s = static_cast<TuningWindow*>(findSheet("tuning")); s && !p.empty()) s->saveFile(p);
      });
    };
    w = static_cast<TuningWindow*>(openSheet(app, "tuning", tuningWindow(app.arrangement(), std::move(h))));
  }
  if (w && !scalaFile.empty()) w->loadFile(scalaFile);
}

void installTuning(AppCore& app, Reg& C) {
  AppCore* ap = &app;
  installTuningMenus(app, C);
  C("song.tuning", "Tuning\xE2\x80\xA6", "Edit", "own tuning scale file scala scl microtonal cents just intonation pythagorean quarter tones 432 concert pitch keys", [ap] { openTuning(*ap); });
  auto before = app.arrangement()->onSongChanged;
  app.arrangement()->onSongChanged = [before] {
    if (before) before();
    if (auto* s = static_cast<TuningWindow*>(findSheet("tuning"))) s->changed();
  };
}

}  // namespace fn::rest
