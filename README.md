# ZeroVault

A DIY password manager that runs on a Waveshare RP2040-Zero. Plug it into an
Android phone over USB-C, open a serial terminal app, type your passphrase, and
your passwords are there. No companion app, no Wi-Fi, no cloud.

It is an educational project. The cryptography is done properly, but the
hardware has real limits. Read
[What this does not protect against](#what-this-does-not-protect-against)
before you trust it with anything.

- Up to 100 entries with label, username, password, tag and note
- Argon2id and XChaCha20-Poly1305 from [Monocypher](https://monocypher.org)
- Password and passphrase generators, using the EFF large wordlist
- Encrypted text backups you can store anywhere
- Survives losing power in the middle of a save
- A demo mode with fake data for filming, and light shows on the onboard LED

**New to this? Start with the [user guide](USER_GUIDE.md).** It goes step by step and
assumes no experience.

## Flash it

**Flashing replaces whatever is on the board.** If it runs MicroPython or
CircuitPython, copy your files off first.

1. Hold **BOOT** and plug the board into a computer. If it is already plugged
   in, hold **BOOT**, tap **RESET**, then let go of **BOOT**.
2. A drive called `RPI-RP2` appears.
3. Copy `dist/zerovault.uf2` onto it. The drive disappears and the board
   restarts with a dim blue light.

Android can also do step 3 with a file manager, but a computer is less fiddly.

If the board ran other firmware before, ZeroVault may say **"The vault area is
not empty"**. It never overwrites data it doesn't recognise. Type `wipe`, then
`ERASE`, to start fresh.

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
   | Local echo | **off** | The app would show your passphrase as you type it |
   | Logging / save to file | **off** | Revealed passwords would be written to storage |
   | Newline (send) | CR+LF | CR or LF alone also work |
   | Timestamps | off | They get mixed into copied backups |
   | Baud rate | anything but 1200 | It has no effect, except that 1200 restarts the board into BOOT mode |

5. Connect. The banner and the `Passphrase:` prompt appear. If not, press Enter.

Turn off your keyboard's personalised suggestions, or use its incognito mode,
while typing secrets.

On a computer, PuTTY, `screen /dev/cu.usbmodem* 115200` and the Arduino Serial
Monitor (line ending "Both NL & CR") work too. A Mac may ask whether to allow the
accessory; until you do, the board has no serial port.

## First run

1. Read the warning and press Enter.
2. Type several lines of random keys until the bar is full. This is the main
   source of randomness for your keys, so really mash it.
3. Create a master passphrase of at least 12 characters, or type `generate` for
   six random words. **There is no recovery if you forget it.**
4. Add entries, then run `backup` and store the text somewhere else.

## Commands

Type a name or its menu number. `cancel` leaves any question without saving.

| # | Command | What it does |
|---|---|---|
| 1 | `list` | All entries, 10 at a time. Never shows passwords |
| 2 | `find <text>` | Search label, username and tag |
| 3 | `show <n>` | Details, password hidden |
| 4 | `reveal <n>` | Password alone on its own line, for copying |
| 5 | `add` | New entry; type a password or generate one |
| 6 | `edit <n>` | Enter keeps a value, `-` clears it, `+` generates a password |
| 7 | `del <n>` | Delete; asks you to type the label |
| 8 | `gen [length] [nosym] [noambig]` | Random password, 20 characters by default |
| 9 | `phrase [words]` | Random words, 6 by default |
| 10 | `passwd` | Change the master passphrase |
| 11 | `backup` | Print an encrypted backup |
| 12 | `restore` | Paste a backup and replace the vault |
| 13 | `settings` | Auto-lock, terminal color, LED brightness and color order |
| 14 | `lamp <color> [1-100]` | Use the LED as a light; `lamp off` |
| 15 | `lights` | List the light modes |
| 16 | `status` | Entries, version, uptime |
| 17 | `lock` | Lock now |
| 18 | `wipe` | Erase everything; asks you to type `ERASE` |
| | `menu`, `help`, `about`, `color on\|off` | |
| | `demo` | Fake data for videos; only while locked |

While locked, only `help`, `lamp`, `lights`, `demo`, `about`, `color` and `wipe`
work. Numbers stay attached to the same entries until the next `list` or `find`.

`nosym` leaves out symbols. `noambig` leaves out look-alikes such as `0`, `O`,
`1`, `l` and `I`.

### Sample session

```
=== ZeroVault ===
DIY password manager, v1.0.0
'help' lists commands.
Passphrase:
Checking...
Unlocked. 2 entries.
...
vault> add

New entry ('cancel' to stop)
Label: GitHub
Username (optional): alice@example.com
Type one, or press Enter to
generate one.
Password (hidden):
Enter = 20 characters. Or a length,
and 'nosym' or 'noambig', like: 16 nosym
Generate: 16 nosym
Generated 16 characters.
Tag (optional): dev
Note (optional): work
Saved as number 3.
vault> reveal 3

Password for GitHub:

cjNt5lqaw7VUjQwV

Clear your terminal and clipboard when
you are done.
Press Enter to hide it:
```

### Lights

`lights 3` or `lights candle` starts a mode, `lights next` steps through them,
`lights off` stops. Modes: rainbow, breathe, candle, fire, ocean, aurora, sunset,
cyberpunk, matrix, heartbeat, police, morse, party, show.

```
lights breathe blue 5 40     color, speed 1-10, brightness 1-100
lights morse SOS             blink your own text
lights show                  every mode for 5 seconds, for filming
lights save on               remember this mode, play it at power-on
```

No mode flashes more than 3 times a second at any speed, and brightness is
capped. If `lamp red` looks green, change the color order in `settings`.

| LED | Meaning |
|---|---|
| Dim blue | Locked |
| Pulsing purple | Collecting randomness, or working out the key |
| Green | Unlocked |
| Blinking amber | Saving. **Do not unplug** |
| Red flash | Wrong passphrase or another error |

## Backups

**Keep an encrypted backup, and don't make this the only copy of important
passwords.** Small boards get lost, washed and fried.

`backup` prints text from a BEGIN line to an END line. Copy all of it, both lines
included, into a file or note. It is encrypted, so where you keep it is not
critical, but it is only as strong as your passphrase.

A backup opens only with the passphrase you were using **when you made it**.
`restore` also works on a brand new board, and that board then uses the backup's
passphrase. Test a restore once, before you need it.

## What this does not protect against

**Someone who has the board.** The RP2040 has no secure boot and no protected
storage. Anyone holding it can:

- copy the encrypted vault in seconds and guess passphrases on fast computers
  for as long as they like. The increasing delay after wrong passphrases only
  slows guessing through the terminal; it does nothing here, and it resets when
  the board is unplugged. Argon2id makes each guess slower, but this chip only
  has room for 128 KiB of memory, far less than password managers on phones and
  computers use. **Your passphrase is the real protection.** Six random words
  are a good choice; a short or clever one is not.
- replace the firmware with a version that steals your passphrase the next time
  you type it. If the board has been out of your sight, consider that possible.
- grab it while it is **unlocked**. RESET and BOOT together start a bootloader
  that can read what is left in memory, including the key. ZeroVault clears its
  memory when that is requested over USB, but it can't detect the buttons. Lock
  it, or unplug it, before you put it down. Locking clears the key, the entries
  and the USB buffers.

**A compromised phone, computer or keyboard.** It sees everything you type and
everything shown, including the master passphrase.

**Traces in the terminal.** Passwords can remain in the app's scrollback, in logs
and on the clipboard. Hiding a password only pushes it off screen. Clear the
terminal and the clipboard yourself.

**Weak randomness.** The RP2040 has no certified random number generator.
ZeroVault hashes together ring-oscillator bits, ADC noise, what you type and when
you type it, and a seed kept inside the encrypted vault. Only your typing counts
towards the first-run progress bar, and even that is an estimate. This design is
reasonable, but nobody has certified it.

**Mistakes in the project.** It has not been independently audited.

**Rollback.** Someone who can write the flash can put back an older copy of your
own vault, and the board can't tell.

## How it works

- The passphrase goes through Argon2id (128 KiB, with as many passes as fit in
  about a second and a half, measured on your board) to make a 256-bit key.
- The whole vault, labels included, is encrypted with XChaCha20-Poly1305 and
  padded to 1 KiB steps. Every save uses a new nonce.
- Two copies are kept. A save writes the older one, checks it, and only then uses
  it, so pulling the plug leaves the previous vault working.
- Changing the passphrase rewrites both copies. Older **backups** still open with
  the old passphrase; delete them if that matters.
- It locks after 2 idle minutes (adjustable) and as soon as the terminal
  disconnects, and wipes the key and entries from memory.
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

## Credits

- [Monocypher](https://monocypher.org) 4.0.3 by Loup Vaillant and contributors,
  BSD-2-Clause or CC0
- [EFF large wordlist](https://www.eff.org/dice), Electronic Frontier Foundation,
  Creative Commons Attribution
- [arduino-pico](https://github.com/earlephilhower/arduino-pico) by Earle F.
  Philhower, III
- WS2812 PIO program from Raspberry Pi's pico-examples, BSD-3-Clause
