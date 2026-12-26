# ZeroVault design notes

## Toolchain

| | |
|---|---|
| Core | earlephilhower/arduino-pico 6.5.0 |
| FQBN | `rp2040:rp2040:waveshare_rp2040_zero:flash=2097152_131072,freq=200,opt=Optimize2,usbstack=picosdk` |
| Crypto | Monocypher 4.0.3, unmodified, in `firmware/zerovault/src/third_party` |

Every option is spelled out because this board's defaults include **no** filesystem
region. Firmware built without it refuses to start rather than write to flash.
200 MHz is the core's default for this board.

## Flash layout

```
0x10000000  firmware, up to 0x101DF000 (linker limit)
0x101DF000  core filesystem region, 128 KiB, used raw
  +0x00000  vault slot A, 48 KiB
  +0x0C000  vault slot B, 48 KiB
  +0x18000  device preferences, 2 x 4 KiB, written in turn
  +0x1A000  unused
0x101FF000  core EEPROM sector, unused
```

The addresses come from the linker symbols `_FS_start` and `_FS_end`. The linker
refuses an image that reaches `_FS_start`. `tools/check_layout.py` then reads the
map file and every block of the `.uf2`, and fails the build if any address falls
inside the region. The same check shows that updating the firmware leaves the
vault alone.

## RAM

| Item | Bytes |
|---|---|
| Argon2 work area, reused for staging | 131,072 |
| Ciphertext or decoded backup | 25,728 |
| Entries (100) | about 24,900 |
| Everything else that is static, core and USB included | about 15,000 |
| **Static total** | **196,652 of 262,144** |
| Left for the heap | 65,492 |

Secrets never go on the heap. The stack has its own 8 KiB. The deepest path,
Argon2 inside an unlock, needs about 3.5 KiB by the compiler's own figures, plus
interrupts.

## Encrypted format, version 1

Flash slots and backups use the same bytes. Integers are little-endian.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `ZVLT` |
| 4 | 1 | version = 1 |
| 5 | 1 | algorithm = 1 (Argon2id, XChaCha20-Poly1305) |
| 6 | 1 | lanes = 1 |
| 7 | 1 | flags = 0 |
| 8 | 4 | Argon2 blocks (KiB), 8 to 128 |
| 12 | 4 | Argon2 passes, 1 to 400 |
| 16 | 16 | salt |
| 32 | 8 | sequence number |
| 40 | 24 | nonce: sequence number, then 16 random bytes |
| 64 | 4 | ciphertext length, a multiple of 1024, up to 25,600 |
| 68 | 12 | zero |
| 80 | n | ciphertext |
| 80+n | 16 | Poly1305 tag |
| 96+n | 32 | BLAKE2b-256 of everything before it |

- The 80-byte header is authenticated as additional data.
- The BLAKE2b checksum has no key. It only lets a locked device tell a complete
  slot from a half-written one. The Poly1305 tag provides the security.
- Bounds are checked before any derivation, so no header can exceed the work area
  or run without limit.

Plaintext: format (u16), entry count (u16), next id (u16), auto-lock minutes (u16),
32-byte random seed, then per entry an id (u16) and five fields, each a length byte
and its text. Zero padding to 1 KiB. The parser rejects anything out of place, even
though the data is authenticated.

## Saving

1. Serialize, encrypt, and check in RAM that the result decrypts.
2. Erase the slot that is not current, first sector first.
3. Program every page except the first.
4. Program the first page, which holds the header. The slot only counts from here.
5. Read back, compare every byte, verify the checksum, then make it current.

At boot the complete slot with the highest sequence number wins.

A passphrase change or a restore uses a fresh salt and key, saves as above, then
erases and rewrites the other slot too. If power fails between the two, the new
passphrase is already in force, and the seed refresh at the next unlock overwrites
the stale slot.

Interrupts are off, and the other core is parked, for one sector or page at a time.

**Wear.** Each unlock is one save, because it refreshes the seed. Slots alternate,
so flash rated for 100,000 erases per sector lasts about 200,000 saves: 27 years
at 20 a day.

## Randomness

A 32-byte pool is updated with keyed BLAKE2b. Inputs: ring-oscillator bits mixed
with ADC readings, every typed byte with its microsecond arrival time (hashed in
batches of up to 24, and at every line end), the seed from
the vault, and the board id (to make boards differ; not counted as entropy). Output
is ChaCha20 with fast key erasure, and fresh hardware noise goes in before every
request.

First run needs 128 credited bits, from typing only: at most 1 bit per character,
none for repeats and runs, at most 2 per distinct character, at most 24 per line,
and nothing for a line already seen. Hardware noise is mixed in but never credited.

## Boot states

| Flash contents | Behavior |
|---|---|
| Both slots erased | First run |
| At least one complete slot | Locked |
| ZeroVault data, no complete slot | "The vault can't be read": `restore` or `wipe` |
| Anything else, such as MicroPython files | "The vault area is not empty": `restore` or `wipe` |

## Bootloader and RAM

The RP2040 bootloader can read RAM over USB, and RAM survives entering it. The core
enters it when a host opens the port at 1200 baud, and has code for picotool's reset
request. The linker's `--wrap` option routes both calls through a routine that zeroes
all RAM, using registers only, and jumps to the ROM. Holding BOOT and tapping RESET
can't be intercepted, so locking has to leave nothing behind by itself.

The USB library keeps the last few hundred bytes sent and received in private
buffers. `hal/usb_scrub.cpp` learns their addresses, also through `--wrap`, and zeroes
whatever has been sent or read on every pass of the main loop. It must not touch a
packet that is still being sent: the library delays some to avoid RP2040 erratum E15,
and clearing those corrupts the output.

## Measured on a real board

RP2040-Zero, revision B2, 200 MHz, over USB to a Mac.

| | |
|---|---|
| Argon2id, 128 KiB | 29 passes chosen |
| Unlock, including the seed save | 1.2 s with 12 entries, 1.7 s with 100 full ones |
| Wrong passphrase | 1.0 s |
| Backup of 100 full entries | 32,636 bytes; prints in 0.1 s, pastes in 4.2 s |
| Restore of 100 full entries, after confirming | 2.2 s |
| 1,000 backups in a row | all identical |

RAM was read out through the bootloader after revealing a password, once while
unlocked with a USB bootloader request, and once after `lock` using a build without the
full wipe, which stands in for BOOT and RESET. Neither held the passphrase, the key, any
entry, or typed bytes. Neither flash slot opened with the previous passphrase.

## Differences from the original spec

1. `restore` is also offered at first run and when storage is damaged. Otherwise a
   replacement board would need a throwaway vault first.
2. LED brightness, LED color order and terminal color are stored outside the vault
   and saved when changed in `settings`, since the locked screen needs them. Light
   modes are saved only by `lights save`. Auto-lock time is inside the vault, where
   it can't be tampered with.
3. Passphrases can't start or end with a space when created, and spaces around them
   are ignored when unlocking, because phone keyboards add them. Stored passwords
   are never trimmed.
4. A passphrase can't begin with a word that works as a command while locked, such
   as `lights` or `help`. It would run the command instead of unlocking.
5. Commands and labels are echoed, so PuTTY and `screen` are usable. Passphrases and
   passwords are not, not even as `*`.
6. Control characters are rejected, and so are bidirectional overrides and zero-width
   characters, which can disguise what is on screen.
7. The 3-flash limit makes Morse slow: about 7 words a minute at full speed.
8. The delay after wrong passphrases (1 s doubling to 64 s) resets when unplugged.
   Storing it would wear the flash and wouldn't stop anyone who copies the flash.
9. `cancel` can't be stored as a field value, and neither can a password that is
   just `+`.
10. The saved light mode doesn't include Morse text, which might be private. A saved
    `morse` mode plays HELLO.
11. Added `menu`, `lights speed` and `lights bright`.
12. A failed save locks the device, so RAM and flash can't disagree. The last good
    vault is still there.

## Adding a light mode

Write one function in `led.cpp` and add one line to `kModes`, before `show`. The
tests measure the flash rate and brightness of every mode at every speed on their own.
