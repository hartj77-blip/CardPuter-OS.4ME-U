// What was open when ZeroShell, or an app in its own process, stopped
// unexpectedly: said once on screen, and kept in a short log.
//
// ZeroShell writes the id of the open app to $XDG_RUNTIME_DIR/zeroshell-open
// (memory only: a reboot clears it) each time one opens, and removes the
// file when it stops cleanly (SIGTERM: a restart, an update, power off). If
// the file is still there when ZeroShell starts, the last one crashed or
// froze (the watchdog), with that app open. Apps in their own process
// (ui/solo.h) are watched by the home screen instead, which sees how they
// ended. Either way a line goes to ~/.local/state/zeroos/crashes.log.
#pragma once

#include <string>

namespace zs::crash {

// The app now open ("home" for the home screen).
void opened(const std::string& id);
// Stopping cleanly: nothing to report next time.
void clean_exit();
// At start: the id that was open when the last run stopped unexpectedly, or
// "" (a clean stop, a reboot, or the first start). Clears it.
std::string take_unclean();
// Add a line to the log: "<UTC time> <id>: <what happened>". Keeps the last
// 100 lines.
void log(const std::string& id, const std::string& what);
std::string log_path();

}  // namespace zs::crash
