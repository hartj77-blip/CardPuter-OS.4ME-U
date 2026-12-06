#!/usr/bin/env python3
"""The beta readout's slow-frame log (shell/src/ui/metrics.h), headless.

    metrics_test.py <zeroshell built with -DZS_BACKEND=headless>

"stall:<ms>" in a script stands for one pass of the main loop that took that
long. With the readout on, a pass of 50 ms or more is written down with the
app that was open; a shorter one, or any with the readout off, is not.
"""
import os
import subprocess
import sys
import tempfile

BIN = os.path.abspath(sys.argv[1])
failures = 0


def check(ok, what):
    global failures
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failures += 1


def run(metrics, extra=None):
    tmp = tempfile.mkdtemp()
    env = dict(os.environ, HOME=tmp, ZS_METRICS=metrics, ZS_WELCOME="0", ZS_WHATS_NEW="0", TZ="UTC")
    env.update(extra or {})
    subprocess.run([BIN, "--script", "open:settings,wait:300,stall:80,stall:20,esc,wait:300,stall:300"],
                   env=env, cwd=tmp, capture_output=True, text=True, timeout=60)
    path = os.path.join(tmp, ".local/state/zeroos/slow-frames.log")
    return open(path).read().splitlines() if os.path.exists(path) else []


lines = run("1")
check(len(lines) == 2, "readout on: two slow passes logged (%d)" % len(lines))
check(len(lines) > 0 and lines[0].split()[2:] == ["settings", "80"], "the first names Settings and 80 ms: %s" % lines[:1])
check(len(lines) > 1 and lines[1].split()[3] == "300", "the second is 300 ms: %s" % lines[1:2])
check(not any(l.split()[3] == "20" for l in lines if len(l.split()) > 3), "a 20 ms pass is not logged")
check(run("0") == [], "readout off: nothing logged")
check(len(run("1", {"ZS_SLOW_MS": "100"})) == 1, "ZS_SLOW_MS=100: only the 300 ms pass")

print("metrics_test: " + ("all passed" if failures == 0 else "%d failed" % failures))
sys.exit(1 if failures else 0)
