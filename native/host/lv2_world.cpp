// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// See lv2_world.h.
#include "lv2_world.h"
#include "lv2/atom/atom.h"
#include "lv2/buf-size/buf-size.h"
#include "lv2/core/lv2.h"
#include "lv2/data-access/data-access.h"
#include "lv2/event/event.h"
#include "lv2/instance-access/instance-access.h"
#include "lv2/log/log.h"
#include "lv2/midi/midi.h"
#include "lv2/options/options.h"
#include "lv2/parameters/parameters.h"
#include "lv2/patch/patch.h"
#include "lv2/port-groups/port-groups.h"
#include "lv2/port-props/port-props.h"
#include "lv2/presets/presets.h"
#include "lv2/resize-port/resize-port.h"
#include "lv2/state/state.h"
#include "lv2/time/time.h"
#include "lv2/ui/ui.h"
#include "lv2/units/units.h"
#include "lv2/uri-map/uri-map.h"
#include "lv2/urid/urid.h"
#include "lv2/worker/worker.h"
#include "live_tools.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace al::lv2 {
namespace {
namespace fs = std::filesystem;
const std::string kType = std::string(ttl::kRdf) + "type", kLabel = "http://www.w3.org/2000/01/rdf-schema#label", kSee = "http://www.w3.org/2000/01/rdf-schema#seeAlso",
                  kDoap = "http://usefulinc.com/ns/doap#", kFoaf = "http://xmlns.com/foaf/0.1/", kRange = "http://www.w3.org/2000/01/rdf-schema#range",
                  kValue = std::string(ttl::kRdf) + "value";

fs::path u8(const std::string& s) { return fs::u8path(s); }
bool slurp(const std::string& path, std::string& out) {
    std::ifstream f(u8(path), std::ios::binary); if (!f) return false;
    std::ostringstream o; o << f.rdbuf(); out = o.str(); return true;
}
bool load(ttl::Graph& g, const std::string& address, std::set<std::string>& had) {
    std::string a = address.substr(0, address.find('#'));
    std::error_code ec;
    if (a.size() < address.size()) if (const std::string w = pathOf(address); !w.empty() && fs::is_regular_file(u8(w), ec)) a = address;   // (Ardour has files with a # in their name)
    if (!had.insert(a).second) return true;
    const std::string p = pathOf(a); std::string t;
    if (p.empty() || p.size() < 4 || !slurp(p, t)) return false;   // (a seeAlso may name a web page or a picture)
    if (p.compare(p.size() - 4, 4, ".ttl") != 0 && t.find("prefix") == std::string::npos) return false;
    g.read(t, a);
    return true;
}
std::string dirOf(const std::string& file) { const size_t i = file.find_last_of("/\\"); return i == std::string::npos ? std::string() : file.substr(0, i + 1); }
std::string withSlash(std::string p) {
#ifdef _WIN32
    if (!p.empty() && p.back() != '\\' && p.back() != '/') p += '\\';
#else
    if (!p.empty() && p.back() != '/') p += '/';
#endif
    return p;
}

// what the Browser groups by, in VST3's words; the exact ones first
const struct { const char* cls; const char* group; } kGroups[] = {
    {LV2_CORE__ReverbPlugin, "Reverb"}, {LV2_CORE__DelayPlugin, "Delay"}, {LV2_CORE__MultiEQPlugin, "EQ"}, {LV2_CORE__ParaEQPlugin, "EQ"}, {LV2_CORE__EQPlugin, "EQ"},
    {LV2_CORE__CompressorPlugin, "Dynamics"}, {LV2_CORE__LimiterPlugin, "Dynamics"}, {LV2_CORE__GatePlugin, "Dynamics"}, {LV2_CORE__ExpanderPlugin, "Dynamics"}, {LV2_CORE__EnvelopePlugin, "Dynamics"},
    {LV2_CORE__ChorusPlugin, "Modulation"}, {LV2_CORE__FlangerPlugin, "Modulation"}, {LV2_CORE__PhaserPlugin, "Modulation"}, {LV2_CORE__ModulatorPlugin, "Modulation"},
    {LV2_CORE__PitchPlugin, "Pitch Shift"}, {LV2_CORE__WaveshaperPlugin, "Distortion"}, {LV2_CORE__DistortionPlugin, "Distortion"}, {LV2_CORE__AmplifierPlugin, "Dynamics"}, {LV2_CORE__SimulatorPlugin, "Distortion"},
    {LV2_CORE__AllpassPlugin, "Filter"}, {LV2_CORE__BandpassPlugin, "Filter"}, {LV2_CORE__CombPlugin, "Filter"}, {LV2_CORE__HighpassPlugin, "Filter"}, {LV2_CORE__LowpassPlugin, "Filter"}, {LV2_CORE__FilterPlugin, "Filter"},
    {LV2_CORE__AnalyserPlugin, "Analyzer"}, {LV2_CORE__SpatialPlugin, "Spatial"}, {LV2_CORE__SpectralPlugin, "Filter"}, {LV2_CORE__DynamicsPlugin, "Dynamics"},
    {LV2_CORE__MixerPlugin, "Tools"}, {LV2_CORE__UtilityPlugin, "Tools"}, {LV2_CORE__ConverterPlugin, "Tools"}, {LV2_CORE__FunctionPlugin, "Tools"}, {LV2_CORE__ConstantPlugin, "Tools"}};

const struct { const char* uri; const char* shown; } kUnits[] = {
    {LV2_UNITS__db, "dB"}, {LV2_UNITS__hz, "Hz"}, {LV2_UNITS__khz, "kHz"}, {LV2_UNITS__mhz, "MHz"}, {LV2_UNITS__ms, "ms"}, {LV2_UNITS__s, "s"}, {LV2_UNITS__min, "min"}, {LV2_UNITS__pc, "%"},
    {LV2_UNITS__bpm, "BPM"}, {LV2_UNITS__bar, "bars"}, {LV2_UNITS__beat, "beats"}, {LV2_UNITS__cent, "ct"}, {LV2_UNITS__semitone12TET, "st"}, {LV2_UNITS__oct, "oct"}, {LV2_UNITS__degree, "deg"},
    {LV2_UNITS__m, "m"}, {LV2_UNITS__cm, "cm"}, {LV2_UNITS__mm, "mm"}, {LV2_UNITS__km, "km"}, {LV2_UNITS__frame, "samples"}};

std::string unitOf(const ttl::Graph& g, const std::string& subject) {
    const ttl::Node n = g.one(subject, LV2_UNITS__unit);
    if (!n) return "";
    for (auto& u : kUnits) if (n.v == u.uri) return u.shown;
    return n.kind == ttl::Node::Text ? n.v : g.text(n.v, LV2_UNITS__symbol);
}
Port::Fed fedOf(const std::string& d) {
    static const struct { const char* uri; Port::Fed f; } k[] = {
        {LV2_CORE__latency, Port::Latency}, {LV2_CORE__enabled, Port::Enabled}, {LV2_CORE__freeWheeling, Port::FreeWheel}, {LV2_TIME__beatsPerMinute, Port::Tempo}, {LV2_TIME__beatsPerBar, Port::BeatsPerBar},
        {LV2_TIME__beatUnit, Port::BeatUnit}, {LV2_TIME__bar, Port::Bar}, {LV2_TIME__barBeat, Port::BarBeat}, {LV2_TIME__beat, Port::Beat}, {LV2_TIME__frame, Port::Frame}, {LV2_TIME__speed, Port::Speed}};
    for (auto& e : k) if (d == e.uri) return e.f;
    return Port::No;
}

Port portOf(const ttl::Graph& g, const std::string& s) {
    Port p; double v = 0;
    if (g.num(s, LV2_CORE__index, v)) p.index = (uint32_t)std::max(0.0, v);
    p.symbol = g.text(s, LV2_CORE__symbol); p.name = asciiClean(g.text(s, LV2_CORE__name)); if (p.name.empty()) p.name = p.symbol;
    p.in = !g.isA(s, LV2_CORE__OutputPort);
    // (a port that can be of several kinds says CV or audio besides: the plain kinds count first)
    p.kind = g.isA(s, LV2_CORE__ControlPort) ? Port::Control : g.isA(s, LV2_CORE__AudioPort) ? Port::Audio : g.isA(s, LV2_CORE__CVPort) ? Port::Cv
           : g.isA(s, LV2_ATOM__AtomPort) ? Port::Atom : g.isA(s, LV2_EVENT__EventPort) ? Port::Event : Port::Other;
    const auto prop = [&](const char* u) { return g.has(s, LV2_CORE__portProperty, u); };
    const bool hasLo = g.num(s, LV2_CORE__minimum, v); if (hasLo) p.lo = (float)v;
    const bool hasHi = g.num(s, LV2_CORE__maximum, v); if (hasHi) p.hi = (float)v;
    const bool hasDef = g.num(s, LV2_CORE__default, v); if (hasDef) p.def = (float)v;
    p.whole = prop(LV2_CORE__integer); p.toggled = prop(LV2_CORE__toggled); p.listed = prop(LV2_CORE__enumeration); p.perRate = prop(LV2_CORE__sampleRate);
    p.optional = prop(LV2_CORE__connectionOptional); p.log = prop(LV2_PORT_PROPS__logarithmic);
    p.side = prop(LV2_CORE_PREFIX "isSideChain");
    p.hidden = prop(LV2_PORT_PROPS__notOnGUI);
    for (const ttl::Node& n : g.get(s, LV2_CORE__scalePoint)) {
        double at; if (!g.num(n.v, kValue, at)) continue;
        p.points.emplace_back((float)at, asciiClean(g.text(n.v, kLabel)));
    }
    std::stable_sort(p.points.begin(), p.points.end(), [](auto& a, auto& b) { return a.first < b.first; });
    p.points.erase(std::unique(p.points.begin(), p.points.end(), [](auto& a, auto& b) { return a.first == b.first; }), p.points.end());
    if (p.listed && p.points.size() < 2) p.listed = false;
    if (!hasHi) p.hi = p.toggled ? 1.f : p.listed ? p.points.back().first : std::max(1.f, p.lo + 1);
    if (!hasLo) p.lo = p.listed ? p.points.front().first : std::min(0.f, hasDef ? p.def : 0.f);
    if (p.hi < p.lo) std::swap(p.lo, p.hi);
    if (p.perRate && p.def > p.hi) p.def /= 48000;   // written in Hz, beside bounds that are parts of the sample rate
    p.def = std::clamp(hasDef && std::isfinite(p.def) ? p.def : p.lo, p.lo, p.hi);
    p.unit = asciiClean(unitOf(g, s));
    for (const ttl::Node& d : g.get(s, LV2_CORE__designation)) {
        if (const Port::Fed f = fedOf(d.v); f != Port::No) p.fed = f;
        if (d.v == LV2_CORE__control) p.main = true;
    }
    if (prop(LV2_CORE__reportsLatency)) p.fed = Port::Latency;
    if ((p.fed == Port::Latency) == p.in) p.fed = Port::No;   // latency is told by the plug-in, all the others by the host
    if (g.num(s, LV2_RESIZE_PORT__minimumSize, v)) p.room = (uint32_t)std::clamp(v, 0.0, 16e6);
    p.midi = g.has(s, LV2_ATOM__supports, LV2_MIDI__MidiEvent) || g.has(s, LV2_EVENT__supportsEvent, LV2_MIDI__MidiEvent);
    p.time = g.has(s, LV2_ATOM__supports, LV2_TIME__Position);
    return p;
}

int uiRank(Ui::Kind k) { return (int)k; }
bool uiKind(const ttl::Graph& g, const std::string& s, Ui::Kind& k) {
#if defined(__APPLE__)
    static const struct { const char* cls; Ui::Kind k; } all[] = {{LV2_UI__CocoaUI, Ui::Cocoa}};
#elif defined(_WIN32)
    static const struct { const char* cls; Ui::Kind k; } all[] = {{LV2_UI__WindowsUI, Ui::Windows}};
#else
    static const struct { const char* cls; Ui::Kind k; } all[] = {{LV2_UI__X11UI, Ui::X11}, {LV2_UI__GtkUI, Ui::Gtk2}, {LV2_UI__Gtk3UI, Ui::Gtk3}};
#endif
    for (auto& e : all) if (g.isA(s, e.cls)) { k = e.k; return true; }
    return false;
}
std::string missing(const ttl::Graph& g, const std::string& s, bool ui) {
    for (const ttl::Node& f : g.get(s, LV2_CORE__requiredFeature)) if (!feature(f.v, ui)) return f.v;
    if (!ui) for (const ttl::Node& f : g.get(s, LV2_OPTIONS__requiredOption)) {
        static const char* const known[] = {LV2_PARAMETERS__sampleRate, LV2_BUF_SIZE__minBlockLength, LV2_BUF_SIZE__maxBlockLength, LV2_BUF_SIZE__nominalBlockLength, LV2_BUF_SIZE__sequenceSize};
        if (std::none_of(std::begin(known), std::end(known), [&](const char* k) { return f.v == k; })) return f.v;
    }
    return "";
}
std::string shortName(const std::string& uri) { const size_t i = uri.find_last_of("#/"); return i == std::string::npos ? uri : uri.substr(i + 1); }
}  // namespace

bool feature(const std::string& u, bool ui) {
    static const std::set<std::string> both = {LV2_URID__map, LV2_URID__unmap, LV2_URI_MAP_URI, LV2_OPTIONS__options, LV2_LOG__log};
    static const std::set<std::string> plug = {LV2_CORE__isLive, LV2_CORE__inPlaceBroken, LV2_CORE__hardRTCapable, LV2_BUF_SIZE__boundedBlockLength, LV2_WORKER__schedule, LV2_STATE__makePath, LV2_STATE__mapPath,
        LV2_STATE__freePath, LV2_STATE__loadDefaultState, LV2_STATE__threadSafeRestore, LV2_RESIZE_PORT__resize, LV2_EVENT__EventPort, LV2_EVENT_URI};
    static const std::set<std::string> gui = {LV2_UI__parent, LV2_UI__resize, LV2_UI__touch, LV2_UI__portMap, LV2_UI__portSubscribe, LV2_UI__idleInterface, LV2_UI_PREFIX "makeResident", LV2_UI__noUserResize, LV2_UI__fixedSize,
        LV2_INSTANCE_ACCESS_URI, LV2_DATA_ACCESS_URI, LV2_UI_PREFIX "makeSONameResident"};
    return both.count(u) || (ui ? gui : plug).count(u);
}

std::string addressOf(const std::string& path, bool folder) {
    static const char* hex = "0123456789ABCDEF";
    std::string o = "file://";
#ifdef _WIN32
    o += '/';
#endif
    for (char c : path) {
#ifdef _WIN32
        if (c == '\\') c = '/';
#endif
        const unsigned char u = (unsigned char)c;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("/-_.~:+,@()&=!$'*;", c)) o += c;
        else { o += '%'; o += hex[u >> 4]; o += hex[u & 15]; }
    }
    if (folder && o.back() != '/') o += '/';
    return o;
}
std::string pathOf(const std::string& a) {
    if (a.compare(0, 7, "file://") != 0) return "";
    const size_t at = a.find('/', 7);   // behind the computer's name, which is empty or "localhost"
    if (at == std::string::npos) return "";
    std::string o;
    const auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
    for (size_t i = at; i < a.size(); i++) {
        if (a[i] == '%' && i + 2 < a.size() && hex(a[i + 1]) >= 0 && hex(a[i + 2]) >= 0) { o += (char)(hex(a[i + 1]) << 4 | hex(a[i + 2])); i += 2; }
        else o += a[i];
    }
#ifdef _WIN32
    if (o.size() > 2 && o[0] == '/' && o[2] == ':') o.erase(0, 1);
    for (char& c : o) if (c == '/') c = '\\';
#endif
    return o;
}

bool offers(const std::string& bundle) {
    std::string t;
    return slurp(withSlash(bundle) + "manifest.ttl", t) && t.find("Plugin") != std::string::npos;
}

std::string bundleOf(const std::string& path) {
    const std::string m = "manifest.ttl"; const size_t n = path.size();
    const std::string dir = n > m.size() && path.compare(n - m.size(), m.size(), m) == 0 ? path.substr(0, n - m.size() - 1) : path;
    std::error_code ec; const fs::path whole = fs::absolute(u8(dir), ec);   // (its texts point at each other by addresses, which have no "from here")
    return ec ? dir : whole.u8string();
}

std::vector<std::string> plugins(const std::string& bundle, std::string& err) {
    ttl::Graph g; std::set<std::string> had; std::vector<std::string> v;
    if (!load(g, addressOf(bundle, true) + "manifest.ttl", had)) { err = "it has no manifest.ttl"; return v; }
    for (auto& s : g.all) if (s.first.compare(0, 2, "_:") != 0 && g.isA(s.first, LV2_CORE__Plugin)) v.push_back(s.first);
    if (v.empty()) err = g.wrong;
    return v;
}

bool describe(const std::string& bundle, const std::string& uri, Plug& o, ttl::Graph& g, std::string& err) {
    std::set<std::string> had;
    const std::string base = addressOf(bundle, true);
    if (!load(g, base + "manifest.ttl", had)) { err = "it has no manifest.ttl"; return false; }
    if (!g.isA(uri, LV2_CORE__Plugin)) { err = g.wrong.empty() ? "no such plug-in in this file" : "its description can not be read (" + g.wrong + ")"; return false; }
    for (const ttl::Node& f : g.get(uri, kSee)) load(g, f.v, had);
    o = Plug(); o.uri = uri; o.dir = withSlash(bundle);
    o.file = pathOf(g.one(uri, LV2_CORE__binary).v);
    if (o.file.empty()) { err = "its description names no program"; return false; }
    o.name = asciiClean(g.text(uri, kDoap + "name")); if (o.name.empty()) o.name = shortName(uri);
    double major = 0, minor = 0;
    if (g.num(uri, LV2_CORE__minorVersion, major) | g.num(uri, LV2_CORE__microVersion, minor)) o.version = std::to_string((int)major) + "." + std::to_string((int)minor);
    for (const std::string& s : {uri, g.one(uri, LV2_CORE__project).v}) for (const char* role : {"maintainer", "developer", "vendor"}) {
        if (s.empty() || !o.maker.empty()) continue;
        const ttl::Node n = g.one(s, kDoap + role);
        o.maker = asciiClean(n.kind == ttl::Node::Text ? n.v : g.text(n.v, kFoaf + "name"));
    }
    std::set<uint32_t> seen;
    for (const ttl::Node& n : g.get(uri, LV2_CORE__port)) { Port p = portOf(g, n.v); if (seen.insert(p.index).second) o.ports.push_back(std::move(p)); }
    std::sort(o.ports.begin(), o.ports.end(), [](const Port& a, const Port& b) { return a.index < b.index; });
    if (!o.ports.empty() && o.ports.back().index + 1 != o.ports.size()) { err = g.wrong.empty() ? "its description leaves out some of its ports" : "its description can not be read (" + g.wrong + ")"; return false; }
    // the second input group feeds a side chain
    for (Port& p : o.ports) if (p.kind == Port::Audio && p.in)
        for (const ttl::Node& n : g.get(uri, LV2_CORE__port)) {
            double at; if (!g.num(n.v, LV2_CORE__index, at) || (uint32_t)at != p.index) continue;
            const ttl::Node group = g.one(n.v, LV2_PORT_GROUPS__group);
            if (group && g.one(group.v, LV2_PORT_GROUPS__sideChainOf)) p.side = true;
        }
    if (std::none_of(o.ports.begin(), o.ports.end(), [](const Port& p) { return p.kind == Port::Audio && p.in && !p.side; })) for (Port& p : o.ports) p.side = false;

    int ins = 0, outs = 0; bool midi = false;
    for (const Port& p : o.ports) { if (p.kind == Port::Audio) (p.in ? ins : outs)++; midi = midi || (p.in && p.midi); }
    o.instrument = outs && midi && (g.isA(uri, LV2_CORE__InstrumentPlugin) || !ins);
    o.effect = !o.instrument && (ins || outs);
    o.cats = o.instrument ? "Instrument" : "Fx";
    if (o.instrument) o.cats += "|Synth";
    else for (auto& e : kGroups) if (g.isA(uri, e.cls)) { o.cats += std::string("|") + e.group; break; }

    for (const Port& p : o.ports) if (p.kind == Port::Other && !p.optional) o.wants = "a kind of port";
    if (const std::string m = missing(g, uri, false); !m.empty()) o.wants = m;
    o.hasDefaultState = (bool)g.one(uri, LV2_STATE__state);

    std::set<std::string> written;
    for (const ttl::Node& n : g.get(uri, LV2_PATCH__writable)) {
        Param p; p.uri = n.v; p.type = g.one(n.v, kRange).v; double v;
        static const char* const known[] = {LV2_ATOM__Float, LV2_ATOM__Double, LV2_ATOM__Int, LV2_ATOM__Long, LV2_ATOM__Bool};
        if (std::none_of(std::begin(known), std::end(known), [&](const char* k) { return p.type == k; }) || !written.insert(p.uri).second) continue;
        p.toggled = p.type == LV2_ATOM__Bool; p.whole = p.type == LV2_ATOM__Int || p.type == LV2_ATOM__Long;
        if (g.num(n.v, LV2_CORE__minimum, v)) p.lo = v;
        if (g.num(n.v, LV2_CORE__maximum, v)) p.hi = v;
        if (p.toggled) { p.lo = 0; p.hi = 1; }
        if (!(p.hi > p.lo)) continue;
        p.def = std::clamp(g.num(n.v, LV2_CORE__default, v) ? v : p.lo, p.lo, p.hi);
        p.name = asciiClean(g.text(n.v, kLabel)); if (p.name.empty()) p.name = shortName(n.v);
        p.unit = asciiClean(unitOf(g, n.v));
        o.params.push_back(std::move(p));
    }

    for (const ttl::Node& n : g.get(uri, LV2_UI__ui)) {
        for (const ttl::Node& f : g.get(n.v, kSee)) load(g, f.v, had);
        Ui u; u.uri = n.v;
        if (!uiKind(g, n.v, u.kind)) continue;
        std::string file = g.one(n.v, LV2_UI__binary).v; if (file.empty()) file = g.one(n.v, LV2_CORE__binary).v;
        u.file = pathOf(file); if (u.file.empty()) continue;
        u.dir = dirOf(u.file);
        for (const char* k : {LV2_UI__fixedSize, LV2_UI__noUserResize}) u.fixed = u.fixed || g.has(n.v, LV2_CORE__optionalFeature, k) || g.has(n.v, LV2_CORE__requiredFeature, k);
        u.scales = g.has(n.v, LV2_OPTIONS__supportedOption, LV2_UI__scaleFactor);
        u.wants = missing(g, n.v, true);
        if (u.wants.empty()) o.uis.push_back(std::move(u));
    }
    std::stable_sort(o.uis.begin(), o.uis.end(), [](const Ui& a, const Ui& b) { return uiRank(a.kind) < uiRank(b.kind); });
    return true;
}

std::vector<Preset> presets(const std::vector<std::string>& bundles, const std::string& plugin) {
    std::vector<Preset> v; std::set<std::string> uris;
    for (const std::string& b : bundles) {
        std::string t;
        if (!slurp(withSlash(b) + "manifest.ttl", t) || t.find("Preset") == std::string::npos) continue;
        if (t.find(shortName(plugin)) == std::string::npos) continue;   // (its address may be shortened, its last part not)
        ttl::Graph g; std::set<std::string> had;
        const std::string base = addressOf(b, true);
        load(g, base + "manifest.ttl", had);
        std::vector<std::string> mine;
        for (auto& s : g.all) if (g.isA(s.first, LV2_PRESETS__Preset) && g.has(s.first, LV2_CORE__appliesTo, plugin)) mine.push_back(s.first);
        for (const std::string& s : mine) {
            if (!uris.insert(s).second) continue;
            Preset p; p.uri = s; p.dir = b; p.name = g.text(s, kLabel);
            if (p.name.empty()) { for (const ttl::Node& f : g.get(s, kSee)) load(g, f.v, had); p.name = g.text(s, kLabel); }
            if (p.name.empty()) p.name = shortName(s);
            p.name = asciiClean(p.name);
            p.bank = asciiClean(g.text(g.one(s, LV2_PRESETS__bank).v, kLabel));
            v.push_back(std::move(p));
        }
    }
    std::stable_sort(v.begin(), v.end(), [](const Preset& a, const Preset& b) { return a.bank != b.bank ? a.bank < b.bank : a.name < b.name; });
    return v;
}
bool readPreset(const Preset& p, ttl::Graph& g) {
    std::set<std::string> had;
    if (!load(g, addressOf(p.dir, true) + "manifest.ttl", had)) return false;
    for (const ttl::Node& f : g.get(p.uri, kSee)) load(g, f.v, had);
    return g.of(p.uri) != nullptr;
}
}  // namespace al::lv2
