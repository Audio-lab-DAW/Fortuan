// Plug-ins beside the app (Linux; docs/native-ui/plugins.md, "Kept apart"): each maker's plug-ins run in one process of their
// own, this same program started with "--al-plug-host". One that crashes or hangs takes only its maker's plug-ins with it.
//  - The app holds a stand-in, an ordinary PluginInstance: calls go over a socket, the sound through shared memory, one round trip
//    a block. The window is the plug-in's own, drawn into the app's (an X11 window works across processes).
//  - A process that ended: the stand-ins are dead() and silent, and say so ({"ev":"plug","k":"crash"}). vst3Revive() loads them
//    again in place, with the settings they were last read with, while the song plays. One that ends again soon waits for a hand.
// ARA plug-ins stay inside: they share memory with the app by design.
#pragma once
#include <memory>
#include <string>

namespace al {
class PluginInstance;
struct PluginInfo;

bool apartOn();              // AL_PLUG_APART=1, or apartSet(true)
void apartSet(bool on);      // for plug-ins loaded from now on
// maker: whoever has the same one shares a process; "" = the file's own
std::unique_ptr<PluginInstance> apartCreate(const PluginInfo& info, const std::string& maker, std::string& err);
bool apartChild(int argc, char** argv, int& code);   // first thing in main()
std::string apartJson();     // [{"maker":..,"pid":..,"plugins":..}]: the processes that run now
}  // namespace al
