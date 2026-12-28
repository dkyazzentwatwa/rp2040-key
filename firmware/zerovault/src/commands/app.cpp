#include "app.h"

#include <string.h>

#include "../crypto/crypto.h"
#include "../vault/text.h"

namespace zv {
namespace {

constexpr size_t kPushLines = 40;       // more than a phone screen
constexpr uint32_t kEchoAfterMs = 30;   // see LineInput::showTyped()

// Leaves the text as it is, so a password with spaces around it survives.
bool isCancel(const char* s) {
  s += strspn(s, " ");
  for (const char* c = "cancel"; *c; c++, s++) {
    if ((*s | 0x20) != *c) return false;
  }
  return s[strspn(s, " ")] == '\0';
}

}  // namespace

char* trimSpaces(char* s) {
  while (*s == ' ') s++;
  size_t n = strlen(s);
  while (n && s[n - 1] == ' ') s[--n] = '\0';
  return s;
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

App::Pick App::parsePick(const char* s) {
  Pick p;
  if (parseNumber(s, &p.number)) return p;
  const char c = static_cast<char>(s[0] | 0x20);
  if (s[0] && !s[1] && c >= 'a' && c <= 'z') p.letter = c;
  return p;
}

// ---- Life cycle ------------------------------------------------------------

void App::begin() {
  applyPrefs();
  if (prefs_.lightsAtBoot && prefs_.lights.mode >= 0) led_.startLights(prefs_.lights);
  store_.scan();
  updateLed();
}

void App::connected() {
  input_.reset();
  term_.clear();
  lastActivity_ = hw_.millis();
  state_ = State::Locked;  // home() works out the real one
  term_.nl();
  banner();
  if (store_.state() == StoreState::Ready && store_.header().noPin) unlock();
  else home();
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
  if (demo_) {
    demo_ = false;
    applyPrefs();  // changes made in the demo end with it
  }
  clearScratch();
  wipe(search_, sizeof search_);
  input_.clear();  // not reset(): the LF of a CRLF may still be on its way
  term_.clear();
  job_ = Job::None;
  vaultCount_ = 0;
  itemCount_ = 0;
  group_ = -1;
  itemId_ = 0;
  secretShown_ = false;
}

void App::clearScratch() {
  wipeObj(scratch_);
  session_.importDiscard();
  pasteLen_ = 0;
  pasteStarted_ = pasteFinal_ = false;
}

void App::lock(const char* why) {
  const bool shown = secretShown_;
  dropSecrets();  // also drops anything not yet sent
  state_ = State::Locked;
  term_.nl(shown ? kPushLines : 1);
  say(Ink::Warn, why);
  home();
}

void App::banner() { title("ZeroVault"); }

void App::title(const char* s) {
  term_.nl().ink(Ink::Title, "== ").ink(Ink::Title, s).line(Ink::Title, " ==");
}

void App::ask(const char* question) {
  prompt_ = question;
  if (demo_) term_.ink(Ink::Warn, "[DEMO] ");
  term_.ink(Ink::Prompt, question);
}

void App::refuse(const char* problem) {
  led_.flashError();
  say(Ink::Bad, problem);
  askAgain();
}

// ---- Moving between screens ---------------------------------------------------

void App::go(State s) {
  if (secretShown_) {
    secretShown_ = false;
    term_.nl(kPushLines);
  }
  state_ = s;
}

void App::home() {
  if (open()) {
    show(State::Main);
  } else if (store_.state() == StoreState::Ready) {
    showLocked();
  } else {
    show(store_.state() == StoreState::Blank ? State::Welcome : State::Broken);
  }
  updateLed();
}

void App::show(State s) {
  go(s);
  switch (s) {
    case State::Welcome: showWelcome(); break;
    case State::Broken: showBroken(); break;
    case State::Main: showMain(); break;
    case State::Vaults: showVaults(); break;
    case State::Items: showItems(); break;
    case State::Item: showItem(); break;
    case State::EditItem: showEditItem(); break;
    case State::PickVault: showPickVault(); break;
    case State::HowPassword: showHowPassword(); break;
    case State::Generate:
    case State::Generated: showGenerate(); break;
    case State::Backup: showBackup(); break;
    case State::Settings: showSettings(); break;
    case State::Lights: showLights(); break;
    default: home(); break;
  }
}

void App::back() {
  switch (state_) {
    case State::Items: show(group_ < 0 ? State::Main : State::Vaults); break;
    case State::Item: show(State::Items); break;
    case State::EditItem:
    case State::DeleteItem: show(State::Item); break;
    case State::PickVault: show(fromGenerator_ ? State::Generate : State::EditItem); break;
    case State::HowPassword:
    case State::ItemField:
    case State::ItemPassword:
      show(itemId_ ? State::EditItem : fromGenerator_ ? State::Generate : State::Items);
      break;
    case State::Generated: show(State::Generate); break;
    case State::VaultName: show(renaming_ ? State::Items : State::Vaults); break;
    case State::DeleteVault: show(State::Items); break;
    case State::OldPin:
    case State::SettingValue: show(State::Settings); break;
    case State::NewPin:
    case State::AgainPin:
    case State::EraseConfirm:
      clearScratch();
      if (open()) show(State::Settings);
      else home();
      break;
    case State::RestorePaste:
    case State::RestoreDrain:
    case State::RestorePin:
    case State::RestoreConfirm:
      clearScratch();
      if (open()) show(State::Backup);
      else home();
      break;
    case State::LightValue: show(State::Lights); break;
    default: home(); break;  // Vaults, Search, Settings and the rest
  }
}

void App::showMain() {
  clearScratch();
  title("Main menu");
  term_.line("1 My vaults");
  term_.line("2 Search");
  term_.line("3 Make a password");
  term_.line("4 Backup");
  term_.line("5 Lights");
  term_.line("6 Settings");
  if (demo_) term_.line("7 Leave the demo");
  else if (session_.hasPin()) term_.line("7 Lock");
  ask("Type a number: ");
}

void App::onMain(Pick p) {
  switch (p.number) {
    case 1: show(State::Vaults); return;
    case 2:
      go(State::SearchFor);
      ask("Search for: ");
      return;
    case 3: show(State::Generate); return;
    case 4: show(State::Backup); return;
    case 5: show(State::Lights); return;
    case 6: show(State::Settings); return;
    case 7:
      if (demo_ || session_.hasPin()) {
        lock(demo_ ? "You left the demo." : "Locked.");
        return;
      }
      break;
    default: break;
  }
  refuse("Please type one of the numbers above.");
}

// ---- Timers and slow work --------------------------------------------------------

void App::updateLed() {
  led_.setBase(open() ? LedEngine::Base::Unlocked : LedEngine::Base::Locked);
}

bool App::holdsSecrets() const {
  if (open()) return true;
  switch (state_) {  // setup and restore hold a PIN while nothing is unlocked
    case State::NewPin:
    case State::AgainPin:
    case State::RestorePaste:
    case State::RestoreDrain:
    case State::RestorePin:
    case State::RestoreConfirm: return true;
    default: return job_ != Job::None;
  }
}

bool App::saveVault() {
  if (demo_) return true;  // the demo never touches flash
  if (session_.save()) return true;
  led_.flashError();
  lock("Saving failed. Nothing was changed.");
  return false;
}

void App::step(Output& out) {
  const uint32_t now = hw_.millis();
  // Forget old failures' timestamps so a rolled-over clock can't revive them.
  if (wrongCount_ && now - wrongAt_ > kMaxDelaySeconds * 1000) wrongAt_ = now - kMaxDelaySeconds * 1000;
  if (state_ == State::Offline) return;

  // Applies to queued work too: a terminal that stops reading must not keep
  // the vault open.
  if (holdsSecrets()) {
    const uint32_t minutes = open() ? session_.vault().autoLockMinutes : kAutoLockDefault;
    if (now - lastActivity_ >= minutes * 60000) lock("Locked: nobody typed for a while.");
  }
  if (state_ == State::RestoreDrain && now - lastActivity_ >= 2000) back();
  if (state_ == State::BackupOut) streamBackup();
  if (input_.hasUnshown() && echoMode() == Echo::Full && now - lastActivity_ >= kEchoAfterMs) {
    input_.showTyped(term_);
  }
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
    case State::Locked:
    case State::NewPin:
    case State::AgainPin:
    case State::OldPin:
    case State::RestorePin:
    case State::ItemPassword: return Echo::Newline;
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
      back();
      break;
  }
  input_.clear();
}

void App::handleLine() {
  // Pasted data has its own rules.
  if (state_ != State::RestorePaste && state_ != State::RestoreDrain) {
    if (input_.tooLong()) {
      refuse("That is too long.");
      return;
    }
    if (input_.hasControl()) {
      refuse("That had characters I can't use.");
      return;
    }
    if (input_.hasEscape() && echoMode() != Echo::Full) {
      refuse("Special keys were pressed. Try again.");
      return;
    }
  }
  route(input_.text());
}

void App::route(char* raw) {
  if (state_ == State::RestorePaste || state_ == State::RestoreDrain) {
    char* t = trimSpaces(raw);
    if (equalsFold(t, "cancel")) back();
    else if (state_ == State::RestorePaste) onPaste(t);
    else onDrain(t);
    return;
  }
  // A stored password may start or end with spaces; everything else is trimmed.
  if (state_ == State::ItemPassword && !isCancel(raw)) {
    onItemPassword(raw, input_.length());
    return;
  }
  const char* s = trimSpaces(raw);
  const Pick p = parsePick(s);
  if (equalsFold(s, "cancel") || (isMenu(state_) && strcmp(s, "0") == 0)) {
    back();
    return;
  }
  if (isMenu(state_) && !*s) {
    if (secretShown_) back();
    else show(state_);
    return;
  }
  switch (state_) {
    case State::Offline:
    case State::BackupOut:
    case State::ItemPassword:
    case State::RestorePaste:
    case State::RestoreDrain: break;
    case State::Welcome: onWelcome(p, s); break;
    case State::Broken: onBroken(p, s); break;
    case State::Main: onMain(p); break;
    case State::Vaults: onVaults(p); break;
    case State::Items: onItems(p); break;
    case State::Item: onItem(p); break;
    case State::EditItem: onEditItem(p); break;
    case State::PickVault: onPickVault(p); break;
    case State::HowPassword: onHowPassword(p); break;
    case State::Generate: onGenerate(p); break;
    case State::Generated: onGenerated(p); break;
    case State::Backup: onBackup(p); break;
    case State::Settings: onSettings(p); break;
    case State::Lights: onLights(p); break;
    case State::Locked: onLocked(s); break;
    case State::NewPin: onNewPin(s); break;
    case State::AgainPin: onAgainPin(s); break;
    case State::OldPin: onOldPin(s); break;
    case State::EraseConfirm: onErase(s); break;
    case State::VaultName: onVaultName(s); break;
    case State::SearchFor: onSearch(s); break;
    case State::ItemField: onItemField(s); break;
    case State::DeleteItem: onDeleteItem(s); break;
    case State::DeleteVault: onDeleteVault(s); break;
    case State::RestorePin: onRestorePin(s); break;
    case State::RestoreConfirm: onRestoreConfirm(s); break;
    case State::SettingValue: onSettingValue(s); break;
    case State::LightValue: onLightValue(s); break;
  }
}

// For questions that need a full "yes". Anything else means no.
bool App::confirmed(const char* s, const char* otherwise) {
  if (equalsFold(s, "yes")) return true;
  term_.line(otherwise);
  back();
  return false;
}

}  // namespace zv
