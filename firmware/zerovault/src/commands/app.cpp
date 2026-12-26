#include "app.h"

#include <string.h>

#include "../crypto/crypto.h"
#include "../vault/text.h"

namespace zv {

char* trimSpaces(char* s) {
  while (*s == ' ') s++;
  size_t n = strlen(s);
  while (n && s[n - 1] == ' ') s[--n] = '\0';
  return s;
}

char* nextWord(char** rest) {
  char* s = *rest;
  while (*s == ' ') s++;
  char* word = s;
  while (*s && *s != ' ') s++;
  if (*s) *s++ = '\0';
  while (*s == ' ') s++;
  *rest = s;
  return word;
}

bool parseNumber(const char* s, uint32_t* out) {
  if (!*s) return false;
  uint32_t v = 0;
  for (; *s; s++) {
    if (*s < '0' || *s > '9' || v > 99999) return false;
    v = v * 10 + static_cast<uint32_t>(*s - '0');
  }
  *out = v;
  return true;
}

const App::Command App::kCommands[] = {
    {"list", 1, false, true, "list", "all entries, no passwords", &App::cmdList},
    {"find", 2, false, true, "find <text>", "search label, user, tag", &App::cmdFind},
    {"show", 3, false, true, "show <n>", "details, password hidden", &App::cmdShow},
    {"reveal", 4, false, true, "reveal <n>", "print the password", &App::cmdReveal},
    {"add", 5, false, true, "add", "new entry", &App::cmdAdd},
    {"edit", 6, false, true, "edit <n>", "change an entry", &App::cmdEdit},
    {"del", 7, false, true, "del <n>", "delete an entry", &App::cmdDel},
    {"gen", 8, false, true, "gen [length]", "random password", &App::cmdGen},
    {"phrase", 9, false, true, "phrase [words]", "random word phrase", &App::cmdPhrase},
    {"passwd", 10, false, false, "passwd", "change the passphrase", &App::cmdPasswd},
    {"backup", 11, false, false, "backup", "print encrypted backup", &App::cmdBackup},
    {"restore", 12, false, false, "restore", "load a backup", &App::cmdRestore},
    {"settings", 13, false, true, "settings", "auto-lock, color, LED", &App::cmdSettings},
    {"lamp", 14, true, true, "lamp <color> [1-100]", "LED as a light", &App::cmdLamp},
    {"lights", 15, true, true, "lights", "LED light modes", &App::cmdLights},
    {"status", 16, false, true, "status", "entries, version, uptime", &App::cmdStatus},
    {"lock", 17, false, true, "lock", "lock now", &App::cmdLock},
    {"wipe", 18, true, false, "wipe", "erase everything", &App::cmdWipe},
    {"menu", 0, false, true, "menu", "short numbered menu", &App::cmdMenu},
    {"help", 0, true, true, "help", "this list", &App::cmdHelp},
    {"about", 0, true, true, "about", "what this is", &App::cmdAbout},
    {"color", 0, true, true, "color on|off", "terminal colors", &App::cmdColor},
    {"demo", 0, true, false, "demo", "fake data, for videos", &App::cmdDemo},
};
const size_t App::kCommandCount = sizeof kCommands / sizeof kCommands[0];

const App::Command* App::findCommand(const char* word) {
  uint32_t n = 0;
  const bool isNumber = parseNumber(word, &n) && n != 0;
  for (size_t i = 0; i < kCommandCount; i++) {
    if (isNumber ? kCommands[i].number == n : equalsFold(kCommands[i].name, word)) {
      return &kCommands[i];
    }
  }
  return nullptr;
}

bool App::looksLikeLockedCommand(const char* s) {
  char word[12];
  size_t n = 0;
  while (*s == ' ') s++;
  while (s[n] && s[n] != ' ') {
    if (n + 1 >= sizeof word) return false;
    word[n] = s[n];
    n++;
  }
  word[n] = '\0';
  const Command* c = findCommand(word);
  uint32_t number;
  const bool hit = c && c->whenLocked && !parseNumber(word, &number);
  wipe(word, sizeof word);
  return hit;
}

// ---- Life cycle ------------------------------------------------------------

void App::begin() {
  prefs_ = prefsStore_.load();
  term_.setColor(prefs_.color);
  led_.setStatusBrightness(prefs_.ledBrightness);
  if (prefs_.lightsAtBoot && prefs_.lights.mode >= 0) led_.startLights(prefs_.lights);
  store_.scan();
  bootMs_ = uptimeMark_ = hw_.millis();
  updateLed();
}

void App::connected() {
  input_.reset();
  term_.clear();
  lastActivity_ = hw_.millis();
  state_ = State::Locked;  // home() works out the real one
  term_.nl();
  banner();
  goHome();
}

void App::disconnected() {
  dropSecrets();
  state_ = State::Offline;
  updateLed();
}

void App::wipeSecrets() {
  dropSecrets();
  rng_.wipeState();
}

void App::dropSecrets() {
  rng_.flushTyped();
  session_.lock();
  demo_ = false;
  clearScratch();
  input_.clear();  // not reset(): the LF of a CRLF may still be on its way
  term_.clear();
  job_ = Job::None;
  mapCount_ = 0;
  secretShown_ = false;
}

void App::clearScratch() {
  wipeObj(scratch_);
  session_.importDiscard();
  pending_ = nullptr;
  entryId_ = 0;
  pasteLen_ = 0;
  pasteStarted_ = pasteFinal_ = false;
}

void App::lock(const char* why) {
  const bool shown = secretShown_;
  dropSecrets();  // also drops anything not yet sent
  state_ = State::Locked;
  term_.nl();
  if (shown) term_.nl(60);
  say(Ink::Warn, why);
  goHome();
}

void App::banner() {
  term_.line(Ink::Title, "=== ZeroVault ===");
  term_.print("DIY password manager, v").line(kVersionText);
}

void App::goHome() {
  clearScratch();
  home();
}

void App::home() {
  if (session_.unlocked() || demo_) {
    state_ = State::Ready;
  } else {
    switch (store_.state()) {
      case StoreState::Ready: state_ = State::Locked; break;
      case StoreState::Blank: state_ = State::Welcome; break;
      default: state_ = State::Broken; break;
    }
  }
  updateLed();
  switch (state_) {
    case State::Ready: ready(); break;
    case State::Welcome: showWelcome(); break;
    case State::Broken: showBroken(); break;
    default:
      say(Ink::Dim, "'help' lists commands.");
      prompt("Passphrase: ");
  }
}

void App::ready() {
  state_ = State::Ready;
  prompt("vault> ");
}

void App::prompt(const char* s) {
  if (demo_) term_.ink(Ink::Warn, "[DEMO] ");
  term_.ink(Ink::Prompt, s);
}

void App::updateLed() {
  led_.setStatus(state_ == State::Entropy ? LedEngine::Status::Entropy : LedEngine::Status::None);
  led_.setBase(session_.unlocked() || demo_ ? LedEngine::Base::Unlocked : LedEngine::Base::Locked);
}

bool App::isIdleHome() const { return state_ == State::Locked || state_ == State::Ready; }

bool App::holdsSecrets() const {
  // Setup and restore steps hold a passphrase even though nothing is unlocked.
  return session_.unlocked() || demo_ ||
         !(state_ == State::Locked || state_ == State::Welcome || state_ == State::Broken ||
           state_ == State::Offline);
}

bool App::saveVault() {
  if (demo_) return true;  // demo mode never touches flash
  if (session_.save()) return true;
  led_.flashError();
  lock("Save failed, so nothing was changed.");
  return false;
}

void App::step(Output& out) {
  const uint32_t now = hw_.millis();
  while (now - uptimeMark_ >= 1000) {
    uptimeMark_ += 1000;
    uptimeS_++;
  }
  // Forget old failures' timestamps so a rolled-over clock can't revive them.
  if (wrongCount_ && now - wrongAt_ > kMaxDelaySeconds * 1000) wrongAt_ = now - kMaxDelaySeconds * 1000;
  if (state_ == State::Offline) return;

  // Applies to queued work too: a terminal that stops reading must not keep
  // the vault open.
  if (holdsSecrets()) {
    const uint32_t minutes =
        session_.unlocked() || demo_ ? session_.vault().autoLockMinutes : kAutoLockDefault;
    if (now - lastActivity_ >= minutes * 60000) lock("Locked: no activity.");
  }
  if (state_ == State::RestoreDrain && now - lastActivity_ >= 2000) goHome();
  if (state_ == State::BackupOut) streamBackup();
  announceShow();
  term_.pump(out);
  if (job_ != Job::None && term_.idle()) runJob();
}

void App::runJob() {
  const Job j = job_;
  job_ = Job::None;
  switch (j) {
    case Job::None: break;
    case Job::Unlock: jobUnlock(); break;
    case Job::Create: jobCreate(); break;
    case Job::CheckOld: jobCheckOld(); break;
    case Job::Change: jobChange(); break;
    case Job::ImportOpen: jobImportOpen(); break;
    case Job::ImportCommit: jobImportCommit(); break;
  }
  updateLed();
  lastActivity_ = hw_.millis();  // the wait was ours, not the user's
}

// ---- Input -----------------------------------------------------------------

Echo App::echoMode() const {
  switch (state_) {
    case State::RestorePaste:
    case State::RestoreDrain: return Echo::None;
    case State::Entropy:
    case State::NewPass:
    case State::ConfirmPass:
    case State::Locked:  // may be a command, but may be the passphrase
    case State::OldPass:
    case State::RestorePass: return Echo::Newline;
    case State::EntryField:
      return static_cast<Field>(field_) == Field::Password ? Echo::Newline : Echo::Full;
    default: return Echo::Full;
  }
}

void App::feed(uint8_t b) {
  if (state_ == State::Offline) return;
  lastActivity_ = hw_.millis();
  rng_.typed(b, hw_.micros());
  switch (input_.feed(b, term_, echoMode())) {
    case LineEvent::None: return;
    case LineEvent::Line:
      rng_.flushTyped();
      handleLine();
      break;
    case LineEvent::Interrupt:
      input_.clear();
      term_.nl();
      char cancel[] = "cancel";
      route(cancel, 6);
      break;
  }
  input_.clear();
}

void App::refuse(const char* s) {
  led_.flashError();
  say(Ink::Bad, s);
}

void App::handleLine() {
  const bool hidden = echoMode() != Echo::Full;
  // Pasted data and random typing have their own rules.
  const bool raw = state_ == State::RestorePaste || state_ == State::RestoreDrain || state_ == State::Entropy;
  if (!raw) {
    const char* problem = nullptr;
    if (input_.tooLong()) {
      problem = "That line is too long. Try again.";
    } else if (input_.hasControl()) {
      problem = "That had characters I can't use.";
    } else if (hidden && input_.hasEscape()) {
      problem = "Special keys were pressed. Try again.";
    }
    if (problem) {
      refuse(problem);
      prompt("Try again, or 'cancel': ");
      return;
    }
  }
  route(input_.text(), input_.length());
}

void App::route(char* s, size_t n) {
  // `cancel` leaves any flow. Lines at the home prompts pass through.
  char trimmed[8] = {};
  if (n < 16) {
    const char* p = s;
    while (*p == ' ') p++;
    size_t len = strlen(p);
    while (len && p[len - 1] == ' ') len--;
    if (len == 6) memcpy(trimmed, p, 6);
  }
  const bool cancel = equalsFold(trimmed, "cancel");
  wipe(trimmed, sizeof trimmed);
  if (cancel) {
    if (state_ == State::Hide) hideSecret();
    const bool home = isIdleHome() || state_ == State::Welcome || state_ == State::Broken;
    say(Ink::Dim, home ? "Nothing to cancel." : "Cancelled. Nothing was saved.");
    goHome();
    return;
  }
  switch (state_) {
    case State::Offline:
    case State::BackupOut: break;
    case State::Welcome: onWelcome(trimSpaces(s)); break;
    case State::Broken: onBroken(trimSpaces(s)); break;
    case State::Entropy: onEntropy(s, n); break;
    case State::NewPass: onNewPass(s, n); break;
    case State::ReviewPhrase: onReviewPhrase(trimSpaces(s)); break;
    case State::ConfirmPass: onConfirmPass(s, n); break;
    case State::Locked: onLocked(s, n); break;
    case State::Ready:
      if (*trimSpaces(s)) runCommand(trimSpaces(s));
      else ready();
      break;
    case State::ListMore: onListMore(s, n); break;
    case State::Hide: onHide(s, n); break;
    case State::AskArg: onAskArg(trimSpaces(s)); break;
    case State::EntryField: onEntryField(s, n); break;
    case State::EntryGen: onEntryGen(s); break;
    case State::DelConfirm: onDelConfirm(trimSpaces(s)); break;
    case State::OldPass: onOldPass(s, n); break;
    case State::RestorePaste: onPaste(s, n); break;
    case State::RestoreDrain: onDrain(s); break;
    case State::RestorePass: onRestorePass(s, n); break;
    case State::RestoreConfirm: onRestoreConfirm(trimSpaces(s)); break;
    case State::Settings: onSettings(s, n); break;
    case State::SettingValue: onSettingValue(trimSpaces(s)); break;
    case State::WipeConfirm: onWipeConfirm(trimSpaces(s)); break;
  }
}

bool App::runCommand(char* s) {
  char* args = s;
  const char* word = nextWord(&args);
  const Command* c = findCommand(word);
  const bool open = session_.unlocked() || demo_;
  if (!c) {
    refuse("I don't know that command.");
    term_.line("Type 'menu' or 'help'.");
    home();
    return false;
  }
  if (demo_ && !c->inDemo) {
    refuse("Not available in demo mode.");
    term_.line("Type 'lock' to leave the demo.");
    ready();
    return false;
  }
  if (!open && !c->whenLocked) {
    refuse("Unlock first.");
    home();
    return false;
  }
  (this->*c->run)(args);
  return true;
}

}  // namespace zv
