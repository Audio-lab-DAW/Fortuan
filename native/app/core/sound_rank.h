// Fortuan Native: the main device by rank (Settings > Audio). Each side, output and input, has a list: the first one that is
// ticked and connected is the one Fortuan uses, so a sound card that comes or goes needs no trip through the menus.
#pragma once
#include <string>
#include <vector>

namespace fn {
namespace ui { class View; }
class SoundPage;

struct RankedDevice { std::string uid, name; bool on = true; };
struct PresentDevice { std::string uid, name; bool on = true; };  // on: how it starts when it is new to the list

std::vector<RankedDevice> parseRanks(const std::string& text);
std::string ranksText(const std::vector<RankedDevice>& list);
// devices that are here and not in the list go to its end; one that came back under another uid (another port) keeps its place
void mergeRanks(std::vector<RankedDevice>& list, const std::vector<PresentDevice>& here);
std::string bestRank(const std::vector<RankedDevice>& list, const std::vector<PresentDevice>& here);  // "" = none of them

void addRankBox(ui::View* page, SoundPage& sound);  // the box at the top of Settings > Audio
}  // namespace fn
