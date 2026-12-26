// A song's plug-in on this computer (Song::plugPlace, plug::PluginHost::place).
#pragma once
#include <string>

namespace fn::song {
struct PlugPlace { std::string path, maker; bool here = true; };
}
