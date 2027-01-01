// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// What ara_link.cpp asks of the ARA documents in other processes. Part of apart.cpp, see apart_ara.inc.
std::shared_ptr<AraLink> araFarMake(std::shared_ptr<PluginInstance> p, const std::string& name, std::string& err, bool& is) {
    Remote* r = dynamic_cast<Remote*>(p.get()); is = r != nullptr; if (!r) return nullptr;
    std::unique_lock<std::mutex> g(gFarM);
    std::shared_ptr<FarLink> l(new FarLink(), [](FarLink* x) { plugUiDelete(x); });
    l->p = std::move(p); l->r = r; l->name = name; gFarLinks.insert(l.get()); ++gFarCount;
    if (!l->bindTo(*r->ln(), err)) { g.unlock(); return nullptr; }
    std::lock_guard<std::mutex> c(r->cbM); r->ara = l.get();
    return l;
}
void araFarSong() { std::lock_guard<std::mutex> g(gFarM); for (auto& p : farProcs()) tellSong(*p); }
void araFarStore(std::vector<AraArchive>& out, long epoch) {
    std::lock_guard<std::mutex> g(gFarM);
    for (auto& p : farProcs()) { std::vector<AraArchive> a; storeOf(*p, a); for (auto& x : a) { if (p->ara.holds == epoch) araKeep(x, epoch); out.push_back(std::move(x)); } }
}
std::string araFarStatus() {
    std::lock_guard<std::mutex> g(gFarM); std::string s;
    for (auto& p : farProcs()) { In r; if (p->call(opAraStatus, 0, {}, r, 30)) if (const std::string x = r.s(); !x.empty()) s += (s.empty() ? "" : ",") + x; }
    return s;
}
bool araFarAny() { return gFarCount.load() > 0; }
void araFarQuit(bool on) { gFarQuit = on; }
