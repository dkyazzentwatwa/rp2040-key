# On-device checklist

Use a throwaway passphrase and fake entries until all of this passes.

`python3 -I tools/board_test.py PORT` covers the parts marked **auto**. It wipes the
board at the end. It passed on a Mac on 2026-12-25.

## Board and LED
- [ ] After flashing, the LED is dim blue
- [ ] `lamp red` is red and `lamp green` is green. If swapped, use `settings`, 4
- [ ] Purple pulses smoothly while unlocking; amber blinks while saving
- [ ] Wrong passphrase flashes red
- [ ] `lights show`: every mode looks right, low-brightness fades are smooth
- [ ] `lights breathe 5 100` for 10 minutes: the board is warm at most

## Android phone
- [ ] Connects with a C-to-C cable, or with an OTG adapter and an A-to-C cable
- [ ] Banner appears on connect; pressing Enter shows it again
- [ ] With local echo off, the passphrase is never visible
- [ ] No line wraps badly in portrait
- [ ] Long-press on a revealed password selects exactly the password
- [ ] Enter pushes the password off screen
- [ ] `backup` can be copied whole; pasting it back into `restore` works
- [ ] Switching apps for a minute behaves sensibly, and disconnecting locks
- [ ] Turning the screen off: note whether the phone keeps the connection

## Other terminals
- [ ] PuTTY: backspace works, passwords are not echoed
- [ ] `screen`: same
- [ ] Arduino Serial Monitor: commands work, no double prompts

## Safety
- [x] **auto** Create, add, list, find, reveal, backup, restore, change passphrase
- [x] **auto** Locks on disconnect and when idle
- [ ] Pull the plug during the amber blink, several times. The vault always unlocks,
      with either the old or the new contents
- [ ] Pull the plug during `passwd`. Either the old or the new passphrase works
- [x] Flash the same `.uf2` again. The vault still unlocks
- [x] 100 entries at maximum length: save, back up, restore, unlock
- [x] No secrets in RAM after locking, or after a USB bootloader request
- [ ] `demo` shows `[DEMO]`, and the real vault is unchanged afterwards
- [ ] Restore your backup onto a second board
