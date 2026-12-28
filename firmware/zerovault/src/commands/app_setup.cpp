// First run, the PIN, unlocking, erasing and the demo.
#include <string.h>

#include "../crypto/crypto.h"
#include "../vault/text.h"
#include "app.h"

namespace zv {
namespace {

// Typed at the PIN prompt, these do something else.
constexpr const char* kLockedWords[] = {"help", "demo", "lights", "about", "erase", "cancel"};

}  // namespace

// ---- First run ---------------------------------------------------------------

void App::showWelcome() {
  clearScratch();
  term_.nl().line("Welcome! Let's set it up.");
  term_.line("Protect it with a PIN or password?").nl();
  term_.line("1 Yes, choose a PIN or password");
  term_.line("2 No, open it without asking");
  term_.line("3 Restore a backup");
  term_.line("4 Just show me the demo");
  ask("Type a number: ");
}

void App::onWelcome(Pick p, const char* s) {
  switch (p.number) {
    case 1: askNewPin(Goal::Create); return;
    case 2:
      clearScratch();
      job_ = Job::Create;
      term_.line("Setting up. Keep it plugged in.");
      return;
    case 3: askPaste(); return;
    case 4: startDemo(); return;
    default: break;
  }
  if (!runLockedWord(s)) refuse("Please type 1, 2, 3 or 4.");
}

void App::showBroken() {
  clearScratch();
  term_.nl();
  if (store_.state() == StoreState::Damaged) {
    say(Ink::Bad, "Your saved passwords can't be read.");
    term_.line("They are damaged, or were saved by a");
    term_.line("newer version of ZeroVault.");
  } else {
    say(Ink::Warn, "This board has other data on it.");
    term_.line("It may be from other software. I won't");
    term_.line("write over it unless you say so.");
  }
  term_.nl().line("1 Erase it and start fresh");
  term_.line("2 Restore a backup");
  ask("Type a number: ");
}

void App::onBroken(Pick p, const char* s) {
  if (p.number == 1) askErase();
  else if (p.number == 2) askPaste();
  else if (!runLockedWord(s)) refuse("Please type 1 or 2.");
}

// ---- The locked screen ------------------------------------------------------------

void App::showLocked() {
  go(State::Locked);
  clearScratch();
  if (store_.header().noPin) {
    ask("Press Enter to open: ");
    return;
  }
  term_.line("Type your PIN, or 'help'.");
  ask("PIN or password: ");
}

bool App::isLockedWord(const char* s) {
  for (const char* w : kLockedWords) {
    if (equalsFold(s, w)) return true;
  }
  return false;
}

bool App::runLockedWord(const char* s) {
  if (equalsFold(s, "help")) {
    term_.nl().line("Type your PIN or password to open it.");
    term_.line("Or type one of these words:").nl();
    term_.line("demo    try it with fake passwords");
    term_.line("lights  play with the light");
    term_.line("about   what this is");
    term_.line("erase   forgot your PIN? Start over").nl();
    askAgain();
  } else if (equalsFold(s, "demo")) {
    startDemo();
  } else if (equalsFold(s, "lights")) {
    show(State::Lights);
  } else if (equalsFold(s, "about")) {
    about();
    askAgain();
  } else if (equalsFold(s, "erase")) {
    askErase();
  } else {
    return false;
  }
  return true;
}

void App::onLocked(const char* s) {
  if (runLockedWord(s)) return;
  if (store_.header().noPin) {
    unlock();
    return;
  }
  if (!*s) {
    banner();
    home();
    return;
  }
  if (delayed()) {
    askAgain();
    return;
  }
  if (!takePin(s)) {
    wrongPin();
    return;
  }
  unlock();
}

void App::unlock() {
  job_ = Job::Unlock;
  term_.line("Opening...");
}

bool App::takePin(const char* s) {
  const size_t n = strlen(s);
  if (n == 0 || n > kPinMax) return false;
  memcpy(scratch_.pin, s, n + 1);
  scratch_.pinLen = n;
  return true;
}

bool App::delayed() {
  if (wrongCount_ == 0) return false;
  const uint32_t shift = wrongCount_ > 7 ? 6 : wrongCount_ - 1u;
  const uint32_t wait = (1u << shift) * 1000;
  const uint32_t past = hw_.millis() - wrongAt_;
  if (past >= wait) return false;
  term_.print("Wait ").num((wait - past + 999) / 1000).line(" s, then try again.");
  return true;
}

void App::wrongPin() {
  if (wrongCount_ < 200) wrongCount_++;
  wrongAt_ = hw_.millis();
  refuse("Wrong PIN or password.");
}

void App::jobUnlock() {
  bool seedSaved = false;
  const bool noPin = store_.header().noPin;
  const OpenResult r = session_.unlock(scratch_.pin, scratch_.pinLen, &seedSaved);
  clearScratch();
  if (r == OpenResult::WrongPassphrase && !noPin) {
    wrongPin();
    return;
  }
  if (r != OpenResult::Ok) {
    led_.flashError();
    say(Ink::Bad, "It opened, but the data is damaged.");
    term_.line("Type 'erase', then restore a backup.");
    showLocked();
    return;
  }
  wrongCount_ = 0;
  if (!seedSaved) say(Ink::Bad, "Warning: can't save. Back up now.");
  show(State::Main);
}

// ---- Choosing a PIN --------------------------------------------------------------------

void App::askNewPin(Goal g) {
  goal_ = g;
  go(State::NewPin);
  clearScratch();
  term_.nl().line("Use 4 or more letters or numbers.");
  term_.line("If you forget it, there is no way to");
  term_.line("get your passwords back.");
  ask("New PIN or password: ");
}

void App::onNewPin(const char* s) {
  const size_t n = strlen(s);
  if (countChars(s, n) < kPinMin) {
    refuse("Too short. Use 4 or more.");
  } else if (isLockedWord(s)) {
    refuse("That word is a command. Pick another.");
  } else if (!takePin(s)) {
    refuse("That is too long.");
  } else {
    state_ = State::AgainPin;
    ask("Type it again: ");
  }
}

void App::onAgainPin(const char* s) {
  if (strcmp(s, scratch_.pin) != 0) {
    wipe(scratch_.pin, sizeof scratch_.pin);
    state_ = State::NewPin;
    prompt_ = "New PIN or password: ";
    refuse("They don't match. Start again.");
    return;
  }
  job_ = goal_ == Goal::Create ? Job::Create : Job::Change;
  term_.line("Saving. Keep it plugged in.");
}

void App::jobCreate() {
  if (!session_.create(scratch_.pin, scratch_.pinLen)) {
    led_.flashError();
    store_.scan();
    say(Ink::Bad, "Couldn't save to the board.");
    home();
    return;
  }
  say(Ink::Good, "All set! Pick 1 to add a password.");
  show(State::Main);
}

// ---- Changing or removing it --------------------------------------------------------------

void App::askOldPin(Goal g) {
  goal_ = g;
  go(State::OldPin);
  ask("Your PIN or password now: ");
}

void App::onOldPin(const char* s) {
  if (delayed()) {
    askAgain();
    return;
  }
  if (!takePin(s)) {
    wrongPin();
    return;
  }
  job_ = Job::CheckOld;
  term_.line("Checking...");
}

void App::jobCheckOld() {
  const bool ok = session_.checkPassphrase(scratch_.pin, scratch_.pinLen);
  clearScratch();
  if (!ok) {
    wrongPin();
    return;
  }
  wrongCount_ = 0;
  if (goal_ == Goal::Change) {
    askNewPin(Goal::Change);
    return;
  }
  job_ = Job::Change;  // to an empty one
  term_.line("Saving. Keep it plugged in.");
}

void App::jobChange() {
  if (!session_.changePassphrase(scratch_.pin, scratch_.pinLen)) {
    led_.flashError();
    store_.scan();
    lock("Saving failed partway. Try the new PIN\r\nfirst, then the old one.");
    return;
  }
  clearScratch();
  say(Ink::Good, session_.hasPin() ? "New PIN saved." : "PIN removed.");
  term_.line("Older backups are not changed.");
  show(State::Settings);
}

// ---- Erasing and the demo ----------------------------------------------------------------------

void App::askErase() {
  go(State::EraseConfirm);
  term_.nl();
  say(Ink::Bad, "This erases ALL passwords and settings.");
  say(Ink::Bad, "Only a backup can bring them back.");
  ask("Type ERASE to do it: ");
}

void App::onErase(const char* s) {
  if (!equalsFold(s, "erase")) {
    say(Ink::Good, "Nothing was erased.");
    back();
    return;
  }
  dropSecrets();
  term_.nl();  // the one waiting to be sent was dropped too
  led_.stopLights();
  led_.lampOff();
  hw_.busyBegin(Busy::Saving);
  const bool a = store_.eraseAll();
  const bool b = prefsStore_.eraseAll();
  hw_.busyEnd();
  applyPrefs();
  wrongCount_ = 0;
  if (a && b) {
    say(Ink::Good, "Everything is erased.");
  } else {
    led_.flashError();
    say(Ink::Bad, "Erasing failed. Please try again.");
  }
  home();
}

void App::startDemo() {
  struct Fake {
    const char* group;
    const char* fields[kFieldCount];  // name, username, password, note
  };
  static constexpr Fake kFake[] = {
      {"Email", {"Example Mail", "alex@example.com", "not-a-real-password-1", "Fake demo entry"}},
      {"Email", {"Old Mail", "alex99@example.com", "Fake-Old-Mail-77", ""}},
      {"Money", {"Example Bank", "alex.demo", "Demo!Only-0000-Fake", "Fake demo entry"}},
      {"Money", {"Pizza Points", "alex@example.com", "extra-cheese-DEMO", ""}},
      {"Money", {"Sample Shop", "alex@example.com", "Sample-Shop-Demo-5", ""}},
      {"Home", {"Demo Wi-Fi", "", "fake wifi password", "Router is imaginary"}},
      {"Home", {"Robot Butler", "admin", "beep-boop-fake-99", ""}},
      {"Home", {"Secret Lair", "villain", "sharks-with-DEMO-lasers", "Feed the sharks"}},
      {"Fun", {"Cat Video Club", "whiskers", "purr-purr-DEMO-42", ""}},
      {"Fun", {"Fake Forum", "demo_user", "Totally.Fake.Forum.7", ""}},
      {"Fun", {"Moon Rover", "commander", "One-Small-Demo-Step", "Keys under the crater"}},
      {"Fun", {"Time Machine", "doc", "88-miles-per-DEMO", "Service due in 1985"}},
  };
  dropSecrets();  // the real vault is always closed first
  demo_ = true;
  Vault& v = session_.vault();
  v.init();
  v.renameGroup(0, kFake[0].group);
  for (const Fake& f : kFake) {
    Entry e = {};
    for (size_t i = 0; i < kFieldCount; i++) {
      setField(e, static_cast<Field>(i), f.fields[i], strlen(f.fields[i]));
    }
    int g = v.findGroup(f.group);
    if (g < 0) g = v.addGroup(f.group);
    e.group = static_cast<uint8_t>(g);
    v.add(e);
  }
  updateLed();
  term_.nl();
  say(Ink::Warn, "DEMO: every password here is fake.");
  term_.line("Nothing you do here is saved.");
  show(State::Main);
}

}  // namespace zv
