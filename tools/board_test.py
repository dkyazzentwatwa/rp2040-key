#!/usr/bin/env python3
"""Exercise a real board over USB, using throwaway data.

Usage: python3 -I tools/board_test.py PORT [--erase]

It creates, changes and finally WIPES a vault. It refuses to start if the board
already holds one. --erase allows it to clear a storage area that holds data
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

PASS1 = "throwaway test passphrase one"
PASS2 = "different throwaway passphrase two"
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

    def entropy(self) -> None:
        for _ in range(20):
            noise = base64.b32encode(os.urandom(25)).decode().lower()
            if "collected" in self.line(noise, r"(Random keys: |collected.)"):
                return


VAULT = r"vault> $"


def timed(b: Board, s: str, until: str):
    start = time.time()
    out = b.line(s, until, timeout=60)
    return out, time.time() - start


def main() -> None:
    erase = "--erase" in sys.argv
    b = Board([a for a in sys.argv[1:] if not a.startswith("--")][0])
    screen = b.open()
    b.check("banner on connect", "ZeroVault" in screen)
    if "New device" not in screen:
        if not erase:
            sys.exit("The board is not empty. Screen says:\n" + screen +
                     "\nAdd --erase only if nothing on it matters.")
        foreign = "not empty" in screen
        print("      storage was: " + ("other firmware's data" if foreign else "a vault or damaged"))
        b.line("wipe", r"go ahead: $")
        out, t = timed(b, "ERASE", r"'restore': $")
        b.check("wipe", "Everything erased" in out, f"{t:.1f} s")
        b.check("CR+LF is one Enter", "Create your" not in b.read(None, timeout=0.5))

    # First run
    b.line("", r"Random keys: $")
    b.entropy()
    b.read(None)
    b.line(PASS1, r"again \(hidden\): $")
    out, t = timed(b, PASS1, VAULT)
    b.check("create vault", "Vault created" in out, f"{t:.1f} s with calibration")
    status = b.line("status", VAULT)
    print("      " + " | ".join(l for l in status.splitlines() if "Key setup" in l or "Free RAM" in l))

    # Entries
    for i in range(12):
        for s in ("add", f"Site {i}", f"user{i}@example.com", f"pw-{i}-{'x' * 40}", "tag", "note"):
            out = b.line(s, r"(: |vault> )$")
        if i == 0:
            b.check("add", "Saved" in out)
    out = b.line("list", r"command: $")
    b.check("list pages", "10 of 12" in out)
    b.line("q", VAULT)
    b.line("find site 3", VAULT)
    out = b.line("reveal 1", r"hide it: $")
    b.check("find and reveal", f"\r\npw-3-{'x' * 40}\r\n" in out)
    b.line("", VAULT)
    b.write(b"status\n")
    b.check("LF only", "Entries" in b.read(VAULT))
    b.write(b"status\r")
    b.check("CR only", "Entries" in b.read(VAULT))
    b.write(b"statux\x7fs\r\n")
    b.check("backspace", "Entries" in b.read(VAULT))

    # Lights must not get in the way
    b.line("lights show", VAULT)
    out = b.read(None, quiet=6, timeout=12)
    b.check("lights show announces modes", "~ " in out)
    b.check("commands work while lights run", "Entries" in b.line("status", VAULT))
    b.line("lights off", VAULT)

    # Backup
    out, t = timed(b, "backup", r"even if you change it later\.\s+vault> $")
    m = re.search(r"-----BEGIN.*?-----END[^\n]*\n", out, re.S)
    b.check("backup", m is not None, f"{t:.1f} s")
    backup = m.group(0) if m else ""
    same = all(backup in b.line("backup", r"later\.\s+vault> $") for _ in range(100))
    b.check("100 more backups are identical", same)

    # Lock on disconnect
    b.close()
    time.sleep(1)
    screen = b.open()
    b.check("locks on disconnect", "Passphrase:" in screen and "vault>" not in screen)
    out, t = timed(b, "not the right one", r"Passphrase: $")
    b.check("wrong passphrase", "Wrong passphrase" in out, f"{t:.1f} s")
    time.sleep(1.2)
    out, t = timed(b, PASS1, VAULT)
    b.check("unlock", "12 entries" in out, f"{t:.1f} s")

    # Passphrase change
    b.line("passwd", r"\(hidden\): $")
    b.line(PASS1, r"New passphrase \(hidden\): $")
    b.line(PASS2, r"again \(hidden\): $")
    out, t = timed(b, PASS2, VAULT)
    b.check("change passphrase", "Passphrase changed" in out, f"{t:.1f} s")
    b.line("lock", r"Passphrase: $")
    b.check("old passphrase refused", "Wrong" in b.line(PASS1, r"Passphrase: $"))
    time.sleep(1.2)
    b.check("new passphrase works", "12 entries" in b.line(PASS2, VAULT))

    # Restore the older backup
    if "Random keys" in b.line("restore", r"(Random keys: |to stop\.\s+)$"):
        b.entropy()
        b.read(None, timeout=1)
    start = time.time()
    b.write(backup.encode())
    out = b.read(r"\(hidden\): $")
    t = time.time() - start
    b.check("paste backup", "received and complete" in out and t < 2, f"{len(backup)} bytes in {t:.1f} s")
    b.line(PASS1, r"go ahead: $")
    out, t = timed(b, "RESTORE", VAULT)
    b.check("restore", "Restored 12 entries" in out, f"{t:.1f} s")

    # Auto-lock
    b.line("settings", r"done: $")
    b.line("1", r"60: $")
    b.line("1", r"done: $")
    b.line("", VAULT)
    start = time.time()
    out = b.read(r"no activity", timeout=75)
    b.check("auto-lock after 1 minute", "no activity" in out, f"{time.time() - start:.0f} s")

    if "--keep" in sys.argv:
        print("Left in place: a vault with passphrase:", PASS1)
    else:
        b.line("wipe", r"go ahead: $")
        b.check("final wipe", "Everything erased" in b.line("ERASE", r"'restore': $"))
    b.close()
    sys.exit(1 if b.failures else 0)


main()
