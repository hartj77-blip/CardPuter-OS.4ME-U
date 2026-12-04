#!/usr/bin/env bash
# Render every built-in screen with the headless build and save PNGs.
#   tools/screenshots.sh <path/to/headless/zeroshell> <out-dir>
# Uses a throwaway HOME with demo files so Files/Notes have content.
set -euo pipefail
BIN=$(realpath "$1")
OUT=$(realpath -m "$2")
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"
DEMO=$(mktemp -d)
trap 'rm -rf "$DEMO"' EXIT
mkdir -p "$DEMO"/{Documents,Music,Pictures,Projects}
printf 'Shopping: solder, heat shrink, 18650s\n\nIdeas:\n- LoRa chat cap\n- IR macro for the TV\n' > "$DEMO/notes.txt"
head -c 48213 /dev/zero > "$DEMO/Pictures/garden.jpg"
echo "# my project" > "$DEMO/Projects/README.md"
# IR Remote: the sample code database, and one remote of the user's own.
ROOT=$(cd "$HERE/../.." && pwd)
python3 -I "$ROOT/tools/irdb/build_irdb.py" --src "$ROOT/tools/irdb/sample" --out "$DEMO/irdb" >/dev/null
mkdir -p "$DEMO/IR"
cp "$DEMO/irdb/TVs/Samsung/Samsung_TV.ir" "$DEMO/IR/Living room TV.ir"
export ZEROOS_IR_DB="$DEMO/irdb"
# Dev Tools: a project that is a Git repository. Libretro: the test-pattern
# core built next to the binary (tests/games/testcore.c), a game for it, and
# a game for a console with no core yet.
mkdir -p "$DEMO/Code/weather-station/.git" "$DEMO/Games/test" "$DEMO/Games/gba"
printf 'import time\nprint("Hello from the weather station")\n' > "$DEMO/Code/weather-station/main.py"
echo "# Weather station" > "$DEMO/Code/weather-station/README.md"
echo test > "$DEMO/Games/test/Test pattern.zstest"
echo homebrew > "$DEMO/Games/gba/Homebrew demo.gba"
export ZS_GAMES_CORES="$(dirname "$BIN")/test-cores"
# AI answers without a network or an API key.
export ZEROOS_AI_FAKE="Four. Two plus two is 4 in every number base above 4."

STEPS="shot:01-home.ppm"
STEPS+=",type:comp,shot:02-home-search.ppm"
STEPS+=",enter,wait:300,shot:03-compass.ppm"
# Battery is Settings > Battery & power: the settings, then the readings.
STEPS+=",open:settings,key:5,wait:1200,shot:04-battery.ppm"
# Wi-Fi and Bluetooth are sections of Settings: rows 1 and 2 of its list.
STEPS+=",open:settings,key:1,wait:200,shot:05-wifi.ppm"
STEPS+=",down,down,enter,wait:200,type:hunter2,shot:06-wifi-password.ppm"
# The Tab menu (docs/UX.md): Wi-Fi's actions for the network in focus.
STEPS+=",esc,wait:200,tab,shot:95-wifi-menu.ppm,esc"
STEPS+=",esc,wait:200,key:2,wait:200,shot:06b-bluetooth.ppm"
STEPS+=",open:ir,wait:200,shot:07-ir-remote.ppm"
STEPS+=",open:files,shot:08-files.ppm"
STEPS+=",open:notes,shot:09-notes.ppm"
STEPS+=",open:clock,key: ,wait:2300,shot:10-clock.ppm"
STEPS+=",open:sysmon,wait:1200,shot:11-system.ppm"
STEPS+=",right,wait:1200,shot:16-system-memory.ppm"
STEPS+=",open:media,down,down,enter,wait:2600,shot:13-media-music.ppm"
STEPS+=",right,key:r,wait:3200,shot:14-media-recording.ppm"
STEPS+=",key:r,wait:300,shot:15-media-voice-notes.ppm"
STEPS+=",open:settings,shot:12-settings.ppm"
STEPS+=",key:3,wait:200,right,shot:96-settings-display.ppm"
STEPS+=",esc,key:9,wait:200,key:2,wait:200,shot:97-settings-confirm.ppm,esc"
STEPS+=",open:settings,type:running,enter,wait:2300,shot:17b-settings-running.ppm"
STEPS+=",open:settings,type:security,enter,wait:300,shot:17d-settings-security.ppm"
# Date & time: the section, typing a time (after agreeing to set it by hand),
# and the time zones, filtered.
STEPS+=",open:settings,key:6,wait:300,shot:17c-settings-time.ppm"
STEPS+=",down,enter,wait:300,enter,wait:300,type:143,shot:17d-settings-time-set.ppm"
STEPS+=",type:0,enter,wait:300,key:4,wait:300,type:lon,wait:200,shot:17e-settings-time-zone.ppm"
STEPS+=",home,wait:31000,shot:18-screen-dimmed.ppm"
STEPS+=",right,open:dock,wait:600,shot:19-dock-no-monitor.ppm"
STEPS+=",hdmi:1,wait:1500,shot:20-dock-monitor.ppm"
STEPS+=",enter,wait:1500,shot:21-docked.ppm,hdmi:0,wait:4500"
STEPS+=",open:remote,wait:1500,shot:22-remote-signin.ppm"
STEPS+=",wait:9000,right,shot:23-remote-devices.ppm"
STEPS+=",open:terminal,wait:300,shot:24-terminal.ppm"
STEPS+=",enter,wait:300,shot:34-terminal-preview.ppm,esc"
STEPS+=",home,wait:300,up,enter,wait:300,shot:35-home-all-apps.ppm,esc"
STEPS+=",type:bright,right,shot:98-home-search-value.ppm,esc"
STEPS+=",home,hold:900,tab,wait:300,key:a,wait:200,shot:99-lock.ppm,key:a,wait:200,tab,wait:200,shot:99b-unlocked.ppm"
STEPS+=",open:sync,wait:9000,shot:25-sync.ppm"
STEPS+=",enter,wait:2500,shot:26-sync-accepted.ppm"
STEPS+=",down,down,down,down,down,down,enter,wait:300,shot:27-sync-id.ppm"
STEPS+=",open:mesh,wait:300,shot:30-mesh-off.ppm"
STEPS+=",enter,wait:3500,shot:31-mesh-chat.ppm"
STEPS+=",type:On my way,enter,wait:4500,shot:32-mesh-reply.ppm"
STEPS+=",tab,wait:300,shot:33-mesh-info.ppm"
STEPS+=",open:media,right,right,wait:300,shot:36-jellyfin-sign-in.ppm"
STEPS+=",enter,wait:300,type:nas.local,shot:37-jellyfin-server.ppm"
STEPS+=",enter,wait:300,type:john,enter,wait:300,type:secret,enter,wait:2500,shot:38-jellyfin-menu.ppm"
STEPS+=",down,down,down,down,down,enter,wait:2500,shot:39-jellyfin-albums.ppm"
STEPS+=",enter,wait:2500,down,enter,wait:2600,shot:40-jellyfin-playing.ppm"
STEPS+=",home,wait:246000,up,open:media,right,right,wait:300,shot:41-jellyfin-screen-was-off.ppm,key:s"
STEPS+=",down,down,enter,wait:2500,shot:75-jellyfin-movies.ppm"
STEPS+=",enter,wait:400,shot:76-jellyfin-video.ppm,wait:3500,shot:77-jellyfin-video-playing.ppm"
STEPS+=",enter,wait:300,shot:78-jellyfin-video-paused.ppm,esc,wait:300,shot:79-jellyfin-video-stopped.ppm"
STEPS+=",open:media,right,right,down,down,down,enter,wait:2500,enter,wait:2500,shot:80-jellyfin-seasons.ppm"
STEPS+=",down,enter,wait:2500,shot:81-jellyfin-episodes.ppm"
STEPS+=",open:media,right,right,down,enter,wait:2500,shot:82-jellyfin-continue.ppm"
STEPS+=",enter,wait:3000,shot:83-jellyfin-resumed.ppm,key:s"
STEPS+=",open:camera,wait:300,shot:42-camera-preview.ppm,esc,wait:300,shot:43-camera.ppm"
STEPS+=",open:car,wait:300,shot:44-car.ppm"
STEPS+=",enter,wait:2500,shot:45-car-copying.ppm,wait:6000,shot:46-car-usb-in-use.ppm"
STEPS+=",down,enter,wait:1500,shot:47-car-bluetooth.ppm,enter,wait:1500,enter"


STEPS+=",open:camera,wait:300,esc,wait:300,key:q,wait:400,shot:48-camera-scan.ppm"
STEPS+=",wait:2700,shot:49-camera-wifi-code.ppm"
STEPS+=",esc,wait:2500,shot:50-camera-link.ppm"
STEPS+=",open:tether,wait:600,shot:51-tether.ppm"
STEPS+=",down,down,down,enter,wait:4000,shot:52-tether-search.ppm"
STEPS+=",enter,wait:2000,shot:53-tether-pairing.ppm"
STEPS+=",wait:7000,down,down,down,shot:54-tether-online.ppm"
STEPS+=",open:update,wait:2500,shot:56-update-available.ppm"
STEPS+=",enter,wait:4000,shot:57-update-downloading.ppm"
STEPS+=",wait:8000,shot:58-update-done.ppm"
STEPS+=",open:ir,down,down,enter,wait:200,shot:59-ir-universal.ppm"
STEPS+=",enter,wait:350,shot:60-ir-universal-sending.ppm"
STEPS+=",key:x,wait:200,shot:61-ir-universal-stopped.ppm"
STEPS+=",key:o,wait:200,shot:62-ir-universal-brand.ppm"
STEPS+=",open:ir,down,down,down,down,down,down,down,enter,wait:200,shot:63-ir-browse.ppm"
STEPS+=",type:sam,wait:200,shot:64-ir-search.ppm"
STEPS+=",enter,wait:200,shot:65-ir-samsung.ppm"
STEPS+=",open:ir,enter,wait:200,right,enter,wait:200,shot:66-ir-my-remote.ppm"
STEPS+=",key:a,wait:200,type:Netflix,shot:67-ir-add-button.ppm,enter,wait:300,shot:68-ir-learned.ppm"
STEPS+=",open:apps,wait:600,shot:70-apps.ppm"
STEPS+=",right,wait:300,shot:70-apps-one-source.ppm,left,wait:300"
STEPS+=",down,down,down,down,down,enter,wait:300,shot:71-apps-details.ppm"
STEPS+=",enter,wait:3500,shot:72-apps-installing.ppm,wait:3000"
STEPS+=",esc,wait:300,type:acid,wait:300,enter,wait:300,shot:72-apps-m5-details.ppm,enter,wait:300,type:hunter2,shot:72-apps-install-password.ppm,esc,wait:300"
STEPS+=",esc,ctrl:p,wait:300,shot:73-apps-sources.ppm"
STEPS+=",down,ctrl:k,wait:2500,shot:73-apps-source-moved.ppm"
STEPS+=",ctrl:n,wait:300,type:someone/cardputer-apps,shot:74-apps-add-source.ppm"
STEPS+=",enter,wait:300,type:hunter2,shot:75-apps-add-password.ppm,enter,wait:2500,shot:76-apps-source-added.ppm,esc,esc"
STEPS+=",open:ai,wait:300,shot:75-ai-settings.ppm,enter,wait:300,shot:76-ai-providers.ppm"
STEPS+=",esc,wait:200,tab,wait:300,type:What is 2+2?,enter,wait:800,shot:77-ai-chat.ppm"
STEPS+=",open:code,wait:300,shot:80-code-projects.ppm"
STEPS+=",enter,wait:300,shot:81-code-files.ppm"
STEPS+=",home,open:code,key:n,wait:200,type:blink,enter,wait:300,shot:82-code-templates.ppm"
STEPS+=",down,enter,wait:300,shot:83-code-new-c.ppm"
STEPS+=",open:repl,wait:300,shot:84-repl.ppm"
STEPS+=",open:git,wait:300,shot:85-git.ppm"
STEPS+=",down,enter,wait:1000,shot:86-git-status.ppm"
STEPS+=",key:l,wait:1000,shot:87-git-log.ppm"
STEPS+=",open:serial,wait:300,shot:88-serial-ports.ppm"
STEPS+=",enter,wait:4500,shot:89-serial-monitor.ppm,esc"
STEPS+=",open:games,wait:300,shot:90-games.ppm"
STEPS+=",down,enter,wait:300,shot:91-games-list.ppm"
STEPS+=",enter,wait:1000,key:d,key:d,wait:300,shot:92-games-playing.ppm"
STEPS+=",esc,wait:300,shot:93-games-menu.ppm"
STEPS+=",down,down,down,down,enter,wait:500,key:c,wait:300,shot:94-games-cores.ppm,esc,esc"
# The welcome tour (ui/welcome.h): a new user's first screen. A script starts
# at Home, so it is opened here; the arrows page with all four keys tried.
STEPS+=",open:welcome,shot:50-welcome.ppm"
STEPS+=",enter,up,left,down,right,shot:51-welcome-arrows.ppm"
STEPS+=",enter,shot:52-welcome-moving.ppm,enter,shot:53-welcome-home.ppm"
STEPS+=",enter,shot:54-welcome-menus.ppm,enter,shot:55-welcome-panel.ppm"
STEPS+=",enter,shot:56-welcome-typing.ppm,enter,shot:57-welcome-lock.ppm"
STEPS+=",enter,shot:58-welcome-done.ppm,esc,esc,esc,esc,esc,esc,esc,esc"
STEPS+=",esc,wait:200,shot:59-welcome-skip.ppm,esc"
# What's new (ui/whats_new.h): the notes of 0.9.8 from the file that ships,
# as someone who never saw the screen before sees them after updating.
export ZS_WHATS_NEW_FILE="$ROOT/image/stage-zeroos/files/whats-new" ZS_WHATS_NEW_VERSION=0.9.8
STEPS+=",open:whats-new,wait:200,shot:60-whats-new.ppm,esc"
(cd "$OUT" && HOME="$DEMO" TZ=UTC "$BIN" --script "$STEPS")
python3 "$HERE/ppm2png.py" "$OUT"
