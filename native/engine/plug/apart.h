// Plug-ins beside the app (docs/native-ui/plugins.md, "Kept apart"): each maker's plug-ins run in one process of their
// own, this same program started with "--al-plug-host". One that crashes or hangs takes only its maker's plug-ins with it.
//  - The app holds a stand-in, an ordinary PluginInstance: calls go over a socket, the sound through shared memory, one round trip
//    a block. On Linux the window is drawn into the app's (an X11 window works across processes). On the Mac and Windows it is a
//    panel of the process's own, laid over the app's window at the same place as before: win...() below.
//  - A process that ended: the stand-ins are dead() and silent, and say so ({"ev":"plug","k":"crash"}). vst3Revive() loads them
//    again in place, with the settings they were last read with, while the song plays. One that ends again soon waits for a hand.
// ARA plug-ins stay inside: they share memory with the app by design.
#pragma once
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "plug_frame.h"

namespace al {
class PluginInstance;
struct PluginInfo;

bool apartOn();              // AL_PLUG_APART=1, or apartSet(true)
void apartSet(bool on);      // for plug-ins loaded from now on
void apartAlone(std::set<std::string> files);   // "path|uid" of the ones that end often: each in a process of its own, away from its maker's others
// maker: whoever has the same one shares a process; "" = the file's own
std::unique_ptr<PluginInstance> apartCreate(const PluginInfo& info, const std::string& maker, std::string& err);
bool apartChild(int argc, char** argv, int& code);   // first thing in main()
std::string apartJson();     // [{"maker":..,"pid":..,"plugins":..}]: the processes that run now
bool apartHas(unsigned long pid);   // one of those processes: the app counts as in front while one of its plug-ins is

// The plug-ins' windows, wherever they are: plug_ui.h's calls of the same name, for a plug-in in the app and for one apart
bool winOpen(const std::string& key, const std::string& title, std::shared_ptr<PluginInstance> p, std::function<void()> onClosed,
             int& width, int& height, std::string& err, bool inApp);
bool winClose(const std::string& key);
void winCloseAll();
std::vector<std::string> winOpenKeys();
int winBehind(bool behind);
int winApp(bool shown);
bool winFrame(const std::string& key, const PlugFrame& f, int& width, int& height, std::string& err);
bool winResize(const std::string& key, int& width, int& height, std::string& err);
bool winCanResize(const std::string& key);
bool winHasRoom(const std::string& key);
bool winZoom(const std::string& key, double zoom, int& width, int& height, std::string& err);
double winZoomOf(const std::string& key);
bool winSnap(const std::string& key, const std::string& file, std::string& err, const std::function<void(const std::function<void()>&)>& onMain);
void winSizeSink(std::function<void(const std::string& key, int width, int height)> sink);
void winSheet(bool up);      // the Mac: a dialog hangs on the app's window; windows of other processes would lie over it
// in such a process: what plug_ui.h's plugUiHand and plugUiDrag would say goes to the app. False in the app
bool apartSaysHand(const std::string& key);
bool apartSaysDrag(const std::string& key, double dx, double dy, bool end);
}  // namespace al
