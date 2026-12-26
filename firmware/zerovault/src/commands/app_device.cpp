// Help, status, settings, lamp and lights.
#include <string.h>

#include "../vault/text.h"
#include "app.h"

namespace zv {
namespace {

void padded(Term& t, const char* s, size_t width) {
  t.print(s);
  for (size_t n = strlen(s); n < width; n++) t.print(" ");
}

}  // namespace

// ---- Help ---------------------------------------------------------------------

void App::cmdMenu(char*) {
  term_.nl();
  constexpr uint8_t kRows = 9;
  for (uint8_t row = 1; row <= kRows; row++) {
    for (uint8_t col = 0; col < 2; col++) {
      const uint8_t number = static_cast<uint8_t>(row + col * kRows);
      for (size_t i = 0; i < kCommandCount; i++) {
        if (kCommands[i].number != number) continue;
        term_.num(number, 2).print(" ");
        if (col == 0) padded(term_, kCommands[i].name, 12);
        else term_.print(kCommands[i].name);
      }
    }
    term_.nl();
  }
  term_.line(Ink::Dim, "Type a number or name. 'help' explains.");
  ready();
}

void App::cmdHelp(char*) {
  const bool open = session_.unlocked() || demo_;
  const bool locked = state_ == State::Locked;
  term_.nl();
  for (size_t i = 0; i < kCommandCount; i++) {
    const Command& c = kCommands[i];
    if ((!open && !c.whenLocked) || (demo_ && !c.inDemo) || (!locked && c.run == &App::cmdDemo)) {
      continue;
    }
    term_.ink(Ink::Title, c.usage).nl().print("  ").line(c.help);
  }
  term_.nl();
  if (open) term_.line("'cancel' leaves any question.");
  if (locked) term_.line("Or type your passphrase to unlock.");
  home();
}

void App::cmdAbout(char*) {
  term_.nl();
  banner();
  term_.line("Runs on an RP2040-Zero. No network, no").line("app, no cloud.").nl();
  term_.line("A DIY, educational project. It has not");
  term_.line("been audited. Someone who has the board");
  term_.line("can copy the encrypted vault, so the");
  term_.line("passphrase is what protects you.").nl();
  term_.line("Crypto: Monocypher (Argon2id,").line("XChaCha20-Poly1305).").nl();
  home();
}

void App::cmdStatus(char*) {
  const Vault& v = session_.vault();
  term_.nl();
  term_.print("Entries:   ").num(v.count).print(" (").num(kMaxEntries - v.count).line(" free)");
  term_.print("Firmware:  ").line(kVersionText);
  term_.print("Uptime:    ").num(uptimeS_ / 3600).print("h ").num(uptimeS_ / 60 % 60).print("m ");
  term_.num(uptimeS_ % 60).line("s");
  term_.print("Auto-lock: ").num(v.autoLockMinutes).line(" min");
  if (!demo_) {
    const KdfParams& k = session_.header().kdf;
    term_.print("Key setup: ").num(k.blocks).print(" KiB x ").num(k.passes).line(" passes");
  }
  term_.print("Free RAM:  ").num(hw_.freeRam() / 1024).line(" KiB");
  ready();
}

void App::cmdColor(char* args) {
  const bool on = equalsFold(args, "on");
  if (!on && !equalsFold(args, "off")) {
    refuse("Use 'color on' or 'color off'.");
    home();
    return;
  }
  term_.setColor(on);
  say(Ink::Good, on ? "Color is on." : "Color is off.");
  home();
}

// ---- Settings -------------------------------------------------------------------

bool App::savePrefs() {
  if (demo_) return true;
  hw_.busyBegin(Busy::Saving);
  const bool ok = prefsStore_.save(prefs_);
  hw_.busyEnd();
  if (!ok) refuse("Couldn't write settings to flash.");
  return ok;
}

void App::cmdSettings(char*) {
  term_.nl().line(Ink::Title, "Settings");
  term_.print("1 Auto-lock        ").num(session_.vault().autoLockMinutes).line(" min");
  term_.print("2 Terminal color   ").line(prefs_.color ? "on" : "off");
  term_.print("3 LED brightness   ").num(prefs_.ledBrightness).line("%");
  term_.print("4 LED color order  ").line(prefs_.ledGrb ? "GRB" : "RGB");
  state_ = State::Settings;
  prompt("Number to change, Enter = done: ");
}

void App::onSettings(char* s, size_t) {
  s = trimSpaces(s);
  if (!*s) {
    ready();
    return;
  }
  uint32_t n = 0;
  if (!parseNumber(s, &n) || n < 1 || n > 4) {
    refuse("Type 1 to 4, or press Enter.");
    prompt("Number to change, Enter = done: ");
    return;
  }
  setting_ = static_cast<uint8_t>(n);
  switch (n) {
    case 1:
      state_ = State::SettingValue;
      prompt("Minutes, 1 to 60: ");
      return;
    case 2:
      prefs_.color = !prefs_.color;
      term_.setColor(prefs_.color);
      break;
    case 3:
      state_ = State::SettingValue;
      prompt("Percent, 1 to 100: ");
      return;
    default:
      prefs_.ledGrb = !prefs_.ledGrb;
      term_.line("Now 'lamp red' should look red.");
      break;
  }
  if (savePrefs()) say(Ink::Good, "Saved.");
  cmdSettings(nullptr);
}

void App::onSettingValue(const char* s) {
  uint32_t n = 0;
  const uint32_t max = setting_ == 1 ? kAutoLockMax : 100;
  if (!parseNumber(s, &n) || n < 1 || n > max) {
    refuse(setting_ == 1 ? "Type a number from 1 to 60." : "Type a number from 1 to 100.");
    prompt(setting_ == 1 ? "Minutes, 1 to 60: " : "Percent, 1 to 100: ");
    return;
  }
  if (setting_ == 1) {
    session_.vault().autoLockMinutes = static_cast<uint16_t>(n);
    if (!saveVault()) return;
    say(Ink::Good, "Saved.");
  } else {
    prefs_.ledBrightness = static_cast<uint8_t>(n);
    led_.setStatusBrightness(prefs_.ledBrightness);
    if (savePrefs()) say(Ink::Good, "Saved.");
  }
  cmdSettings(nullptr);
}

// ---- Lamp and lights --------------------------------------------------------------

void App::cmdLamp(char* args) {
  const char* what = nextWord(&args);
  uint32_t brightness = kLightBrightnessDefault;
  Rgb c = {};
  if (equalsFold(what, "off")) {
    led_.lampOff();
    say(Ink::Good, "Lamp off.");
  } else if (!parseColor(what, &c)) {
    if (*what) refuse("I don't know that color.");
    term_.line("Try: lamp warm 60, lamp ff8800, lamp off");
    term_.print("Colors:").nl().print("  ").line(kColorNames);
  } else if (*args && (!parseNumber(args, &brightness) || brightness < 1 || brightness > 100)) {
    refuse("Brightness must be 1 to 100.");
  } else {
    led_.lampOn(c, static_cast<uint8_t>(brightness));
    say(Ink::Good, "Lamp on. 'lamp off' stops it.");
  }
  home();
}

void App::startLights(int mode, char* args) {
  const LightMode& m = kModes[mode];
  const bool isMorse = equalsFold(m.name, "morse");
  Lights l = led_.lights();
  l.mode = mode;
  l.customColor = false;
  if (isMorse) {
    if (*args && (strlen(args) > kMorseMax || !isMorseText(args))) {
      refuse("Morse: up to 32 letters or digits.");
      return;
    }
    led_.startLights(l, *args ? args : "HELLO");
  } else {
    uint32_t numbers[2] = {l.speed, l.brightness};
    size_t count = 0;
    for (const char* w = nextWord(&args); *w; w = nextWord(&args)) {
      uint32_t n = 0;
      Rgb c = {};
      // Six digits are a color, anything shorter is a number.
      if (strlen(w) < 6 && parseNumber(w, &n) && count < 2 && n >= 1 && n <= (count ? 100u : 10u)) {
        numbers[count++] = n;
      } else if (count == 0 && parseColor(w, &c)) {
        l.customColor = true;
        l.color = c;
      } else {
        refuse("Use: lights <mode> [color]");
        term_.line("  [speed 1-10] [brightness 1-100]");
        return;
      }
    }
    l.speed = static_cast<uint8_t>(numbers[0]);
    l.brightness = static_cast<uint8_t>(numbers[1]);
    if (l.customColor && !m.usesColor) {
      l.customColor = false;
      term_.print(m.name).line(" has its own colors, so I").line("ignored yours.");
    }
    led_.startLights(l);
  }
  showIndex_ = -1;
  term_.ink(Ink::Good, "Playing ").print(m.name).line(".");
}

void App::cmdLights(char* args) {
  const char* what = nextWord(&args);
  uint32_t n = 0;
  if (!*what) {
    term_.nl().line(Ink::Title, "Light modes");
    for (size_t i = 0; i < kModeCount; i++) {
      term_.num(static_cast<uint32_t>(i + 1), 2).print(" ");
      padded(term_, kModes[i].name, 10);
      term_.line(kModes[i].about);
    }
    term_.nl().line("lights 3        start number 3");
    term_.line("lights breathe blue 5 40");
    term_.line("lights morse SOS");
    term_.line("lights next, lights off");
    term_.line("lights speed 1-10");
    term_.line("lights bright 1-100");
    term_.line("lights save     remember this mode");
    term_.line("lights save on  ...and play at power-on");
  } else if (equalsFold(what, "off")) {
    led_.stopLights();
    say(Ink::Good, "Lights off.");
  } else if (equalsFold(what, "next")) {
    const int next = (led_.lights().mode + 1) % static_cast<int>(kModeCount);
    startLights(next, args);
  } else if (equalsFold(what, "speed") || equalsFold(what, "bright")) {
    const bool speed = equalsFold(what, "speed");
    if (!parseNumber(args, &n) || n < 1 || n > (speed ? 10u : 100u)) {
      refuse(speed ? "Speed must be 1 to 10." : "Brightness must be 1 to 100.");
    } else {
      const Lights& l = led_.lights();
      led_.adjustLights(speed ? static_cast<uint8_t>(n) : l.speed,
                        speed ? l.brightness : static_cast<uint8_t>(n));
      say(Ink::Good, speed ? "Speed set." : "Brightness set.");
    }
  } else if (equalsFold(what, "save")) {
    if (demo_) {
      refuse("Nothing is saved in demo mode.");
    } else if (*args && !equalsFold(args, "on") && !equalsFold(args, "off")) {
      refuse("Use: lights save, save on, save off");
    } else {
      prefs_.lights = led_.lights();
      if (*args) prefs_.lightsAtBoot = equalsFold(args, "on");
      if (savePrefs()) {
        term_.ink(Ink::Good, "Saved.");
        term_.line(prefs_.lightsAtBoot && prefs_.lights.mode >= 0 ? " Plays at power-on."
                                                                  : " Stays off at power-on.");
        if (prefs_.lights.mode >= 0 && equalsFold(kModes[prefs_.lights.mode].name, "morse")) {
          term_.line("The text isn't stored: it plays HELLO.");
        }
      }
    }
  } else {
    const int mode = parseNumber(what, &n) ? (n >= 1 && n <= kModeCount ? static_cast<int>(n) - 1 : -1)
                                           : findMode(what);
    if (mode < 0) {
      refuse("No such mode. 'lights' lists them.");
    } else {
      startLights(mode, args);
    }
  }
  home();
}

// `show` prints each preset's name as it starts, for filming.
void App::announceShow() {
  const int i = led_.showIndex();
  if (i == showIndex_) return;
  showIndex_ = i;
  if (i < 0 || !isIdleHome() || input_.length() != 0 || !term_.idle() || job_ != Job::None) return;
  term_.nl().print("~ ").line(kModes[i].name);
  prompt(state_ == State::Ready ? "vault> " : "Passphrase: ");
}

}  // namespace zv
