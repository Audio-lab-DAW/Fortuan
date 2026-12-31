// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: feedback from inside the app (see feedback.h): what is sent and what comes back.
#include "feedback/feedback.h"

#include <algorithm>
#include <cmath>

#include "core/ui/resources.h"

namespace fn::feedback {

std::string server = "https://fortuan-feedback.fortuan421.workers.dev";

bool readPage(const std::string& json, Page& out) {
  bool ok = false;
  const frame::Json j = frame::Json::parse(json, &ok);
  const frame::Json *A = j.find("areas"), *S = j.find("statements"), *T = j.find("tally");
  if (!ok || !A || !S || A->type != frame::Json::Arr || S->type != frame::Json::Arr) return false;
  Page p;
  for (auto& a : A->a) if (!a.get("id").empty() && !a.get("name").empty() && p.areas.size() < 16) p.areas.push_back({a.get("id"), a.get("name"), a.get("ask")});
  for (auto& s : S->a) {
    const frame::Json* off = s.find("off");
    if (!s.get("id").empty() && !s.get("text").empty()) p.statements.push_back({s.get("id"), s.get("text"), off && off->boolean()});
  }
  if (p.areas.empty()) return false;
  if (T) for (auto& [id, v] : T->o) p.tally[id] = {v.getNum("y"), v.getNum("n")};
  out = std::move(p);
  return true;
}

Page builtInPage() {
  Page p;
  if (const res::Blob* b = res::find("feedback/questions.json")) readPage(std::string((const char*)b->data, b->size), p);
  return p;
}

const Statement* choose(const Page& page, const std::vector<std::string>& answered, double (*dice)()) {
  const Statement* best = nullptr;
  double most = -1;
  for (const Statement& s : page.statements) {
    if (s.off || std::find(answered.begin(), answered.end(), s.id) != answered.end()) continue;
    const auto it = page.tally.find(s.id);
    const Votes v = it == page.tally.end() ? Votes{} : it->second;
    const double n = v.y + v.n, p = (v.y + 1) / (n + 2), unsure = std::sqrt(p * (1 - p) / (n + 3));
    if (n >= 40 && std::abs(p - 0.5) > 3 * unsure) continue;
    // log(dice) / unsure^2: the same order as dice^(1 / unsure^2), without running out of small numbers
    const double k = std::log(std::max(dice(), 1e-12)) / (unsure * unsure);
    if (!best || k > most) { best = &s; most = k; }
  }
  return best;
}

frame::Json bodyOf(const Answer& a) {
  frame::Json j = frame::Json::object();
  auto put = [&](const char* k, const std::string& v) { if (!v.empty()) j.set(k, frame::Json(v)); };
  put("text", a.text);
  put("area", a.area);
  put("contact", a.contact);
  put("ver", a.ver);
  put("os", a.os);
  put("src", a.src);
  if (!a.vote.empty()) {
    frame::Json v = frame::Json::object();
    v.set(a.vote, frame::Json(a.says));
    j.set("votes", std::move(v));
  }
  return j;
}

}  // namespace fn::feedback
