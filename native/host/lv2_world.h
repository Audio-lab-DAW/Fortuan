// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// What an LV2 bundle (a folder ending in .lv2) says about its plug-ins, read from its text files (lv2_ttl.h). None of the
// plug-in's code runs here.
#pragma once
#include "lv2_ttl.h"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace al::lv2 {

struct Port {
    enum Kind { Control, Audio, Cv, Atom, Event, Other };
    enum Fed { No, Latency, Enabled, FreeWheel, Tempo, BeatsPerBar, BeatUnit, Bar, BarBeat, Beat, Frame, Speed };   // Fed: a control the host itself answers
    uint32_t index = 0;
    std::string symbol, name;
    Kind kind = Other;
    bool in = true;
    float def = 0, lo = 0, hi = 1;
    bool whole = false, toggled = false, listed = false, log = false, perRate = false, optional = false, side = false, hidden = false;
    std::vector<std::pair<float, std::string>> points;   // named values, from the lowest up
    std::string unit;
    Fed fed = No;
    uint32_t room = 0;        // the least size of an atom port's buffer
    bool midi = false, time = false, main = false;   // takes notes; takes the song's place; the port for notes among several
};
struct Param {   // a value sent as a message instead of over a port (patch:writable)
    std::string uri, name, unit, type;   // type: the atom's address
    double def = 0, lo = 0, hi = 1; bool whole = false, toggled = false;
};
struct Ui {
    enum Kind { X11, Cocoa, Windows, Gtk2, Gtk3 };
    std::string uri, file, dir;
    Kind kind = X11;
    bool fixed = false, scales = false;   // keeps its size; takes a scale factor when it is made
    std::string wants;                    // a feature it can not do without and Fortuan does not have
};
struct Plug {
    std::string uri, name, maker, version, file, dir, cats, wants;
    bool instrument = false, effect = false, hasDefaultState = false;
    std::vector<Port> ports;
    std::vector<Param> params;
    std::vector<Ui> uis;                  // the one to prefer first; only those this computer can show
};
struct Preset { std::string uri, name, bank, dir; };

// A bundle's folder. One whose name does not end in .lv2 goes by its manifest.ttl, so that its path tells its format.
std::string bundleOf(const std::string& path);
std::string addressOf(const std::string& path, bool folder);   // file:///...
std::string pathOf(const std::string& address);                 // back again; "" when it is no file
std::vector<std::string> plugins(const std::string& bundle, std::string& err);   // their addresses
bool describe(const std::string& bundle, const std::string& uri, Plug& out, ttl::Graph& g, std::string& err);
// the presets in every bundle of these folders, also those the user saved in another program
std::vector<Preset> presets(const std::vector<std::string>& bundles, const std::string& plugin);
bool readPreset(const Preset& p, ttl::Graph& g);
bool offers(const std::string& bundle);                         // a look at its first file: is there a plug-in in it at all?
bool feature(const std::string& uri, bool ui);                  // Fortuan has it
}  // namespace al::lv2
