// Plug-ins in processes of their own: see apart.h.
#include "plug_helpers.h"
#include "apart.h"
#include "plug_ui.h"
#include "../../host/live_tools.h"
#include "../../host/plugin_api.h"

#ifndef __linux__
namespace al {
bool apartOn() { return false; }
void apartSet(bool) {}
std::unique_ptr<PluginInstance> apartCreate(const PluginInfo&, const std::string&, std::string& err) { err = "only on Linux"; return nullptr; }
bool apartChild(int, char**, int&) { return false; }
std::string apartJson() { return "[]"; }
}  // namespace al
#else
#include <fcntl.h>
#include <linux/futex.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <climits>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "../../common/json.h"

extern char** environ;

namespace al {
namespace {
constexpr int kFrames = 4096, kCh = 2, kNotes = 1024, kAutos = 256, kSock = 3;
constexpr int64_t kHungNs = 3000000000ll;   // a block that is not back by then: the plug-in hangs

struct AutoVal { uint32_t id; double v; };
// one plug-in's place in shared memory. req: the app has put a block there; ack: the plug-in is done with it
struct Shared {
    std::atomic<uint32_t> req, ack, latChanged, reload;
    std::atomic<int32_t> latency, prio;       // prio: the real-time priority of the thread that asks (0: none)
    int32_t frames, inCh, outCh, nNotes, nAutos, ok, quit;
    ProcessContext ctx;
    NoteEvent notes[kNotes];
    AutoVal autos[kAutos];
    float in[kCh][kFrames], out[kCh][kFrames];
};
static_assert(std::atomic<uint32_t>::is_always_lock_free);

void futexWake(std::atomic<uint32_t>& a) { syscall(SYS_futex, (uint32_t*)&a, FUTEX_WAKE, INT_MAX, nullptr, nullptr, 0); }
void futexWait(std::atomic<uint32_t>& a, uint32_t is, int64_t ns) {
    timespec t{(time_t)(ns / 1000000000), (long)(ns % 1000000000)};
    syscall(SYS_futex, (uint32_t*)&a, FUTEX_WAIT, is, ns > 0 ? &t : nullptr, nullptr, 0);
}
Shared* mapShared(int fd) {
    void* p = mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    return p == MAP_FAILED ? nullptr : (Shared*)p;
}

// ---- the lines on the socket: length, kind, the plug-in's number, then the values in order
enum Op : uint32_t { opReply = 1, opEvent, opSize, opCreate, opDestroy, opPrepare, opParams, opVals, opSet, opText, opGetState, opSetState,
                     opHasEditor, opOpen, opClose, opCanResize, opResize, opScale, opPresets, opLoadPreset, opStats, opTouched };
struct Out {
    std::vector<uint8_t> b;
    template <class T> Out& v(const T& x) { const uint8_t* p = (const uint8_t*)&x; b.insert(b.end(), p, p + sizeof x); return *this; }
    Out& s(const std::string& x) { v((uint32_t)x.size()); b.insert(b.end(), x.begin(), x.end()); return *this; }
    Out& d(const std::vector<uint8_t>& x) { v((uint32_t)x.size()); b.insert(b.end(), x.begin(), x.end()); return *this; }
};
struct In {
    std::vector<uint8_t> b; size_t at = 0; bool bad = false;
    template <class T> T v() { T x{}; if (at + sizeof x > b.size()) { bad = true; return x; } std::memcpy(&x, b.data() + at, sizeof x); at += sizeof x; return x; }
    std::string s() { const uint32_t n = v<uint32_t>(); if (bad || at + n > b.size()) { bad = true; return ""; } std::string x((const char*)b.data() + at, n); at += n; return x; }
    std::vector<uint8_t> d() { const uint32_t n = v<uint32_t>(); if (bad || at + n > b.size()) { bad = true; return {}; } std::vector<uint8_t> x(b.begin() + (std::ptrdiff_t)at, b.begin() + (std::ptrdiff_t)(at + n)); at += n; return x; }
};
struct Head { uint32_t size, op, id; };

bool sendAll(int fd, const Head& h, const std::vector<uint8_t>& body, int pass) {
    std::vector<uint8_t> all(sizeof h + body.size());
    std::memcpy(all.data(), &h, sizeof h);
    if (!body.empty()) std::memcpy(all.data() + sizeof h, body.data(), body.size());
    for (size_t at = 0; at < all.size();) {
        iovec io{all.data() + at, all.size() - at};
        msghdr m{}; m.msg_iov = &io; m.msg_iovlen = 1;
        alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))] = {};
        if (pass >= 0 && at == 0) {   // the shared memory goes along with the first byte
            m.msg_control = ctl; m.msg_controllen = sizeof ctl;
            cmsghdr* c = CMSG_FIRSTHDR(&m); c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int));
            std::memcpy(CMSG_DATA(c), &pass, sizeof pass);
        }
        const ssize_t n = sendmsg(fd, &m, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        at += (size_t)n;
    }
    return true;
}
bool readAll(int fd, void* to, size_t n, int* got) {
    for (size_t at = 0; at < n;) {
        iovec io{(char*)to + at, n - at};
        msghdr m{}; m.msg_iov = &io; m.msg_iovlen = 1;
        alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))] = {};
        m.msg_control = ctl; m.msg_controllen = sizeof ctl;
        const ssize_t k = recvmsg(fd, &m, MSG_CMSG_CLOEXEC);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) { int f = -1; std::memcpy(&f, CMSG_DATA(c), sizeof f); if (got) *got = f; else close(f); }
        at += (size_t)k;
    }
    return true;
}
bool readMsg(int fd, Head& h, In& in, int* got) {
    if (!readAll(fd, &h, sizeof h, got) || h.size > (1u << 30)) return false;
    in = In(); in.b.resize(h.size);
    return !h.size || readAll(fd, in.b.data(), h.size, got);
}
void put(Out& o, const PluginInfo& i) { o.s(i.format).s(i.path).s(i.uid).s(i.name).s(i.vendor).s(i.version).s(i.categories).s(i.sdk).v(i.isInstrument).v(i.isEffect); }
PluginInfo getInfo(In& in) {
    PluginInfo i; i.format = in.s(); i.path = in.s(); i.uid = in.s(); i.name = in.s(); i.vendor = in.s(); i.version = in.s(); i.categories = in.s(); i.sdk = in.s();
    i.isInstrument = in.v<bool>(); i.isEffect = in.v<bool>(); return i;
}

// ================================================================ the app's side
class Remote;
// one process, for one maker's plug-ins. The last stand-in that lets go of it ends it
struct Proc {
    std::string maker;
    int fd = -1; pid_t pid = -1;
    std::atomic<bool> dead{false};
    std::string why;                     // written before dead
    std::mutex sendM, callM, replyM, listM;
    std::condition_variable replyCv;
    bool replied = false; In reply;
    std::map<uint32_t, Remote*> list;    // listM; null: still being set up
    std::set<Shared*> waits;             // listM: their shared memory
    std::thread reader;

    bool send(uint32_t op, uint32_t id, const Out& o, int pass = -1) {
        if (dead.load()) return false;
        std::lock_guard<std::mutex> g(sendM);
        return sendAll(fd, {(uint32_t)o.b.size(), op, id}, o.b, pass);
    }
    // a call that waits for its answer; one that takes longer than `secs` ends the process
    bool call(uint32_t op, uint32_t id, const Out& o, In& r, int secs, int pass = -1) {
        std::lock_guard<std::mutex> one(callM);
        { std::lock_guard<std::mutex> g(replyM); replied = false; }
        if (!send(op, id, o, pass)) return false;
        std::unique_lock<std::mutex> g(replyM);
        if (!replyCv.wait_for(g, std::chrono::seconds(secs), [&] { return replied || dead.load(); })) { g.unlock(); end("does not answer"); return false; }
        if (!replied) return false;
        r = std::move(reply); return true;
    }
    void end(const char* w) { bool no = false; if (stopping.compare_exchange_strong(no, true)) { stopWhy = w; kill(pid, SIGKILL); } }
    std::atomic<bool> stopping{false}; std::string stopWhy;
    void read();
    ~Proc();
};
std::mutex gProcM;
std::map<std::string, std::weak_ptr<Proc>> gProcs;
std::atomic<int> gOn{-1};

// a stand-in's plug-in in one process: another one takes its place after a crash (revive)
struct Line {
    std::shared_ptr<Proc> proc; uint32_t id = 0; Shared* sh = nullptr;
    ~Line() {
        if (proc) { { std::lock_guard<std::mutex> g(proc->listM); proc->list.erase(id); proc->waits.erase(sh); } if (!proc->dead.load()) { In r; proc->call(opDestroy, id, {}, r, 10); } }
        if (sh) munmap(sh, sizeof *sh);
    }
};
class Remote : public PluginInstance {
public:
    std::shared_ptr<Line> line; mutable std::mutex lineM;   // the audio thread reads `line` under blockM, where revive changes it, too
    std::shared_ptr<Line> ln() const { std::lock_guard<std::mutex> g(lineM); return line; }
    std::string maker; double sr = 0; int block = 0; bool off = false;
    PluginInfo pinfo; BusLayout bl; HostDiag d;
    std::atomic<bool> prepared{false}, gone{false};   // gone: no sound comes from it now
    mutable std::atomic<int> lat{0};                   // its latency as last seen: asked for by the audio thread
    std::atomic<uint64_t> blocks{0}; std::atomic<int64_t> lastNs{0};
    int64_t tail = 0;
    bool maps[130] = {}; int fingers = 0;
    // audio thread
    AutoVal autos[kAutos]; int nAutos = 0;
    std::mutex blockM; bool pending = false; int64_t sentAt = 0; int32_t prioSet = -1;
    // the parameters as the plug-in last told them
    mutable std::mutex valM; mutable std::vector<ParamInfo> par; mutable int parAt = -1; mutable std::map<uint32_t, double> vals; mutable int64_t valsAt = 0;
    std::mutex cbM; std::function<void(uint32_t, uint32_t)> sink; std::function<void(int, int)> onSize; std::shared_ptr<int> alive = std::make_shared<int>(0);

    ~Remote() override {   // its process may still speak: from here on nobody calls it, while everything the call needs is still there
        if (const auto l = ln(); l && l->proc) { std::lock_guard<std::mutex> g(l->proc->listM); const auto it = l->proc->list.find(l->id); if (it != l->proc->list.end() && it->second == this) it->second = nullptr; }
    }
    bool ask(uint32_t op, const Out& o, In& r, int secs = 10) const { const auto l = ln(); return l->proc->call(op, l->id, o, r, secs) && !r.bad; }
    bool dead() const override { return ln()->proc->dead.load(); }
    const PluginInfo& info() const override { return pinfo; }
    BusLayout buses() const override { return bl; }

    std::vector<ParamInfo> params() const override {
        const int at = editStats().restarts;   // it may have others after a restart
        std::lock_guard<std::mutex> g(valM);
        if (parAt == at) return par;
        In r; if (!ask(opParams, {}, r)) return par;
        par.assign(std::min<uint32_t>(r.v<uint32_t>(), 1u << 20), {});
        for (ParamInfo& p : par) { p.id = r.v<uint32_t>(); p.name = r.s(); p.units = r.s(); p.defaultValue = r.v<double>(); p.steps = r.v<int>(); p.automatable = r.v<bool>(); p.readOnly = r.v<bool>(); p.isBypass = r.v<bool>(); p.hidden = r.v<bool>(); if (r.bad) break; }
        parAt = at; return par;
    }
    double getParam(uint32_t pid) const override {   // all of them at once: a panel asks for hundreds
        std::lock_guard<std::mutex> g(valM);
        if ((int64_t)nowNs() - valsAt > 20000000) {
            In r;
            if (ask(opVals, {}, r)) { vals.clear(); for (uint32_t n = r.v<uint32_t>(); n-- && !r.bad;) { const uint32_t i = r.v<uint32_t>(); vals[i] = r.v<double>(); } }
            valsAt = (int64_t)nowNs();
        }
        const auto it = vals.find(pid); return it == vals.end() ? 0 : it->second;
    }
    void setParam(uint32_t pid, double v) override {
        const auto l = ln(); l->proc->send(opSet, l->id, Out().v(pid).v(v));
        std::lock_guard<std::mutex> g(valM); valsAt = 0;   // it may round it, or move others with it
    }
    void automate(uint32_t pid, double v) override {
        for (int i = 0; i < nAutos; i++) if (autos[i].id == pid) { autos[i].v = v; return; }
        if (nAutos < kAutos) autos[nAutos++] = {pid, v};
    }
    std::string paramText(uint32_t pid, double v) const override { In r; return ask(opText, Out().v(pid).v(v), r) ? r.s() : ""; }

    // what a process says about a plug-in it has set up
    struct Setup { bool ok = false; std::string err; BusLayout bl; int64_t tail = 0; bool maps[130] = {}; int fingers = 0; std::vector<std::string> lines; };
    static Setup setUp(Line& l, double sr, int block, bool offline) {
        Setup s; In r;
        if (!l.proc->call(opPrepare, l.id, Out().v(sr).v(block).v(offline), r, 60) || r.bad) { s.err = l.proc->dead.load() ? l.proc->why : "it ended while it was being set up"; return s; }
        s.ok = r.v<bool>(); s.err = r.s(); s.bl = r.v<BusLayout>(); s.tail = r.v<int64_t>();
        for (bool& m : s.maps) m = r.v<bool>();
        s.fingers = r.v<int>();
        s.lines.assign(std::min<uint32_t>(r.v<uint32_t>(), 1000), ""); for (auto& x : s.lines) x = r.s();
        return s;
    }
    void take(Setup& s) { bl = s.bl; tail = s.tail; std::copy(s.maps, s.maps + 130, maps); fingers = s.fingers; d.setup = std::move(s.lines); }
    bool prepare(double r, int b, bool offline, std::string& err) override {
        prepared = false; sr = r; block = b; off = offline;
        Setup s = setUp(*ln(), r, b, offline); err = s.err; if (!s.ok) return false;
        take(s); lat = ln()->sh->latency.load(); prepared = true; return true;
    }
    // its process ended: a new one takes its place, while the song plays (the new one is loaded and set first)
    bool revive(const std::vector<uint8_t>& state, std::string& err) override {
        if (!dead()) return true;
        std::shared_ptr<Line> l = lineOf(pinfo, maker, err, nullptr, nullptr); if (!l) return false;
        Setup s = setUp(*l, sr, block, off); err = s.err; if (!s.ok) return false;
        if (!state.empty()) { In r; l->proc->call(opSetState, l->id, Out().d(state), r, 60); }
        if (l->proc->dead.load()) { err = l->proc->why; return false; }
        { std::lock_guard<std::mutex> g(l->proc->listM); l->proc->list[l->id] = this; }
        {
            std::lock_guard<std::mutex> b(blockM); std::lock_guard<std::mutex> g(lineM);
            line.swap(l); take(s); lat = line->sh->latency.load(); gone = false; pending = false; prioSet = -1; nAutos = 0; prepared = true;
        }
        { std::lock_guard<std::mutex> g(valM); valsAt = 0; parAt = -1; }
        ln()->sh->latChanged = 1;
        return true;   // (the old line ends here, off the audio thread)
    }
    static std::shared_ptr<Line> lineOf(PluginInfo& info, const std::string& maker, std::string& err, Remote* to, BusLayout* bl);
    bool process(const float* const* in, int inCh, float** out, int outCh, int frames, const NoteEvent* notes, int noteCount, const ProcessContext& c) override {
        if (!prepared.load(std::memory_order_acquire) || frames < 1 || frames > kFrames || !blockM.try_lock()) return false;
        std::lock_guard<std::mutex> one(blockM, std::adopt_lock);
        Proc* const proc = line->proc.get(); Shared* const sh = line->sh; auto dead = [proc] { return proc->dead.load(); };
        struct Say { std::atomic<bool>& g; bool ok = false; ~Say() { g.store(!ok, std::memory_order_relaxed); } } say{gone};
        if (dead()) return false;
        const uint32_t was = sh->req.load(std::memory_order_relaxed);
        if (pending) {   // the last block took too long
            if (sh->ack.load(std::memory_order_acquire) != was) { if ((int64_t)nowNs() - sentAt > kHungNs) proc->end("does not answer"); return false; }
            pending = false;
        }
        if (prioSet < 0) { int pol = 0; sched_param sp{}; pthread_getschedparam(pthread_self(), &pol, &sp); prioSet = pol == SCHED_FIFO || pol == SCHED_RR ? sp.sched_priority : 0; sh->prio = prioSet; }
        inCh = std::min(inCh, kCh); const int oc = std::min(outCh, kCh);
        sh->frames = frames; sh->inCh = inCh; sh->outCh = oc; sh->ctx = c;
        sh->nNotes = std::min(noteCount, kNotes); if (sh->nNotes > 0) std::memcpy(sh->notes, notes, sizeof(NoteEvent) * (size_t)sh->nNotes);
        sh->nAutos = nAutos; if (nAutos) std::memcpy(sh->autos, autos, sizeof(AutoVal) * (size_t)nAutos);
        nAutos = 0;
        for (int k = 0; k < inCh; k++) std::memcpy(sh->in[k], in[k], sizeof(float) * (size_t)frames);
        const uint32_t my = was + 1; sentAt = (int64_t)nowNs();
        sh->req.store(my, std::memory_order_release); futexWake(sh->req);
        const int64_t until = sentAt + (c.offline ? 30000000000ll : std::max<int64_t>(25000000, (int64_t)(4e9 * frames / c.sampleRate)));
        for (int spin = 0;; spin++) {
            const uint32_t a = sh->ack.load(std::memory_order_acquire); if (a == my) break;
            if (dead()) return false;
            if (spin < 300) { __builtin_ia32_pause(); continue; }   // a few microseconds: most effects are done by then
            const int64_t left = until - (int64_t)nowNs(); if (left <= 0) { pending = true; return false; }
            futexWait(sh->ack, a, left);
        }
        if (dead()) return false;
        for (int k = 0; k < outCh; k++) std::memcpy(out[k], sh->out[std::min(k, kCh - 1)], sizeof(float) * (size_t)frames);
        blocks.fetch_add(1, std::memory_order_relaxed); lastNs.store((int64_t)nowNs(), std::memory_order_relaxed); say.ok = true;
        return sh->ok != 0;
    }
    int latencySamples() const override { return lat.load(std::memory_order_relaxed); }
    bool stuck() const override { return gone.load(std::memory_order_relaxed); }
    bool mapsController(int k) const override { return k >= 0 && k < 130 && maps[k]; }
    int perNote() const override { return fingers; }
    int64_t tailSamples() const override { return tail; }
    bool getState(std::vector<uint8_t>& o) const override { In r; if (!ask(opGetState, {}, r, 30) || !r.v<bool>()) return false; o = r.d(); return !r.bad; }
    bool setState(const std::vector<uint8_t>& s) override { In r; { std::lock_guard<std::mutex> g(valM); valsAt = 0; } return ask(opSetState, Out().d(s), r, 60) && r.v<bool>(); }

    bool hasEditor() override { In r; return ask(opHasEditor, {}, r) && r.v<bool>(); }
    bool openEditor(void* parent, int& w, int& h, std::function<void(int, int)> f, std::string& err) override {
        { std::lock_guard<std::mutex> g(cbM); onSize = std::move(f); }
        In r; if (!ask(opOpen, Out().v((uint64_t)parent), r, 30)) { err = "it ended while its window opened"; return false; }
        const bool ok = r.v<bool>(); w = r.v<int>(); h = r.v<int>(); err = r.s(); return ok;
    }
    void closeEditor() override { { std::lock_guard<std::mutex> g(cbM); onSize = nullptr; } In r; if (!dead()) ask(opClose, {}, r); }
    bool editorCanResize() override { In r; return ask(opCanResize, {}, r) && r.v<bool>(); }
    bool resizeEditor(int& w, int& h) override { return sized(opResize, Out().v(w).v(h), w, h); }
    bool scaleEditor(double s, int& w, int& h) override { return sized(opScale, Out().v(s).v(w).v(h), w, h); }
    bool sized(uint32_t op, const Out& o, int& w, int& h) { In r; if (!ask(op, o, r)) return false; const bool ok = r.v<bool>(); const int a = r.v<int>(), b = r.v<int>(); if (ok) { w = a; h = b; } return ok; }

    bool takeLatencyChanged() override { const auto l = ln(); if (!l->sh->latChanged.exchange(0)) return false; lat = l->sh->latency.load(); return true; }
    bool takeReloadAsked() override { return ln()->sh->reload.exchange(0) != 0; }
    int editsFromEditor() const override { return editStats().performs; }
    mutable EditStats last;
    EditStats editStats() const override { In r; if (ask(opStats, {}, r)) { const EditStats s = r.v<EditStats>(); std::lock_guard<std::mutex> g(valM); last = s; } std::lock_guard<std::mutex> g(valM); return last; }
    HostDiag diag() const override { return d; }
    std::vector<PresetInfo> presets() override {
        std::vector<PresetInfo> v; In r; if (!ask(opPresets, {}, r, 30)) return v;
        v.resize(std::min<uint32_t>(r.v<uint32_t>(), 100000)); for (PresetInfo& p : v) { p.name = r.s(); p.source = r.s(); p.index = r.v<int>(); if (r.bad) break; }
        return v;
    }
    bool loadPreset(const PresetInfo& p, std::string& err) override {
        { std::lock_guard<std::mutex> g(valM); valsAt = 0; }
        In r; if (!ask(opLoadPreset, Out().s(p.name).s(p.source).v(p.index), r, 60)) { err = "it ended while it loaded the preset"; return false; }
        const bool ok = r.v<bool>(); err = r.s(); return ok;
    }
    void setEventSink(std::function<void(uint32_t, uint32_t)> f) override { std::lock_guard<std::mutex> g(cbM); sink = std::move(f); }
    std::set<uint32_t> takeTouchedParams() override {
        std::set<uint32_t> t; In r; if (ask(opTouched, {}, r)) for (uint32_t n = r.v<uint32_t>(); n-- && !r.bad;) t.insert(r.v<uint32_t>());
        if (!t.empty()) { std::lock_guard<std::mutex> g(valM); valsAt = 0; }
        return t;
    }
    RunState runState() const override {
        RunState s; s.active = s.processing = prepared.load() && !dead(); s.blocks = blocks.load(); s.lastProcessNs = lastNs.load();
        if (dead()) s.why = ln()->proc->why; else if (!s.active) s.why = "being set up";
        return s;
    }
    void event(uint32_t kind, uint32_t arg) { std::lock_guard<std::mutex> g(cbM); if (sink) sink(kind, arg); }
};

void Proc::read() {
    for (;;) {
        Head h{}; In in;
        if (!readMsg(fd, h, in, nullptr)) break;
        if (h.op == opReply) { { std::lock_guard<std::mutex> g(replyM); reply = std::move(in); replied = true; } replyCv.notify_all(); continue; }
        std::lock_guard<std::mutex> g(listM);
        const auto it = list.find(h.id); if (it == list.end() || !it->second) continue;
        Remote* r = it->second;
        if (h.op == opEvent) { const uint32_t k = in.v<uint32_t>(), a = in.v<uint32_t>(); r->event(k, a); }
        else if (h.op == opSize) {
            const int w = in.v<int>(), hh = in.v<int>();
            plugUiPost([r, w, hh, a = std::weak_ptr<int>(r->alive)] { if (a.expired()) return; std::function<void(int, int)> f; { std::lock_guard<std::mutex> c(r->cbM); f = r->onSize; } if (f) f(w, hh); });
        }
    }
    int st = 0; siginfo_t si{};
    waitid(P_PID, (id_t)pid, &si, WEXITED | WNOWAIT);   // its number stays its own until nobody can send it a signal any more
    { bool no = false; stopping.compare_exchange_strong(no, true); }
    waitpid(pid, &st, 0);
    why = !stopWhy.empty() ? stopWhy : WIFSIGNALED(st) ? "crashed (signal " + std::to_string(WTERMSIG(st)) + ")" : "ended by itself";
    dead = true;
    { std::lock_guard<std::mutex> g(replyM); } replyCv.notify_all();
    std::lock_guard<std::mutex> g(listM);
    for (Shared* s : waits) { s->ack.fetch_xor(0x80000000u); futexWake(s->ack); }   // whoever waits for a block goes on at once
    for (auto& kv : list) if (kv.second) kv.second->event(evCrashed, 0);
}
Proc::~Proc() {
    if (fd >= 0) shutdown(fd, SHUT_RDWR);   // it leaves when its line is cut; one that hangs is ended
    if (pid > 0) {
        for (int i = 0; i < 100 && !dead.load(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (!dead.load()) end("closed");
    }
    if (reader.joinable()) { if (reader.get_id() == std::this_thread::get_id()) reader.detach(); else reader.join(); }
    if (fd >= 0) close(fd);
}

std::shared_ptr<Proc> procOf(const std::string& maker, std::string& err) {
    std::lock_guard<std::mutex> g(gProcM);
    if (auto it = gProcs.find(maker); it != gProcs.end()) if (auto p = it->second.lock(); p && !p->dead.load() && !p->stopping.load()) return p;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) { err = "could not start its process"; return nullptr; }
    int theirs = sv[1];
    if (theirs == kSock) { theirs = fcntl(sv[1], F_DUPFD_CLOEXEC, 10); close(sv[1]); }   // dup2 onto itself would keep it closed for the child
    char self[4096]; const ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1); self[n > 0 ? n : 0] = 0;
    posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, theirs, kSock);
    std::string name = "--al-plug-host", who = maker;   // the maker's name shows in a list of processes
    char* av[] = {self, name.data(), who.data(), nullptr};
    pid_t pid = -1;
    const int e = posix_spawn(&pid, "/proc/self/exe", &fa, nullptr, av, environ);
    posix_spawn_file_actions_destroy(&fa); close(theirs);
    if (e) { close(sv[0]); err = "could not start its process"; return nullptr; }
    auto p = std::make_shared<Proc>(); p->maker = maker; p->fd = sv[0]; p->pid = pid;
    Proc* raw = p.get(); p->reader = std::thread([raw] { raw->read(); });
    gProcs[maker] = p;
    return p;
}

// ================================================================ the plug-ins' side
struct Hosted {
    std::unique_ptr<PluginInstance> p; Shared* sh = nullptr; std::thread audio; uint32_t id = 0;
    void run() {   // the plug-in's sound: one block for each the app asks for
        uint32_t last = sh->ack.load(); int32_t prio = 0;
        for (;;) {
            uint32_t r;
            while ((r = sh->req.load(std::memory_order_acquire)) == last) futexWait(sh->req, last, 0);
            if (sh->quit) return;
            if (const int32_t want = sh->prio.load(); want != prio) { prio = want; sched_param sp{}; sp.sched_priority = want; pthread_setschedparam(pthread_self(), want > 0 ? SCHED_FIFO : SCHED_OTHER, &sp); }
            for (int i = 0; i < sh->nAutos; i++) p->automate(sh->autos[i].id, sh->autos[i].v);
            const float* in[kCh]; float* out[kCh];
            for (int k = 0; k < kCh; k++) { in[k] = sh->in[std::min(k, std::max(0, sh->inCh - 1))]; out[k] = sh->out[k]; }
            sh->ok = p->process(in, sh->inCh, out, sh->outCh, sh->frames, sh->notes, sh->nNotes, sh->ctx) ? 1 : 0;
            last = r; sh->ack.store(r, std::memory_order_release); futexWake(sh->ack);
        }
    }
    void stop() { if (!audio.joinable()) return; sh->quit = 1; sh->req.fetch_add(1); futexWake(sh->req); audio.join(); sh->quit = 0; sh->ack.store(sh->req.load()); }
    void news() { if (!p) return; if (p->takeLatencyChanged()) { sh->latency = p->latencySamples(); sh->latChanged = 1; } if (p->takeReloadAsked()) sh->reload = 1; }
    ~Hosted() { stop(); p.reset(); if (sh) munmap(sh, sizeof *sh); }
};
struct Child {
    int wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    std::mutex qM, sendM; std::deque<std::function<void()>> q;
    std::map<uint32_t, std::unique_ptr<Hosted>> list;
    void post(std::function<void()> f) { { std::lock_guard<std::mutex> g(qM); q.push_back(std::move(f)); } const uint64_t one = 1; const ssize_t n = write(wake, &one, sizeof one); (void)n; }
    void say(uint32_t op, uint32_t id, const Out& o) { std::lock_guard<std::mutex> g(sendM); if (!sendAll(kSock, {(uint32_t)o.b.size(), op, id}, o.b, -1)) _exit(0); }
    void one(const Head& h, In& in, int fd);
    int run();
};
Out layout(PluginInstance& p, bool ok, const std::string& err) {
    Out o; o.v(ok).s(err).v(p.buses()).v(p.tailSamples()); for (int i = 0; i < 130; i++) o.v(p.mapsController(i));
    o.v(p.perNote());
    const HostDiag d = p.diag(); o.v((uint32_t)d.setup.size()); for (auto& l : d.setup) o.s(l);
    return o;
}
void Child::one(const Head& h, In& in, int fd) {
    if (h.op == opCreate) {
        const PluginInfo info = getInfo(in); std::string err;
        auto H = std::make_unique<Hosted>(); H->id = h.id; H->sh = mapShared(fd); if (fd >= 0) close(fd);
        if (H->sh) H->p = formatOf(info.path)->create(info, err); else err = "no shared memory";
        const bool ok = H->p != nullptr; Out o; o.v(ok).s(err);
        if (ok) {
            put(o, H->p->info()); o.v(H->p->buses());
            const uint32_t id = h.id; H->sh->latency = H->p->latencySamples();
            H->p->setEventSink([this, id](uint32_t k, uint32_t a) { say(opEvent, id, Out().v(k).v(a)); });
            list[id] = std::move(H);
        }
        return say(opReply, h.id, o);
    }
    if (fd >= 0) close(fd);
    const auto it = list.find(h.id); Hosted* H = it == list.end() ? nullptr : it->second.get();
    if (!H) { if (h.op != opSet) say(opReply, h.id, {}); return; }
    PluginInstance& p = *H->p; Out o; std::string err;
    switch (h.op) {
        case opDestroy: list.erase(it); break;
        case opPrepare: {
            const double sr = in.v<double>(); const int block = in.v<int>(); const bool off = in.v<bool>();
            H->stop(); const bool ok = p.prepare(sr, std::min(block, kFrames), off, err);
            H->sh->latency = p.latencySamples(); H->sh->prio = 0;
            if (ok) H->audio = std::thread([H] { H->run(); });
            o = layout(p, ok, err); break;
        }
        case opParams: { const auto v = p.params(); o.v((uint32_t)v.size()); for (auto& i : v) o.v(i.id).s(i.name).s(i.units).v(i.defaultValue).v(i.steps).v(i.automatable).v(i.readOnly).v(i.isBypass).v(i.hidden); break; }
        case opVals: { const auto v = p.params(); o.v((uint32_t)v.size()); for (auto& i : v) o.v(i.id).v(p.getParam(i.id)); break; }
        case opSet: { const uint32_t i = in.v<uint32_t>(); const double v = in.v<double>(); p.setParam(i, v); return; }
        case opText: { const uint32_t i = in.v<uint32_t>(); const double v = in.v<double>(); o.s(p.paramText(i, v)); break; }
        case opGetState: { std::vector<uint8_t> b; const bool ok = p.getState(b); o.v(ok).d(b); break; }
        case opSetState: { const bool ok = p.setState(in.d()); o.v(ok); break; }
        case opHasEditor: o.v(p.hasEditor()); break;
        case opOpen: {
            void* w = (void*)in.v<uint64_t>(); int x = 0, y = 0; const uint32_t id = h.id;
            const bool ok = p.openEditor(w, x, y, [this, id](int a, int b) { say(opSize, id, Out().v(a).v(b)); }, err);
            o.v(ok).v(x).v(y).s(err); break;
        }
        case opClose: p.closeEditor(); break;
        case opCanResize: o.v(p.editorCanResize()); break;
        case opResize: { int w = in.v<int>(), y = in.v<int>(); const bool ok = p.resizeEditor(w, y); o.v(ok).v(w).v(y); break; }
        case opScale: { const double s = in.v<double>(); int w = in.v<int>(), y = in.v<int>(); const bool ok = p.scaleEditor(s, w, y); o.v(ok).v(w).v(y); break; }
        case opPresets: { const auto v = p.presets(); o.v((uint32_t)v.size()); for (auto& i : v) o.s(i.name).s(i.source).v(i.index); break; }
        case opLoadPreset: { PresetInfo i; i.name = in.s(); i.source = in.s(); i.index = in.v<int>(); const bool ok = p.loadPreset(i, err); o.v(ok).s(err); break; }
        case opStats: o.v(p.editStats()); break;
        case opTouched: { const auto t = p.takeTouchedParams(); o.v((uint32_t)t.size()); for (uint32_t i : t) o.v(i); break; }
        default: break;
    }
    say(opReply, h.id, o);
}
int Child::run() {
    for (;;) {
        pollfd f[2] = {{kSock, POLLIN, 0}, {wake, POLLIN, 0}};
        if (poll(f, 2, list.empty() ? -1 : 200) < 0 && errno != EINTR) return 0;
        if (f[1].revents) { uint64_t x; const ssize_t n = ::read(wake, &x, sizeof x); (void)n; }
        std::deque<std::function<void()>> now; { std::lock_guard<std::mutex> g(qM); now.swap(q); }
        for (auto& c : now) c();
        if (f[0].revents) { Head h{}; In in; int fd = -1; if (!readMsg(kSock, h, in, &fd)) return 0; one(h, in, fd); }
        for (auto& kv : list) kv.second->news();
    }
}
// a plug-in made in its maker's process; `to`: whom its events go to from the start
std::shared_ptr<Line> Remote::lineOf(PluginInfo& info, const std::string& maker, std::string& err, Remote* to, BusLayout* bl) {
    auto proc = procOf(maker, err); if (!proc) return nullptr;
    const int fd = memfd_create("fortuan-plug", MFD_CLOEXEC);
    Shared* sh = fd < 0 || ftruncate(fd, sizeof(Shared)) ? nullptr : mapShared(fd);
    if (!sh) { if (fd >= 0) close(fd); err = "no shared memory"; return nullptr; }
    static std::atomic<uint32_t> next{0};
    auto l = std::make_shared<Line>(); l->proc = proc; l->id = ++next; l->sh = sh;
    { std::lock_guard<std::mutex> g(proc->listM); proc->list[l->id] = to; proc->waits.insert(sh); }
    Out o; put(o, info); In in;
    const bool said = proc->call(opCreate, l->id, o, in, 120, fd); close(fd);
    if (!said) { err = proc->dead.load() ? proc->why + " while it was loading" : "it ended while it was loading"; return nullptr; }
    const bool ok = in.v<bool>(); err = in.s(); if (!ok) return nullptr;
    info = getInfo(in); const BusLayout b = in.v<BusLayout>(); if (bl) *bl = b;
    return l;
}
}  // namespace

bool apartOn() {
    int o = gOn.load();
    if (o < 0) { const char* e = getenv("AL_PLUG_APART"); gOn = o = e && *e && *e != '0'; }
    return o > 0;
}
void apartSet(bool on) { gOn = on ? 1 : 0; }

std::unique_ptr<PluginInstance> apartCreate(const PluginInfo& info, const std::string& maker, std::string& err) {
    auto r = std::make_unique<Remote>(); r->maker = maker.empty() ? info.path : maker; r->pinfo = info;
    r->line = Remote::lineOf(r->pinfo, r->maker, err, r.get(), &r->bl);
    if (!r->line) return nullptr;
    r->lat = r->line->sh->latency.load();
    return r;
}

bool apartChild(int argc, char** argv, int& code) {
    if (argc < 2 || std::strcmp(argv[1], "--al-plug-host")) return false;
    rlimit none{0, 0}; setrlimit(RLIMIT_CORE, &none);
    fcntl(kSock, F_SETFD, FD_CLOEXEC);
    static Child c;   // never taken apart: many plug-ins crash while they are unloaded
    plugHelpersOn();
    setPluginMainPost([](std::function<void()> f) { c.post(std::move(f)); });
    plugUiAttach();   // (X11's error messages do not end this process)
    std::thread([] { for (;;) { pollfd f{kSock, POLLRDHUP, 0}; if (poll(&f, 1, -1) > 0 && (f.revents & (POLLRDHUP | POLLHUP | POLLERR | POLLNVAL))) { std::this_thread::sleep_for(std::chrono::milliseconds(300)); _exit(0); } } }).detach();   // the app is gone, whatever a plug-in is doing
    code = c.run();
    _exit(code);
    return true;
}

std::string apartJson() {
    std::lock_guard<std::mutex> g(gProcM); std::string s = "["; bool first = true;
    for (auto& kv : gProcs) if (auto p = kv.second.lock(); p && !p->dead.load()) {
        std::lock_guard<std::mutex> l(p->listM);
        s += std::string(first ? "" : ",") + "{\"maker\":" + jstr(kv.first) + ",\"pid\":" + std::to_string(p->pid) + ",\"plugins\":" + std::to_string(p->list.size()) + "}"; first = false;
    }
    return s + "]";
}
}  // namespace al
#endif
