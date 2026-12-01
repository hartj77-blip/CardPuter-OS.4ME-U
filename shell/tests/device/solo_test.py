#!/usr/bin/env python3
"""Apps in their own process, and saying which app was open after a crash.

    solo_test.py <zeroshell built with -DZS_BACKEND=device> <fakedev.so> [screenshot-dir]

An app listed in /etc/zeroos/own-process runs in a second ZeroShell
("zeroshell --solo <id>", ui/solo.h) that draws on the same LCD while the home
screen waits behind it. This runs the device build with the fake LCD and
keyboard from device_test.py and the device's own hardware layer, and checks:

- the app opens in its own process, sandboxed (no_new_privs), and Esc closes
  it and gives the screen back, with nothing logged;
- the app crashing (SIGSEGV) closes only it: the home screen stays up, says so,
  and logs it in ~/.local/state/zeroos/crashes.log;
- an app that isn't in the list still opens inside ZeroShell;
- ZeroShell itself crashing with an app open: the next start logs which app
  (ui/crash.h); a clean stop logs nothing.

The fake keyboard is a FIFO, so the app's process gets one of its own
(ZS_SOLO_KEYBOARD) and every key goes to both, as on the device, where every
reader of the keyboard gets every key.
"""
import os
import re
import signal
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from apps_test import bare_path  # noqa: E402
from device_test import Device  # noqa: E402


class TwoKeyboards(Device):
    """Every key to the home screen's FIFO and the app process's."""

    def __init__(self, *args, kb2, **kw):
        super().__init__(*args, **kw)
        # O_RDWR: opening doesn't wait for a reader, and nothing blocks while
        # no app process has it open (the FIFO's buffer takes the keys).
        self.out2 = os.open(kb2, os.O_RDWR | os.O_NONBLOCK)

    def event(self, etype, code, value):
        super().event(etype, code, value)
        try:
            os.write(self.out2, __import__("struct").pack("llHHi", 0, 0, etype, code, value))
        except BlockingIOError:
            pass

    def drain2(self):
        """Throw away keys no app process read (one that has gone)."""
        try:
            while os.read(self.out2, 4096):
                pass
        except BlockingIOError:
            pass

    def stop(self):
        rc = super().stop()
        os.close(self.out2)
        return rc


def main():
    binary, shim = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shots = sys.argv[3] if len(sys.argv) > 3 else None
    failures = []

    def check(what, ok, detail=""):
        print(("ok   " if ok else "FAIL ") + what + (f": {detail}" if detail and not ok else ""))
        if not ok:
            failures.append(what)
        return ok

    def wait_for(cond, secs=8.0):
        end = time.time() + secs
        while time.time() < end:
            if cond():
                return True
            time.sleep(0.05)
        return cond()

    with tempfile.TemporaryDirectory(prefix="zs-solo-") as tmp:
        home = os.path.join(tmp, "home")
        run = os.path.join(tmp, "run")
        os.makedirs(os.path.join(home, ".config", "zeroos"))
        os.makedirs(run)
        own = os.path.join(tmp, "own-process")
        with open(own, "w") as f:
            f.write("# test\nclock\n")
        kb2 = os.path.join(tmp, "kb2")
        os.mkfifo(kb2)
        crashes = os.path.join(home, ".local", "state", "zeroos", "crashes.log")
        bindir, _ = bare_path(tmp)
        env = {"HOME": home, "PATH": bindir, "XDG_RUNTIME_DIR": run, "ZS_OWN_PROCESS": "1",
               "ZS_OWN_PROCESS_FILE": own, "ZS_APPS_CATALOG": os.path.join(tmp, "none"), "ZS_SOLO_KEYBOARD": kb2}

        def start():
            d = TwoKeyboards(binary, shim, shots, hal="--real-hal", env_extra=env, kb2=kb2)
            time.sleep(1.5)
            return d

        def crash_lines():
            if not os.path.exists(crashes):
                return []
            with open(crashes) as f:
                return f.read().splitlines()

        d = start()
        seen = 0

        def new_log():
            nonlocal seen
            text = d.read_log()
            out, seen = text[seen:], len(text)
            return out

        def open_by_name(name):
            d.drain2()   # keys typed while no app process was there to read them
            d.type(name)
            time.sleep(0.3)
            d.nav("enter")

        def solo_pid():
            """The app process's pid, from the home screen's log line."""
            got = []

            def found():
                m = re.search(r"clock runs in its own process \((\d+)\)", d.read_log()[seen:])
                if m:
                    got.append(int(m.group(1)))
                return bool(m)
            wait_for(found)
            return got[0] if got else None

        home_frame = d.frame()
        open_by_name("clock")
        pid = solo_pid()
        if check("Clock starts in its own process", pid is not None, d.read_log()[-600:]):
            new_log()
            with open(f"/proc/{pid}/cmdline", "rb") as f:
                argv = f.read().split(b"\0")
            check("  ...as zeroshell --solo clock", b"--solo" in argv and b"clock" in argv, repr(argv))
            with open(f"/proc/{pid}/status") as f:
                status = f.read()
            check("  ...sandboxed: no_new_privs", re.search(r"^NoNewPrivs:\s*1$", status, re.M) is not None)
            check("  ...and it draws", wait_for(lambda: d.frame() != home_frame, 4))
            d.shot("01-clock-own-process")
            d.nav("esc")
            check("Esc closes it", wait_for(lambda: not os.path.exists(f"/proc/{pid}") or
                                            open(f"/proc/{pid}/stat").read().split()[2] == "Z", 5))
            check("  ...the home screen is up", d.proc.poll() is None)
            time.sleep(1)
            check("  ...and nothing is logged as a crash", crash_lines() == [], str(crash_lines()))
            d.drain2()

        new_log()
        open_by_name("clock")
        pid = solo_pid()
        if check("Clock opens in its own process again", pid is not None):
            new_log()
            time.sleep(1)
            os.kill(pid, signal.SIGSEGV)
            check("it crashes: the home screen logs it",
                  wait_for(lambda: any("clock: stopped unexpectedly in its own process (signal 11" in l
                                       for l in crash_lines())), str(crash_lines()))
            check("  ...and stays up", d.proc.poll() is None)
            time.sleep(0.5)
            d.shot("02-after-crash")
            d.drain2()

        # Not in the list: inside ZeroShell, as before.
        new_log()
        open_by_name("notes")
        check("Notes (not in the list) opens inside ZeroShell",
              wait_for(lambda: "zeroshell: open notes" in d.read_log()[seen:]) and
              "runs in its own process" not in d.read_log()[seen:])

        # ZeroShell itself crashes with Notes open: the next start says so.
        time.sleep(0.5)
        before = len(crash_lines())
        d.proc.send_signal(signal.SIGSEGV)
        d.proc.wait(timeout=5)
        d.stop()
        d = start()
        seen = 0
        check("after ZeroShell crashed, the next start logs which app was open",
              wait_for(lambda: len(crash_lines()) > before and "notes: ZeroShell stopped unexpectedly" in crash_lines()[-1]),
              str(crash_lines()))
        d.shot("03-start-after-crash")
        # A clean stop (SIGTERM: a restart, an update) logs nothing next time.
        rc = d.stop()
        check("a clean stop exits cleanly", rc == 0, str(rc))
        before = len(crash_lines())
        d = start()
        time.sleep(1)
        check("  ...and the next start logs nothing", len(crash_lines()) == before, str(crash_lines()))
        d.stop()

    if failures:
        print(f"{len(failures)} failed")
        sys.exit(1)
    print("solo_test: all passed")


if __name__ == "__main__":
    main()
