#!/usr/bin/env python3
"""Exercise a real board over USB, using throwaway data.

Usage: python3 -I tools/board_test.py PORT [--erase]

It creates, changes and finally ERASES passwords. It refuses to start if the board
already holds any. --erase allows it to clear a storage area that holds data
from other firmware, or one left behind by an earlier run of this script.
Needs macOS or Linux; no packages required.
"""
import base64
import os
import re
import select
import sys
import termios
import time
import tty

PIN1 = "throwaway pin one"
PIN2 = "2468"
ANSI = re.compile(r"\x1b\[[0-9;]*m")


class Board:
    def __init__(self, port: str):
        self.port, self.fd = port, None
        self.failures = 0

    def open(self) -> str:
        deadline = time.time() + 15
        while True:
            try:
                self.fd = os.open(self.port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
                break
            except OSError:
                if time.time() > deadline:
                    raise
                time.sleep(0.2)
        tty.setraw(self.fd)
        attrs = termios.tcgetattr(self.fd)
        attrs[2] |= termios.HUPCL | termios.CLOCAL  # drop DTR on close
        attrs[4] = attrs[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        return self.read(until=None, quiet=0.8, timeout=5)

    def close(self) -> None:
        os.close(self.fd)
        self.fd = None

    def read(self, until, quiet=0.3, timeout=20.0) -> str:
        data, start, last = b"", time.time(), time.time()
        while time.time() - start < timeout:
            if select.select([self.fd], [], [], 0.05)[0]:
                try:
                    chunk = os.read(self.fd, 4096)
                except BlockingIOError:
                    chunk = b""
                if chunk:
                    data += chunk
                    last = time.time()
                    continue
            text = ANSI.sub("", data.decode("utf-8", "replace"))
            if until is None and data and time.time() - last > quiet:
                break
            if until is not None and re.search(until, text):
                break
        else:
            if until is not None:
                self.check(f"reply matching {until!r}", False, f"got {text[-200:]!r}")
        if b"\0" in data:
            self.check("no stray bytes in the output", False)
        return ANSI.sub("", data.decode("utf-8", "replace"))

    def write(self, data: bytes) -> None:
        while data:
            try:
                data = data[os.write(self.fd, data):]
            except BlockingIOError:
                time.sleep(0.005)

    def line(self, s: str, until=None, timeout=20.0) -> str:
        self.write(s.encode() + b"\r\n")
        return self.read(until, timeout=timeout)

    def check(self, name: str, ok: bool, detail: str = "") -> None:
        print(("ok    " if ok else "FAIL  ") + name + (f"  ({detail})" if detail else ""), flush=True)
        self.failures += not ok

    def menu(self) -> None:
        """Back to the main menu from anywhere, while unlocked."""
        for _ in range(6):
            if "== Main menu ==" in self.line("cancel", PROMPT):
                return
        self.check("main menu", False)

    def steps(self, *answers: str) -> str:
        out = ""
        for a in answers:
            out = self.line(a, PROMPT)
        return out


# Every screen ends with a question.
PROMPT = r"[^\n]: $"


def timed(b: Board, s: str, until: str):
    start = time.time()
    out = b.line(s, until, timeout=60)
    return out, time.time() - start


def main() -> None:
    erase = "--erase" in sys.argv
    b = Board([a for a in sys.argv[1:] if not a.startswith("--")][0])
    screen = b.open()
    b.check("banner on connect", "ZeroVault" in screen)
    if "Welcome!" not in screen:
        if not erase:
            sys.exit("The board is not empty. Screen says:\n" + screen +
                     "\nAdd --erase only if nothing on it matters.")
        print("      storage was: " + ("other software's data" if "other data" in screen else "in use"))
        if "== Main menu ==" in screen:  # no PIN
            b.steps("6", "8")
        else:
            b.line("erase" if "PIN or password" in screen else "1", r"do it: $")
        out, t = timed(b, "ERASE", PROMPT)
        b.check("erase", "Everything is erased" in out, f"{t:.1f} s")
        b.check("CR+LF is one Enter", b.read(None, timeout=0.5) == "")

    # First run without a PIN
    out, t = timed(b, "2", PROMPT)
    b.check("set up without a PIN", "All set" in out, f"{t:.1f} s")
    b.close()
    time.sleep(1)
    screen = b.open()
    b.check("opens without asking", "== Main menu ==" in screen)
    b.steps("6", "1", PIN1)
    out, t = timed(b, PIN1, PROMPT)
    b.check("set a PIN later", "New PIN saved" in out, f"{t:.1f} s")

    # Vaults and passwords
    b.menu()
    out = b.steps("1", "n", "Test vault")
    b.check("new vault", "== Test vault ==" in out)
    for i in range(12):
        out = b.steps("a", f"Site {i}", f"user{i}@example.com", "3", f"pw-{i}-{'x' * 40}")
        if i == 0:
            b.check("add", "Saved." in out and f"\r\n\r\npw-0-{'x' * 40}\r\n\r\n" in out)
        b.steps("0")
    out = b.steps("a", "Made up", "", "1")
    b.check("make a strong password", re.search(r"Password:\r\n\r\n\S{16}\r\n\r\n", out) is not None)
    out = b.steps("0")
    b.check("list has pages", "(1-8 of 13)" in out)
    b.menu()
    out = b.steps("2", "site 3", "1")
    b.check("search and open", f"\r\npw-3-{'x' * 40}\r\n" in out)
    b.menu()
    b.write(b"3\n")
    b.check("LF only", "Make a password" in b.read(PROMPT))
    b.write(b"0\r")
    b.check("CR only", "Main menu" in b.read(PROMPT))
    b.write(b"99\x7f\x7f3\r\n")
    b.check("backspace", "Make a password" in b.read(PROMPT))
    b.menu()
    b.steps("2")
    b.check("whole lines are not repeated", "zebra" not in b.steps("zebra"))
    b.steps("0", "2")
    b.write(b"zeb")
    b.check("single keys are shown", b.read(None) == "zeb")
    b.line("", PROMPT)
    b.menu()

    # Lights must not get in the way
    b.steps("5", "14")
    out = b.read(None, quiet=6, timeout=12)
    b.check("the show names its lights", "~ " in out)
    b.check("menus work while lights run", "== Main menu ==" in b.steps("0"))
    b.steps("5", "x", "0")

    # Backup
    done = r"your backup\.[\s\S]*number: $"
    b.steps("4")
    out, t = timed(b, "1", done)
    m = re.search(r"-----BEGIN.*?-----END[^\n]*\n", out, re.S)
    b.check("backup", m is not None, f"{t:.1f} s")
    backup = m.group(0) if m else ""
    same = True
    for _ in range(100):
        b.steps("4")
        same = same and backup in b.line("1", done)
    b.check("100 more backups are identical", same)

    # Lock on disconnect
    b.close()
    time.sleep(1)
    screen = b.open()
    b.check("locks on disconnect", "PIN or password:" in screen and "Main menu" not in screen)
    out, t = timed(b, "not the right one", PROMPT)
    b.check("wrong PIN", "Wrong PIN" in out, f"{t:.1f} s")
    time.sleep(1.2)
    out, t = timed(b, PIN1, PROMPT)
    b.check("unlock", "== Main menu ==" in out, f"{t:.1f} s")

    # Change the PIN
    b.steps("6", "1", PIN1, PIN2)
    out, t = timed(b, PIN2, PROMPT)
    b.check("change the PIN", "New PIN saved" in out, f"{t:.1f} s")
    b.menu()
    b.steps("7")
    b.check("old PIN refused", "Wrong PIN" in b.steps(PIN1))
    time.sleep(1.2)
    b.check("new PIN works", "== Main menu ==" in b.steps(PIN2))

    # Restore the older backup
    b.steps("4")
    b.line("2", r"type 'cancel'\.\s+$")
    start = time.time()
    b.write(backup.encode())
    out = b.read(r"of the backup: $")
    t = time.time() - start
    b.check("paste backup", "Got the whole backup" in out and t < 2, f"{len(backup)} bytes in {t:.1f} s")
    b.check("backup opens", "It has 13 passwords" in b.steps(PIN1))
    out, t = timed(b, "yes", PROMPT)
    b.check("restore", "Restored 13 passwords" in out, f"{t:.1f} s")

    # Auto-lock
    b.steps("6", "2", "1", "0")
    start = time.time()
    out = b.read(r"nobody typed", timeout=75)
    b.check("locks after 1 idle minute", "nobody typed" in out, f"{time.time() - start:.0f} s")

    if "--keep" in sys.argv:
        print("Left in place: a vault with PIN:", PIN1)
    else:
        b.read(None)
        b.steps("erase")
        b.check("final erase", "Everything is erased" in b.steps("ERASE"))
    b.close()
    sys.exit(1 if b.failures else 0)


main()
