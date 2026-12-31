// Apps that keep working after you leave them: a service that runs in the
// background (Ragnar and Bjorn scan the network until they are turned off).
//
// An installed app says so with a file named after its app id in
// /usr/lib/zeroos/background/, listing its systemd units:
//
//   # Ragnar's scanner and its LAN-access toggle
//   ragnar.service zeroos-ragnar-lan.service
//
// While any of them has processes (ZeroOS 0.9.17 and older: the first one),
// the status bar shows the app's icon and the Alt + Tab strip (ui/switcher.h)
// marks it, and Close App there stops every unit listed. A oneshot unit that
// stays on (a firewall rule) has none. Read from the unit's cgroup
// (cgroup.events: "populated 1"), a file read, so checking costs no fork.
//
// An app that turns itself on again at boot (Reticulum keeps an "on" file)
// may also install an executable <app id>.off beside it. Close App runs it
// as the UI user after stopping the units, so closed means off until the
// app turns it on again, after a reboot too. The "." keeps it from being
// read as an app of its own.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace zs {

// The unit names in a background file: words, "#" to the end of a line is a comment.
std::vector<std::string> background_units(const std::string& text);

// Look again, about every 2 s (the shell's timer).
void background_tick(uint32_t now_ms);
// The app ids running in the background now, in file name order.
const std::vector<std::string>& background_running();
bool background_is_running(const std::string& id);
// Stop the app's units (systemctl stop --no-block; ZeroShell may, by the
// app's polkit rule), then run its .off, if it has one. False if `id` has
// no background file.
bool background_close(const std::string& id);

}  // namespace zs
