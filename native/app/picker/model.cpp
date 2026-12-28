#include "picker/model.h"

#include <algorithm>
#include <cmath>

namespace fn::picker {
using frame::Json;

namespace {
template <class T, size_t N>
T byName(const std::string& s, const std::pair<const char*, T> (&list)[N], T usual) {
  for (auto& [n, v] : list) if (s == n) return v;
  return usual;
}
template <class T, size_t N>
const char* nameOf(T v, const std::pair<const char*, T> (&list)[N]) {
  for (auto& [n, x] : list) if (x == v) return n;
  return list[0].first;
}
constexpr std::pair<const char*, Labels> kLabels[] = {{"mix", Labels::Mix}, {"icons", Labels::Icons}, {"text", Labels::Text}, {"both", Labels::Both}};
constexpr std::pair<const char*, Look> kLooks[] = {{"boxes", Look::Boxes}, {"joined", Look::Joined}};

std::vector<Slot> slotsOf(std::initializer_list<const char*> ids) {
  std::vector<Slot> v;
  for (const char* id : ids) v.push_back({id, "", "", ""});
  return v;
}
}  // namespace

const std::vector<ShapeInfo>& shapes() {
  static const std::vector<ShapeInfo> v{
      {Shape::Half, "half", "Half circle", 5, 7}, {Shape::Circle, "circle", "Circle", 8, 12}, {Shape::Fan, "fan", "Fan", 5, 7},
      {Shape::Grid, "grid", "Grid", 9, 12},       {Shape::Column, "column", "Column", 7, 9},  {Shape::Row, "row", "Row", 7, 9},
      {Shape::Rings, "rings", "Two rings", 16, 8}, {Shape::Honey, "honey", "Honeycomb", 6, 6}};
  return v;
}
const ShapeInfo& shapeInfo(Shape s) {
  for (auto& i : shapes()) if (i.shape == s) return i;
  return shapes()[0];
}

const Picker* Sets::find(const std::string& id) const {
  for (const Picker& p : all) if (p.id == id) return &p;
  return nullptr;
}

Sets defaults() {
  Sets s;
  Picker tools;
  tools.id = "tools";
  tools.name = "Tools";
  tools.on = {0, 2};
  tools.slots = slotsOf({"tool:scissors", "tool:pencil", "tool:pointer", "tool:marquee", "tool:eraser"});
  Picker edit;
  edit.id = "edit";
  edit.name = "Mix and edit";
  edit.shape = Shape::Grid;
  edit.slots = slotsOf({"smart:solo", "smart:mute", "smart:arm", "cmd:edit.undo", "smart:part", "cmd:edit.redo", "smart:snap", "cmd:transport.loop", "cmd:transport.metronome"});
  Picker mine;
  mine.id = "mine";
  mine.name = "My buttons";
  mine.shape = Shape::Grid;
  mine.slots.resize(9);
  s.all = {std::move(tools), std::move(edit), std::move(mine)};
  return s;
}

void setShape(Picker& p, Shape s) {
  p.shape = s;
  const size_t usual = (size_t)shapeInfo(s).usual;
  // the tools' half circle goes on below as the brief has it, where nobody has put something else
  static const std::vector<Slot> below = slotsOf({"tool:glue", "tool:mute", "tool:fade"});
  const bool round = s == Shape::Circle && p.id == "tools" && p.slots.size() == 5;
  if (round) p.slots.insert(p.slots.end(), below.begin(), below.end());
  else if ((s == Shape::Half || s == Shape::Fan) && p.id == "tools" && p.slots.size() == 8 && std::equal(below.begin(), below.end(), p.slots.begin() + 5)) p.slots.resize(5);
  while (p.slots.size() > usual && p.slots.back().empty()) p.slots.pop_back();
  if (p.slots.size() < usual) p.slots.resize(usual);
}

std::string newId(const Sets& s) {
  for (int i = 1;; ++i)
    if (const std::string id = "p" + std::to_string(i); !s.find(id)) return id;
}

Json toJson(const Sets& s) {
  Json list = Json::array();
  for (const Picker& p : s.all) {
    Json j = Json::object();
    j.set("id", p.id).set("name", p.name).set("on", p.hasTrigger() ? ui::writeTrigger(p.on) : "").set("shape", shapeInfo(p.shape).id);
    j.set("labels", nameOf(p.labels, kLabels)).set("look", nameOf(p.look, kLooks)).set("size", (double)std::round(p.size * 100) / 100).set("delay", p.delay);
    Json slots = Json::array();
    for (const Slot& k : p.slots) {
      Json o = Json::object();
      o.set("do", k.id);
      if (!k.label.empty()) o.set("label", k.label);
      if (!k.icon.empty()) o.set("icon", k.icon);
      if (!k.how.empty()) o.set("how", k.how);
      slots.push(std::move(o));
    }
    j.set("slots", std::move(slots));
    list.push(std::move(j));
  }
  return Json::object().set("v", 1).set("pickers", std::move(list));
}

Sets fromJson(const Json& j) {
  const Json* list = j.find("pickers");
  if (!list || list->type != Json::Arr) return defaults();
  Sets s;
  for (const Json& o : list->a) {
    if (o.type != Json::Obj || (int)s.all.size() >= kMostPickers) continue;
    Picker p;
    p.id = o.get("id");
    if (p.id.empty() || s.find(p.id)) p.id = newId(s);
    p.name = o.get("name", "Picker");
    if (ui::MouseTrigger t; ui::readTrigger(o.get("on"), t)) p.on = t;
    const std::string shape = o.get("shape");
    for (const ShapeInfo& i : shapes()) if (shape == i.id) p.shape = i.shape;
    p.labels = byName(o.get("labels"), kLabels, Labels::Mix);
    p.look = byName(o.get("look"), kLooks, Look::Boxes);
    const double size = o.getNum("size", 1), delay = o.getNum("delay", 0);
    p.size = std::isfinite(size) ? (float)std::clamp(size, 0.75, 1.6) : 1;
    p.delay = std::isfinite(delay) ? std::clamp(delay, 0.0, 1.0) : 0;
    if (const Json* v = o.find("slots"); v && v->type == Json::Arr)
      for (const Json& k : v->a) {
        if ((int)p.slots.size() >= kMostSlots) break;
        if (k.type == Json::Str) p.slots.push_back({k.s, "", "", ""});  // written by hand: "tool:pencil"
        else p.slots.push_back({k.get("do"), k.get("label"), k.get("icon"), k.get("how")});  // no object: an empty place, the others stay where they are
      }
    s.all.push_back(std::move(p));
  }
  return s;
}

}  // namespace fn::picker
