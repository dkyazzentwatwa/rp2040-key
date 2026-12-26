// First run, unlocking, passphrases, wipe and demo.
#include <string.h>

#include "../crypto/crypto.h"
#include "../vault/text.h"
#include "app.h"

namespace zv {

// ---- First run ---------------------------------------------------------------

void App::showWelcome() {
  term_.nl();
  term_.line("New device: no vault here yet.").nl();
  say(Ink::Warn, "Please read:");
  term_.line("- This is a DIY project, not audited.");
  term_.line("- Someone who takes the board can copy");
  term_.line("  the vault and guess passphrases.");
  term_.line("- Keep a backup. Don't make this the");
  term_.line("  only copy of important passwords.").nl();
  prompt("Enter = start, or type 'restore': ");
}

void App::onWelcome(char* s) {
  if (!*s) {
    askEntropy(Goal::Create);
  } else if (equalsFold(s, "restore")) {
    askEntropy(Goal::Restore);
  } else if (looksLikeLockedCommand(s) && !equalsFold(s, "demo")) {
    runCommand(s);
  } else {
    refuse("Press Enter, or type 'restore'.");
    prompt("> ");
  }
}

void App::showBroken() {
  term_.nl();
  if (store_.state() == StoreState::Damaged) {
    say(Ink::Bad, "The vault can't be read.");
    term_.line("Both copies are damaged, or were made");
    term_.line("by a newer version of ZeroVault.");
  } else {
    say(Ink::Warn, "The vault area is not empty.");
    term_.line("It holds data from other firmware, or");
    term_.line("a wipe that was cut short.");
  }
  term_.line("I won't write over it by myself.").nl();
  term_.line("restore  load a backup, replacing it");
  term_.line("wipe     erase it and start fresh").nl();
  prompt("> ");
}

void App::onBroken(char* s) {
  if (!*s) {
    banner();
    home();
  } else if (equalsFold(s, "restore")) {
    askEntropy(Goal::Restore);
  } else if (looksLikeLockedCommand(s) && !equalsFold(s, "demo")) {
    runCommand(s);
  } else {
    refuse("Type 'restore' or 'wipe'.");
    prompt("> ");
  }
}

void App::askEntropy(Goal g) {
  goal_ = g;
  if (rng_.userReady()) {
    if (g == Goal::Restore) askPaste();
    else askNewPass();
    return;
  }
  state_ = State::Entropy;
  updateLed();
  term_.nl();
  say(Ink::Title, "Collecting randomness");
  term_.line("Mash random keys, then send the line.");
  term_.line("Repeat with different keys each time");
  term_.line("until the bar is full.");
  progressBar();
}

void App::progressBar() {
  const uint32_t bits = rng_.creditedBits();
  term_.print("[");
  for (uint32_t i = 0; i < 16; i++) term_.print(i * 8 < bits ? "#" : "-");
  term_.print("] ").num(bits * 100 / kEntropyTargetBits).line("%");
  if (!rng_.userReady()) prompt("Random keys: ");
}

void App::onEntropy(const char* s, size_t n) {
  const uint32_t got = rng_.creditLine(s, n);
  if (got < 4) term_.line("Too simple or repeated. Mix it up.");
  progressBar();
  if (!rng_.userReady()) return;
  say(Ink::Good, "Randomness collected.");
  if (goal_ == Goal::Restore) askPaste();
  else askNewPass();
}

// ---- Choosing a passphrase -----------------------------------------------------

void App::askNewPass() {
  state_ = State::NewPass;
  updateLed();
  term_.nl();
  say(Ink::Title, goal_ == Goal::Create ? "Create your master passphrase" : "New master passphrase");
  term_.line("At least 12 characters. Five or more");
  term_.line("random words work well. Upper and lower");
  term_.line("case matter.").nl();
  say(Ink::Warn, "If you forget it, nothing can recover");
  say(Ink::Warn, "the vault. There is no reset.").nl();
  say(Ink::Warn, kEchoTip).nl();
  term_.line("Type 'generate' and I'll make one.");
  prompt("New passphrase (hidden): ");
}

void App::onNewPass(char* s, size_t n) {
  // Phone keyboards like to add a space after a word.
  if (n < 12 && (strncmp(s, "generate", 8) == 0 || strncmp(s, "Generate", 8) == 0) && !s[8 + strspn(s + 8, " ")]) {
    offerPhrase();
    return;
  }
  const char* problem = nullptr;
  size_t distinct = 0;
  for (size_t i = 0; i < n; i++) distinct += memchr(s, s[i], i) == nullptr;
  if (n == 0) problem = "Type a passphrase, or 'generate'.";
  else if (n > kPassphraseMax) problem = "Too long: 128 characters at most.";
  else if (s[0] == ' ' || s[n - 1] == ' ') problem = "It can't start or end with a space.";
  else if (countChars(s, n) < kPassphraseMin) problem = "Too short: use 12 or more characters.";
  else if (distinct < 5) problem = "Too repetitive. Try random words.";
  else if (looksLikeLockedCommand(s)) problem = "It can't start with a command word.";
  if (problem) {
    refuse(problem);
    prompt("New passphrase (hidden): ");
    return;
  }
  memcpy(scratch_.pass, s, n);
  scratch_.pass[n] = '\0';
  scratch_.passLen = n;
  state_ = State::ConfirmPass;
  prompt("Type it again (hidden): ");
}

void App::offerPhrase() {
  do {
    scratch_.passLen = generatePhrase(rng_, 6, scratch_.pass);
  } while (looksLikeLockedCommand(scratch_.pass));
  state_ = State::ReviewPhrase;
  secretShown_ = true;
  term_.nl().line("Write this down somewhere safe:").nl();
  term_.line(scratch_.pass).nl();
  term_.line("Enter = use it, 'again' = another one,");
  term_.line("'own' = type your own instead.");
  prompt("> ");
}

void App::onReviewPhrase(const char* s) {
  if (equalsFold(s, "again")) {
    offerPhrase();
  } else if (equalsFold(s, "own")) {
    hideSecret();
    wipe(scratch_.pass, sizeof scratch_.pass);
    askNewPass();
  } else if (!*s) {
    hideSecret();
    state_ = State::ConfirmPass;
    term_.line("Now type it, to be sure you have it.");
    prompt("Passphrase (hidden): ");
  } else {
    refuse("Press Enter, or type 'again' or 'own'.");
    prompt("> ");
  }
}

void App::onConfirmPass(char* s, size_t n) {
  // A trailing space from a phone keyboard is not a mismatch.
  (void)n;
  const char* t = trimSpaces(s);
  if (strcmp(t, scratch_.pass) != 0) {
    refuse("They don't match. Let's start over.");
    wipe(scratch_.pass, sizeof scratch_.pass);
    state_ = State::NewPass;
    prompt("New passphrase (hidden): ");
    return;
  }
  if (goal_ == Goal::Create) {
    job_ = Job::Create;
    term_.line("Creating the vault. Keep it plugged in.");
  } else {
    job_ = Job::Change;
    term_.line("Re-encrypting. Keep it plugged in.");
  }
}

void App::jobCreate() {
  if (!session_.create(scratch_.pass, scratch_.passLen)) {
    led_.flashError();
    store_.scan();
    say(Ink::Bad, "Couldn't write the vault to flash.");
    goHome();
    return;
  }
  clearScratch();
  buildMap(nullptr);
  updateLed();
  say(Ink::Good, "Vault created and unlocked.");
  term_.line("Type 'add' for your first entry.");
  cmdMenu(nullptr);
}

// ---- Unlocking -------------------------------------------------------------------

bool App::delayed() {
  if (wrongCount_ == 0) return false;
  const uint32_t shift = wrongCount_ > 7 ? 6 : wrongCount_ - 1u;
  const uint32_t wait = (1u << shift) * 1000;
  const uint32_t past = hw_.millis() - wrongAt_;
  if (past >= wait) return false;
  term_.print("Wait ").num((wait - past + 999) / 1000).line(" s, then try again.");
  return true;
}

void App::onLocked(char* s, size_t n) {
  if (looksLikeLockedCommand(s)) {
    runCommand(trimSpaces(s));
    return;
  }
  const char* t = trimSpaces(s);
  if (!*t) {
    banner();
    home();
    return;
  }
  (void)n;
  if (delayed()) {
    prompt("Passphrase: ");
    return;
  }
  const size_t len = strlen(t);
  if (len > kPassphraseMax) {
    wrongPassphrase();
    prompt("Passphrase: ");
    return;
  }
  memcpy(scratch_.pass, t, len + 1);
  scratch_.passLen = len;
  job_ = Job::Unlock;
  term_.line("Checking...");
}

void App::wrongPassphrase() {
  if (wrongCount_ < 200) wrongCount_++;
  wrongAt_ = hw_.millis();
  refuse("Wrong passphrase.");
}

void App::jobUnlock() {
  bool seedSaved = false;
  const OpenResult r = session_.unlock(scratch_.pass, scratch_.passLen, &seedSaved);
  clearScratch();
  if (r == OpenResult::WrongPassphrase) {
    wrongPassphrase();
    prompt("Passphrase: ");
    return;
  }
  if (r != OpenResult::Ok) {
    refuse("It opened, but the contents are damaged.");
    term_.line("Use 'wipe', then restore a backup.");
    prompt("Passphrase: ");
    return;
  }
  wrongCount_ = 0;
  buildMap(nullptr);
  updateLed();
  term_.ink(Ink::Good, "Unlocked. ").num(session_.vault().count).line(
      session_.vault().count == 1 ? " entry." : " entries.");
  if (!seedSaved) say(Ink::Bad, "Warning: flash write failed. Back up now.");
  cmdMenu(nullptr);
}

void App::cmdLock(char*) { lock(demo_ ? "Left demo mode." : "Locked."); }

// ---- Changing the passphrase --------------------------------------------------------

void App::cmdPasswd(char*) {
  state_ = State::OldPass;
  prompt("Current passphrase (hidden): ");
}

void App::onOldPass(char* s, size_t n) {
  (void)n;
  const char* t = trimSpaces(s);
  if (delayed()) {
    ready();
    return;
  }
  const size_t len = strlen(t);
  if (len == 0 || len > kPassphraseMax) {
    wrongPassphrase();
    ready();
    return;
  }
  memcpy(scratch_.pass, t, len + 1);
  scratch_.passLen = len;
  job_ = Job::CheckOld;
  term_.line("Checking...");
}

void App::jobCheckOld() {
  const bool ok = session_.checkPassphrase(scratch_.pass, scratch_.passLen);
  clearScratch();
  if (!ok) {
    wrongPassphrase();
    term_.line("The passphrase was not changed.");
    ready();
    return;
  }
  wrongCount_ = 0;
  goal_ = Goal::Change;
  askNewPass();
}

void App::jobChange() {
  if (!session_.changePassphrase(scratch_.pass, scratch_.passLen)) {
    led_.flashError();
    store_.scan();
    lock("Flash write failed partway. Try the new\r\npassphrase first, then the old one.");
    return;
  }
  clearScratch();
  say(Ink::Good, "Passphrase changed.");
  term_.line("Older backups still need the old one.");
  ready();
}

// ---- Wipe and demo ---------------------------------------------------------------------

void App::cmdWipe(char*) {
  state_ = State::WipeConfirm;
  term_.nl();
  say(Ink::Bad, "This erases the vault and settings.");
  say(Ink::Bad, "Only a backup can bring them back.");
  prompt("Type ERASE to go ahead: ");
}

void App::onWipeConfirm(const char* s) {
  if (strcmp(s, "ERASE") != 0) {
    say(Ink::Good, "Not erased.");
    goHome();
    return;
  }
  dropSecrets();
  led_.stopLights();
  led_.lampOff();
  hw_.busyBegin(Busy::Saving);
  const bool a = store_.eraseAll();
  const bool b = prefsStore_.eraseAll();
  hw_.busyEnd();
  prefs_ = Prefs{};
  term_.setColor(prefs_.color);
  led_.setStatusBrightness(prefs_.ledBrightness);
  wrongCount_ = 0;
  if (a && b) say(Ink::Good, "Everything erased.");
  else refuse("Erase failed. Run 'wipe' again.");
  goHome();
}

void App::cmdDemo(char*) {
  static constexpr const char* kFake[][5] = {
      {"Example Mail", "alex@example.com", "not-a-real-password-1", "mail", "Fake demo entry"},
      {"Example Bank", "alex.demo", "Demo!Only-0000-Fake", "money", "Fake demo entry"},
      {"Cat Video Club", "whiskers", "purr-purr-DEMO-42", "fun", ""},
      {"Demo Wi-Fi", "", "fake wifi password", "home", "Router is imaginary"},
      {"Fake Forum", "demo_user", "Totally.Fake.Forum.7", "fun", ""},
      {"Library Card", "000-DEMO", "1234-not-real", "", "Overdue since 1999"},
      {"Moon Rover", "commander", "One-Small-Demo-Step", "space", "Keys under the crater"},
      {"Pizza Points", "alex@example.com", "extra-cheese-DEMO", "food", ""},
      {"Robot Butler", "admin", "beep-boop-fake-99", "home", ""},
      {"Sample Shop", "alex@example.com", "Sample-Shop-Demo-5", "shopping", ""},
      {"Secret Lair", "villain", "sharks-with-DEMO-lasers", "home", "Feed the sharks"},
      {"Time Machine", "doc", "88-miles-per-DEMO", "space", "Service due in 1985"},
  };
  if (state_ != State::Locked) {
    refuse("Demo mode only starts while locked.");
    home();
    return;
  }
  session_.lock();
  demo_ = true;
  Vault& v = session_.vault();
  v.init();
  for (const auto& f : kFake) {
    Entry e = {};
    for (size_t i = 0; i < kFieldCount; i++) setField(e, static_cast<Field>(i), f[i], strlen(f[i]));
    v.add(e);
  }
  buildMap(nullptr);
  updateLed();
  say(Ink::Warn, "DEMO MODE: every entry here is fake.");
  term_.line("Your real vault is not opened, and");
  term_.line("nothing you do here is saved.");
  cmdMenu(nullptr);
}

}  // namespace zv
