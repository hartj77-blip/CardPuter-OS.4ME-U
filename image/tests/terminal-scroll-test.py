#!/usr/bin/env python3
"""The Terminal's tmux settings (image/stage-zeroos/files/remote/tmux.conf):
Page Up scrolls back, and a full-screen program gets the key itself.

Runs a real tmux with the settings, on a terminal of the Cardputer's size, and
types the keys the Linux console sends. Skipped where tmux isn't installed.

  image/tests/terminal-scroll-test.py
"""
import os
import pty
import select
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
CONF = os.path.join(HERE, "..", "stage-zeroos", "files", "remote", "tmux.conf")
PAGE_UP, PAGE_DOWN, ESC = b"\x1b[5~", b"\x1b[6~", b"\x1b"


def main():
    if not shutil.which("tmux"):
        print("skip: tmux is not installed")
        return 0
    sock = "zs-scroll-test-%d" % os.getpid()
    tmux = ["tmux", "-L", sock, "-f", CONF]
    fails = []

    def check(what, ok, detail=""):
        print(("ok   " if ok else "FAIL ") + what + (": " + detail if detail and not ok else ""))
        if not ok:
            fails.append(what)

    def q(fmt):
        return subprocess.run(tmux + ["display-message", "-p", "-t", "main", fmt],
                              capture_output=True, text=True).stdout.strip()

    env = dict(os.environ, TERM="linux")
    subprocess.run(tmux + ["new-session", "-d", "-s", "main", "-x", "53", "-y", "14", "sh"], env=env, check=True)
    pid, fd = pty.fork()
    if pid == 0:
        os.environ["TERM"] = "linux"
        os.execvp("tmux", tmux + ["attach-session", "-t", "main"])

    def drain(seconds=0.4):
        end = time.time() + seconds
        while time.time() < end:
            if select.select([fd], [], [], 0.05)[0]:
                try:
                    os.read(fd, 65536)
                except OSError:
                    return

    def keys(data, wait=0.4):
        os.write(fd, data)
        drain(wait)

    try:
        drain(0.8)
        keys(b"seq 1 200\r", 0.8)
        check("at the prompt, nothing is scrolled", q("#{pane_in_mode}") == "0")
        keys(PAGE_UP)
        check("Page Up starts scrolling back", q("#{pane_in_mode}") == "1")
        first = int(q("#{scroll_position}") or 0)
        check("...by a page", first > 0, str(first))
        keys(PAGE_UP)
        second = int(q("#{scroll_position}") or 0)
        check("Page Up again goes further up", second > first, f"{first} -> {second}")
        keys(PAGE_DOWN)
        keys(PAGE_DOWN)
        check("Page Down at the last line is back at the prompt", q("#{pane_in_mode}") == "0")
        keys(PAGE_UP)
        keys(ESC, 0.6)
        check("Esc goes back to the prompt", q("#{pane_in_mode}") == "0")
        keys(PAGE_UP)
        keys(b"q")
        check("q goes back to the prompt", q("#{pane_in_mode}") == "0")
        # A full-screen program has its own Page Up, and no lines above it.
        keys(b"seq 1 500 | less\r", 0.8)
        check("less is full screen", q("#{alternate_on}") == "1")
        keys(PAGE_DOWN)
        keys(PAGE_DOWN)
        keys(PAGE_UP)
        check("Page Up in less doesn't start tmux's scrolling", q("#{pane_in_mode}") == "0")
        top = subprocess.run(tmux + ["capture-pane", "-p", "-t", "main"],
                             capture_output=True, text=True).stdout.split("\n")[0].strip()
        check("...less got the keys: two pages down, one up", top.isdigit() and 1 < int(top) < 30, top)
        keys(b"q")
        check("the bar at the bottom says how to scroll", "Fn+L" in q("#{status-right}"))
    finally:
        subprocess.run(tmux + ["kill-server"], capture_output=True)
    print("terminal-scroll-test: " + ("all passed" if not fails else f"{len(fails)} failed"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
