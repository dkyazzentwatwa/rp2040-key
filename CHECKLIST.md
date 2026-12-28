# On-device checklist

Use a throwaway PIN and fake passwords until all of this passes.

**Version 2.0 has passed the tests on a computer, but nothing below has been repeated on a
board since version 1.0.**

`python3 -I tools/board_test.py PORT` covers the parts marked **auto**. It erases
the board at the end.

## Board and LED
- [ ] After flashing, the LED is dim blue
- [ ] A red lamp (Lights, L) is red and a green one is green. If not, use Settings, 4
- [ ] Purple pulses smoothly while unlocking; amber blinks while saving
- [ ] A wrong PIN flashes red
- [ ] Lights, 14 (show): every mode looks right, low-brightness fades are smooth
- [ ] Lights, 2 (breathe) at brightness 100 for 10 minutes: the board is warm at most

## Android phone
- [ ] Connects with a C-to-C cable, or with an OTG adapter and an A-to-C cable
- [ ] The first menu appears on connect; sending an empty line shows it again
- [ ] No stray codes such as `[1;36m`, and nothing typed appears twice
- [ ] Without a PIN, it goes straight to the main menu
- [ ] With local echo off, the PIN is never visible
- [ ] No line wraps badly in portrait
- [ ] Long-press on a password selects exactly the password
- [ ] `0` pushes the password off screen
- [ ] A backup can be copied whole, and pasting it back restores it
- [ ] Switching apps for a minute behaves sensibly, and disconnecting locks
- [ ] Turning the screen off: note whether the phone keeps the connection

## Other terminals
- [ ] PuTTY: backspace works, normal typing is shown, PINs and passwords are not
- [ ] `screen`: same
- [ ] Arduino Serial Monitor: menus work, no double prompts

## Safety
- [ ] **auto** Set up, vaults, add, search, open, backup, restore, change PIN
- [ ] **auto** Locks on disconnect and when idle
- [ ] Pull the plug during the amber blink, several times. The vault always unlocks,
      with either the old or the new contents
- [ ] Pull the plug while changing the PIN. Either the old or the new one works
- [ ] Flash the same `.uf2` again. The vault still unlocks
- [ ] 100 entries at maximum length: save, back up, restore, unlock
- [ ] No secrets in RAM after locking, or after a USB bootloader request
- [ ] A vault made with version 1.0 opens, with its tags as vaults
- [ ] The demo shows `[DEMO]`, and the real vault is unchanged afterwards
- [ ] Restore your backup onto a second board
