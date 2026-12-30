// Fortuan Native: reads a REAPER project (.rpp, text) into the neutral project of foreign.h.
#pragma once
#include <string>

#include "imports/foreign.h"

namespace fn::imports {

bool isReaperProject(const std::string& path);  // by its name: .rpp
// deep false: only what a list of its tracks needs (no notes, no sounds looked for, no settings of plug-ins)
bool readReaper(const std::string& path, Project& out, std::string& err, bool deep = true);

}  // namespace fn::imports
