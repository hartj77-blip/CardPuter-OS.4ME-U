// Apps in their own process (docs/APPS.md, "Apps in their own process").
//
// Most apps are modules loaded into ZeroShell. The ones listed in
// /etc/zeroos/own-process (the heavy ones, and any app from a source other
// than this project's) run in a second ZeroShell instead: "zeroshell --solo
// <id>", which loads only that app's module and draws on the same screen
// while the home screen behind it stops drawing, as it does for M5Stack's
// apps. A crash or freeze there closes that app only; the home screen says
// so and logs it (ui/crash.h).
//
// The process is sandboxed: no_new_privs, so neither it nor anything it
// starts can gain privileges (sudo, setuid programs), and the polkit rule
// (files/90-zeroos.rules) refuses such processes what changes the system:
// installing or removing apps, ZeroOS updates, Wi-Fi, the clock, power off.
// It also gets ordinary priority and OOM score, so when memory runs out the
// app is killed before the home screen.
#pragma once

#include <string>

namespace zs::solo {

// Device build with real hardware, not turned off with ZS_OWN_PROCESS=0.
void set_enabled(bool on);
bool enabled();
// Should this app run in its own process? (/etc/zeroos/own-process)
bool wanted(const std::string& id);
// Start "zeroshell --solo <id> [--solo-arg <arg>]". The pid, or -1.
int spawn(const std::string& id, const std::string& arg);

// How it ended.
enum class End { Running, Clean, CouldNotOpen, Crashed };
// Has it ended? what: for a crash, how ("signal 11, Segmentation fault").
End poll(int pid, std::string* what);
// Stop it (SIGTERM, SIGKILL after about a second) and collect it.
void stop(int pid);

// In the app's own process: it asks the home screen to open another app
// once it has closed (the app opened Files, say). Read by the home screen.
void request_open(const std::string& id, const std::string& arg);
bool take_request(std::string* id, std::string* arg);

// The exit code for "the app isn't on this device" (End::CouldNotOpen).
constexpr int kCouldNotOpen = 3;

}  // namespace zs::solo
