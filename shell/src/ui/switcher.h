// Alt + Tab: switch between the apps you used last, as on a PC.
//
// Hold Alt and press Tab: a strip of the recent apps pops up over the
// screen, newest first, with the one before this one picked. Each Tab moves
// on one (Shift + Tab, or Left/Up, goes back); let go of Alt and it opens.
// Esc puts the strip away. A quick Alt + Tab is the last app, so pressing it
// again goes back to where you were. Tap Alt, then Tab, opens the strip
// without holding anything; then Enter opens. Home is in the strip too, last.
//
// Del (Backspace) is Close App: the picked app leaves the strip and Recent,
// and if it works in the background (ui/background.h; a green dot on its
// icon), that stops too.
//
// Only one app runs at a time in ZeroShell: switching closes the open app
// (it saves, as on Esc) and opens the other one again. The list is home's
// Recent (home.recent in settings.conf).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace zs {

// A key, before anything else sees it (PRSC aside). True if it was the
// switcher's: Alt + Tab, Alt + Shift + Tab and Alt let go always are, and
// while the strip is up every key is.
bool switcher_key(uint32_t key);
bool switcher_is_open();
void switcher_close();

// What the strip lists, in order, and which it picks first, for the open
// app `current` and home's Recent.
std::vector<std::string> switcher_entries(const std::string& current, const std::vector<std::string>& recent,
                                          const std::vector<std::string>& running, int* first);

}  // namespace zs
