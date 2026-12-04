#!/usr/bin/env python3
"""The console never stays on screen over the home screen.

    console_test.py <zeroshell built with -DZS_BACKEND=device> <fakedev.so>

Seen on a Cardputer: a black screen of console text over the UI, with
ZeroShell still running under it, until the power was cut. tty1 is ZeroShell's
(zeroshell.service) and it keeps it in graphics mode with the keyboard off, so
the console draws nothing. If anything puts tty1 back in text mode, ZeroShell
must notice within a couple of seconds, put it back, and draw the whole screen
again (LVGL alone only redraws what changes).

Runs ZeroShell with the fake LCD and keyboard from device_test.py and a fake
console on stdin (fakedev.c, ZS_FAKE_TTY), whose modes are in a file.
"""
import os
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from device_test import Device  # noqa: E402

KD_TEXT, KD_GRAPHICS = 0, 1
K_UNICODE, K_OFF = 3, 4


def main():
    binary, shim = sys.argv[1], sys.argv[2]
    failures = []

    def check(what, ok, detail=""):
        print(("ok   " if ok else "FAIL ") + what + (f": {detail}" if detail and not ok else ""))
        if not ok:
            failures.append(what)

    tty = os.path.join(tempfile.mkdtemp(prefix="zs-console-"), "tty")

    def modes():
        with open(tty) as f:
            return tuple(int(x) for x in f.read().split())

    def set_modes(mode, kb):
        with open(tty, "w") as f:
            f.write(f"{mode} {kb}\n")

    def wait_for(want, seconds=4):
        end = time.time() + seconds
        while time.time() < end:
            try:
                if modes() == want:
                    return True
            except ValueError:
                pass   # caught between the two writes
            time.sleep(0.1)
        return False

    set_modes(KD_TEXT, K_UNICODE)   # a console, as at boot
    d = Device(binary, shim, None, env_extra={"ZS_FAKE_TTY": tty})
    try:
        time.sleep(1.5)
        check("starts", d.proc.poll() is None, d.read_log())
        check("takes the console: graphics mode, keyboard off", wait_for((KD_GRAPHICS, K_OFF)), str(modes()))
        check("home screen draws", any(d.frame()))
        check("nothing to take back yet", "console was in text mode" not in d.read_log(), d.read_log())

        # The console comes back over the UI: text mode, and its text all
        # over the LCD (here: black).
        set_modes(KD_TEXT, K_UNICODE)
        with open(d.fb, "r+b") as f:
            f.write(bytes(len(d.frame())))
        check("console in text mode: back to graphics, keyboard off", wait_for((KD_GRAPHICS, K_OFF)), str(modes()))
        time.sleep(1.0)
        frame = d.frame()
        lit = sum(1 for b in frame if b)
        check("the whole screen is drawn again", lit > len(frame) // 50, f"{lit} of {len(frame)} bytes lit")
        check("the journal says why", "console was in text mode" in d.read_log(), d.read_log()[-600:])

        # Only the console's keyboard back on (console-setup, when a keyboard
        # or a Bluetooth remote appears): off again, and nothing redrawn for it.
        set_modes(KD_GRAPHICS, K_UNICODE)
        check("console keyboard back on: off again", wait_for((KD_GRAPHICS, K_OFF)), str(modes()))
        check("still running", d.proc.poll() is None, d.read_log()[-600:])
    finally:
        d.stop()
    print("console_test:", "FAILED: " + ", ".join(failures) if failures else "ok")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
