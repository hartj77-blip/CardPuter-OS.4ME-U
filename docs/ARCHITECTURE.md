# Architecture

ZeroOS is five layers. Each one only talks to the layer below it, so apps never touch raw hardware.

| Layer | What it is | Where |
| --- | --- | --- |
| 5. Apps | C++/LVGL apps: three built in (Apps, Settings, Update; Wi-Fi and Bluetooth are sections of Settings), the rest installable modules from the Apps app ([APPS.md](APPS.md)) | `shell/src/apps/`, `image/apps/` |
| 4. ZeroShell | Status bar, launcher, app switching, toasts, key routing | `shell/src/ui/` |
| 3. Hardware layer | One interface (`zs::Hal`) for battery, IMU, radios, audio, IR, LEDs, power | `shell/src/hal/` |
| 2. Linux services | NetworkManager, BlueZ, PipeWire, libcamera, systemd | Debian packages |
| 1. Base image | Raspberry Pi OS trixie arm64, pinned 6.18.39 kernel, M5 board drivers | `image/` |

IR codes (`shell/src/ir/`: Flipper `.ir` files, protocol encoders, the code database) are a small library
the IR Remote app and the hardware layer share, with no LVGL in it so it is unit tested on its own (docs/IR.md).

## ZeroShell

- **LVGL 9.2** (pinned), 16-bit color, the Ubuntu typeface (`shell/src/fonts/`, made by `shell/tools/fonts.sh`). One binary, four backends chosen at
  build time: `sim` (SDL2 window), `device` (the LCD's framebuffer, found via `/dev/fb_lcd` + evdev keyboard), `headless` (renders to
  files, drives CI screenshots and smoke tests), `web` (WebAssembly in a browser, for the demo).
- **Key routing.** The shell wraps the keypad driver. Print screen and Alt + Tab (the app switcher,
  `ui/switcher.h`, which takes every key while its strip is up) come first, whatever is open. Every other
  key press goes first to the current app's `on_key()`, then to shell keys (Esc = back, Up/Down = move focus, the Fn layer's volume,
  brightness and media keys, and away from a text box the number keys of [KEYS.md](KEYS.md)), and
  only then to the focused LVGL widget. This is how an app can use letters as shortcuts while text
  fields still type. A screen that needs no typing calls `shell_set_fn_layer(true)` (the home screen
  does): its plain letters then arrive as their Fn keys (`fn_layer_key()` in `platform/keys.h`).
- **Apps** implement `zs::App` (`build`, `tick`, `on_key`, `on_back`) and are listed in
  `shell/apps.cmake`. Base apps are compiled into ZeroShell; on the device every other app is a module
  (`/usr/lib/zeroos/apps/<id>.so`) that `apps/registry.cpp` loads, installed as a package by the Apps
  app (see [APPS.md](APPS.md)). The simulator compiles every app in. Apps reach each other only through
  `shell_open_app(id, arg)`, never by calling into another app's code, since that app may not be installed. Switching apps is deferred until the current key handler returns, so an app
  can safely open another app from its own handler.

- **Look.** "Monochrome" ([UX.md](UX.md#look-monochrome-ui-3)): black, white and greys, the item
  in focus lit white, menus and dialogs as lifted sheets with a soft gradient, square corners;
  colour only for state and for app icons. Colours and fonts live in `ui/theme.h`. The Terminal app's console uses Ubuntu's terminal colours.

## Hardware layer

`zs::Hal` (`hal/hal.h`) is the only way the UI reaches hardware.

- `MockHal`: plausible simulated readings for the simulator and CI.
- `LinuxHal`: real readings through standard kernel interfaces (sysfs power_supply, iio,
  backlight, leds, rc-core) and system tools (nmcli, wpctl, rfkill, ir-ctl, rpicam-vid). Every read degrades to
  "unknown" instead of crashing, so a missing driver shows `--`, not a dead UI.

Phase 1 moves `LinuxHal` behind a small system service (`zerod`) with a D-Bus API, so Python apps
and scripts get the same hardware access and the UI process no longer needs extra permissions.
The `Hal` interface stays the same.

## Image

`image/build.sh` does not fork M5's builder. It pins M5's open pi-gen fork at a known commit and:

1. keeps M5's kernel pin and board-driver build, but pins the driver repo to a commit (M5 builds `main`);
2. removes M5's launcher and demo apps;
3. stops after stage 2 (no desktop, 512 MB RAM);
4. adds `stage2/06-zeroos` (`image/stage-zeroos/`): ZeroShell as a systemd service, polkit and udev
   rules so it runs as `pi`, memory tuning (zram + SD writeback, earlyoom, logs on the SD card capped at 24 MB; see PERFORMANCE.md), and the fixes from early owner reports (see HARDWARE.md).

Everything ZeroOS owns goes onto the image as one Debian package, `zeroos` (`image/stage-zeroos/payload.sh`
lists the files). The same package is what an update installs later, over Wi-Fi or Ethernet, so a
flashed card and an updated one hold the same files. See [UPDATE.md](UPDATE.md).
