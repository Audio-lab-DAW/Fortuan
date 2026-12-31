// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: the relatives of a held letter (os/accents.h).
#include "os/accents.h"

#include <map>

#include "include/core/SkCanvas.h"

#include "core/ui/widgets.h"

namespace fn::os {

const std::vector<std::string>& relatives(const std::string& letter) {
  // most used in Belgium and around it first
  static const std::map<std::string, std::vector<std::string>> M = {
      {"a", {"à", "â", "ä", "á", "æ", "ã", "å"}}, {"e", {"é", "è", "ê", "ë", "ē", "ę"}}, {"i", {"î", "ï", "í", "ì", "ī"}}, {"o", {"ô", "ö", "ó", "œ", "ò", "õ", "ø"}},
      {"u", {"ù", "û", "ü", "ú", "ū"}}, {"c", {"ç", "ć", "č"}}, {"n", {"ñ", "ń"}}, {"s", {"ß", "ś", "š"}}, {"y", {"ÿ", "ý"}}, {"z", {"ž", "ź", "ż"}}, {"l", {"ł"}},
      {"A", {"À", "Â", "Ä", "Á", "Æ", "Ã", "Å"}}, {"E", {"É", "È", "Ê", "Ë", "Ē", "Ę"}}, {"I", {"Î", "Ï", "Í", "Ì", "Ī"}}, {"O", {"Ô", "Ö", "Ó", "Œ", "Ò", "Õ", "Ø"}},
      {"U", {"Ù", "Û", "Ü", "Ú", "Ū"}}, {"C", {"Ç", "Ć", "Č"}}, {"N", {"Ñ", "Ń"}}, {"S", {"Ś", "Š"}}, {"Y", {"Ÿ", "Ý"}}, {"Z", {"Ž", "Ź", "Ż"}}, {"L", {"Ł"}}};
  static const std::vector<std::string> none;
  const auto it = M.find(letter);
  return it == M.end() ? none : it->second;
}

namespace {
class Bar : public ui::Box {
 public:
  Bar(Accents& a, const std::vector<std::string>& list) : Box(Panel, 8, true) {
    row().padding(4).gap(2);
    for (size_t i = 0; i < list.size(); ++i) {
      ui::View* k = add<Letter>(a, i);
      k->alignItems(1).padding(3, 9);
      k->add<ui::Label>(list[i], 3, ui::Label::Ink)->oneLine();
      k->add<ui::Label>(std::to_string(i + 1), 1, ui::Label::Mut)->oneLine();
    }
  }
  std::string describe() const override { return "Relatives of a letter"; }

 private:
  struct Letter : ui::View {
    Letter(Accents& a, size_t i) : fA(a), fI(i) {}
    bool hitSelf(SkPoint) const override { return true; }
    void paint(SkCanvas* c, const ui::Ctx& x) override {
      if (!hovered() && !on) return;
      SkPaint p;
      p.setAntiAlias(true);
      p.setColor(ui::quietFace(x.th, true));
      c->drawRoundRect(bounds(), 5, 5, p);
    }
    void hoverChanged() override { invalidate(); }
    bool pointer(const PointerEvent& e, SkPoint) override {
      if (e.kind == PointerEvent::Up && e.button == 0) fA.take(fI);  // closed layers are freed at the next frame
      return e.kind == PointerEvent::Down || e.kind == PointerEvent::Up;
    }
    bool on = false;
    Accents& fA;
    size_t fI;
  };

 public:
  void mark(int at) {
    for (size_t i = 0; i < children().size(); ++i) {
      auto* l = static_cast<Letter*>(children()[i].get());
      if (l->on != ((int)i == at)) { l->on = !l->on; l->invalidate(); }
    }
  }
};
}  // namespace

void Accents::close() {
  if (open()) fW.closeLayer(fBar);
  fBar = nullptr;
  fAt = -1;
}

void Accents::show(const std::string& letter) {
  fList = relatives(letter);
  fField = fW.focused();
  const SkRect r = fField->winRect();
  const float x = r.left() + fField->caretX() * fField->winScale();
  auto b = std::make_unique<Bar>(*this, fList);
  fBar = b.get();
  fW.openLayer(std::move(b), {std::max(4.f, std::min(x, r.right()) - 18), r.top() > 70 ? r.top() - 58 : r.bottom() + 6});
}

void Accents::take(size_t i) {
  const std::string s = i < fList.size() ? fList[i] : "";
  close();
  if (s.empty() || !fField || !ui::View::alive(fField) || fW.focused() != fField) return;
  KeyEvent back;
  back.down = true;
  back.key = Key::Backspace;  // the letter itself stands there already
  fField->key(back);
  fField->text({s, false});
}

bool Accents::key(const KeyEvent& e) {
  if (!e.down) return false;
  fHeld = e.repeat;
  fSwallow = false;
  if (!open()) { fBar = nullptr; return false; }
  if (e.repeat && e.key != Key::Left && e.key != Key::Right) return fSwallow = true;
  if (fW.focused() != fField) { close(); return false; }
  const char c = keyChar(e.key);
  // where the numbers are, also on a keyboard that has them with Shift (French, Belgian)
  const int n = c >= '1' && c <= '9' ? c - '1' : e.pos >= 2 && e.pos <= 10 ? e.pos - 2 : -1;
  if (n >= 0 && n < (int)fList.size()) { take((size_t)n); return fSwallow = true; }
  const int most = (int)fList.size();
  if (e.key == Key::Left || e.key == Key::Right) {
    fAt = fAt < 0 ? (e.key == Key::Right ? 0 : most - 1) : (fAt + (e.key == Key::Right ? 1 : most - 1)) % most;
    static_cast<Bar*>(fBar)->mark(fAt);
    return true;
  }
  if ((e.key == Key::Enter || e.key == Key::Space) && fAt >= 0) { take((size_t)fAt); return fSwallow = true; }
  close();
  return e.key == Key::Escape;  // only the row goes, the field stays
}

bool Accents::text(const std::string& typed) {
  if (fSwallow) return true;
  if (!fHeld || open()) return open() && fHeld;
  ui::View* f = fW.focused();
  if (!f || !f->typing() || relatives(typed).empty()) return false;
  show(typed);
  return true;
}

}  // namespace fn::os
