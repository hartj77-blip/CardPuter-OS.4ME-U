// "What's new": after an update, the first time ZeroShell starts it shows a
// few lines on what changed (the whats-new file, ui/whats_new_notes.h)
// instead of Home, once. "what's new" in the home search opens it again.
//
//   Enter, Esc   Home       Up, Down   scroll
#pragma once

#include <memory>

#include "ui/app.h"

namespace zs {

// The id the shell opens it by. It isn't in the app list (ui/app.h).
constexpr const char* kWhatsNewId = "whats-new";

std::unique_ptr<App> make_whats_new();

// True when it should open instead of Home: ZeroOS was updated since this
// user last saw it, and the new versions have notes. A user who never saw it
// (it is new, or so are they) gets the notes of this version only.
// ZS_WHATS_NEW=0 in the environment turns it off (the tests).
bool whats_new_due();

// Nothing is new for this user now: a new owner, who gets the welcome tour.
void whats_new_seen();

}  // namespace zs
