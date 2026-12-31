// Fortuan Native: the ready check at the Live button (Ilja's pick of 31 Dec 2026). A click on the button while Live is off
// shows what could stop or interrupt a set, green or orange, and "Go live". Keys, menus, Push and the Touch Bar go live
// at once (the command live.on), and so does the button with Settings > Live > Ready check switched off.
#pragma once

namespace fn {
class AppCore;
void installReadyCheck(AppCore& app);  // the command "live.ready"
}  // namespace fn
