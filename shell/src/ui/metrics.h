// The beta readout: CPU, memory and frames drawn per second, small in the
// bottom-right corner, on every screen (docs/UPDATE.md, "Reporting from a
// beta"). It is on when the device is on the beta channel (CHANNEL=beta in
// /etc/zeroos/update.conf), or with ZS_METRICS=1 (ZS_METRICS=0: off).
//   CPU 12% RAM 214M 30fps
// CPU is all cores since the last reading; RAM is used (total - available);
// fps counts the frames LVGL actually drew in the last second. A still screen
// draws nothing, so it shows about 1 fps: the readout's own update.
//
// While it is on, every pass of the main loop that kept the screen from
// answering for 50 ms or more (ZS_SLOW_MS) is written down with the app that
// was open, in ~/.local/state/zeroos/slow-frames.log:
//   2026-12-06 20:21:03 settings 182
// zeroos-report sums it up (the worst ones, and which apps).
#pragma once

#include <cstdint>

#include "lvgl.h"

namespace zs {

// Once, at start, before the shell's top-layer covers (they stay above it).
void metrics_build(lv_display_t* disp);
// The shell's timer (every 100 ms; it updates about once a second).
void metrics_tick();
// The main loop (platform.cpp): one pass of LVGL's timers took `ms`.
void metrics_note_busy(uint32_t ms);

}  // namespace zs
