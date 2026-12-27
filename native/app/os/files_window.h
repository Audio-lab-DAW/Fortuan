// Fortuan Native on Fortuan OS: the Files window (Ilja's pick FL2, 26 Dec 2026): this system at the left, a drive or the part
// shared with macOS at the right. Copying goes by the two buttons in between, or by dragging from one side to the other.
#pragma once
#include <string>

namespace fn::os {
class System;
void openFiles(System& s, const std::string& drive = "");  // again: closes it, unless a drive is named
void filesChanged(System& s, bool places);                 // an open window reads its folders again
}  // namespace fn::os
