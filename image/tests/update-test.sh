#!/usr/bin/env bash
# Tests for the update path, with no device: builds a real package from the
# payload, then drives zeroos-update against a folder standing in for the
# update server. dpkg -i and systemctl are stand-ins (stubs on PATH), so
# nothing on this machine is installed or restarted.
#   image/tests/update-test.sh
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
ARCH=$(dpkg --print-architecture)
fails=0
ok() { echo "ok   $1"; }
bad() { echo "FAIL $1"; fails=$((fails + 1)); }
expect() {   # expect <name> <key> <value>: a line of the status file
    if grep -qx "$2=$3" "$T/run/update.status"; then ok "$1"; else bad "$1 (wanted $2=$3)"; sed 's/^/     /' "$T/run/update.status"; fi
}

# --- the package ---------------------------------------------------------
printf '#!/bin/sh\necho fake zeroshell\n' > "$T/zeroshell"
chmod +x "$T/zeroshell"
build() { ZEROOS_ARCH=$ARCH "$ROOT/image/stage-zeroos/package.sh" "$T/zeroshell" "$T/server-$1" "$1" >/dev/null; }
build 1.0.0; build 1.1.0
DEB=$T/server-1.1.0/zeroos_1.1.0_$ARCH.deb
[ "$(dpkg-deb -f "$DEB" Package)" = zeroos ] && ok "package is called zeroos" || bad "package name"
dpkg-deb -x "$DEB" "$T/x"
for f in usr/bin/zeroshell usr/bin/zeroos-update etc/systemd/system/zeroshell.service \
         etc/systemd/system/zeroos-update.service etc/zeroos/update.conf etc/zeroos-release \
         usr/share/zeroos/overrides/etc/default/earlyoom usr/bin/zeroos-apps \
         etc/systemd/system/zeroos-apps@.service etc/zeroos/apps.sources usr/bin/zeroos-report; do
    [ -e "$T/x/$f" ] && ok "package has /$f" || bad "package is missing /$f"
done
# Files other Debian packages own must not be in ours (dpkg would refuse).
for f in etc/default/gpsd etc/default/earlyoom; do
    [ ! -e "$T/x/$f" ] && ok "package leaves /$f to its owner" || bad "package ships /$f"
done
grep -q '^ZeroOS 1.1.0 ' "$T/x/etc/zeroos-release" && ok "release file names the version" || bad "release file"
# Every file in files/ is in the payload, or in an installable app (image/apps).
missing=$(cd "$ROOT/image/stage-zeroos/files" && find . -type f ! -name 'initramfs-*' | while read -r f; do
    grep -q "$(basename "$f")" "$ROOT/image/stage-zeroos/payload.sh" "$ROOT"/image/apps/*.pkg || echo "$f"; done)
[ -z "$missing" ] && ok "every file in files/ is in the payload or an app" || bad "not in payload.sh or an app: $missing"
# Installable apps depend on the app ABI this package provides.
abi=$(sed -n 's/^#define ZS_APP_ABI \([0-9]*\).*/\1/p' "$ROOT/shell/src/ui/app.h")
dpkg-deb -f "$DEB" Provides | grep -qx "zeroos-app-abi-$abi" && ok "package provides zeroos-app-abi-$abi" || bad "Provides"
grep -qx /etc/zeroos/apps.sources <(dpkg-deb --ctrl-tarfile "$DEB" | tar -xO ./conffiles) &&
    ok "apps.sources is kept when edited" || bad "apps.sources is not a conffile"

# --- postinst: /etc/default overrides, kept when edited ------------------
R=$T/root
mkdir -p "$R/usr/share/zeroos" "$R/etc/default" "$T/ctl"
cp -r "$T/x/usr/share/zeroos/overrides" "$R/usr/share/zeroos/"
dpkg-deb -e "$DEB" "$T/ctl"
postinst() { ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst"; }
# A second override (gpsd's moved to the GPS app), to test one file left alone.
echo "ours" > "$R/usr/share/zeroos/overrides/etc/default/zz-test"
echo "theirs" > "$R/etc/default/earlyoom"
postinst > "$T/pi.out"
cmp -s "$R/etc/default/earlyoom" "$R/usr/share/zeroos/overrides/etc/default/earlyoom" && ok "postinst: first run installs ours" || bad "postinst: first run"
grep -qx theirs "$R/etc/default/earlyoom.zeroos-old" && ok "postinst: first run backs up the old one" || bad "postinst: no backup"
[ -f "$R/etc/default/zz-test" ] && ok "postinst: missing file installed" || bad "postinst: missing file"
postinst > "$T/pi.out"
grep -qx "changed:" "$T/pi.out" && ok "postinst: unchanged run changes nothing" || bad "postinst: unchanged run: $(cat "$T/pi.out")"
echo "# mine" >> "$R/etc/default/earlyoom"
echo "# new" >> "$R/usr/share/zeroos/overrides/etc/default/earlyoom"
echo "# new" >> "$R/usr/share/zeroos/overrides/etc/default/zz-test"
postinst > "$T/pi.out"
tail -1 "$R/etc/default/earlyoom" | grep -qx "# mine" && ok "postinst: edited file kept" || bad "postinst: edited file overwritten"
tail -1 "$R/etc/default/earlyoom.zeroos-new" | grep -qx "# new" && ok "postinst: new version alongside" || bad "postinst: no .zeroos-new"
tail -1 "$R/etc/default/zz-test" | grep -qx "# new" && ok "postinst: unedited file updated" || bad "postinst: unedited file not updated"
# The kernel command line of a device from an older image (this one from a
# Cardputer, where Plymouth ran from the initramfs and drew over ZeroShell):
# Plymouth is switched off and kernel errors kept off the console, once.
mkdir -p "$R/boot/firmware"
echo "console=tty1 root=PARTUUID=fd385792-02 rootfstype=ext4 fsck.repair=yes rootwait cfg80211.ieee80211_regdom=US initcall_blacklist=simplefb_driver_init quiet" > "$R/boot/firmware/cmdline.txt"
postinst > "$T/pi.out"
[ "$(wc -l < "$R/boot/firmware/cmdline.txt")" = 1 ] && grep -q ' plymouth\.enable=0' "$R/boot/firmware/cmdline.txt" &&
    grep -q ' loglevel=3' "$R/boot/firmware/cmdline.txt" && grep -q '^changed:.*cmdline.txt' "$T/pi.out" &&
    ok "postinst: Plymouth off and kernel errors off the console, on one line" || bad "postinst: cmdline: $(cat "$R/boot/firmware/cmdline.txt")"
postinst > "$T/pi.out"
[ "$(grep -o 'plymouth.enable=' "$R/boot/firmware/cmdline.txt" | wc -l)" = 1 ] && grep -qx "changed:" "$T/pi.out" &&
    ok "postinst: the command line is edited once" || bad "postinst: cmdline again: $(cat "$T/pi.out")"
rm -rf "$R/boot"
# Terminal, Files and Dock became apps: an update brings them back (once);
# a new install (the image) preinstalls them instead.
A=$R/var/lib/zeroos/apps
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure > /dev/null
[ ! -e "$A/restore" ] && [ -e "$A/.restored-builtins" ] && ok "postinst, new install: nothing to restore" || bad "postinst, new install: restore list"
rm -f "$A/.restored-builtins"
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.1.0 > /dev/null
grep -qx "terminal files dock" "$A/restore" 2>/dev/null && ok "postinst, update: lists the former built-in apps" || bad "postinst, update: no restore list"
rm -f "$A/restore"
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.2.0 > /dev/null
[ ! -e "$A/restore" ] && ok "postinst, next update: not again" || bad "postinst, next update: listed them again"
# The apps' own repository goes first in the sources, once.
S=$R/etc/zeroos/apps.sources
mkdir -p "$R/etc/zeroos"
printf '# mine\nhartj77-blip/CardPuter-OS.4ME-U\nsomeone/apps\n' > "$S"
rm -f "$A/.apps-repo-added" "$A/.m5-store-added"
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.3.4 > /dev/null
[ "$(grep -v '^#' "$S" | tr '\n' ' ')" = "hartj77-blip/CardPuter-Apps.4ME-U hartj77-blip/CardPuter-OS.4ME-U someone/apps m5stack " ] &&
    ok "postinst: an edited sources list gets the apps repository first, M5Stack's store last" || { bad "postinst: sources not added"; cat "$S"; }
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.3.5 > /dev/null
[ "$(grep -c 'CardPuter-Apps' "$S")" = 1 ] && ok "postinst: not added twice" || bad "postinst: apps repository added twice"
echo "someone/apps" > "$S"
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.3.5 > /dev/null
! grep -q 'CardPuter-Apps' "$S" && ok "postinst: taking the apps repository out sticks" || bad "postinst: apps repository came back"
! grep -q m5stack "$S" && ok "postinst: taking M5Stack's store out sticks" || bad "postinst: M5Stack's store came back"
rm -f "$A/.m5-store-added"
printf 'someone/apps\nhttps://cardputerzero.github.io/generated/registry.json\n' > "$S"
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.4.1 > /dev/null
! grep -qx m5stack "$S" && ok "postinst: M5Stack's store by its address is not added again" || bad "postinst: M5Stack's store twice"
grep -v '^#' "$T/x/etc/zeroos/apps.sources" | head -1 | grep -qx 'hartj77-blip/CardPuter-Apps.4ME-U' &&
    ok "a new install reads the apps repository first" || bad "apps.sources: the apps repository is not first"
# PipeWire starts through its sockets, not at boot (docs/PERFORMANCE.md), once.
U=$R/etc/systemd/user
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.9.0 > /dev/null
[ ! -e "$R/var/lib/zeroos/.audio-on-demand" ] && [ ! -e "$U/sockets.target.wants" ] &&
    ok "postinst: without PipeWire, its start list is left alone" || bad "postinst: touched PipeWire's units without PipeWire"
mkdir -p "$R/usr/lib/systemd/user" "$U/default.target.wants" "$U/pipewire.service.wants"
for u in pipewire.socket pipewire.service pipewire-pulse.socket pipewire-pulse.service wireplumber.service; do
    touch "$R/usr/lib/systemd/user/$u"
done
ln -s /usr/lib/systemd/user/pipewire.service "$U/default.target.wants/pipewire.service"
ln -s /usr/lib/systemd/user/pipewire-pulse.service "$U/default.target.wants/pipewire-pulse.service"
ln -s /usr/lib/systemd/user/wireplumber.service "$U/pipewire.service.wants/wireplumber.service"
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.9.0 > /dev/null
[ ! -e "$U/default.target.wants/pipewire.service" ] && [ ! -L "$U/default.target.wants/pipewire.service" ] &&
    [ ! -L "$U/default.target.wants/pipewire-pulse.service" ] &&
    ok "postinst: PipeWire's services are off the session's start list" || bad "postinst: PipeWire still starts at boot"
[ "$(readlink "$U/sockets.target.wants/pipewire.socket")" = /usr/lib/systemd/user/pipewire.socket ] &&
    [ "$(readlink "$U/sockets.target.wants/pipewire-pulse.socket")" = /usr/lib/systemd/user/pipewire-pulse.socket ] &&
    ok "postinst: PipeWire's sockets are on it" || bad "postinst: PipeWire's sockets are not enabled"
[ -L "$U/pipewire.service.wants/wireplumber.service" ] &&
    ok "postinst: WirePlumber still starts with PipeWire" || bad "postinst: WirePlumber no longer follows PipeWire"
ln -s /usr/lib/systemd/user/pipewire.service "$U/default.target.wants/pipewire.service"
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.9.1 > /dev/null
[ -L "$U/default.target.wants/pipewire.service" ] &&
    ok "postinst: PipeWire put back on the list by hand stays" || bad "postinst: took PipeWire off the list again"
# bluetoothd starts when Bluetooth is used, not at boot or over D-Bus
# (docs/PERFORMANCE.md), once.
Y=$R/etc/systemd/system
rm -f "$R/var/lib/zeroos/.bluetooth-on-demand"
mkdir -p "$Y/bluetooth.target.wants"
ln -s /usr/lib/systemd/system/bluetooth.service "$Y/bluetooth.target.wants/bluetooth.service"
ln -s /usr/lib/systemd/system/bluetooth.service "$Y/dbus-org.bluez.service"
ln -s /usr/lib/systemd/system/other.service "$Y/bluetooth.target.wants/other.service"
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.9.13 > /dev/null
[ ! -L "$Y/bluetooth.target.wants/bluetooth.service" ] && [ ! -L "$Y/dbus-org.bluez.service" ] &&
    ok "postinst: bluetoothd no longer starts at boot or over D-Bus" || bad "postinst: bluetooth.service still enabled"
[ -L "$Y/bluetooth.target.wants/other.service" ] &&
    ok "postinst: other Bluetooth units are left alone" || bad "postinst: removed a unit that isn't bluetoothd"
ln -s /usr/lib/systemd/system/bluetooth.service "$Y/dbus-org.bluez.service"
ZEROOS_POSTINST_ROOT=$R sh "$T/ctl/postinst" configure 0.9.14 > /dev/null
[ -L "$Y/dbus-org.bluez.service" ] &&
    ok "postinst: bluetoothd enabled again by hand stays" || bad "postinst: disabled bluetoothd again"

# --- the Terminal's console goes on the LCD ---------------------------------
# Whichever framebuffer the LCD is (fb1 with a monitor at boot), and with or
# without con2fbmap on the card.
C=$ROOT/image/stage-zeroos/files/remote/console-on-lcd
FB=$T/fbroot
mkdir -p "$FB/dev" "$FB/sys/class/graphics/fb0/device/of_node" "$FB/sys/class/graphics/fb1/device/of_node" "$T/fbbin"
printf 'brcm,bcm2835-hdmi\0' > "$FB/sys/class/graphics/fb0/device/of_node/compatible"
printf 'sitronix,st7789v\0panel-mipi-dbi-spi\0' > "$FB/sys/class/graphics/fb1/device/of_node/compatible"
printf '#!/bin/sh\necho "$*" >> "%s/con2fb.log"\n' "$T" > "$T/fbbin/con2fbmap"
chmod +x "$T/fbbin/con2fbmap"
ln -s fb1 "$FB/dev/fb_lcd"
PATH="$T/fbbin:$PATH" ZEROOS_FB_ROOT=$FB sh "$C" 3
grep -qx "3 1" "$T/con2fb.log" && ok "console-on-lcd: follows /dev/fb_lcd" || bad "console-on-lcd: $(cat "$T/con2fb.log" 2>&1)"
rm -f "$FB/dev/fb_lcd" "$T/con2fb.log"
PATH="$T/fbbin:$PATH" ZEROOS_FB_ROOT=$FB sh "$C" 3 x 1
[ "$(tr '\n' ',' < "$T/con2fb.log")" = "3 1,1 1," ] && ok "console-on-lcd: finds the panel with no /dev/fb_lcd" || bad "console-on-lcd, no link: $(cat "$T/con2fb.log" 2>&1)"
mkdir -p "$FB/sys/class/vtconsole/vtcon0" "$FB/sys/class/vtconsole/vtcon1"
echo "(S) dummy device" > "$FB/sys/class/vtconsole/vtcon0/name"; echo 1 > "$FB/sys/class/vtconsole/vtcon0/bind"
echo "(M) frame buffer device" > "$FB/sys/class/vtconsole/vtcon1/name"; echo 0 > "$FB/sys/class/vtconsole/vtcon1/bind"
PATH="$T/fbbin:$PATH" ZEROOS_FB_ROOT=$FB sh "$C" 3
[ "$(cat "$FB/sys/class/vtconsole/vtcon1/bind")" = 1 ] && [ "$(cat "$FB/sys/class/vtconsole/vtcon0/bind")" = 1 ] &&
    ok "console-on-lcd: binds the framebuffer console" || bad "console-on-lcd: framebuffer console not bound"
rm -rf "$FB/sys/class/graphics/fb1" "$FB/sys/class/vtconsole" "$T/con2fb.log"
PATH="$T/fbbin:$PATH" ZEROOS_FB_ROOT=$FB sh "$C" 3 2>/dev/null
[ $? = 0 ] && [ ! -e "$T/con2fb.log" ] && ok "console-on-lcd: no LCD found is not an error" || bad "console-on-lcd: no LCD"
# m5-fb0-link: M5Stack's apps draw on /dev/fb0.
L=$ROOT/image/stage-zeroos/files/apps/m5-fb0-link
LR=$T/fb0root
mkdir -p "$LR/dev"; touch "$LR/dev/fb1"; ln -s fb1 "$LR/dev/fb_lcd"
ZEROOS_FB_ROOT=$LR sh "$L"
[ "$(readlink "$LR/dev/fb0")" = fb1 ] && ok "m5-fb0-link: no fb0, the LCD is fb1: fb0 is the LCD" || bad "m5-fb0-link: no link to the LCD"
rm "$LR/dev/fb0"; touch "$LR/dev/fb0"
ZEROOS_FB_ROOT=$LR sh "$L"
[ -f "$LR/dev/fb0" ] && [ ! -L "$LR/dev/fb0" ] && ok "m5-fb0-link: a real fb0 (HDMI) is left alone" || bad "m5-fb0-link: replaced a real fb0"
rm "$LR/dev/fb0"; ln -s fb1 "$LR/dev/fb0"; rm "$LR/dev/fb_lcd" "$LR/dev/fb1"
ZEROOS_FB_ROOT=$LR sh "$L"
[ ! -e "$LR/dev/fb0" ] && [ ! -L "$LR/dev/fb0" ] && ok "m5-fb0-link: the link goes with the LCD" || bad "m5-fb0-link: link left behind"
touch "$LR/dev/fb0"; ln -s fb0 "$LR/dev/fb_lcd"
ZEROOS_FB_ROOT=$LR sh "$L"
[ -f "$LR/dev/fb0" ] && [ ! -L "$LR/dev/fb0" ] && ok "m5-fb0-link: the LCD already fb0: nothing to do" || bad "m5-fb0-link: touched fb0 when the LCD is fb0"
grep -qx 'DPKG::Lock::Timeout "900";' "$T/x/etc/apt/apt.conf.d/90zeroos-lock-wait" &&
    ok "apt waits for another install's lock" || bad "apt lock wait not packaged"
[ -x "$T/x/usr/lib/zeroos/m5-fb0-link" ] && grep -q 'RUN+="/usr/lib/zeroos/m5-fb0-link"' "$T/x/etc/udev/rules.d/90-zeroos.rules" &&
    ok "m5-fb0-link: in the package and run by udev" || bad "m5-fb0-link: not packaged or not run"
grep -q '^ExecStartPre=-+/usr/lib/zeroos/console-on-lcd 3$' "$ROOT/image/stage-zeroos/files/remote/zeroos-terminal.service" &&
    [ -x "$T/x/usr/lib/zeroos/console-on-lcd" ] &&
    ok "console-on-lcd: in the package and run before the Terminal" || bad "console-on-lcd: not packaged or not run"
# gpu_mem follows Dock; the decoder is hidden while gpu_mem is too small.
G=$T/x/usr/lib/zeroos/gpu-mem
[ -x "$G" ] && grep -q 'gpu-mem sync' "$T/x/etc/apt/apt.conf.d/90zeroos-gpu-mem" &&
    grep -q 'PROGRAM="/usr/lib/zeroos/gpu-mem check", RESULT=="low"' "$T/x/etc/udev/rules.d/90-zeroos.rules" &&
    ok "gpu-mem: in the package, run by apt and udev" || bad "gpu-mem: not packaged or not run"
GC=$T/gpu-config.txt
printf 'x=1\ngpu_mem=32\n' > "$GC"
ZEROOS_CONFIG_TXT=$GC ZEROOS_DOCK_INSTALLED=1 sh "$G" sync >/dev/null
grep -qx 'gpu_mem=64' "$GC" && ok "gpu-mem: 64 with Dock" || bad "gpu-mem: not raised with Dock"
ZEROOS_CONFIG_TXT=$GC ZEROOS_DOCK_INSTALLED=0 sh "$G" sync >/dev/null
grep -qx 'gpu_mem=32' "$GC" && ok "gpu-mem: back to 32 without Dock" || bad "gpu-mem: not lowered without Dock"
printf 'gpu_mem=128\n' > "$GC"
ZEROOS_CONFIG_TXT=$GC ZEROOS_DOCK_INSTALLED=0 sh "$G" sync >/dev/null
grep -qx 'gpu_mem=128' "$GC" && ok "gpu-mem: a value set by hand is kept" || bad "gpu-mem: changed a value set by hand"

# zeroos-report: the full report prints; --short is one line and an issue
# link short enough for System > Report's QR code (version 9: 180 bytes).
R=$T/x/usr/bin/zeroos-report
echo "ZeroOS 0.9.13-rc2 (test)" > "$T/report-release"
printf 'CHANNEL=beta\n' > "$T/report.conf"
out=$(ZEROOS_RELEASE=$T/report-release ZEROOS_UPDATE_CONF=$T/report.conf "$R" 2>/dev/null)
grep -q '^Version        0.9.13-rc2 (beta channel)$' <<< "$out" && grep -q '^Memory ' <<< "$out" &&
    ok "zeroos-report: full report" || bad "zeroos-report: $out"
short=$(ZEROOS_RELEASE=$T/report-release ZEROOS_UPDATE_CONF=$T/report.conf "$R" --short 2>/dev/null)
line=$(sed -n 1p <<< "$short"); url=$(sed -n 2p <<< "$short")
[[ $line == "ZeroOS 0.9.13-rc2 (beta), up "* ]] && [[ $url == https://github.com/*/issues/new\?title=Beta+0.9.13-rc2+* ]] &&
    ok "zeroos-report --short: line and link" || bad "zeroos-report --short: $short"
[ "${#url}" -le 180 ] && ok "zeroos-report --short: link fits the QR code (${#url} bytes)" || bad "link is ${#url} bytes"
[[ $url =~ ^[A-Za-z0-9:/?=._~%+-]+$ ]] && ok "zeroos-report --short: link is URL-safe" || bad "link: $url"
# Slow moments (the beta readout's log) and the home screen's memory.
mkdir -p "$T/rstate" "$T/cg"
old=$(date -d '-3 days' '+%Y-%m-%d %H:%M:%S'); now=$(date '+%Y-%m-%d %H:%M:%S')
printf '%s settings 999\n%s home 120\n%s files 340\n%s home 75\n' "$old" "$now" "$now" "$now" > "$T/rstate/slow-frames.log"
echo $((50 * 1048576)) > "$T/cg/memory.current"; echo $((2 * 1048576)) > "$T/cg/memory.swap.current"
echo $((64 * 1048576)) > "$T/cg/memory.low"
rep() { ZEROOS_STATE=$T/rstate ZEROOS_CGROUP=$T/cg ZEROOS_RELEASE=$T/report-release ZEROOS_UPDATE_CONF=$T/report.conf "$R" "$@" 2>/dev/null; }
out=$(rep)
grep -q '^Slow moments this boot: 3,' <<< "$out" && ok "zeroos-report: slow moments since boot only" || bad "slow moments: $out"
grep -A1 '  Worst:' <<< "$out" | grep -q '340 ms  files' && ok "zeroos-report: the worst first, with its app" || bad "worst: $out"
grep -qE '^ +2 +120  home$' <<< "$out" && ok "zeroos-report: counted by app" || bad "by app: $out"
grep -q '^Home screen    50 MB in RAM, 2 MB swapped; 64 MB kept in RAM$' <<< "$out" && ok "zeroos-report: home screen memory" || bad "home screen memory: $out"
short=$(rep --short)
[[ $(sed -n 1p <<< "$short") == *", slow 3" ]] && ok "zeroos-report --short: slow count" || bad "short slow: $short"
out=$(ZEROOS_CGROUP=$T/nowhere ZEROOS_STATE=$T/rstate "$R" 2>/dev/null)
grep -q 'memory controller is off' <<< "$out" &&
    ok "zeroos-report: says when the memory controller is off" || bad "no memory controller: not said"
grep -qx 'MemoryLow=64M' "$T/x/etc/systemd/system/zeroshell.service" &&
    grep -qx 'MemoryLow=64M' "$T/x/etc/systemd/system/system.slice.d/90-zeroos-ui.conf" &&
    ok "the home screen is kept in RAM (MemoryLow, and its share in system.slice)" || bad "MemoryLow not packaged"

# --- the updater ---------------------------------------------------------
mkdir -p "$T/bin" "$T/run" "$T/state"
# dpkg: "install" = note the version (or fail for the version in
# $T/bad-install); --configure -a does nothing; the rest is the real dpkg.
cat > "$T/bin/dpkg" <<STUB
#!/bin/sh
case " \$* " in *" --configure "*) [ -e "$T/bad-configure" ] && exit 1; exit 0 ;; esac
case " \$* " in *" -i "*)
    for deb; do :; done
    v=\$(dpkg-deb -f "\$deb" Version)
    grep -qsx "\$v" "$T/bad-install" && exit 1
    echo "ZeroOS \$v (test)" > "$T/release"
    echo "\$v" >> "$T/installed.log"
    exit 0 ;;
esac
exec /usr/bin/dpkg "\$@"
STUB
# systemctl: ZeroShell stays up unless the version in $T/broken is installed.
cat > "$T/bin/systemctl" <<STUB
#!/bin/sh
case "\$*" in
    *is-enabled*|*restart*) exit 0 ;;
    *MainPID*) if grep -qsx "\$(awk '{print \$2}' "$T/release")" "$T/broken"; then date +%N; else echo 4242; fi ;;
    *is-active*) ! grep -qsx "\$(awk '{print \$2}' "$T/release")" "$T/broken" ;;
esac
STUB
cat > "$T/bin/id" <<'STUB'
#!/bin/sh
[ "$1" = -u ] && { echo 0; exit 0; }
exec /usr/bin/id "$@"
STUB
chmod +x "$T/bin"/*
update() {
    PATH="$T/bin:$PATH" ZEROOS_UPDATE_CONF=$T/update.conf ZEROOS_UPDATE_STATE=$T/state ZEROOS_UPDATE_RUN=$T/run \
        ZEROOS_RELEASE=$T/release ZEROOS_UPDATE_SETTLE=0 \
        "$ROOT/image/stage-zeroos/files/update/zeroos-update" "$@" 2>>"$T/log"
}
serve() { echo "UPDATE_URL=file://$T/server-$1" > "$T/update.conf"; }
echo "ZeroOS 1.0.0 (test)" > "$T/release"
cp "$T/server-1.0.0/zeroos_1.0.0_$ARCH.deb" "$T/state/current.deb"

serve 1.0.0; update check
expect "same version: up to date" state up-to-date

serve 1.1.0; update check
expect "newer version: available" state available
expect "newer version: named" latest 1.1.0

echo "UPDATE_URL=file://$T/nowhere" > "$T/update.conf"; update check || true
expect "no server: offline" state offline

# Plain http only to your own network (the manifest's checksum proves nothing
# about who sent it).
echo "UPDATE_URL=http://updates.example.com" > "$T/update.conf"; update check || true
expect "http to the internet: refused" state failed
echo "UPDATE_URL=http://192.168.1.20:8000" > "$T/update.conf"; update check || true
expect "http on the LAN: allowed" state offline
for u in http://10.example.com http://192.168.1.1.example.net http://172.32.0.1 http://100.128.0.1 http://10.0.0.256; do
    echo "UPDATE_URL=$u" > "$T/update.conf"; update check || true
    expect "http to $u (not your network): refused" state failed
done
for u in http://10.0.0.5 http://172.20.1.1/x http://100.100.100.100 http://user@127.0.0.1:8080 http://box.local; do
    echo "UPDATE_URL=$u" > "$T/update.conf"; update check || true
    expect "http to $u: allowed" state offline
done
printf 'UPDATE_URL=http://updates.example.com\nALLOW_HTTP=1\n' > "$T/update.conf"; update check || true
expect "http with ALLOW_HTTP=1: allowed" state offline

# The beta channel: the stable address means the beta release instead; an
# address of your own is kept. "channel" sets it in update.conf.
build 1.1.0-rc1
beta() { ZEROOS_UPDATE_STABLE_URL=file://$T/server-1.0.0 ZEROOS_UPDATE_BETA_URL=file://$T/server-1.1.0-rc1 update "$@"; }
printf 'CHANNEL=stable\nUPDATE_URL=file://%s/server-1.0.0\n' "$T" > "$T/update.conf"
beta check || true
expect "stable channel: final versions only" state up-to-date
[ "$(beta channel)" = stable ] && ok "channel: says stable" || bad "channel: $(beta channel)"
beta channel beta >/dev/null
grep -qx 'CHANNEL=beta' "$T/update.conf" && grep -q '^UPDATE_URL=' "$T/update.conf" &&
    ok "channel beta: set in update.conf, address kept" || bad "channel beta: $(cat "$T/update.conf")"
[ "$(beta channel)" = beta ] && ok "channel: says beta" || bad "channel: $(beta channel)"
beta check
expect "beta channel: test version on offer" latest 1.1.0-rc1
beta channel nonsense >/dev/null 2>&1 && bad "channel: took a bad name" || ok "channel: refuses a bad name"
printf 'CHANNEL=beta\nUPDATE_URL=file://%s/server-1.0.0\n' "$T" > "$T/update.conf"
ZEROOS_UPDATE_BETA_URL=file://$T/server-1.1.0-rc1 update check || true
expect "beta channel, own address: kept" state up-to-date
beta channel stable >/dev/null
grep -qx 'CHANNEL=stable' "$T/update.conf" && ok "channel stable: set back" || bad "channel stable: $(cat "$T/update.conf")"
grep -c '^CHANNEL=' "$T/update.conf" | grep -qx 1 && ok "channel: one line only" || bad "channel: $(cat "$T/update.conf")"
# A device on a test version still takes the final one (dpkg alone would
# sort 1.1.0-rc1 after 1.1.0).
echo "ZeroOS 1.1.0-rc1 (test)" > "$T/release"
serve 1.1.0; update check
expect "on a test version: the final one is newer" state available
serve 1.1.0-rc1; update check || true
expect "on a test version: same version, up to date" state up-to-date
echo "ZeroOS 1.0.0 (test)" > "$T/release"

# Signatures (zeroos-verify): once a key for updates is shipped, the manifest
# must be signed with it.
K=$T/keys
mkdir -p "$K"
openssl genpkey -algorithm ed25519 -out "$T/release-key.pem" 2>/dev/null
openssl pkey -in "$T/release-key.pem" -pubout -out "$K/zeroos-release.pem" 2>/dev/null
openssl genpkey -algorithm ed25519 -out "$T/other-key.pem" 2>/dev/null
echo "update zeroos-release" > "$K/signers"
signed() { ZEROOS_VERIFY=$ROOT/image/stage-zeroos/files/keys/zeroos-verify ZEROOS_KEYS_DIRS=$K update "$@"; }
sign() {   # sign <key> <dir>
    openssl pkeyutl -sign -inkey "$1" -rawin -in "$2/zeroos-update.manifest" -out "$2/zeroos-update.manifest.sig"
}
serve 1.1.0
rm -f "$T/server-1.1.0/zeroos-update.manifest.sig"
signed check || true
expect "key shipped, manifest unsigned: refused" state failed
grep -q "isn't signed" "$T/run/update.status" && ok "unsigned: says why" || bad "unsigned: $(cat "$T/run/update.status")"
sign "$T/other-key.pem" "$T/server-1.1.0"
signed check || true
expect "signed with another key: refused" state failed
sign "$T/release-key.pem" "$T/server-1.1.0"
signed check
expect "signed with the update key: available" state available
cp "$T/server-1.1.0/zeroos-update.manifest" "$T/manifest.signed"
sed -i 's/^size=.*/size=1/' "$T/server-1.1.0/zeroos-update.manifest"
signed check || true
expect "manifest changed after signing: refused" state failed
cp "$T/manifest.signed" "$T/server-1.1.0/zeroos-update.manifest"
mv "$K/zeroos-release.pem" "$K/zeroos-release.pem.off"
rm -f "$T/server-1.1.0/zeroos-update.manifest.sig"
signed check
expect "no key shipped yet: taken unsigned, as before" state available
mv "$K/zeroos-release.pem.off" "$K/zeroos-release.pem"
sign "$T/release-key.pem" "$T/server-1.1.0"
signed install
expect "signed update installs" state done
echo "ZeroOS 1.0.0 (test)" > "$T/release"
cp "$T/server-1.0.0/zeroos_1.0.0_$ARCH.deb" "$T/state/current.deb"
rm -f "$T/server-1.1.0/zeroos-update.manifest.sig"

serve 1.1.0
cp "$T/server-1.1.0/zeroos-update.manifest" "$T/manifest.good"
sed -i 's/^sha256=.*/sha256=0000000000000000000000000000000000000000000000000000000000000000/' "$T/server-1.1.0/zeroos-update.manifest"
update install || true
expect "wrong checksum: refused" state failed
grep -q '^ZeroOS 1.0.0' "$T/release" && ok "wrong checksum: nothing installed" || bad "wrong checksum installed anyway"
printf 'version=1.1.0; rm -rf /\nfile=../../etc/passwd\nsha256=x\nsize=1\n' > "$T/server-1.1.0/zeroos-update.manifest"
update check || true
expect "odd manifest: refused" state failed
cp "$T/manifest.good" "$T/server-1.1.0/zeroos-update.manifest"

update install
expect "install: done" state done
expect "install: now on 1.1.0" current 1.1.0
cmp -s "$T/state/previous.deb" "$T/server-1.0.0/zeroos_1.0.0_$ARCH.deb" && ok "install: old package kept" || bad "old package not kept"

update rollback
expect "rollback: done" state done
grep -q '^ZeroOS 1.0.0' "$T/release" && ok "rollback: back on 1.0.0" || bad "rollback did not go back"

# A version whose ZeroShell keeps crashing is taken off again.
build 1.2.0; serve 1.2.0; echo 1.2.0 > "$T/broken"
update install || true
expect "crashing version: rolled back" state rolled-back
grep -q '^ZeroOS 1.0.0' "$T/release" && ok "crashing version: old one is back" || bad "crashing version left installed"
rm "$T/broken"

# A package dpkg won't install: the old one stays, and the message says so.
build 1.3.0; serve 1.3.0; echo 1.3.0 > "$T/bad-install"
update install || true
expect "install fails: failed" state failed
grep -q '^message=Could not install 1.3.0. 1.0.0 is still on' "$T/run/update.status" &&
    ok "install fails: says the old version is still on" || bad "install fails: message"
echo "1.3.0
1.0.0" > "$T/bad-install"
update install || true
grep -q 'putting 1.0.0 back failed too' "$T/run/update.status" &&
    ok "install and put-back fail: says so" || bad "install and put-back fail: message"
rm "$T/bad-install"

# A package pushed from a PC, and one that is not ours.
update install-file "$T/server-1.2.0/zeroos_1.2.0_$ARCH.deb"
expect "install-file: done" current 1.2.0
mkdir -p "$T/other/DEBIAN"
printf 'Package: other\nVersion: 9\nArchitecture: all\nMaintainer: x\nDescription: x\n' > "$T/other/DEBIAN/control"
dpkg-deb --build "$T/other" "$T/other.deb" >/dev/null
update install-file "$T/other.deb" || true
expect "foreign package: refused" state failed

# Another package left half installed (an app's extra that won't set up) is
# not a reason to refuse a ZeroOS update.
touch "$T/bad-configure"
printf '#!/bin/sh\necho "apt-get $*" >> "%s/apt.log"\nexit 1\n' "$T" > "$T/bin/apt-get"
chmod +x "$T/bin/apt-get"
update install-file "$T/server-1.1.0/zeroos_1.1.0_$ARCH.deb"
expect "half-installed other package: still updates" current 1.1.0
grep -q 'apt-get -f install -y' "$T/apt.log" && ok "half-installed other package: repair tried" || bad "half-installed: no repair"
rm "$T/bad-configure"
# The Apps app is in the middle of an install: wait for it, don't fail.
flock "$T/run/apps.lock" sleep 2 &
sleep 0.3
ZEROOS_UPDATE_APPS_WAIT=20 update install-file "$T/server-1.2.0/zeroos_1.2.0_$ARCH.deb"
expect "Apps busy: waits, then updates" current 1.2.0
wait
flock "$T/run/apps.lock" sleep 3 &
sleep 0.3
ZEROOS_UPDATE_APPS_WAIT=1 update install-file "$T/server-1.1.0/zeroos_1.1.0_$ARCH.deb" || true
expect "Apps busy for too long: says so" state failed
grep -q 'Apps is still installing' "$T/run/update.status" && grep -q '^ZeroOS 1.2.0' "$T/release" &&
    ok "Apps busy for too long: nothing installed" || bad "Apps busy for too long: $(cat "$T/run/update.status")"
wait

# --- versions ------------------------------------------------------------
dpkg --compare-versions 0.1.0 gt "0.0.0+30.gcb85d31" && ok "a release is newer than an untagged build" || bad "version order"
dpkg --compare-versions "0.1.0+3.gabc1234" gt 0.1.0 && ok "a build after a release is newer than it" || bad "version order"
v=$("$ROOT/image/version.sh")
[[ $v =~ ^[0-9][0-9A-Za-z.+~-]*$ ]] && ok "version.sh gives a dpkg version ($v)" || bad "version.sh: $v"

[ "$fails" = 0 ] && echo "all passed" || { echo "$fails failed"; echo "--- log"; cat "$T/log"; exit 1; }
