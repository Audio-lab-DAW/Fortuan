// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// ARA plug-ins (Melodyne) in a process of their own. Part of apart.cpp. The plug-in's ARA document lives in its process, made by the
// same ara_link.cpp as in the app; here is what lies between. The sounds stay in the app: a clip names its sound by a number, and
// whatever thread of the plug-in reads it gets the piece it asks for through a window of shared memory, filled by the app's reader
// thread. So no sound is stored twice, and a plug-in that reads while the app's main thread waits for it is served, too.

// ---- the app's side
void AraBox::read(In& in) {
    const uint32_t w = in.v<uint32_t>(), no = in.v<uint32_t>(), tag = in.v<uint32_t>(); const long long pos = in.v<long long>(); const int n = in.v<int>();
    if (in.bad || w >= (uint32_t)kPieces || !open || n < 0 || n > kPiece) return;
    Sound s; { std::lock_guard<std::mutex> g(m); const auto it = sounds.find(tag); if (it != sounds.end()) s = it->second; }
    Piece* p = (Piece*)mem[w].p;
    const std::vector<float>* ch[kCh] = {s.L.get(), s.R ? s.R.get() : nullptr};
    for (int c = 0; c < kCh; c++) {
        if (c && !ch[c]) break;
        const long long size = ch[c] ? (long long)ch[c]->size() : 0, a = std::clamp<long long>(-pos, 0, n), b = std::clamp<long long>(size - pos, a, n);
        std::memset(p->s[c], 0, sizeof(float) * (size_t)a);
        if (b > a) std::memcpy(p->s[c] + a, ch[c]->data() + pos + a, sizeof(float) * (size_t)(b - a));
        std::memset(p->s[c] + b, 0, sizeof(float) * (size_t)(n - b));
    }
    p->done.store(no); mem[w].wake(p->done, 0);
}
void AraBox::drop(In& in) {   // the plug-in has let go of a sound (unless a track was handed it again since)
    const uint32_t tag = in.v<uint32_t>(), given = in.v<uint32_t>(); Sound s;
    std::lock_guard<std::mutex> g(m); const auto it = sounds.find(tag);
    if (it != sounds.end() && it->second.given == given) { s = std::move(it->second); sounds.erase(it); }
}
void putEdits(Out& o, const AraArchive& a) { o.s(a.factory).s(a.archiveId).s(a.name).d(a.data); }
AraArchive getEdits(In& in) { AraArchive a; a.factory = in.s(); a.archiveId = in.s(); a.name = in.s(); a.data = in.d(); return a; }
// the process hears of the song's tempo and saved edits, when it has not yet
void tellSong(Proc& p) {
    AraBox& b = p.ara; std::vector<AraTempo> t; int num = 4, den = 4; In r;
    if (const long no = araContext(t, num, den); no != b.song) {
        Out o; o.v((uint32_t)t.size()); for (const AraTempo& e : t) o.v(e); o.v(num).v(den);
        if (p.call(opAraSong, 0, o, r, 60)) b.song = no;
    }
    if (const long no = araEpoch(); no != b.edits) {
        std::vector<AraArchive> a; for (const std::string& f : b.factories) if (AraArchive x; araArchiveOf(f, x)) a.push_back(std::move(x));
        Out o; o.v((uint32_t)a.size()); for (const AraArchive& x : a) putEdits(o, x);
        if (p.call(opAraEdits, 0, o, r, 120)) b.edits = no;
    }
}
bool storeOf(Proc& p, std::vector<AraArchive>& out) {
    In r; if (!p.call(opAraStore, 0, {}, r, 120)) return false;
    for (uint32_t n = r.v<uint32_t>(); n-- && !r.bad;) { AraArchive a = getEdits(r); if (!r.bad && !a.data.empty()) out.push_back(std::move(a)); }
    return !r.bad;
}
class FarLink;
std::set<FarLink*>& gFarLinks = *new std::set<FarLink*>;   // gFarM
std::atomic<int> gFarCount{0}; std::atomic<bool> gFarQuit{false};
class FarLink : public AraLink, public FarAra {
public:
    std::shared_ptr<PluginInstance> p; Remote* r = nullptr; std::string name;
    std::vector<AraClip> clips; double sr = 0, bpm = 0; std::string sig;   // what the track plays: given again after a crash

    bool bindTo(Line& l, std::string& err) override {
        Proc& q = *l.proc; AraBox& b = q.ara;
        if (!b.open) {
            for (auto& m : b.mem) if (!m.p && !m.make(sizeof(Piece))) { m.end(sizeof(Piece)); err = "no shared memory"; return false; }
            b.open = true;
            for (int i = 0; i < kPieces; i++) {
                const sys::Gift g = q.kid.give(b.mem[i]); Out o;
#ifdef _WIN32
                o.v(g.h[0]).v(g.h[1]).v(g.h[2]);
#endif
                q.send(opAraWindow, (uint32_t)i, o, &g); b.mem[i].shared();
            }
        }
        In a; if (!q.call(opAraBind, l.id, Out().s(name), a, 60) || a.bad) { err = "it ended while it was bound to the song"; return false; }
        const bool ok = a.v<bool>(); err = a.s(); if (!ok) return false;
        factoryName = a.s(); factoryId = a.s();
        if (b.factories.insert(factoryId).second) b.edits = -1;
        return true;
    }
    std::string giveTo(Line& l) override {
        if (!sr) return "";
        Proc& q = *l.proc; AraBox& b = q.ara;
        if (r->araGeneration == araEpoch()) tellSong(q);
        Out o; o.v(sr).v(bpm).v((uint32_t)clips.size());
        for (const AraClip& c : clips) {
            uint32_t tag = 0, given = 0; const bool two = c.R && c.R != c.L;
            {
                std::lock_guard<std::mutex> g(b.m);
                for (auto& kv : b.sounds) if (kv.second.L == c.L) tag = kv.first;
                if (!tag) { tag = ++b.next; b.sounds[tag] = {c.L, two ? c.R : nullptr, 0}; }
                given = ++b.sounds[tag].given;
            }
            o.v(tag).v(given).v((int64_t)c.L->size()).v(two).v((int64_t)c.at).v((int64_t)c.off).v((int64_t)c.len).s(c.src).s(c.id);
        }
        In a; if (!q.call(opAraClips, l.id, o, a, 120) || a.bad) return "ARA: the plug-in ended while it took the clips";
        const std::string line = a.s(); nRegions_ = a.v<int>(); nSources_ = a.v<int>(); holds_ = a.v<int>();
        if (a.v<bool>()) b.holds = b.edits;
        return line;
    }
    void analysed(float v) override { progressIs(v); }
    std::string setClips(const std::vector<AraClip>& all, double rate, double tempo) override {
        std::lock_guard<std::mutex> g(gFarM);
        keepLevels(all);   // a gain or a fade needs nothing of the plug-in
        std::vector<AraTempo> t; int x, y;
        std::string s = std::to_string(rate) + "|" + std::to_string(tempo) + "|" + std::to_string(araContext(t, x, y)) + "|" + std::to_string(araEpoch());
        for (const AraClip& c : all) s += "|" + std::to_string((uintptr_t)c.L.get()) + ":" + std::to_string(c.at) + ":" + std::to_string(c.off) + ":" + std::to_string(c.len) + ":" + c.src + ":" + c.id;
        if (s == sig) return "";
        sig = s; sr = rate; bpm = tempo; clips.clear();
        for (const AraClip& c : all) if (c.L && c.len > 0) { clips.push_back(c); if (c.src.empty()) clips.back().src = "buffer-" + std::to_string((uintptr_t)c.L.get()); }
        return r->dead() ? "" : giveTo(*r->ln());   // (one that has ended gets them when it comes back)
    }
    bool select(const std::vector<std::string>& ids) override {
        Out o; o.v((uint32_t)ids.size()); for (auto& i : ids) o.s(i);
        In a; return r->ask(opAraSelect, o, a, 30) && a.v<bool>();
    }
    std::string notesJson(const std::string& clip) override {
        In a; if (!r->ask(opAraNotes, Out().s(clip), a, 60)) return "\"ok\":false,\"error\":\"this plug-in has stopped\"";
        return a.s();
    }
    ~FarLink() override {
        std::lock_guard<std::mutex> g(gFarM);
        { std::lock_guard<std::mutex> c(r->cbM); r->ara = nullptr; }
        gFarLinks.erase(this); --gFarCount;
        const auto l = r->ln(); Proc& q = *l->proc; if (r->dead()) return;
        bool last = true; for (FarLink* o : gFarLinks) last &= o->r->ln()->proc != l->proc;
        // the last one: its process ends with it, so its edits are kept for an undo (unless another song is open since)
        if (last && !gFarQuit && q.ara.holds == r->araGeneration && r->araGeneration == araEpoch()) {
            std::vector<AraArchive> a; storeOf(q, a); for (auto& x : a) araKeep(std::move(x), r->araGeneration);
        }
        In a; q.call(opAraUnbind, l->id, {}, a, 60);
    }
};
std::vector<std::shared_ptr<Proc>> farProcs() {   // gFarM
    std::vector<std::shared_ptr<Proc>> v;
    const long generation = araEpoch();
    for (FarLink* l : gFarLinks) {
        if (l->r->araGeneration != generation) continue;
        auto p = l->r->ln()->proc;
        if (!p->dead.load() && std::find(v.begin(), v.end(), p) == v.end()) v.push_back(std::move(p));
    }
    return v;
}

// ---- the plug-in's side
sys::Mem gPiece[kPieces]; std::mutex gPieceM; std::condition_variable gPieceCv; bool gPieceBusy[kPieces]; uint32_t gPieceNo = 0;
struct FarSound : AraSound {
    uint32_t tag = 0, given = 0;
    ~FarSound() override { gChild->say(opAraDrop, 0, Out().v(tag).v(given)); }
    bool read(long long pos, long long n, void* const bufs[], bool f64) override {
        int w = -1; uint32_t no = 0;
        {
            std::unique_lock<std::mutex> l(gPieceM);
            gPieceCv.wait(l, [&] { for (int i = 0; i < kPieces; i++) if (!gPieceBusy[i]) { w = i; return true; } return false; });
            gPieceBusy[w] = true;
        }
        Piece* p = (Piece*)gPiece[w].p; bool ok = p != nullptr;
        for (long long at = 0; ok && at < n; at += kPiece) {
            const int m = (int)std::min<long long>(kPiece, n - at);
            { std::lock_guard<std::mutex> l(gPieceM); no = ++gPieceNo; }
            gChild->say(opAraRead, 0, Out().v((uint32_t)w).v(no).v(tag).v(pos + at).v(m));
            for (const int64_t end = (int64_t)nowNs() + 10000000000ll; ok && p->done.load(std::memory_order_acquire) != no;) {
                const uint32_t was = p->done.load(); if (was == no) break;
                gPiece[w].wait(p->done, was, 1000000000, 0); ok = (int64_t)nowNs() < end;
            }
            for (int c = 0; ok && c < ch; c++) {
                const float* s = p->s[std::min(c, kCh - 1)];
                if (f64) std::copy(s, s + m, (double*)bufs[c] + at); else std::memcpy((float*)bufs[c] + at, s, sizeof(float) * (size_t)m);
            }
        }
        { std::lock_guard<std::mutex> l(gPieceM); gPieceBusy[w] = false; }
        gPieceCv.notify_one();
        return ok;
    }
};
std::map<uint32_t, std::weak_ptr<FarSound>> gFarSounds;   // main thread
bool Child::ara(const Head& h, In& in, sys::Gift gift) {
    if (h.op == opAraWindow) {
#ifdef _WIN32
        for (uint64_t& x : gift.h) x = in.v<uint64_t>();
#endif
        if (h.id >= (uint32_t)kPieces || !gPiece[h.id].take(gift, sizeof(Piece))) sys::leave(1);
        return true;
    }
    Out o; const auto it = list.find(h.id); Hosted* H = it == list.end() ? nullptr : it->second.get();
    struct Inside { Shared* s; Inside(Shared* x) : s(x) { if (s) s->asked = 1; } ~Inside() { if (s) s->asked = 0; } } inside(H ? H->sh : nullptr);
    switch (h.op) {
        case opAraSong: {
            std::vector<AraTempo> t(std::min<uint32_t>(in.v<uint32_t>(), 1u << 20)); for (AraTempo& e : t) e = in.v<AraTempo>();
            const int num = in.v<int>(), den = in.v<int>(); if (!in.bad) araSetContext(t, num, den);
            break;
        }
        case opAraEdits: { std::vector<AraArchive> a; for (uint32_t n = in.v<uint32_t>(); n-- && !in.bad;) a.push_back(getEdits(in)); araSetArchives(std::move(a), false); break; }
        case opAraStore: { const auto a = araStoreArchives(); o.v((uint32_t)a.size()); for (auto& x : a) putEdits(o, x); break; }
        case opAraStatus: { const std::string s = araStatusJson(); o.s(s.substr(8, s.size() - 9)); break; }   // (what is between the brackets of "docs":[])
        default:
            if (!H) break;
            if (h.op == opAraBind) { std::string err; H->link = AraLink::make(H->p, in.s(), err); o.v(H->link != nullptr).s(err); if (H->link) o.s(H->link->factoryName).s(H->link->factoryId); }
            else if (h.op == opAraUnbind) { const bool plays = H->place >= 0; players.remove(H); H->link.reset(); if (plays) players.add(H); }
            else if (!H->link) break;
            else if (h.op == opAraClips) {
                const double sr = in.v<double>(), bpm = in.v<double>(); std::vector<AraClip> v; std::vector<std::shared_ptr<FarSound>> hold;
                for (uint32_t n = in.v<uint32_t>(); n-- && !in.bad;) {
                    const uint32_t tag = in.v<uint32_t>(), given = in.v<uint32_t>(); const int64_t frames = in.v<int64_t>(); const bool two = in.v<bool>();
                    AraClip c; c.at = (long)in.v<int64_t>(); c.off = (long)in.v<int64_t>(); c.len = (long)in.v<int64_t>(); c.src = in.s(); c.id = in.s(); if (in.bad) break;
                    auto s = gFarSounds[tag].lock();
                    if (!s) { s = std::make_shared<FarSound>(); s->tag = tag; s->frames = (long)frames; s->ch = two ? 2 : 1; gFarSounds[tag] = s; }
                    s->given = given; c.away = s; v.push_back(std::move(c));
                }
                o.s(H->link->setClips(v, sr, bpm)).v(H->link->regions()).v(H->link->sources()).v(H->link->holds()).v(H->link->current());
                v.clear(); for (auto g = gFarSounds.begin(); g != gFarSounds.end();) g = g->second.expired() ? gFarSounds.erase(g) : std::next(g);
            }
            else if (h.op == opAraSelect) { std::vector<std::string> v; for (uint32_t n = in.v<uint32_t>(); n-- && !in.bad;) v.push_back(in.s()); o.v(H->link->select(v)); }
            else if (h.op == opAraNotes) o.s(H->link->notesJson(in.s()));
    }
    say(opReply, h.id, o);
    return true;
}
void Child::araNews() {
    static int64_t last = 0; const int64_t now = (int64_t)nowNs();
    if (!araAny() || now - last < 100000000) return;
    last = now;
    for (const std::string& l : araPump()) say(opAraEvent, 0, Out().s(l));
    for (auto& kv : list) if (Hosted& H = *kv.second; H.link && H.link->progress() != H.analysed) say(opAraProgress, kv.first, Out().v(H.analysed = H.link->progress()));
}
