#!/bin/bash
# The polkit rule (files/90-zeroos.rules) run in node with a stand-in polkit:
# the UI user may run the Apps jobs that put nothing new on the device, but
# not install an app or add a source without a password (both decide what
# runs as root), and nobody else gets anything.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
command -v node >/dev/null || { echo "polkit-test: needs node" >&2; exit 1; }
node - "$ROOT/image/stage-zeroos/files/90-zeroos.rules" <<'JS'
const fs = require("fs");
const src = fs.readFileSync(process.argv[2], "utf8");
const rules = [];
// pid 666 is an app in its own process (NoNewPrivs: 1), 999 is gone (its
// /proc can't be read); any other pid is the home screen.
const polkit = {
    Result: { YES: "yes", NO: "no", AUTH_ADMIN: "auth_admin" },
    addRule: (f) => rules.push(f),
    spawn: (argv) => {
        if (argv[0] === "/usr/bin/id") return "pi\n";
        if (argv[0] === "/usr/bin/awk") {
            if (argv[2] === "/proc/999/status") throw new Error("exit 2");
            return argv[2] === "/proc/666/status" ? "1\n" : "0\n";
        }
        throw new Error("unexpected spawn " + argv.join(" "));
    },
};
new Function("polkit", src)(polkit);
function decide(user, id, unit, pid = 100) {
    const action = { id, lookup: (k) => (k === "unit" ? unit : undefined) };
    for (const r of rules) { const v = r(action, { user, pid }); if (v !== undefined) return v; }
    return "default";
}
// unit names as ZeroShell makes them (store.cpp unit_escape).
const esc = (s) => [...s].map((c, i) => c === "/" ? "-" :
    (/[A-Za-z0-9:_]/.test(c) || (c === "." && i > 0)) ? c : "\\x" + c.charCodeAt(0).toString(16).padStart(2, "0")).join("");
const unit = (job) => "zeroos-apps@" + esc(job) + ".service";
const M = "org.freedesktop.systemd1.manage-units";
let fails = 0;
function expect(what, got, want) {
    if (got === want) console.log("ok   " + what);
    else { console.log("FAIL " + what + ": " + got + ", wanted " + want); fails++; }
}
for (const job of ["refresh", "upgrade", "update:media", "remove:media",
                   "remove-source:someone/apps", "source-up:m5stack", "source-down:someone/apps"])
    expect("pi may run " + job, decide("pi", M, unit(job)), "yes");
for (const job of ["install:media", "install:m5-hello", "update:", "add-source:someone/apps", "add-source:https://example.com/x", "add-source:m5stack",
                   "refreshx", "install:", "add\\x2dsource:x", "evil", ""])
    expect("pi may not run '" + job + "' unasked", decide("pi", M, unit(job)), "default");
expect("raw add-source unit", decide("pi", M, "zeroos-apps@add\\x2dsource:a-b.service"), "default");
expect("another user can't update", decide("mallory", M, unit("update:media")), "default");
expect("pi may start the Terminal", decide("pi", M, "zeroos-terminal.service"), "yes");
expect("pi may let phones reach Mesh", decide("pi", M, "zeroos-mesh-lan.service"), "yes");
expect("pi may start and stop bluetoothd", decide("pi", M, "bluetooth.service"), "yes");
expect("another user can't stop bluetoothd", decide("mallory", M, "bluetooth.service"), "default");
expect("pi may not start sshd", decide("pi", M, "ssh.service"), "default");
expect("pi may reboot", decide("pi", "org.freedesktop.login1.reboot", ""), "yes");
// Settings > Date & time.
for (const a of ["set-time", "set-timezone", "set-ntp"])
    expect("pi may " + a, decide("pi", "org.freedesktop.timedate1." + a, ""), "yes");
expect("pi may not put the hardware clock on local time", decide("pi", "org.freedesktop.timedate1.set-local-rtc", ""), "default");
expect("another user can't set the time", decide("mallory", "org.freedesktop.timedate1.set-time", ""), "default");
// An app in its own process (sandboxed): nothing that changes the system.
for (const job of ["refresh", "upgrade", "update:media", "remove:media", "remove-source:someone/apps"])
    expect("sandboxed app may not run " + job, decide("pi", M, unit(job), 666), "default");
for (const u of ["zeroos-update.service", "zeroos-update-check.service"])
    expect("sandboxed app may not start " + u, decide("pi", M, u, 666), "default");
for (const a of ["org.freedesktop.NetworkManager.settings.modify.system", "org.freedesktop.login1.reboot",
                 "org.freedesktop.login1.power-off", "org.freedesktop.timedate1.set-time"])
    expect("sandboxed app may not " + a, decide("pi", a, "", 666), "default");
expect("sandboxed app may still start the Dock (Jellyfin)", decide("pi", M, "zeroos-dock.service", 666), "yes");
expect("sandboxed app may still start bluetoothd", decide("pi", M, "bluetooth.service", 666), "yes");
expect("a caller whose /proc can't be read counts as sandboxed", decide("pi", "org.freedesktop.login1.reboot", "", 999), "default");
expect("the home screen still may update ZeroOS", decide("pi", M, "zeroos-update.service"), "yes");
process.exit(fails ? 1 : 0);
JS
