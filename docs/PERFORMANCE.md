# Performance: memory, CPU and battery

The Cardputer Zero has 512 MB of RAM and four 1 GHz Cortex-A53 cores. This page
covers what ZeroOS changes to make that go further, what we have measured so
far, and how to measure the rest on a real unit.

Anything marked **(measure)** is an estimate until someone runs
`zeroos-measure` on the hardware. Please replace estimates with real numbers
as they come in.

## What ZeroOS changes

| Change | Where | Why |
| --- | --- | --- |
| No desktop. Image stops after pi-gen stage2 | `image/build.sh` | X/Wayland plus a desktop costs 150-250 MB. ZeroShell draws straight to the framebuffer. |
| `gpu_mem=32` | `stage-zeroos/01-run.sh` | No 3D desktop to feed; gives the rest back to Linux. With the Dock app installed it's 64 instead; see [GPU memory](#gpu-memory). |
| zram swap, zstd, 1.5x RAM | `files/swap.conf`, `files/zram-zeroos.conf` | Idle pages are compressed in RAM (typically 2.5-3x) instead of written to the SD card. Uses Raspberry Pi OS's own `rpi-swap`, so there is only one zram device. |
| 512 MB SD swap file as zram writeback | `files/swap.conf` (`Mechanism=zram+file`) | Pages that stay idle get moved from zram to the card now and then, which frees RAM with very little card wear. It is also the last-resort safety net. |
| `vm.swappiness=150`, `page-cluster=0`, `vfs_cache_pressure=80`, `min_free_kbytes=8192` | `files/90-zeroos-memory.conf` | Swap to zram early (it is RAM speed, faster than re-reading files from the card), read swap one page at a time (read-ahead only helps a disk), keep file and directory caches, keep a reserve for the display and Wi-Fi drivers. |
| `watermark_scale_factor=125`, `watermark_boost_factor=0` | `files/90-zeroos-memory.conf` | Background reclaim starts a little earlier so apps rarely stall reclaiming memory themselves, without the reclaim bursts that churn zram. |
| MGLRU on, `min_ttl_ms=1000` | `files/zeroos-memory.tmpfiles` | Better choice of what to swap out on small machines (ChromeOS uses it); the last second's working set stays in RAM, so the UI doesn't thrash. Skipped if the kernel lacks it. |
| The home screen kept in RAM: `MemoryLow=64M` | `files/zeroshell.service`, `files/90-zeroos-ui.conf` (`system.slice`) | When memory runs short, other services are swapped out before the first 64 MB of ZeroShell. On 0.9.13-rc2, under a stress test with Car v2's speech model loaded, ZeroShell was down to 3 MB in RAM of a 48 MB peak, and every return to it paused while it came back from zram. Needs the kernel's memory controller (cgroup v2); `zeroos-report` says whether it is on (its "Home screen" line). |
| earlyoom (4% RAM and 8% swap left) | `files/earlyoom` | Kills the biggest app (browser, player, Python) before the whole system stalls. Never picks ZeroShell, ssh, networking or audio. |
| Logs on the card, capped at 24 MB | `files/journald.conf` | Small enough to keep card writes low; a failed boot can still be read afterwards. |
| Services off: apt-daily, man-db, e2scrub, wait-online, eeprom-update, ModemManager, rpi-connect, triggerhappy, rsyslog, dphys-swapfile, rpcbind, raspi-config | `stage-zeroos/01-run.sh` | Each costs RAM, CPU at boot, or random background work. Debian's security updates install by themselves instead, once a day at the lowest priority and not on a low battery (`zeroos-security-updates`, [UPDATE.md](UPDATE.md#debian-security-updates)); the rest with `sudo apt upgrade` when you choose. |
| `boot_delay=0`, `disable_splash=1`, `display_auto_detect=0` | `stage-zeroos/01-run.sh` (config.txt) | The firmware's default 1 s wait, its rainbow screen, and a probe for a DSI panel this board doesn't have. |
| CPU at full speed during boot (`cpufreq.default_governor=performance`) | `stage-zeroos/01-run.sh` (cmdline.txt) | Boot work isn't slowed by the governor ramping up. ZeroShell switches to the power profile's governor as soon as it starts. |
| Dock, Chromium and the desktop start only when asked | `files/dock/zeroos-dock.service` (not enabled) | They cost nothing until you open Dock or plug in a monitor. |
| PipeWire and bluetoothd run only while needed | `shell/src/hal/demand.h`, `linux_hal.cpp`, `stage-zeroos/package.sh` | Sound and Bluetooth used to sit in memory from boot whether used or not. See "Started when needed". |
| The status bar starts no programs while nothing changes | `shell/src/hal/demand.h`, `linux_hal.cpp` | It used to run about seven (`nmcli`, `bluetoothctl`, `rfkill`...) every 2 s, and `wpctl` every second, screen on or off. See "Started when needed". |
| LCD driver chain loaded first | `payload.sh` (`modules-load.d/zeroos-lcd.conf`) | The home screen waits for the LCD; left to udev it came up about 15 s in. |
| Home screen doesn't wait for NetworkManager or the user session | `files/zeroshell.service`, `shell/src/hal/linux_hal.cpp` | They held it until 17 s into the boot on a Cardputer Zero; see "Boot". |
| UI doesn't wait for the expansion 5 V | `files/zeroos-power-perms` | Used to hold the home screen up to 10 s more; udev and ZeroShell already pick it up whenever it appears. |
| Removed: armhf, nexmon, plymouth, desktop packages | `stage-zeroos/01-run.sh` | Smaller image, fewer things starting. |
| ZeroShell instead of a desktop | `shell/` | One small C++ process (LVGL) with a fixed 512 KB UI memory pool. |

## GPU memory

`gpu_mem=32` is enough for the LCD, HDMI and the camera, but not for the firmware's H.264
decoder. At 32 MB the first hardware decode (Dock's video player, Jellyfin on the TV:
`mpv --hwdec=v4l2m2m-copy`) hangs the firmware's media services (VCHIQ timeouts in `dmesg`), and
the camera stops working until a reboot. 48 MB isn't enough either; 64 MB works (1080p at
about 30 fps, measured on a Cardputer Zero).

Only Dock plays video on a monitor, so the 32 MB extra is spent only there:

- `/usr/lib/zeroos/gpu-mem sync` sets `gpu_mem=64` in `config.txt` while the Dock app
  (`zeroos-app-dock`) is installed and `gpu_mem=32` once it's removed. An apt hook
  (`/etc/apt/apt.conf.d/90zeroos-gpu-mem`) and the zeroos postinst run it; it takes effect at
  the next boot. A value set by hand (anything but 32 or 64) is left alone.
- Until then, and whenever the GPU has less than 64 MB, a udev rule makes the decoder
  (`bcm2835-codec-decode`) root-only, so mpv and ffmpeg don't find it and decode on the CPU
  instead. The encoder and the camera aren't affected.

## Started when needed

The rule: a service runs while something uses it, and not otherwise. GPS,
Tailscale, Sync, Mesh, the camera and Dock already worked that way. After
0.9.1 so do sound and Bluetooth, and the status bar no longer starts programs
to find out that nothing changed. None of this has been measured on a unit
yet **(measure)**; the checks to run are in
[HARDWARE-TEST.md](HARDWARE-TEST.md#started-when-needed).

**The status bar.** Wi-Fi, address, Bluetooth and tethering used to be read by
running `nmcli` (twice), `hostname`, `rfkill`, `bluetoothctl` and `ip` every
2 seconds for as long as ZeroShell ran, screen on or off, so the CPU never
rested. Now ZeroShell's status thread takes a fingerprint of `/sys` every 2
seconds (radio switches, each network interface's state and carrier count,
addresses, Bluetooth links: a few dozen small reads, no program started) and
only runs `nmcli` and `bluetoothctl` when the fingerprint changed, when the UI
itself just changed something, and every 30 seconds while the screen is on
(for the signal strength, which changes with no event). Addresses and radio
switches are read directly. The Wi-Fi look no longer starts a scan
(`--rescan no`); the Wi-Fi page scans when it is opened. The mute icon asks
PipeWire at most every 5 seconds instead of every second, and not at all
while PipeWire is stopped.

**Bluetooth.** `bluetoothd` runs while the Bluetooth radio is on, and for a
minute after ZeroShell last asked it something (the list of paired devices
with Bluetooth off). Switched off, in Settings or by "Turn off when unused",
the daemon is stopped a minute later; switched on, it is started first.
ZeroShell starts it itself (`systemctl start bluetooth.service`):
`bluetooth.service` isn't enabled, so it doesn't start at boot, and it has no
D-Bus name to be started by. Up to 0.9.13-rc1 it was enabled, and WirePlumber,
whenever bluetoothd was stopped, asked BlueZ a question that started it again
within milliseconds. Updating turns it off once (someone who enables it again
keeps it). WirePlumber's Bluetooth MIDI server is off too
(`52-zeroos-no-bluetooth-midi.conf`): this BlueZ refuses it, so it only
logged errors each time bluetoothd started.

**Sound.** PipeWire (with WirePlumber and pipewire-pulse) no longer starts
with the UI user's session. Its sockets do, so the first program that plays,
records or sets the volume starts it. ZeroShell stops it when, for a minute:
no sound device is open, ZeroShell itself is not playing or recording, the
volume was not changed, Dock mode is off and Bluetooth is off (a headset or a
phone needs PipeWire there before it connects, so with Bluetooth on it
stays). Before stopping it ZeroShell asks PipeWire whether any program still
has a stream open, even a silent one (a paused game), and leaves it running
if so.

While PipeWire is stopped, the volume and mute shown are the ones it had
(kept in `settings.conf` as `audio.volume` and `audio.muted`). A volume or
mute key starts PipeWire and sets the new value once the speaker is there,
without holding up the UI.

What it costs: the first sound after a quiet spell starts PipeWire first, so
it comes later than it used to **(measure: expect one to three seconds)**.

If something starts a stopped service again by itself (a script that asks
BlueZ a question every few seconds), ZeroShell waits twice as long before
stopping it the next time, up to half an hour, so nothing is stopped and
started in a loop. The Car app up to 1.3.0 did exactly that
(`zeroos-car-wifi`, every 5 seconds), so with it installed bluetoothd in
effect stays; Car 1.3.1 only asks while Bluetooth is on.

To turn either off, add a line to `~/.config/zeroos/settings.conf` and
restart ZeroShell (`sudo systemctl restart zeroshell`):

```
audio.on_demand=0
bluetooth.on_demand=0
```

With `bluetooth.on_demand=0` ZeroShell starts bluetoothd when it starts and
never stops it.

With `audio.on_demand=0` PipeWire is never stopped. To have it start at boot
again as well: `sudo systemctl --global enable pipewire.service pipewire-pulse.service`.

To see what is running: `journalctl -u zeroshell -b | grep stopping`, and
`zeroos-measure --quick` for the list of running services.

## Battery

Stock idle draw is reported at about 2.5 W, which drains the 1750 mAh cell
(about 6.5 Wh) in under 3 hours. The Pi has no suspend, so ZeroOS saves power
by doing less while awake and almost nothing while the screen is off.

| What | Default | Where |
| --- | --- | --- |
| Dim the backlight to 10% | after 30 s idle | Settings → Dim screen after |
| Backlight and panel off, CPU to lowest speed, UI stops drawing | after 1 min idle, on battery only | Settings → Screen off after |
| First key after screen-off only wakes the screen | always | `ui/power.cpp` |
| Power profile: Saver (on-demand, capped near 70% speed), Balanced (on-demand to full speed), Performance (full speed) | Balanced | Settings → Battery & power → Power profile |
| Low battery: Saver turns on by itself | 15% | `ui/power.cpp` |
| Clean shutdown | 3% | `ui/power.cpp` |
| Bluetooth off when nothing is connected | after 10 min | Settings → Bluetooth → Turn off when unused |
| Wi-Fi off while the screen is off | off by default (after 10 min when on) | Settings → Wi-Fi off with screen |
| Wi-Fi chip power save between beacons | on | `files/nm-wifi-powersave.conf` |
| The built-in Ethernet chip sleeps while no cable is linked | always | `files/90-zeroos.udev` (see "The Ethernet chip and the USB controller") |
| Main loop sleeps until the next timer or key, instead of waking every 5 ms | always | `platform.cpp` |
| Screen off: keyboard and redraw timers stop; the loop wakes every 0.5 s (to read the motion sensor) or on a key | always | `platform.cpp` |
| Screen off as soon as it's placed face down (1.5 s) | on | Settings → Screen off face down |
| Screen on when picked up and tilted toward you; off again after 8 s with no key; paused for 15 min after 3 such wakes in 5 min (a bag or pocket) | on | Settings → Wake on pickup |
| Small log cap, background jobs off | always | step 1 |

**Time left** in the top bar and in Settings → Battery & power comes from our own average of
the gauge's voltage x current with a 3-minute time constant, divided into the
gauge's remaining charge. The gauge's own estimate is used for the first 30 s
and while charging. Turn it off in Settings → Time left in top bar.

ZeroShell runs as `pi`; `zeroshell.service` runs `/usr/lib/zeroos/power-perms`
as root first, which lets the `video` group change the CPU governor and top
speed and blank the panel.

Measured so far: 1.35 to 1.41 W idle with the screen off and several apps
installed, in the table under "On a unit". Still to measure on the unit: the
draw in each profile with the screen on and dimmed, and on a fresh image; whether the speaker amplifier draws power while silent; how
much Wi-Fi power save and Bluetooth off actually save, and how much the Ethernet chip sleeping saves.

### The Ethernet chip and the USB controller

The built-in Ethernet port is a USB chip (SR9900A, USB id `0fe6:9900`) on the built-in hub. Left
alone it never sleeps, and while anything on the hub is awake the USB controller raises about
8,000 interrupts a second, cable or no cable. That is expected to cost about 100 mA. ZeroOS's own
1.35 to 1.41 W with the screen off was measured with the chip awake.

Since ZeroOS 0.9.14 a udev rule sets the chip's `power/control` to `auto`: it sleeps while no
cable is linked and wakes when one is plugged in. Once everything on the hub sleeps, the hub and
the controller stop too. What still keeps them awake: a cable that is linked, and any USB device
plugged in that can't sleep (some USB Wi-Fi dongles).

With the **Host / Slave switch** on **Slave**, the board cuts power to the USB hub, the USB-A port,
the other USB-C port and Ethernet ([Car](CAR.md#usb-stick-mode)), so the controller sees an empty
root hub: `lsusb` lists no `0fe6:9900`, and `zeroos-measure` reads "not found" for the Ethernet
chip. That is not a fault, and the rule has nothing to act on until the switch is back on **Host**.

`zeroos-measure` shows whether it worked: "USB controller interrupts" should be near 0 a second
with nothing plugged in, and "Built-in Ethernet chip" should read `suspended`. **Sleep and wake
confirmed on a unit** (0.9.14-rc1, switch on Host): with no cable the chip was `suspended` and `eth0`
had no carrier; with a cable in, the chip went active, `eth0` got an address and pings went out.
**Measured on one unit** with a full `zeroos-measure` (0.9.14-rc1, 2026-12-11, 18 minutes after
boot, on battery, screen off for the whole 60 s sample, no cable, `powersave` at 600 MHz, 21
services running): 0 USB controller interrupts a second, the chip `suspended`, and 1.20 W on average
(1.16 to 1.58 W), 2.9% CPU. Earlier builds measured 1.35 to 1.41 W in the same state, but that was
another day, another build and possibly other services, so it is **not a measured saving from the
rule**: the saving above is still an estimate. Still to check: the draw with the chip forced awake
and asleep on the same boot.

## Measured so far

These were measured in the cloud build machine, not on the device.

| What | Result | How |
| --- | --- | --- |
| ZeroShell peak memory, all 10 apps opened in turn | **5.2 MB** resident (x86-64, headless build) | `/proc/<pid>/status` VmHWM during a scripted run of every app |
| ZeroShell binary, arm64 | 1.1 MB (965 KB code), plus 0.5 MB of zeroed memory for the UI pool | `aarch64-linux-gnu-size` |
| One full screen frame | 109 KB (320 x 170, 16-bit) | arithmetic |

On a Cardputer Zero, ZeroShell measured **5.9 MB** resident, 9.0 MB at its
peak and 3.1 MB proportional (PSS) on 0.9.13-rc1, and 5.2, 8.6 and 2.4 MB on
0.9.12 (both 2026-12-06, on the home screen): the same code, plus the shared
C++ runtime and the evdev/fbdev buffers. The System app shows the live number
under Memory → This UI.

## On a unit: measured and estimated

Measured on one Cardputer Zero with `zeroos-measure -s 300` (0.9.13-rc1,
2026-12-06), twice: 7 and 26 minutes after boot, on battery, Wi-Fi
connected, one SSH session open, the device left alone. The screen was off
both times: on battery it turns itself off after a minute untouched, and
both reports show the screen-off CPU setting (`powersave`, 600 MHz). Where
the two runs differ, both numbers are given. It was not a fresh image: Tailscale, Mesh (with
`meshtasticd`), Car, Car v2, Pi-hole and Dock were installed, and their
services were running. A fresh image has not been measured yet, so its
column is still an estimate. Nobody has run the stock M5 image through the
same script yet.

| | Stock M5 image | ZeroOS, fresh image (estimate) | ZeroOS, measured with those apps |
| --- | --- | --- | --- |
| RAM visible to Linux | ~440 MB | ~470 MB (smaller GPU split) | 414.8 MB with `gpu_mem=64` (Dock installed) |
| In use at idle (total - available) | **(measure)** | 90-120 MB | 196.5 and 186.4 MB, with 30.1 and 49.3 MB more in zram |
| Available to apps at idle | **(measure)** | 340-380 MB | 218.3 and 228.4 MB |
| Usable memory with zram full | n/a | about 600-750 MB worth of apps | not measured |
| Boot to UI | **(measure)** | 14-15 s | about 15 s from the kernel starting (0.9.12: about 22 s), see "Boot" |
| Services running | **(measure)** | ~15 | 24 and 23 |
| Idle CPU (Wi-Fi up) | **(measure)** | under 3% with the screen on | 5.9% and 6.6% of the four cores with the screen off, at 600 MHz |
| Idle power, screen on | **(measure)** | 0.7-1.0 W, about 6-9 h on the 1750 mAh cell | not measured |
| Idle power, screen off | **(measure)** | 0.4-0.6 W, 11-16 h | 1.35 and 1.41 W on average (1.30 to 1.84 W), about 4.6 to 4.8 h |

What the measured column shows:

- With the screen off this unit draws two to three times the estimate, and
  about a quarter of one core is busy with nobody using it. That is the
  first thing to track down: `zeroos-measure` now lists the busiest
  processes during the sample, and says whether the screen was on.
- It isn't Car v2's **Directions**. Its listener loads a speech model at the
  first loud sound (114.8 MB resident two minutes after boot, when 297.8 MB
  was in use) and lets it go after five minutes of quiet. It was loaded for
  part of the first sample and gone before the second, and the second drew
  no less.
- zram held 26.6 MB of data in 10.3 MB of RAM (3.96x), then 43.7 MB in
  15.9 MB (3.54x); nothing had been written back to the card.
- `bluetooth.service`, PipeWire and WirePlumber were running, with Car and
  Car v2 installed. Whether they stay down on a fresh image
  ("Started when needed") is still to check.

The zram figure works like this: 768 MB of swap space at a 2.5-3x
compression ratio takes about 260-300 MB of real RAM when completely full.
Idle pages also spill to the SD file, so in practice the device behaves like a
machine with roughly 0.9-1.1 GB of memory for anything that isn't all busy at
once. Heavy apps that keep everything busy (a browser on a big page) still
only have the real 512 MB.

## Boot

ZeroShell can't draw until the LCD driver has loaded. Left to udev, that was
about 15 s into the boot: the driver sits behind the I2C IO expander (which
drives the backlight) and waited its turn behind every other device. ZeroOS
now loads that chain first (`/etc/modules-load.d/zeroos-lcd.conf`: I2C bus, IO
expander, backlight, SPI bus, M5's panel driver), so the screen should be up
within a few seconds of Linux starting. Measured on a Cardputer Zero (0.9.12
and 0.9.13-rc1, 2026-12-06): the IO expander is up 8.5 s and 9.4 s after the
kernel starts, which is 4.3 s into userspace both times, so the LCD is no
longer what the home screen waits for.

What it waited for on the 0.9.12 boot (4.25 s kernel, 18.5 s userspace, 22.7 s in
all, with Tailscale, Mesh, Car and Pi-hole installed):

| | Seconds into userspace |
| --- | --- |
| Basic system up (`basic.target`) | 8.9 |
| NetworkManager started, took 5.8 s | 9.9 to 15.7 |
| The UI user's session (`user@1000.service`), 1.4 s | 15.9 to 17.3 |
| ZeroShell started | 17.3 |

ZeroShell needs neither to draw the home screen, so `zeroshell.service` no
longer orders itself after them. It still asks for the user's session, and
waits only for `/run/user/1000` (there at 10.1 s on that boot).

Measured on the same unit with the same apps, on 0.9.13-rc1 (5.08 s kernel,
20.8 s userspace, 25.8 s in all): ZeroShell started 9.7 s into userspace
where it had started at 17.3 s, so 7.6 s sooner. Counted from the kernel
starting, that is about 15 s where it was about 22 s (the kernel took 0.8 s
longer on that boot).

| | Seconds into userspace |
| --- | --- |
| Basic system up (`basic.target`) | 8.4 |
| `systemd-logind`, 1.1 s | 8.5 to 9.6 |
| `/run/user/1000` (`user-runtime-dir@1000.service`), 0.1 s | 9.6 to 9.7 |
| ZeroShell started, and took 0.5 s to start | 9.7 |

Until NetworkManager and the user's session are up:

- The status bar asks NetworkManager every 2 s until it answers (for a
  minute at most), so Wi-Fi shows as off for the first few seconds.
- PipeWire isn't started and a volume change isn't applied until the user's
  systemd is there; the change is kept and applied then.
- Terminal and Dock wait for the session themselves
  (`zeroos-terminal.service`, `zeroos-dock.service`).

Next on that list, not done: NetworkManager (6.6 s on 0.9.13-rc1),
`tailscaled` (4.6 s) and Pi-hole's setup (2.3 s) share the CPU with
everything else at boot, and the 8.4 s before `basic.target` is now most of
the wait.

One line to time a boot (run it after a restart, before and after an update):

```sh
systemd-analyze; systemd-analyze critical-chain zeroshell.service | head -12; dmesg | grep -iE 'st7789|m5ioe|backlight|fb[0-9]+:' | head -8
```

`zeroos-measure` prints the same, with memory, zram, CPU and battery draw.

## Measuring on the unit

On the beta channel, ZeroShell also logs every moment the screen didn't answer for 50 ms or more,
with the app that was open, and `zeroos-report` lists the worst of them
([Reporting from a beta](UPDATE.md#reporting-from-a-beta)).

ZeroOS ships `zeroos-measure`. It also runs on M5's stock image (copy
`image/stage-zeroos/files/zeroos-measure` across), so we can compare them.

```sh
zeroos-measure            # full report: boot, memory, zram, processes, CPU, 60 s idle power, busiest processes
zeroos-measure -s 300     # sample idle power for 5 minutes (better runtime estimate)
zeroos-measure --quick    # skip the CPU and power samples
```

It prints Markdown and saves it to `~/zeroos-measure-<host>-<date>.md`.

For a fair comparison:

1. Flash the image, boot, connect Wi-Fi, then reboot.
2. Wait 3 minutes after the UI appears, so first-boot jobs have finished.
3. Unplug USB power, Wi-Fi connected, nothing playing.
4. Run `zeroos-measure -s 300` over ssh and leave the device alone. On
   battery the screen turns off after a minute, so this is the screen-off
   number; the report says which it was.
5. For the screen-on number, set Settings > Display > Screen off after to
   Never first, run it again, and put the setting back.
6. Do the same on the stock image, then paste both reports into an issue or
   below.

The System app (Memory page) shows the live view of the same numbers: RAM
used and available, file cache, zram (data stored, RAM it takes, ratio), SD
swap, ZeroShell's own memory, and the five biggest processes. In the
simulator these are marked "simulated".

## Things to try once we have numbers

- `RamMultiplier` 1.5 vs 2, and lz4 vs zstd (speed vs ratio).
- CPU governor `schedutil` vs `ondemand`, and a lower max clock on battery.
- Without the initramfs (`auto_initramfs=0`): the firmware wouldn't read and
  unpack it, likely 1-2 s. Needs a check that the root filesystem and the LCD
  still come up.
- If the LCD is still late after loading it early: put the same modules and
  the panel's settings file in the initramfs.
- The camera's drivers load on every boot (`dtoverlay=imx219`), also on
  devices without the Camera app. Loading them only when it is installed
  would save a few MB and some boot time.
- NetworkManager and wpa_supplicant while Wi-Fi is off, and the status
  thread's `nmcli` every 30 s: reading the signal from `/proc/net/wireless`
  would make that zero.
- Splitting ZeroShell's hardware work into the `zerod` service (Phase 1), so
  apps outside the shell can share it.
