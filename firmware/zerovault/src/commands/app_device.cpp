// Settings and lights.
#include <string.h>

#include "../vault/text.h"
#include "app.h"

namespace zv {

// ---- Settings -------------------------------------------------------------------

void App::applyPrefs() {
  prefs_ = prefsStore_.load();
  term_.setColor(prefs_.color);
  led_.setStatusBrightness(prefs_.ledBrightness);
}

bool App::savePrefs() {
  if (demo_) return true;
  hw_.busyBegin(Busy::Saving);
  const bool ok = prefsStore_.save(prefs_);
  hw_.busyEnd();
  if (!ok) {
    led_.flashError();
    say(Ink::Bad, "Couldn't save that setting.");
  }
  return ok;
}

void App::showSettings() {
  clearScratch();
  const bool pin = !demo_ && session_.hasPin();
  title("Settings");
  term_.line(pin ? "1 Change your PIN" : "1 Set a PIN");
  term_.print("2 Lock when idle: ").num(session_.vault().autoLockMinutes).line(" min");
  term_.print("3 Status light: ").num(prefs_.ledBrightness).line("%");
  term_.print("4 Swap red and green: ").line(prefs_.ledGrb ? "yes" : "no");
  term_.print("5 Colored text: ").line(prefs_.color ? "on" : "off");
  term_.line("6 Demo with fake passwords");
  term_.line("7 About");
  term_.line("8 Erase everything");
  if (pin) term_.line("9 Remove your PIN");
  term_.line("0 Back");
  ask("Type a number: ");
}

void App::onSettings(Pick p) {
  const bool offInDemo = p.number == 1 || p.number == 6 || p.number == 8 || p.number == 9;
  if (demo_ && offInDemo) {
    refuse("That is switched off in the demo.");
    return;
  }
  switch (p.number) {
    case 1:
      if (session_.hasPin()) askOldPin(Goal::Change);
      else askNewPin(Goal::Change);
      return;
    case 2:
    case 3:
      setting_ = static_cast<uint8_t>(p.number);
      go(State::SettingValue);
      ask(setting_ == 2 ? "Minutes, 1 to 60: " : "Brightness, 1 to 100: ");
      return;
    case 4: prefs_.ledGrb = !prefs_.ledGrb; break;
    case 5:
      prefs_.color = !prefs_.color;
      term_.setColor(prefs_.color);
      if (prefs_.color) say(Ink::Good, "If you see codes like [32m, turn it off.");
      break;
    case 6: startDemo(); return;
    case 7:
      about();
      show(State::Settings);
      return;
    case 8: askErase(); return;
    case 9:
      if (session_.hasPin()) {
        askOldPin(Goal::Remove);
        return;
      }
      [[fallthrough]];
    default: refuse("Please type one of the numbers above."); return;
  }
  savePrefs();
  show(State::Settings);
}

void App::onSettingValue(const char* s) {
  uint32_t n = 0;
  const bool minutes = setting_ == 2;
  if (!parseNumber(s, &n) || n < 1 || n > (minutes ? kAutoLockMax : 100u)) {
    refuse(minutes ? "Please type a number from 1 to 60." : "Please type a number from 1 to 100.");
    return;
  }
  if (minutes) {
    session_.vault().autoLockMinutes = static_cast<uint16_t>(n);
    if (!saveVault()) return;
  } else {
    prefs_.ledBrightness = static_cast<uint8_t>(n);
    led_.setStatusBrightness(prefs_.ledBrightness);
    savePrefs();
  }
  show(State::Settings);
}

void App::about() {
  term_.nl().print("ZeroVault ").line(kVersionText);
  term_.line("A password keeper on an RP2040-Zero.");
  term_.line("No internet, no app, no cloud.").nl();
  term_.line("It's a hobby project and nobody has");
  term_.line("audited it. Keep a backup, and don't");
  term_.line("make it your only copy.");
  if (open()) {
    term_.nl().print("Passwords saved: ").num(session_.vault().count).print(" of ").num(kMaxEntries).nl();
  }
}

// ---- Lights --------------------------------------------------------------

void App::showLights() {
  title("Lights");
  const size_t rows = (kModeCount + 1) / 2;
  for (size_t i = 0; i < rows; i++) {
    term_.num(static_cast<uint32_t>(i + 1), 2).print(" ").print(kModes[i].name);
    if (i + rows < kModeCount) {
      for (size_t n = strlen(kModes[i].name); n < 12; n++) term_.print(" ");
      term_.num(static_cast<uint32_t>(i + rows + 1), 2).print(" ").print(kModes[i + rows].name);
    }
    term_.nl();
  }
  term_.nl().line("C Color        S Speed");
  term_.line("B Brightness   L Lamp");
  term_.line("X Turn off     0 Back");
  term_.print("P Play when plugged in: ").line(prefs_.lightsAtBoot ? "yes" : "no");
  ask("Type a number or letter: ");
}

void App::onLights(Pick p) {
  Lights l = led_.lights();
  if (p.number >= 1 && p.number <= kModeCount) {
    l.mode = static_cast<int>(p.number) - 1;
    l.customColor = false;
    if (equalsFold(kModes[l.mode].name, "morse")) {
      askLight('m');
      return;
    }
    led_.lampOff();
    led_.startLights(l);
    showIndex_ = -1;
    term_.print("Playing ").print(kModes[l.mode].name).line(".");
    askAgain();
    return;
  }
  switch (p.letter) {
    case 'c':
      if (l.mode < 0) refuse("Pick a light first.");
      else if (!kModes[l.mode].usesColor) refuse("That light has its own colors.");
      else askLight('c');
      return;
    case 's':
    case 'b':
    case 'l': askLight(p.letter); return;
    case 'x':
      led_.stopLights();
      led_.lampOff();
      say(Ink::Good, "The light is off.");
      askAgain();
      return;
    case 'p':
      if (demo_) {
        refuse("That is switched off in the demo.");
        return;
      }
      if (!prefs_.lightsAtBoot && l.mode < 0) {
        refuse("Pick a light first.");
        return;
      }
      prefs_.lightsAtBoot = !prefs_.lightsAtBoot;
      prefs_.lights = l;
      savePrefs();
      show(State::Lights);
      return;
    default: refuse("Please type one of the choices above."); return;
  }
}

void App::askLight(char what) {
  light_ = what;
  go(State::LightValue);
  switch (what) {
    case 'c':
    case 'l':
      term_.line("Colors:").print("  ").line(kColorNames);
      term_.line("Or a code like ff8800.");
      ask("Color: ");
      break;
    case 's': ask("Speed, 1 to 10: "); break;
    case 'b': ask("Brightness, 1 to 100: "); break;
    default: ask("Message to blink: "); break;
  }
}

void App::onLightValue(const char* s) {
  Lights l = led_.lights();
  uint32_t n = 0;
  Rgb color = {};
  switch (light_) {
    case 'c':
    case 'l':
      if (!parseColor(s, &color)) {
        refuse("I don't know that color.");
        return;
      }
      if (light_ == 'l') {
        led_.lampOn(color, l.brightness);
        break;
      }
      l.customColor = true;
      l.color = color;
      led_.startLights(l);
      break;
    case 's':
    case 'b': {
      const bool speed = light_ == 's';
      if (!parseNumber(s, &n) || n < 1 || n > (speed ? 10u : 100u)) {
        refuse(speed ? "Please type a number from 1 to 10." : "Please type a number from 1 to 100.");
        return;
      }
      const uint8_t v = static_cast<uint8_t>(n);
      led_.adjustLights(speed ? v : l.speed, speed ? l.brightness : v);
      break;
    }
    default:
      if (!*s || strlen(s) > kMorseMax || !isMorseText(s)) {
        refuse("Use up to 32 letters or numbers.");
        return;
      }
      l.mode = findMode("morse");
      l.customColor = false;
      led_.lampOff();
      led_.startLights(l, s);
      break;
  }
  say(Ink::Good, "Done.");
  show(State::Lights);
}

// The `show` mode prints each light's name as it starts, for filming.
void App::announceShow() {
  const int i = led_.showIndex();
  if (i == showIndex_) return;
  showIndex_ = i;
  const bool here = state_ == State::Lights || state_ == State::Main || state_ == State::Locked;
  if (i < 0 || !here || input_.length() != 0 || !term_.idle() || job_ != Job::None) return;
  term_.nl().print("~ ").line(kModes[i].name);
  askAgain();
}

}  // namespace zv
