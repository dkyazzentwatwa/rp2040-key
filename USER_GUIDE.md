# ZeroVault user guide

ZeroVault is a tiny board that stores your passwords. You plug it into your phone,
type one master passphrase, and look up the password you need. This guide assumes you
have never used a terminal app before.

**Contents**

1. [Before you start](#1-before-you-start)
2. [Put ZeroVault on the board](#2-put-zerovault-on-the-board)
3. [Connect your phone](#3-connect-your-phone)
4. [Create your vault](#4-create-your-vault)
5. [Everyday use](#5-everyday-use)
6. [Back up and restore](#6-back-up-and-restore)
7. [Try it safely with demo mode](#7-try-it-safely-with-demo-mode)
8. [Lights](#8-lights)
9. [Settings](#9-settings)
10. [All commands](#10-all-commands)
11. [When something goes wrong](#11-when-something-goes-wrong)
12. [Staying safe](#12-staying-safe)

## 1. Before you start

**This is a DIY, educational project. No security expert has audited it.** Your
passwords are encrypted, but the board can't stop someone who has it from copying the
encrypted data and guessing your passphrase. Don't make it the only place you keep an
important password.

You need:

- a Waveshare RP2040-Zero board
- a computer, once, to install ZeroVault
- an Android phone with USB-C, and a cable that carries data (some only charge)
- the free app **Serial USB Terminal** by Kai Morich

Some words used in this guide:

| Word | Meaning |
|---|---|
| Terminal | An app that shows text from the board and sends what you type |
| Vault | The encrypted storage that holds all your entries |
| Entry | One saved login: label, username, password, tag and note |
| Master passphrase | The one secret that opens the vault |
| Prompt | The text where the board waits for you, such as `vault>` |

## 2. Put ZeroVault on the board

**This erases whatever is on the board now.**

1. Get the file `zerovault.uf2`, or build it as described in the [README](README.md).
2. Hold the **BOOT** button while you plug the board into the computer.
3. A drive named `RPI-RP2` appears. Copy `zerovault.uf2` onto it.
4. The drive disappears by itself. That is normal: the board has restarted. The light
   turns dim blue.

## 3. Connect your phone

1. Install **Serial USB Terminal** and open its settings.
2. Change these settings. Names can differ a little between versions.

   | Setting | Set it to |
   |---|---|
   | DTR | On when connected |
   | Local echo | **Off**, or your passphrase shows on screen |
   | Logging or saving to a file | **Off** |
   | Newline when sending | CR+LF |
   | Timestamps | Off |

3. Plug the board into the phone and allow access if Android asks.
4. Tap connect. You should see `=== ZeroVault ===`. If not, send an empty line.

To send something, type it in the box at the bottom and tap send. In this guide,
**press Enter** means send an empty line.

## 4. Create your vault

You do this once.

1. Read the short warning, then press Enter.
2. **Type random keys.** Mash the keyboard and send the line. Repeat, using different
   keys each time, until the bar is full. This helps make your encryption key
   unpredictable.
3. **Choose a master passphrase**, at least 12 characters. The easy way is to type
   `generate`, which gives you six random words. Write them on paper before going on.
4. **Type it again** to confirm.

Your passphrase doesn't appear while you type it. That is on purpose.

**If you forget the passphrase, nobody can open the vault, and there is no reset.**

A passphrase can't begin with a word the locked screen uses as a command, such as
`lights` or `help`. The board tells you if that happens.

## 5. Everyday use

### Unlock

Type your passphrase at the `Passphrase:` prompt. It takes a second or two. The light
turns green and you see a menu, then `vault>`.

After a wrong passphrase you have to wait: 1 second, then 2, then 4, up to 64.

You can type a command's name or its menu number, so `list` and `1` do the same.

**`cancel` gets you out of any question without saving.**

### Add an entry

```
vault> add

New entry ('cancel' to stop)
Label: GitHub
Username (optional): alice@example.com
Type one, or press Enter to
generate one.
Password (hidden):
Enter = 20 characters. Or a length,
and 'nosym' or 'noambig', like: 16 nosym
Generate:
Generated 20 characters.
Tag (optional): dev
Note (optional): work account
Saved as number 1.
```

- To save a password you already have, type it at `Password (hidden):`.
- To get a new random one, press Enter there, then Enter again.
- Press Enter to skip anything marked optional.

A tag is a word for grouping entries, such as `work` or `bank`.

### Find an entry

```
vault> find mail

  1 Example Mail
    alex@example.com

show, reveal, edit, del + number
```

`find` searches labels, usernames and tags. `list` shows everything, 10 at a time.
Neither shows passwords.

The number on the left is what you use next. Numbers can change each time you use
`list` or `find`, so look before you type one.

### See a password

```
vault> reveal 1

Password for Example Mail:

not-a-real-password-1

Clear your terminal and clipboard when
you are done.
Press Enter to hide it:
```

Press and hold the password to copy it. Then press Enter to push it off the screen.
**Scrolling back still shows it**, so clear the app's screen too.

`show 1` displays the rest of the entry and keeps the password hidden.

### Change or delete an entry

`edit 1` goes through each part. Press Enter to keep it, type something new to replace
it, or type `-` to empty an optional part. At the password, `+` generates a new one.

`del 1` asks you to type the entry's label, so you can't delete one by accident.

### Lock it

Type `lock`, or just unplug it. It also locks after 2 minutes without typing, and when
the app disconnects. **Don't unplug while the light blinks amber.** That means it is
saving.

## 6. Back up and restore

Boards get lost and broken. Make a backup after you add something important.

**To back up:**

1. Type `backup`.
2. Copy everything from the `BEGIN` line to the `END` line, including both.
3. Save it somewhere other than the board: a file, a note or an email to yourself.

The backup is encrypted, but it is only as safe as your passphrase is hard to guess.
**It opens with the passphrase you had when you made it**, even if you change it later.

**To restore**, on the same board or a new one:

1. Type `restore`. On a new board, do this at the first screen.
2. If it asks for random keys, type them until the bar is full.
3. Paste the whole backup and send it.
4. Type the backup's passphrase.
5. Type `RESTORE` in capitals to confirm.

**Restoring replaces everything in the current vault.** It doesn't combine the two.
Nothing changes until that last step.

## 7. Try it safely with demo mode

Demo mode fills the screen with invented entries such as "Cat Video Club" and "Robot
Butler". It is made for learning, screenshots and videos.

- **To start:** type `demo` at the `Passphrase:` prompt.
- **To leave:** type `lock`.

A brand-new board has to be set up first (section 4). Until then there is no
`Passphrase:` prompt, and `demo` won't start.

While it runs, every prompt starts with `[DEMO]`. Your real vault stays locked, and
nothing you do is saved. You can add, edit, delete and reveal as much as you like. The
commands `backup`, `restore`, `passwd` and `wipe` are switched off.

Things to try:

```
list
find mail
reveal 1
gen
phrase
lights show
```

**Filming?** Start the demo before you record, and check that `[DEMO]` is on screen.
Never film yourself typing your real passphrase: the board hides it, but your keyboard
doesn't. The demo also closes after 2 minutes without typing. To get longer, raise
auto-lock in `settings` after starting it.

## 8. Lights

These work even while the board is locked.

**As a lamp:**

```
lamp warm            soft white
lamp purple 30       a color, at brightness 30 of 100
lamp ff8800          any color, as a hex code
lamp off
```

Colors: red, orange, amber, yellow, green, teal, cyan, blue, purple, magenta, pink,
white, warm.

**As a light show:**

```
lights                     see all the modes
lights candle              start one
lights breathe blue 5 40   color, speed 1-10, brightness 1-100
lights morse SOS           blink a message
lights next                go to the next mode
lights speed 8             change speed, 1-10
lights bright 20           change brightness, 1-100
lights show                play every mode, 5 seconds each
lights off
```

Modes: rainbow, breathe, candle, fire, ocean, aurora, sunset, cyberpunk, matrix,
heartbeat, police, morse, party, show.

`lights save` remembers the mode. `lights save on` also plays it every time the board
powers up, and `lights save off` stops that.

**What the light is telling you:**

| Light | Meaning |
|---|---|
| Dim blue | Locked |
| Pulsing purple | Working on your key, or collecting random keys |
| Green | Unlocked |
| Blinking amber | Saving. Don't unplug |
| Red flash | Wrong passphrase, or another error |

## 9. Settings

Type `settings`, then the number to change. Press Enter when you are done.

| # | Setting | What it does |
|---|---|---|
| 1 | Auto-lock | Minutes without typing before it locks, 1 to 60 |
| 2 | Terminal color | Turn off if you see odd codes like `[32m` |
| 3 | LED brightness | How bright the status light is |
| 4 | LED color order | Change it if `lamp red` looks green |

## 10. All commands

**Passwords**

| Command | What it does | Example |
|---|---|---|
| `list` | Show all entries | `list` |
| `find <text>` | Search | `find bank` |
| `show <number>` | Details, password hidden | `show 3` |
| `reveal <number>` | Show the password | `reveal 3` |
| `add` | Add an entry | `add` |
| `edit <number>` | Change an entry | `edit 3` |
| `del <number>` | Delete an entry | `del 3` |
| `gen` | Make a random password, without saving it | `gen 24` |
| `phrase` | Make a random phrase, without saving it | `phrase 5` |

`gen` takes a length from 8 to 64. Add `nosym` to leave out symbols, or `noambig` to
leave out look-alikes such as `0` and `O`: `gen 16 nosym noambig`. `phrase` takes 4 to
10 words.

**Your vault**

| Command | What it does |
|---|---|
| `passwd` | Change your master passphrase |
| `backup` | Print an encrypted backup |
| `restore` | Replace the vault with a backup |
| `settings` | Change settings |
| `status` | Entries used, version, time since power-on |
| `lock` | Lock now, or leave demo mode |
| `wipe` | Erase everything. Asks you to type `ERASE` |

**Anytime**

| Command | What it does |
|---|---|
| `menu` | The numbered menu, while unlocked |
| `help` | List the commands you can use now |
| `cancel` | Leave a question without saving |
| `lamp`, `lights` | Use the light |
| `color on`, `color off` | Colored text, until you unplug |
| `about` | What this is |
| `demo` | Fake data. Only while locked |

**Limits:** 100 entries. Labels up to 32 characters, usernames, passwords and notes up
to 64, tags up to 16. Accented letters and emoji count as more than one.

## 11. When something goes wrong

| Problem | Try this |
|---|---|
| Phone doesn't see the board | Turn on **USB OTG** in Android settings. Try another cable. If a C-to-C cable fails, use a USB-C OTG adapter with an A-to-C cable |
| Connected, but nothing appears | Turn on **DTR** in the app, reconnect, press Enter |
| My passphrase shows as I type | Turn off **local echo** in the app |
| Everything I type appears twice | Turn off **local echo** in the app |
| Text looks like `[32m` | Type `color off` |
| "Wrong passphrase", but it's right | Check capitals, and that the keyboard didn't autocorrect it |
| "I don't know that command" | Type `help`, and check the spelling |
| It locked while I was reading | Raise auto-lock in `settings` |
| "The vault area is not empty" | The board has data from other software. If you don't need it, type `wipe`, then `ERASE` |
| "The vault can't be read" | Type `restore` and use a backup |
| "The backup is incomplete or damaged" | Copy it again, with the `BEGIN` and `END` lines, and turn off timestamps in the app |
| `lamp red` is green | `settings`, then `4` |
| I forgot my passphrase | It can't be recovered. `wipe` starts over with an empty vault |

A Mac may ask whether to allow the accessory. The board can't connect until you do.

## 12. Staying safe

- **Pick a strong passphrase.** Six random words are good. This is what protects you if
  the board is stolen.
- **Keep a backup** somewhere else, and test restoring it once.
- **Lock or unplug the board** before you put it down.
- **Clear the app's screen and your clipboard** after revealing a password.
- **Use only a phone you trust.** One with malware can see everything you type and
  reveal.
- **If the board goes missing**, change the passwords that were on it, starting with
  email and banking. Restoring a backup to another board shows you which ones.
- **If it was out of your sight and came back**, someone could have changed its
  software. Install ZeroVault again before you type your passphrase.

The README explains [what ZeroVault does not protect
against](README.md#what-this-does-not-protect-against) in more detail.
