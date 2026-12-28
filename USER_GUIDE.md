# ZeroVault user guide

ZeroVault is a tiny board that keeps your passwords. Plug it into your phone, pick from
a menu, and copy the password you need. You never have to remember a command.

**Contents**

1. [Before you start](#1-before-you-start)
2. [Put ZeroVault on the board](#2-put-zerovault-on-the-board)
3. [Connect your phone](#3-connect-your-phone)
4. [First-time setup](#4-first-time-setup)
5. [Using it](#5-using-it)
6. [Back up and restore](#6-back-up-and-restore)
7. [Demo](#7-demo)
8. [Lights](#8-lights)
9. [Settings](#9-settings)
10. [When something goes wrong](#10-when-something-goes-wrong)
11. [Staying safe](#11-staying-safe)

## 1. Before you start

You need:

- a Waveshare RP2040-Zero board
- a computer, once, to install ZeroVault
- an Android phone with USB-C, and a cable that carries data (some only charge)
- the free app **Serial USB Terminal** by Kai Morich

This is a hobby project and nobody has audited it. Don't make it the only place you keep
an important password.

## 2. Put ZeroVault on the board

**If the board has other software on it, this replaces it.** Updating ZeroVault keeps
your passwords.

1. Download `zerovault.uf2` from the [latest release](https://github.com/dkyazzentwatwa/rp2040-key/releases/latest).
2. Hold the **BOOT** button while you plug the board into the computer.
3. A drive named `RPI-RP2` appears. Copy `zerovault.uf2` onto it.
4. The drive disappears by itself. That is normal. The light turns dim blue.

## 3. Connect your phone

1. Install **Serial USB Terminal**.
2. Open its settings and change these. Names can differ a little between versions.

   | Setting | Set it to | Why |
   |---|---|---|
   | Timestamps | **Off** | Otherwise every line starts with the time |
   | Local echo | **Off** | Otherwise your PIN shows on screen |
   | Saving a log | **Off** | Otherwise your passwords end up in a file |
   | Newline, for Send | CR+LF | This is usually set already |

3. Plug in the board and allow access if Android asks.
4. Tap the plug icon to connect. You should see `== ZeroVault ==`.

**How to answer:** type in the box at the bottom, then tap the send arrow. Sending an
empty box shows the menu again.

## 4. First-time setup

```
== ZeroVault ==

Welcome! Let's set it up.
Protect it with a PIN or password?

1 Yes, choose a PIN or password
2 No, open it without asking
3 Restore a backup
4 Just show me the demo
Type a number:
```

- **1** asks for a PIN or password, twice. Use at least 4 letters or numbers.
  **If you forget it, there is no way to get your passwords back.**
- **2** skips the PIN. Anyone who plugs the board in can see your passwords. You can add
  a PIN later in the settings.

That's all. You are now at the main menu.

## 5. Using it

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

Type a number or letter from the menu. **`0` always goes back.** When it asks you to type
something, such as a name, send `cancel` to go back instead.

### Vaults

A vault is a folder with a name, such as Email, Work or Games. You start with one called
"My passwords". Pick **1 My vaults** to see them, then a number to open one, or **N** to
make a new one.

```
== My vaults ==
1 My passwords (0)
2 Email (1)

N New vault
0 Back
Type a number to open, or N:
```

Inside a vault, **R** renames it and **D** deletes it, along with every password in it.

### Add a password

Open a vault and pick **A**. It asks for a name, then a username, then this:

```
Password:
1 Make a strong one for me
2 Make one without symbols
3 I'll type my own
Type a number:
```

Pick **1** to get a random 16-character password. Use **2** for websites that don't allow
symbols. It is saved and shown right away, ready to copy.

### See and copy a password

Open a vault and pick the password's number:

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

Press and hold the password to copy it, then send `0`. That pushes it off the screen, but
**scrolling back still shows it**. The trash icon in the app clears the screen.

**E** changes the name, username, password or note, or moves it to another vault.

### Search

Pick **2 Search** and type part of a name, username or vault name.

### Make a password

Pick **3 Make a password** if you only want a new password:

```
== Make a password ==
1 Strong (16 characters)
2 Extra long (24 characters)
3 No symbols (16 characters)
4 Easy to type (4 words)
0 Back
Type a number:
```

Send **S** afterwards to save it in a vault. If you don't, it is forgotten.

### Lock it

Pick **7 Lock**, or just unplug it. It also locks after 5 minutes without typing.
**Don't unplug it while the light blinks amber.** That means it is saving.

## 6. Back up and restore

Boards get lost and broken, so make a backup after you add something important.

**To back up:** pick **4 Backup**, then **1**. Copy everything from the `BEGIN` line to
the `END` line, both included, and save it somewhere else, such as in a file or note.

- With a PIN, the backup is encrypted and opens with the PIN you had when you made it.
  A short PIN can be guessed, so still keep the backup private.
- **Without a PIN, anyone who gets the text can read your passwords.** Set one first.

**To restore:** pick **4 Backup**, then **2**. On a new board, pick **3** on the welcome
screen. Paste the whole backup and send it, type its PIN, and send `yes`.

**Restoring replaces everything on the board.** Nothing changes until you send `yes`.

## 7. Demo

The demo is full of made-up passwords, such as "Cat Video Club" and "Robot Butler". Use
it to look around or to make a video. Nothing you do in it is saved, and your real
passwords stay locked.

- **To start:** pick **6 Settings**, then **6**. You can also type `demo` instead of your
  PIN, or pick **4** on the welcome screen.
- **To leave:** pick **7** on the main menu.

Every question starts with `[DEMO]` while it is on. Backup, erase and PIN changes are
switched off.

**Filming?** Start the demo before you record. Raise the idle time in the demo's settings
if 5 minutes is too short.

## 8. Lights

Pick **5 Lights** on the main menu. You can also type `lights` instead of your PIN.

Send a number to play a light. **C** changes its color, **S** its speed, **B** its
brightness. **L** turns the board into a lamp in one color, and **X** turns everything
off. **P** plays your light every time you plug the board in. `show` plays them all, and
`morse` blinks a message you type.

**What the light is telling you:**

| Light | Meaning |
|---|---|
| Dim blue | Locked |
| Pulsing purple | Checking your PIN |
| Green | Open |
| Blinking amber | Saving. Don't unplug |
| Red flash | Wrong PIN, or something it didn't understand |

## 9. Settings

| # | Setting | What it does |
|---|---|---|
| 1 | Set or change your PIN | |
| 2 | Lock when idle | Minutes without typing, 1 to 60 |
| 3 | Status light | Its brightness, 1 to 100 |
| 4 | Swap red and green | Use this if a red lamp looks green |
| 5 | Colored text | Only for apps that support it |
| 6 | Demo with fake passwords | |
| 7 | About | Version, and how many passwords are saved |
| 8 | Erase everything | Asks you to type `ERASE` |
| 9 | Remove your PIN | Only shown if you have one |

**Limits:** 100 passwords and 20 vaults. Names can be up to 32 characters, vault names 24,
and usernames, passwords and notes 64. Accented letters and emoji count as more than one.

## 10. When something goes wrong

| Problem | Try this |
|---|---|
| The phone doesn't see the board | Turn on **USB OTG** in Android's settings. Try another cable. If a C-to-C cable fails, use a USB-C OTG adapter with an A-to-C cable |
| Connected, but nothing appears | Send an empty line. Check that **DTR** is on in the app, then reconnect |
| Every line starts with the time | Turn off **timestamps** in the app |
| What I type shows up, even my PIN | Turn off **local echo** in the app |
| Text looks like `[32m` | Turn off **Colored text**, number 5 in the settings |
| "Wrong PIN", but it's right | Check capitals, and that the keyboard didn't autocorrect it |
| "Wait 4 s, then try again" | Each wrong PIN makes the wait longer, up to 64 seconds |
| It locked while I was reading | Raise **Lock when idle** in the settings |
| "This board has other data on it" | It has data from other software. If you don't need it, pick 1 to erase it |
| "Your saved passwords can't be read" | Pick 2 and restore a backup |
| "The backup is incomplete or damaged" | Copy it again, with the `BEGIN` and `END` lines, and with timestamps off |
| I forgot my PIN | It can't be recovered. Type `erase` instead of the PIN to start over |

A Mac may ask whether to allow the accessory. The board can't connect until you do.

## 11. Staying safe

- **Keep a backup** somewhere else, and test restoring it once.
- **A longer PIN is a better PIN.** Four digits stop someone who picks up the board. They
  don't stop someone with the skills to copy its memory, who can try every short PIN on a
  computer. If that worries you, use several random words.
- **Lock or unplug the board** before you put it down.
- **Clear the app's screen and your clipboard** after copying a password.
- **Use a phone you trust.** One with malware can see everything you type and open.
- **If you lose the board**, change the passwords that were on it, starting with email and
  banking. Your backup shows you which ones.

The README explains [what ZeroVault does not protect
against](README.md#what-this-does-not-protect-against) in more detail.
