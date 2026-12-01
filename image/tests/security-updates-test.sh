#!/usr/bin/env bash
# Tests for zeroos-security-updates (Debian's security updates, by
# themselves), with no device: apt-get, dpkg and id are stand-ins on PATH,
# so nothing on this machine is installed.
#   image/tests/security-updates-test.sh
set -uo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SEC=$ROOT/image/stage-zeroos/files/security/zeroos-security-updates
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fails=0
ok() { echo "ok   $1"; }
bad() { echo "FAIL $1"; fails=$((fails + 1)); }
mkdir -p "$T/bin" "$T/run" "$T/power/BAT"

# apt-get: log; "update" fails while $T/offline exists; the dry run prints $T/sim.
cat > "$T/bin/apt-get" <<STUB
#!/bin/sh
echo "apt-get \$*" >> "$T/apt.log"
case " \$* " in
    *" update "*) [ -e "$T/offline" ] && exit 100; exit 0 ;;
    *" -s "*) cat "$T/sim"; exit 0 ;;
    *" install "*) [ -e "$T/apt-fail" ] && exit 100; exit 0 ;;
esac
STUB
printf '#!/bin/sh\necho "dpkg $*" >> "%s/apt.log"\n' "$T" > "$T/bin/dpkg"
printf '#!/bin/sh\necho 0\n' > "$T/bin/id"
chmod +x "$T/bin"/*
echo Battery > "$T/power/BAT/type"
bat() { echo "$1" > "$T/power/BAT/status"; echo "$2" > "$T/power/BAT/capacity"; }
bat Charging 50

# The dry run, as apt prints it: two from the security archive (one listed
# in both), one point-release update, one from Raspberry Pi.
cat > "$T/sim" <<'SIM'
NOTE: This is only a simulation!
Inst libssl3t64 [3.5.1-1] (3.5.1-1+deb13u1 Debian-Security:13/stable-security [arm64])
Inst openssh-client [1:10.0p1-7] (1:10.0p1-7+deb13u1 Debian:13.2/stable, Debian-Security:13/stable-security [arm64])
Inst tzdata [2025b-4] (2025b-4+deb13u1 Debian:13.2/stable [all])
Inst raspi-firmware [1:1.2025] (1:1.2026 Raspberry Pi Foundation:/stable [all])
Inst fake-security-name [1] (2 Debian:13.2/stable-security-ish [all])
Conf libssl3t64 (3.5.1-1+deb13u1 Debian-Security:13/stable-security [arm64])
SIM

sec() {
    PATH="$T/bin:$PATH" ZEROOS_SEC_RUN=$T/run ZEROOS_SEC_STATE=$T/state ZEROOS_SEC_POWER=$T/power \
        "$SEC" "$@" 2>>"$T/log"
}
installed() { grep "apt-get install" "$T/apt.log" | tail -1; }

: > "$T/apt.log"
sec
i=$(installed)
case $i in *" libssl3t64 "*openssh-client*) ok "installs the security updates" ;; *) bad "security updates: $i" ;; esac
case $i in *tzdata*|*raspi-firmware*|*fake-security-name*) bad "installed something else: $i" ;; *) ok "nothing but security updates" ;; esac
case $i in *--only-upgrade*--no-remove*) ok "only upgrades, never removes" ;; *) bad "flags: $i" ;; esac
case $i in *--force-confold*) ok "keeps edited configuration files" ;; *) bad "conffiles: $i" ;; esac
grep -q "dpkg .*--configure -a" "$T/apt.log" && ok "finishes a cut-short run first" || bad "no dpkg --configure -a"
grep -qx 'result=done' "$T/state" && ok "notes it ran" || bad "state: $(cat "$T/state")"
[ ! -e "$T/run/security-updates.running" ] && ok "marker removed afterwards" || bad "marker left"

: > "$T/apt.log"
sec
[ -s "$T/apt.log" ] && bad "ran again within the day" || ok "at most once a day"
touch -d '-21 hours' "$T/state"
sec
grep -q "apt-get update" "$T/apt.log" && ok "runs again the next day" || bad "didn't run after 21 h"

rm -f "$T/state"; : > "$T/apt.log"
bat Discharging 20
sec
[ -s "$T/apt.log" ] && bad "ran on a low battery" || ok "waits on a low battery"
sec now
grep -q "apt-get update" "$T/apt.log" && ok "'now' runs on a low battery" || bad "'now' didn't run"
bat Discharging 80

rm -f "$T/state"; : > "$T/apt.log"; touch "$T/offline"
sec
grep -qx 'result=offline' "$T/state" && ok "offline: says so" || bad "offline: $(cat "$T/state")"
grep -q "apt-get install" "$T/apt.log" && bad "offline: installed" || ok "offline: nothing installed"
sec
grep -q "apt-get update" <(tail -1 "$T/apt.log") && ok "offline: tries again next time" || bad "offline: not retried"
rm -f "$T/offline"

rm -f "$T/state"; : > "$T/apt.log"; touch "$T/apt-fail"
sec && bad "apt fails: exit 0" || ok "apt fails: exit 1"
grep -qx 'result=failed' "$T/state" && ok "apt fails: noted" || bad "apt fails: $(cat "$T/state")"
rm -f "$T/apt-fail"

rm -f "$T/state"; : > "$T/apt.log"; grep -v Debian-Security "$T/sim" > "$T/sim2"; mv "$T/sim2" "$T/sim"
sec
grep -q "apt-get install" "$T/apt.log" && bad "nothing to do: installed" || ok "nothing to do: nothing installed"
grep -qx 'message=Up to date' "$T/state" && ok "nothing to do: up to date" || bad "nothing to do: $(cat "$T/state")"

# Apps or Update holds the lock: skip, and leave the package system alone.
rm -f "$T/state"; : > "$T/apt.log"
exec 7> "$T/run/apps.lock"; flock 7
sec
[ -s "$T/apt.log" ] && bad "ran while Apps was busy" || ok "skips while Apps or Update is busy"
exec 7>&-

sec status | grep -q '^result=' && ok "status prints the last run" || bad "status"

[ "$fails" = 0 ] && echo "all passed" || { echo "$fails failed"; exit 1; }
