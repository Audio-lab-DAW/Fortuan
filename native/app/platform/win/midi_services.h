// Fortuan Native: Windows MIDI Services, the MIDI of Windows 11 (25H2 and later): a message comes with the moment it arrived and leaves at
// the moment it is given, several programs share a port, and MIDI 2.0 comes whole. midi_win.cpp asks here first for each port and
// falls back to WinMM.
// Nothing of Microsoft's is shipped or needed to build: the few interfaces used are declared by hand, ids and order of the methods from
// Microsoft's own metadata (Windows.Devices.Midi2.winmd 0.99.107, "locked for shipping in Windows"; github.com/microsoft/MIDI, MIT).
// Only the copy that is part of Windows is used. Its calls can take seconds while the service starts, so they all run on a thread
// of their own here; messages come in on the service's thread and go out from any.
#pragma once
#include <windows.h>
#include <mmsystem.h>
#include <activation.h>
#include <inspectable.h>
#include <roapi.h>
#include <winstring.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "ctl/ump.h"

namespace fn::ctl::wms {

// ---- Microsoft's interfaces. "Slot": methods that are not used, there to keep the order
#define FN_SLOT(n) virtual HRESULT STDMETHODCALLTYPE unused##n() = 0;
struct IApi : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE EnsureServiceAvailable(boolean* r) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCurrentlySelectedApiMode(INT32* r) = 0;
};
struct IConnection : IInspectable {
  FN_SLOT(6) FN_SLOT(7)
  virtual HRESULT STDMETHODCALLTYPE Open(boolean* r) = 0;
};
struct IConnectionSource : IInspectable {
  FN_SLOT(6) FN_SLOT(7) FN_SLOT(8) FN_SLOT(9) FN_SLOT(10) FN_SLOT(11)
  virtual HRESULT STDMETHODCALLTYPE get_ConnectionId(GUID* r) = 0;
};
struct ISession : IInspectable {
  FN_SLOT(6) FN_SLOT(7) FN_SLOT(8) FN_SLOT(9)
  virtual HRESULT STDMETHODCALLTYPE CreateEndpointConnection(HSTRING endpoint, IConnection** r) = 0;
  FN_SLOT(11)
  virtual HRESULT STDMETHODCALLTYPE DisconnectEndpointConnection(GUID id) = 0;
};
struct ISessionStatics : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE Create(HSTRING name, ISession** r) = 0;
};
struct IGroup : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE get_Index(BYTE* r) = 0;
};
struct IPort : IInspectable {  // a port as WinMM shows it, and where it is in the new system
  FN_SLOT(6) FN_SLOT(7)
  virtual HRESULT STDMETHODCALLTYPE get_Name(HSTRING* r) = 0;
  FN_SLOT(9)
  virtual HRESULT STDMETHODCALLTYPE get_AssociatedEndpointDeviceId(HSTRING* r) = 0;
  FN_SLOT(11) FN_SLOT(12) FN_SLOT(13)
  virtual HRESULT STDMETHODCALLTYPE get_Group(IGroup** r) = 0;
  FN_SLOT(15)
  virtual HRESULT STDMETHODCALLTYPE get_Number(UINT32* r) = 0;
};
struct IPorts : IInspectable {  // IVectorView<MidiLegacyPortDeviceInformation>
  virtual HRESULT STDMETHODCALLTYPE GetAt(UINT32 i, IPort** r) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Size(UINT32* r) = 0;
};
struct IPortStatics : IInspectable {
  FN_SLOT(6) FN_SLOT(7)
  virtual HRESULT STDMETHODCALLTYPE FindAll(INT32 flow, IPorts** r) = 0;  // 0 inputs, 1 outputs
};
#undef FN_SLOT
struct IReceived : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE MessagesReceived(GUID session, GUID connection, UINT64 at, UINT32 n, const UINT32* words) = 0;
};
struct IRaw : IUnknown {
  virtual UINT32 STDMETHODCALLTYPE GetSupportedMaxMidiWordsPerTransmission() = 0;
  virtual BOOL STDMETHODCALLTYPE ValidateBufferHasOnlyCompleteUmps(UINT32 n, const UINT32* words) = 0;
  virtual HRESULT STDMETHODCALLTYPE SendMidiMessagesRaw(UINT64 at, UINT32 n, const UINT32* words) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetMessagesReceivedCallback(IReceived* r) = 0;
  virtual HRESULT STDMETHODCALLTYPE RemoveMessagesReceivedCallback() = 0;
};
constexpr GUID kApi{0x8087b303, 0x0519, 0xc0de, {0x31, 0xd1, 0xee, 0x00, 0x10, 0x00, 0x00, 0x00}};  // colour: none, a Windows interface id
constexpr GUID kConnectionSource{0x8087b303, 0x0519, 0xc0de, {0x31, 0xd1, 0xcc, 0x00, 0x10, 0x00, 0xf0, 0x30}};  // colour: none, a Windows interface id
constexpr GUID kSessionStatics{0x8087b303, 0x0519, 0xc0de, {0x31, 0xd1, 0xee, 0x00, 0x10, 0x00, 0x90, 0x00}};  // colour: none, a Windows interface id
constexpr GUID kPortStatics{0x8087b303, 0x0519, 0xc0de, {0x31, 0xd1, 0xee, 0x00, 0x40, 0x01, 0xa0, 0x00}};  // colour: none, a Windows interface id
constexpr GUID kReceived{0x8087b303, 0x0519, 0x31d1, {0x31, 0xd1, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10}};  // colour: none, a Windows interface id
constexpr GUID kRaw{0x8087b303, 0x0519, 0x31d1, {0x31, 0xd1, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20}};  // colour: none, a Windows interface id
constexpr INT32 kLegacyMode = 1;       // MidiApiMode: the user chose the old MIDI for this PC
constexpr DWORD kFirstBuild = 26200;   // Windows 11 25H2; Microsoft: never use it on an earlier one

// ---- Small helpers
template <class T>
struct Ref {  // owns one COM reference
  T* p = nullptr;
  Ref() = default;
  Ref(const Ref&) = delete;
  Ref& operator=(const Ref&) = delete;
  ~Ref() { reset(); }
  void reset() { if (auto* q = std::exchange(p, nullptr)) q->Release(); }
  T* operator->() const { return p; }
  explicit operator bool() const { return p != nullptr; }
};
struct Str {  // owns one HSTRING
  HSTRING h = nullptr;
  Str() = default;
  explicit Str(const std::wstring& s) { WindowsCreateString(s.c_str(), (UINT32)s.size(), &h); }
  Str(const Str&) = delete;
  Str& operator=(const Str&) = delete;
  ~Str() { WindowsDeleteString(h); }
  std::wstring text() const { UINT32 n = 0; const wchar_t* w = WindowsGetStringRawBuffer(h, &n); return {w, n}; }
};
inline DWORD windowsBuild() {  // (the usual calls answer Windows 8 to a program without a manifest)
  using Get = LONG(WINAPI*)(RTL_OSVERSIONINFOW*);
  const auto get = (Get)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
  RTL_OSVERSIONINFOW v{};
  v.dwOSVersionInfoSize = sizeof v;
  return get && get(&v) == 0 ? v.dwBuildNumber : 0;
}
// the service's clock is the performance counter
inline int64_t ticksNow() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
inline double ticksPerNs() { static const double r = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return (double)f.QuadPart * 1e-9; }(); return r; }
inline UINT64 toTicks(int64_t ns) { return (UINT64)std::max<int64_t>(1, ticksNow() + (int64_t)((double)(ns - midiNowNs()) * ticksPerNs())); }
inline int64_t toNs(UINT64 ticks) {  // when a message came in; one without a believable time came now
  const int64_t now = midiNowNs(), age = (int64_t)((double)(ticksNow() - (int64_t)ticks) / ticksPerNs());
  return ticks && age > 0 && age < 1000000000 ? now - age : now;
}

struct Place { std::wstring endpoint; int group = 0; };  // where a port is in the new system

// ---- One device: all its ports share a connection
class Connection final : public IReceived {
 public:
  using Got = std::function<void(const std::string& id, std::vector<MidiIn>& m, int64_t at)>;
  explicit Connection(std::shared_ptr<Got> got) : fGot(std::move(got)) {}

  bool start(ISession* s, const std::wstring& endpoint) {  // service thread, as finish
    boolean ok = 0;
    Ref<IConnectionSource> src;
    if (FAILED(s->CreateEndpointConnection(Str(endpoint).h, &fConn.p)) || !fConn) return false;
    if (FAILED(fConn->QueryInterface(kConnectionSource, (void**)&src.p)) || FAILED(src->get_ConnectionId(&fId))) return false;
    if (FAILED(fConn->QueryInterface(kRaw, (void**)&fRaw.p)) || FAILED(fRaw->SetMessagesReceivedCallback(this))) return false;
    fHears = true;
    if (FAILED(fConn->Open(&ok)) || !ok) return false;
    fMost = std::max<UINT32>(4, fRaw->GetSupportedMaxMidiWordsPerTransmission());
    return true;
  }
  void finish(ISession* s) {
    {
      std::lock_guard<std::mutex> g(fSendM);
      fMost = 0;
    }
    if (fHears) fRaw->RemoveMessagesReceivedCallback();  // returns when no message is on its way in any more
    fRaw.reset();
    if (fConn && fId != GUID{}) s->DisconnectEndpointConnection(fId);
    fConn.reset();
  }

  void hear(const std::string& id, int group) { std::lock_guard<std::mutex> g(fM); fEars[id].group = group; }
  void deaf(const std::string& id) { std::lock_guard<std::mutex> g(fM); fEars.erase(id); }
  bool send(const std::vector<uint32_t>& w, UINT64 at) {
    std::lock_guard<std::mutex> g(fSendM);  // a SysEx stays in one piece
    if (!fMost || w.empty()) return false;
    for (size_t i = 0; i < w.size();) {
      size_t n = 0;  // as many whole packets as one call takes
      while (i + n < w.size() && n + UmpReader::length(w[i + n]) <= fMost) n += UmpReader::length(w[i + n]);
      if (!n) return false;
      HRESULT r = S_OK;
      for (int k = 0; k < 20; ++k) {  // its buffer is full: a moment
        r = fRaw->SendMidiMessagesRaw(at, (UINT32)n, w.data() + i);
        if (r != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)) break;
        Sleep(1);
      }
      if (FAILED(r)) return false;
      i += n;
    }
    return true;
  }

  // IReceived. The connection keeps this pointer without counting it; finish() takes it away before the object goes
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** r) override {
    if (!r) return E_POINTER;
    *r = id == kReceived || id == __uuidof(IUnknown) ? this : nullptr;
    return *r ? S_OK : E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
  HRESULT STDMETHODCALLTYPE MessagesReceived(GUID, GUID, UINT64 at, UINT32 n, const UINT32* w) override {
    const int64_t ns = toNs(at);
    std::lock_guard<std::mutex> g(fM);
    for (auto& [id, ear] : fEars) {
      std::vector<MidiIn> in;
      for (UINT32 i = 0; i < n;) {
        const uint32_t a = w[i], len = (uint32_t)UmpReader::length(a);
        if (i + len > n) break;
        const uint32_t kind = a >> 28;
        if (kind && kind != 15 && (int)((a >> 24) & 15) == ear.group) ear.reader.read((const uint32_t*)w + i, len, in);  // (0 and 15 speak of the whole device)
        i += len;
      }
      if (!in.empty()) (*fGot)(id, in, ns);
    }
    return S_OK;
  }

 private:
  struct Ear { int group = 0; UmpReader reader; };
  std::shared_ptr<Got> fGot;
  Ref<IConnection> fConn;
  Ref<IRaw> fRaw;
  GUID fId{};
  bool fHears = false;
  UINT32 fMost = 0;  // words in one call, 0: closed. Under fSendM
  std::mutex fM, fSendM;
  std::map<std::string, Ear> fEars;
};

// ---- The service
class Services {
 public:
  // got: on the service's thread. ready: on a thread of ours, once, when the service runs
  Services(Connection::Got got, std::function<void()> ready) : fC(std::make_shared<Core>()) {
    fC->got = std::make_shared<Connection::Got>([c = std::weak_ptr<Core>(fC), got = std::move(got)](const std::string& id, std::vector<MidiIn>& m, int64_t at) {
      const auto core = c.lock();
      if (!core) return;
      std::shared_lock<std::shared_mutex> g(core->aliveM);  // (devices do not wait for each other)
      if (core->alive) got(id, m, at);
    });
    if (windowsBuild() < kFirstBuild) return;
    fT = std::thread([c = fC, ready = std::move(ready)] { c->run(ready); });
  }
  ~Services() {
    if (!fT.joinable()) return;
    for (auto& [id, p] : fPorts) p.conn->deaf(id);
    {
      std::lock_guard<std::mutex> g(fC->m);
      fC->quit = true;
    }
    fC->cv.notify_all();
    std::unique_lock<std::mutex> g(fC->m);
    const bool gone = fC->cv.wait_for(g, std::chrono::seconds(2), [&] { return fC->gone; });
    g.unlock();
    if (gone) fT.join();
    else {  // the service hangs: the app closes all the same
      std::lock_guard<std::shared_mutex> a(fC->aliveM);
      fC->alive = false;
      fT.detach();
    }
  }
  bool ready() const { return fC->ready; }

  // UI thread. Where the port with this WinMM number and name is; empty: only WinMM has it
  Place find(bool input, UINT number, const std::wstring& name) {
    const auto r = std::make_shared<Place>();
    ask([c = fC.get(), r, input, number, name] { *r = c->find(input, number, name); return !r->endpoint.empty(); }, nullptr);
    return fC->ready ? *r : Place();
  }
  bool open(const std::string& id, bool input, const Place& at) {
    const auto conn = std::make_shared<std::shared_ptr<Connection>>();
    Core* c = fC.get();
    if (!ask([c, conn, at] { *conn = c->take(at.endpoint); return *conn != nullptr; }, [c, conn] { c->drop(*conn); })) return false;
    if (input) (*conn)->hear(id, at.group);
    std::lock_guard<std::mutex> g(fPortsM);
    fPorts[id] = {*conn, at.group};
    return true;
  }
  void close(const std::string& id) {
    std::shared_ptr<Connection> conn;
    {
      std::lock_guard<std::mutex> g(fPortsM);
      const auto it = fPorts.find(id);
      if (it == fPorts.end()) return;
      conn = it->second.conn;
      fPorts.erase(it);
    }
    conn->deaf(id);
    fC->post([c = fC.get(), conn] { c->drop(conn); });
  }
  // Any thread. atNs 0: at once
  bool send(const std::string& id, const uint8_t* b, size_t n, int64_t atNs) {
    Port p;
    {
      std::lock_guard<std::mutex> g(fPortsM);
      const auto it = fPorts.find(id);
      if (it == fPorts.end()) return false;
      p = it->second;
    }
    return p.conn->send(umpOf(b, n, p.group), atNs ? toTicks(atNs) : 0);
  }
  std::set<std::string> ids() const {
    std::set<std::string> r;
    std::lock_guard<std::mutex> g(fPortsM);
    for (auto& [id, p] : fPorts) r.insert(id);
    return r;
  }
  bool has(const std::string& id) const { std::lock_guard<std::mutex> g(fPortsM); return fPorts.count(id) > 0; }

 private:
  struct Core {  // outlives Services when the service hangs
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::function<void()>> jobs;
    bool quit = false, gone = false;
    std::atomic<bool> ready{false};
    std::shared_ptr<Connection::Got> got;
    std::shared_mutex aliveM;
    bool alive = true;
    // the service thread's own
    Ref<ISession> session;
    Ref<IPortStatics> portList;
    struct Open { std::shared_ptr<Connection> conn; int uses = 0; };
    std::map<std::wstring, Open> open;

    void post(std::function<void()> f) {
      { std::lock_guard<std::mutex> g(m); jobs.push_back(std::move(f)); }
      cv.notify_all();
    }
    template <class T>
    static bool statics(const wchar_t* cls, const GUID& id, Ref<T>& r) { return SUCCEEDED(RoGetActivationFactory(Str(cls).h, id, (void**)&r.p)) && r; }
    bool begin() {
      Ref<IApi> api;
      Ref<ISessionStatics> make;
      boolean on = 0;
      INT32 mode = 0;
      return statics(L"Windows.Devices.Midi2.MidiApi", kApi, api) && SUCCEEDED(api->EnsureServiceAvailable(&on)) && on &&
             SUCCEEDED(api->GetCurrentlySelectedApiMode(&mode)) && mode != kLegacyMode &&
             statics(L"Windows.Devices.Midi2.Enumeration.Legacy.MidiLegacyPortDeviceInformation", kPortStatics, portList) &&
             statics(L"Windows.Devices.Midi2.MidiSession", kSessionStatics, make) && SUCCEEDED(make->Create(Str(L"Fortuan").h, &session.p)) && session;
    }
    void run(const std::function<void()>& said) {
      const bool com = SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED));
      if (com && begin()) {
        ready = true;
        {
          std::shared_lock<std::shared_mutex> g(aliveM);
          if (alive) said();
        }
        for (std::unique_lock<std::mutex> g(m);;) {
          cv.wait(g, [&] { return quit || !jobs.empty(); });
          if (jobs.empty()) break;  // what was asked is finished first
          const auto f = std::move(jobs.front());
          jobs.pop_front();
          g.unlock();
          f();
          g.lock();
        }
        ready = false;
        for (auto& [e, o] : open) o.conn->finish(session.p);
        open.clear();
      }
      portList.reset();
      session.reset();
      if (com) RoUninitialize();
      { std::lock_guard<std::mutex> g(m); gone = true; }
      cv.notify_all();
    }
    Place find(bool input, UINT number, const std::wstring& name) {
      Ref<IPorts> all;
      UINT32 n = 0;
      if (FAILED(portList->FindAll(input ? 0 : 1, &all.p)) || !all || FAILED(all->get_Size(&n))) return {};
      for (UINT32 i = 0; i < n; ++i) {
        Ref<IPort> p;
        Ref<IGroup> group;
        Str called, endpoint;
        UINT32 k = 0;
        BYTE g = 0;
        if (FAILED(all->GetAt(i, &p.p)) || !p || FAILED(p->get_Number(&k)) || k != number) continue;
        if (FAILED(p->get_Name(&called.h)) || called.text().substr(0, MAXPNAMELEN - 1) != name) continue;  // a driver may count in its own way
        if (FAILED(p->get_AssociatedEndpointDeviceId(&endpoint.h)) || FAILED(p->get_Group(&group.p)) || !group || FAILED(group->get_Index(&g))) continue;
        return {endpoint.text(), g & 15};
      }
      return {};
    }
    std::shared_ptr<Connection> take(const std::wstring& endpoint) {
      if (const auto it = open.find(endpoint); it != open.end()) { it->second.uses++; return it->second.conn; }
      auto c = std::make_shared<Connection>(got);
      if (!c->start(session.p, endpoint)) { c->finish(session.p); return nullptr; }
      open[endpoint] = {c, 1};
      return c;
    }
    void drop(const std::shared_ptr<Connection>& c) {
      for (auto it = open.begin(); it != open.end(); ++it) {
        if (it->second.conn != c) continue;
        if (--it->second.uses == 0) { c->finish(session.p); open.erase(it); }
        return;
      }
    }
  };

  // Runs f on the service thread and waits. When it takes too long the answer is no, `undo` follows if it did work out
  // after all, and new ports stay with WinMM
  bool ask(std::function<bool()> f, std::function<void()> undo) {
    if (!fC->ready) return false;
    struct Asked { std::mutex m; std::condition_variable cv; bool done = false, ok = false, late = false; };
    const auto a = std::make_shared<Asked>();
    fC->post([a, f = std::move(f), undo = std::move(undo)] {
      const bool ok = f();
      std::lock_guard<std::mutex> g(a->m);
      a->done = true;
      a->ok = ok;
      if (a->late && ok && undo) undo();
      a->cv.notify_all();
    });
    std::unique_lock<std::mutex> g(a->m);
    if (a->cv.wait_for(g, std::chrono::seconds(3), [&] { return a->done; })) return a->ok;
    a->late = true;
    fC->ready = false;
    return false;
  }

  struct Port { std::shared_ptr<Connection> conn; int group = 0; };
  std::shared_ptr<Core> fC;
  std::thread fT;
  mutable std::mutex fPortsM;
  std::map<std::string, Port> fPorts;
};

}  // namespace fn::ctl::wms
