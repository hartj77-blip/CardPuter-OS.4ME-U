// ZeroShell entry point.
//
//   zeroshell                 run (SDL window on PC, framebuffer on device)
//   zeroshell --mock          device build, but with simulated hardware
//   zeroshell --zoom N        simulator window scale (default 3)
//   zeroshell --script S      headless build: run a key script and save screenshots
//   zeroshell --app-abi       the app module ABI (docs/APPS.md)
//   zeroshell --solo ID [--solo-arg A]   run one app in its own process (ui/solo.h);
//                             the home screen starts this, not people
//
// Script syntax (headless): comma-separated steps
//   right left up down enter esc bksp   navigation keys
//   type:<text>                          type characters
//   key:<char>                           one character key
//   open:<app-id>  home                  jump straight to an app / home
//   wait:<ms>                            let timers and animations run
//   live:<ms>                            the same, in real time (real processes, e.g. video)
//   shot:<file.ppm>                      save the screen
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>

#include "hal/hal.h"
#include "lvgl.h"
#include "platform/platform.h"
#include "platform/watchdog.h"
#include "ui/app_watch.h"
#include "ui/crash.h"
#include "ui/shell.h"
#include "ui/solo.h"
#include "ui/store.h"
#include "ui/theme.h"

using namespace zs;

int main(int argc, char** argv) {
    // First: so the programs ZeroShell starts never inherit systemd's socket.
    watchdog_init();
    bool mock = std::strcmp(ZS_BACKEND_NAME, "device") != 0;
    int zoom = 3;
    std::string script, solo_id, solo_arg;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--mock") mock = true;
        else if (a == "--real-hal") mock = false;
        else if (a == "--zoom" && i + 1 < argc) zoom = std::atoi(argv[++i]);
        else if (a == "--script" && i + 1 < argc) script = argv[++i];
        else if (a == "--solo" && i + 1 < argc) solo_id = argv[++i];
        else if (a == "--solo-arg" && i + 1 < argc) solo_arg = argv[++i];
        else if (a == "--app-abi") {   // zeroos-apps offers only modules built for this
            std::printf("%d\n", ZS_APP_ABI);
            return 0;
        } else if (a == "--version") {
            std::printf("zeroshell %s (%s)\n", ZS_VERSION, ZS_BACKEND_NAME);
            return 0;
        } else {
            std::fprintf(stderr, "usage: %s [--mock|--real-hal] [--zoom N] [--script STEPS] [--version] [--app-abi]\n", argv[0]);
            return 2;
        }
    }

    set_hal(mock ? make_mock_hal() : make_linux_hal());
    store::set_mock(mock);
    // Heavy and outside apps in their own process: on the device, with its
    // real hardware, and never from a scripted run.
    solo::set_enabled(!mock && ZS_BACKEND_DEVICE && script.empty() && solo_id.empty());
    lv_init();

    lv_indev_t* keypad = platform_init(theme::kScreenW, theme::kScreenH, zoom);
    if (!solo_id.empty()) {
        Shell::get().start_solo(keypad, solo_id, solo_arg);
        int rc = platform_run();
        Shell::get().prepare_power_off();
        return rc ? rc : Shell::get().exit_code();
    }
    // A script starts at Home, as the screenshots and tests expect.
    Shell::get().start(keypad, script.empty());
    // New apps on home after a command-line install, without a restart.
    app_watch_start();

    int rc = script.empty() ? platform_run() : platform_run_script(script);
    // Stopped (systemctl stop, an update, SIGTERM): close the open app so
    // Notes saves, and finish the GPS track, while LVGL is still up.
    Shell::get().prepare_power_off();
    crash::clean_exit();
    return rc;
}
