// Fortuan Native: the main device by rank (core/sound_rank.h) and its box in Settings > Audio.
#include "core/sound_rank.h"

#include <algorithm>
#include <memory>
#include <sstream>

#include "core/sound_page.h"
#include "core/ui/face_button.h"
#include "core/ui/widgets.h"

namespace fn {

std::vector<RankedDevice> parseRanks(const std::string& text) {  // a line each: 1 or 0, tab, uid, tab, name
  std::vector<RankedDevice> list;
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);) {
    const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
    if (b == std::string::npos) continue;
    list.push_back({l.substr(a + 1, b - a - 1), l.substr(b + 1), l.substr(0, a) == "1"});
  }
  return list;
}

std::string ranksText(const std::vector<RankedDevice>& list) {
  std::string t;
  for (auto& d : list) t += std::string(d.on ? "1" : "0") + "\t" + d.uid + "\t" + d.name + "\n";
  return t;
}

void mergeRanks(std::vector<RankedDevice>& list, const std::vector<PresentDevice>& here) {
  auto isHere = [&](const std::string& uid) { return std::any_of(here.begin(), here.end(), [&](const PresentDevice& p) { return p.uid == uid; }); };
  for (auto& p : here) {
    auto same = std::find_if(list.begin(), list.end(), [&](const RankedDevice& d) { return d.uid == p.uid; });
    if (same != list.end()) { same->name = p.name; continue; }
    auto moved = std::find_if(list.begin(), list.end(), [&](const RankedDevice& d) { return d.name == p.name && !isHere(d.uid); });
    if (moved != list.end()) moved->uid = p.uid;
    else list.push_back({p.uid, p.name, p.on});
  }
}

std::string bestRank(const std::vector<RankedDevice>& list, const std::vector<PresentDevice>& here) {
  for (auto& d : list)
    if (d.on) for (auto& p : here) if (p.uid == d.uid) return d.uid;
  return "";
}

namespace {

const char* const kExplain =
    "Main device connects by itself, so there is no menu to open again.\n"
    "Rank devices: number 1 is your main one. Plug it in and Fortuan switches to it.\n"
    "Unplug it, switch it off or untick it, and Fortuan goes to the next one, and keeps playing.\n"
    "Output and input each have their own list. New devices go to the end.\n"
    "A device picked by hand stays until a higher one comes or it goes.";

class Explain : public ui::Label {
 public:
  Explain() : ui::Label("?", 3, ui::Label::Mut, 700) { tip = kExplain; tipAlways = true; hitPad = 6; }
  bool hitSelf(SkPoint) const override { return true; }  // words are clear to the pointer; this one explains
};

class RankBox : public ui::Box {
 public:
  explicit RankBox(SoundPage& s) : ui::Box(ui::Box::Panel, 8, true), fS(s) {
    padding(8, 12).gap(4).shrink(0);
    ui::View* head = add<ui::View>();
    head->row().alignItems(1).gap(10).height(26);
    fOn = head->add<ui::FaceButton>(ui::FaceButton::Tick, "", "Connect main device by itself", [this] { fS.setByRank(!fS.byRank()); });
    head->add<ui::View>()->grow();
    head->add<Explain>();
    fLists = add<ui::View>();
    fLists->gap(2);
    // never rebuilt inside a click: a change asks for the next frame
    fS.onRanks = [this, alive = std::weak_ptr<int>(fAlive)] { if (!alive.expired() && window()) wakeAt(window()->now()); };
    build();
  }
  void wake(double) override { build(); }

 private:
  void build() {
    fOn->setOn(fS.byRank());
    fLists->clearChildren();
    if (fS.byRank()) { list(true, "Output"); list(false, "Input"); }
    relayout();
  }
  void list(bool out, const char* title) {
    fLists->add<ui::Label>(title, 1, ui::Label::Mut);
    const std::vector<SoundPage::RankRow> rows = fS.ranks(out);
    if (rows.empty()) fLists->add<ui::Label>("None connected", 1, ui::Label::Mut);
    for (size_t i = 0; i < rows.size(); ++i) {
      const SoundPage::RankRow& r = rows[i];
      ui::View* v = fLists->add<ui::View>();
      v->row().alignItems(1).gap(8).height(26);
      v->add<ui::Label>(std::to_string(i + 1), 2, ui::Label::Mut)->width(18);
      const std::string uid = r.uid;
      auto* tick = v->add<ui::FaceButton>(ui::FaceButton::Tick, "", r.name, [this, out, uid, on = r.on] { fS.rankOn(out, uid, !on); });
      tick->setOn(r.on);
      tick->shrink(1);
      v->add<ui::View>()->grow();
      if (r.now || !r.here) v->add<ui::Label>(r.now ? "In use" : "Not connected", 1, r.now ? ui::Label::Accent : ui::Label::Mut);
      auto* up = v->add<ui::FaceButton>(ui::FaceButton::Key, "rankup", "", [this, out, uid] { fS.rankMove(out, uid, -1); }, 0, "Rank " + r.name + " higher");
      up->tip = "Rank higher";
      up->setEnabled(i > 0);
      auto* down = v->add<ui::FaceButton>(ui::FaceButton::Key, "rankdown", "", [this, out, uid] { fS.rankMove(out, uid, 1); }, 0, "Rank " + r.name + " lower");
      down->tip = "Rank lower";
      down->setEnabled(i + 1 < rows.size());
    }
  }
  SoundPage& fS;
  ui::FaceButton* fOn = nullptr;
  ui::View* fLists = nullptr;
  std::shared_ptr<int> fAlive = std::make_shared<int>(0);
};

}  // namespace

void addRankBox(ui::View* page, SoundPage& sound) { page->add<RankBox>(sound); }

}  // namespace fn
