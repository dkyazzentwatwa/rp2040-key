# ZeroVault

<p align="center">
  <img src="docs/images/board-and-phone.jpg" height="420" alt="An RP2040-Zero board with its blue light on, next to an Android phone running a serial terminal app">
  <img src="docs/images/vault-menu.jpg" height="420" alt="ZeroVault's demo on the phone, showing a list of vaults and the passwords in the Email vault">
</p>

A DIY password manager that runs on a Waveshare RP2040-Zero. Plug it into an
Android phone over USB-C, open a serial terminal app, and pick from a menu. No
companion app, no Wi-Fi, no cloud.

It is an educational project. The cryptography is done properly, but the
hardware has real limits. Read
[What this does not protect against](#what-this-does-not-protect-against)
before you trust it with anything, and keep a backup. Nobody has audited it, and
[CHECKLIST.md](CHECKLIST.md) shows what hasn't been tested on a real board yet.

- Simple numbered menus, with nothing to memorize
- Up to 100 passwords, sorted into vaults you name
- Makes strong passwords for you
- Optional PIN or password
- Argon2id and XChaCha20-Poly1305 from [Monocypher](https://monocypher.org)
- Text backups you can store anywhere
- Survives losing power in the middle of a save
- A demo mode with fake data for filming, and light shows on the onboard LED

**[Download the latest version](https://github.com/dkyazzentwatwa/rp2040-key/releases/latest)**

**New to this? Start with the [user guide](USER_GUIDE.md).** It goes step by step and
assumes no experience.

## Flash it

**Flashing replaces whatever is on the board.** If it runs MicroPython or
CircuitPython, copy your files off first.

1. Hold **BOOT** and plug the board into a computer. If it is already plugged
   in, hold **BOOT**, tap **RESET**, then let go of **BOOT**.
2. A drive called `RPI-RP2` appears.
3. Copy [`zerovault.uf2`](https://github.com/dkyazzentwatwa/rp2040-key/releases/latest) onto it. The drive disappears and the board
   restarts with a dim blue light.

Android can also do step 3 with a file manager, but a computer is less fiddly.

If the board ran other firmware before, ZeroVault may say **"This board has other
data on it"**. It never overwrites data it doesn't recognise. Pick 1 and type
`ERASE` to start fresh.

**Updating** works the same way and keeps your vault: the `.uf2` only writes the
firmware area, and `make firmware` checks that. Make a backup first anyway.
Tools that erase the whole chip, such as `flash_nuke.uf2`, do erase the vault.

## Set up your Android phone

1. Install **Serial USB Terminal** by Kai Morich.
2. Plug in the board. If nothing happens, turn on **USB OTG** in the phone's
   settings; some phones hide it or switch it off again after a while.
3. If a C-to-C cable doesn't work, use a **USB-C OTG adapter with an A-to-C
   cable**. Many small boards don't identify themselves properly over C-to-C.
4. In the app's settings (names vary a little between versions):

   | Setting | Value | Why |
   |---|---|---|
   | DTR | on when connected | Without it the board can't tell you're there and prints nothing |
   | Local echo | **off** | The app would show your PIN as you type it |
   | Logging / save to file | **off** | Revealed passwords would be written to storage |
   | Newline (send) | CR+LF | CR or LF alone also work |
   | Timestamps | **off** | They clutter every line and get mixed into copied backups |
   | Baud rate | anything but 1200 | It has no effect, except that 1200 restarts the board into BOOT mode |

5. Connect. `== ZeroVault ==` appears. If not, send an empty line.

Turn off your keyboard's personalised suggestions, or use its incognito mode,
while typing secrets.

On a computer, PuTTY, `screen /dev/cu.usbmodem* 115200` and the Arduino Serial
Monitor (line ending "Both NL & CR") work too. A Mac may ask whether to allow the
accessory; until you do, the board has no serial port.

## Using it

On first use it asks whether you want a PIN or password. After that, everything is
a menu:

```
== Main menu ==
1 My vaults
2 Search
3 Make a password
4 Backup
5 Lights
6 Settings
7 Lock
Type a number:
```

`0` goes back, an empty line shows the menu again, and `cancel` leaves a question.
Opening a password shows it on a line of its own, for copying:

```
== Gmail ==
Username: alex@example.com
Password:

not-a-real-password-1

E Edit
D Delete
0 Back (hides the password)
Type a letter or 0:
```

At the PIN prompt you can also type `help`, `demo`, `lights`, `about` or `erase`.
The [user guide](USER_GUIDE.md) covers every screen.

**Without a PIN** the board opens for anyone who plugs it in, and its backups can be
read by anyone who has them. The data is still stored in the encrypted format, but
with no secret, that protects nothing.

**Lights.** No mode flashes more than 3 times a second at any speed, and brightness
is capped.

| LED | Meaning |
|---|---|
| Dim blue | Locked |
| Pulsing purple | Working out the key |
| Green | Open |
| Blinking amber | Saving. **Do not unplug** |
| Red flash | Wrong PIN or another error |

## Backups

**Keep an encrypted backup, and don't make this the only copy of important
passwords.** Small boards get lost, washed and fried.

A backup is text from a BEGIN line to an END line. Copy all of it, both lines
included, into a file or note. It is only as well protected as your PIN or password
is hard to guess: treat a backup made with a short PIN, or none, as readable.

A backup opens only with the PIN you were using **when you made it**. Restoring also
works on a brand new board, and that board then uses the backup's PIN. Test a restore
once, before you need it.

## What this does not protect against

**Someone who has the board.** The RP2040 has no secure boot and no protected
storage. Anyone holding it can:

- copy the encrypted data in seconds and guess PINs on a fast computer for as long as
  they like. The growing delay after a wrong PIN only slows guessing through the
  terminal; it does nothing here, and it resets when the board is unplugged.
  Argon2id makes each guess slower, but this chip only has room for 128 KiB of
  memory, far less than password managers on phones and computers use. **A short PIN
  falls quickly to this.** It takes some skill, and a PIN is enough against someone
  who merely finds the board. If you want protection against more than that, use
  several random words.
- replace the firmware with a version that steals your PIN the next time
  you type it. If the board has been out of your sight, consider that possible.
- grab it while it is **unlocked**. RESET and BOOT together start a bootloader
  that can read what is left in memory, including the key. ZeroVault clears its
  memory when that is requested over USB, but it can't detect the buttons. Lock
  it, or unplug it, before you put it down. Locking clears the key, the entries
  and the USB buffers.

**A compromised phone, computer or keyboard.** It sees everything you type and
everything shown, including your PIN.

**Traces in the terminal.** Passwords can remain in the app's scrollback, in logs
and on the clipboard. Hiding a password only pushes it off screen. Clear the
terminal and the clipboard yourself.

**Weak randomness.** The RP2040 has no certified random number generator.
ZeroVault hashes together ring-oscillator bits, ADC noise, what you type and when
you type it, and a seed kept with your passwords. Keys and generated passwords rely
mostly on the ring oscillator and the ADC. This is a common approach on this chip,
but nobody has certified or measured its quality here.

**Mistakes in the project.** It has not been independently audited.

**Rollback.** Someone who can write the flash can put back an older copy of your
own vault, and the board can't tell.

## How it works

- The PIN or password goes through Argon2id (128 KiB, with as many passes as fit in
  about a second and a half, measured on your board) to make a 256-bit key.
- Everything, names included, is encrypted with XChaCha20-Poly1305 and
  padded to 1 KiB steps. Every save uses a new nonce.
- Two copies are kept. A save writes the older one, checks it, and only then uses
  it, so pulling the plug leaves the previous vault working.
- Changing the PIN rewrites both copies. Older **backups** still open with
  the old PIN; delete them if that matters.
- It locks after 5 idle minutes (adjustable) and as soon as the terminal
  disconnects, and wipes the key and entries from memory.
- The device doesn't repeat whole lines, because phone apps already show them. Keys
  arriving one at a time, as from PuTTY, are echoed, but never in a PIN or password.
- LED and color settings are stored unencrypted, because they work while locked.

[PLAN.md](PLAN.md) has the exact formats, memory budget and design decisions.

## Build it yourself

You need [`arduino-cli`](https://arduino.github.io/arduino-cli/), Python 3 and a
C++20 compiler.

```
arduino-cli core install rp2040:rp2040@6.5.0 --additional-urls https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json
make test        # native tests, with address and undefined-behavior sanitizers
make firmware    # builds dist/zerovault.uf2 and checks the flash layout
```

Build with `make`, not the Arduino IDE: the build passes linker options that the
IDE doesn't, and stops with an "undefined reference" error without them.

`tools/board_test.py` runs an automatic test on a real board. It erases the board
when it finishes. [CHECKLIST.md](CHECKLIST.md) covers what needs a person.

## License

ZeroVault is under the [MIT license](LICENSE). The parts listed below keep their own
licenses.

## Credits

- [Monocypher](https://monocypher.org) 4.0.3 by Loup Vaillant and contributors,
  [BSD-2-Clause or CC0](firmware/zerovault/src/third_party/monocypher/LICENCE.md)
- [EFF large wordlist](https://www.eff.org/dice), Electronic Frontier Foundation,
  Creative Commons Attribution
- [arduino-pico](https://github.com/earlephilhower/arduino-pico) by Earle F.
  Philhower, III
- WS2812 PIO program from Raspberry Pi's pico-examples,
  [BSD-3-Clause](firmware/zerovault/src/third_party/pico-examples/LICENSE.txt)
