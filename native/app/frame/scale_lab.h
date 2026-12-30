// Fortuan Native: the Scaling Lab (Ilja, 29 and 30 Dec 2026): a ruler that has to match a real one, the interface size in steps
// of whole pixels, and picks of how sharp things are drawn, made on the real screen. A pick counts for the whole app at once.
#pragma once
#include <string>
#include <vector>

namespace fn {
class Host;
namespace ui { class Window; class View; }
}
namespace fn::frame {
class AppFrame;
class Prefs;

struct ScaleVotes { std::string best; int votes = 0, bestVotes = 0; bool sure = false; };
ScaleVotes scaleVotes(const Prefs& p, const std::string& question);  // "IC", "IW", "LN", "WV", "DL", "MV", "GV"
void scaleVote(Prefs& p, const std::string& question, const std::string& code, double size);  // code "" = not sure
void applyScalePicks(const Prefs& p);  // what was picked, in use
void openScaleLab(AppFrame& f, Host& host, ui::Window& w);
void addScaleLab(AppFrame& f, Host& host, ui::Window& w);
}  // namespace fn::frame
