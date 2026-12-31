// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the main device by rank (Settings > Audio). Each side, output and input, has a list: the first one that is
// ticked and connected is the one Fortuan uses, so a sound card that comes or goes needs no trip through the menus.
#pragma once
#include <string>
#include <vector>

namespace fn {
namespace ui { class View; }
class SoundPage;

struct RankedDevice { std::string uid, name; bool on = true; };
struct PresentDevice { std::string uid, name; bool on = true; int score = 0; };  // on: how it starts when it is new to the list; score: deviceScore
// How likely this is the one the person means, out or in: their interface first, then what is plugged in, what the computer
// itself uses (systemDefault) when there is no interface; Bluetooth microphones and programs in between last.
int deviceScore(const std::string& name, const std::string& transport, int ins, int outs, bool out, bool systemDefault);

std::vector<RankedDevice> parseRanks(const std::string& text);
std::string ranksText(const std::vector<RankedDevice>& list);
// devices that are here and not in the list go to its end, but a new interface (score 70 up) goes above built-in and Bluetooth
// ones; one that came back under another uid (another port) keeps its place
void mergeRanks(std::vector<RankedDevice>& list, const std::vector<PresentDevice>& here);
std::string bestRank(const std::vector<RankedDevice>& list, const std::vector<PresentDevice>& here);  // "" = none of them

bool passesAsioOn(const std::string& name);  // an ASIO driver that is no card's own: it goes through Windows after all
bool sameMaker(const std::string& a, const std::string& b);  // "Speakers (Focusrite USB Audio)" and "Focusrite USB ASIO"
void addAsioBox(ui::View* page, SoundPage& sound);  // under it, while there is an ASIO driver
void addDelayBox(ui::View* page);  // on top of all: how late the sound is now
void addRankBox(ui::View* page, SoundPage& sound);  // the box at the top of Settings > Audio
void addRankLists(ui::View* to, SoundPage& sound);  // its two lists, outputs and inputs (also in the setup)
}  // namespace fn
