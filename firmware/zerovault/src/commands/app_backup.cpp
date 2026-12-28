// Backup and restore. A backup is the current flash slot, as text.
#include <string.h>

#include "../crypto/crypto.h"
#include "../vault/text.h"
#include "app.h"
#include "base64.h"

namespace zv {
namespace {

constexpr char kBegin[] = "-----BEGIN ZEROVAULT BACKUP V1-----";
constexpr char kEnd[] = "-----END ZEROVAULT BACKUP V1-----";

}  // namespace

void App::showBackup() {
  clearScratch();
  title("Backup");
  term_.line("1 Make a backup");
  term_.line("2 Restore a backup");
  term_.line("0 Back");
  ask("Type a number: ");
}

void App::onBackup(Pick p) {
  if (demo_ && p.number) refuse("That is switched off in the demo.");
  else if (p.number == 1) startBackup();
  else if (p.number == 2) askPaste();
  else refuse("Please type 1, 2 or 0.");
}

void App::startBackup() {
  term_.nl();
  if (session_.hasPin()) {
    term_.line("Copy everything from BEGIN to END and");
    term_.line("keep it somewhere safe. It opens with");
    term_.line("the PIN or password you use now.");
  } else {
    say(Ink::Warn, "Careful: you have no PIN, so anyone who");
    say(Ink::Warn, "gets this text can open it. Copy all of");
    say(Ink::Warn, "it, from BEGIN to END.");
  }
  term_.nl().line(kBegin);
  streamAt_ = 0;
  go(State::BackupOut);
}

void App::streamBackup() {
  const uint8_t* blob = store_.blob();
  const size_t n = store_.blobSize();
  char text[kB64Line + 1];
  while (streamAt_ < n && term_.space() > 1024) {
    const size_t take = n - streamAt_ < kB64LineBytes ? n - streamAt_ : kB64LineBytes;
    b64Encode(blob + streamAt_, take, text);
    term_.line(text);
    streamAt_ += take;
  }
  if (streamAt_ < n) return;
  term_.line(kEnd).nl();
  say(Ink::Good, "That's your backup.");
  show(State::Main);
}

void App::askPaste() {
  go(State::RestorePaste);
  clearScratch();
  title("Restore a backup");
  term_.line("Paste the whole backup and send it,");
  term_.line("from BEGIN to END. Or type 'cancel'.");
}

void App::pasteFailed(const char* why) {
  led_.flashError();
  say(Ink::Bad, why);
  term_.line("Nothing was changed.");
  session_.importDiscard();
  // The rest of the paste is still arriving. Without this it would be taken
  // for menu choices.
  state_ = State::RestoreDrain;
}

void App::onDrain(const char* s) {
  if (strstr(s, "END ZEROVAULT")) back();
}

void App::onPaste(char* t) {
  const size_t n = strlen(t);
  if (input_.tooLong() || input_.hasControl() || input_.hasEscape()) {
    pasteFailed("A line had characters I can't use.");
    return;
  }
  if (n == 0) return;
  if (!pasteStarted_) {
    if (strcmp(t, kBegin) == 0) {
      pasteStarted_ = true;
    } else if (strncmp(t, "-----BEGIN ZEROVAULT", 20) == 0) {
      pasteFailed("This backup version isn't supported.");
    } else {
      pasteFailed("It must start with the BEGIN line.");
    }
    return;
  }
  if (strcmp(t, kEnd) == 0) {
    const BlobStatus status = session_.importCheck(pasteLen_);
    if (status != BlobStatus::Ok) {
      led_.flashError();
      say(Ink::Bad, status == BlobStatus::Unsupported ? "This backup version isn't supported."
                                                      : "The backup is incomplete or damaged.");
      term_.line("Nothing was changed. Copy it again.");
      back();
      return;
    }
    term_.line("Got the whole backup.");
    go(State::RestorePin);
    if (session_.importNeedsPin()) {
      ask("PIN of the backup: ");
    } else {
      job_ = Job::ImportOpen;
      term_.line("Checking...");
    }
    return;
  }
  uint8_t bytes[kB64LineBytes];
  size_t got = 0;
  bool final = false;
  if (pasteFinal_ || !b64Decode(t, n, bytes, &got, &final)) {
    pasteFailed("The backup text is damaged.");
    return;
  }
  if (got > kBlobMax - pasteLen_) {
    pasteFailed("That is too big to be a backup.");
    return;
  }
  memcpy(session_.importBuffer() + pasteLen_, bytes, got);
  pasteLen_ += got;
  pasteFinal_ = final;
}

void App::onRestorePin(const char* s) {
  if (delayed()) {
    askAgain();
    return;
  }
  if (!takePin(s)) {
    refuse(*s ? "That is too long." : "Type the PIN, or 'cancel'.");
    return;
  }
  job_ = Job::ImportOpen;
  term_.line("Checking...");
}

void App::jobImportOpen() {
  const OpenResult r = session_.importOpen(scratch_.pin, scratch_.pinLen, &importCount_);
  if (r == OpenResult::WrongPassphrase && session_.importNeedsPin()) {
    wrongPin();
    return;
  }
  // A PIN that is also a command could never be typed at the locked screen.
  if (r != OpenResult::Ok || isLockedWord(scratch_.pin)) {
    led_.flashError();
    say(Ink::Bad, "The backup's contents are not valid.");
    term_.line("Nothing was changed.");
    back();
    return;
  }
  wrongCount_ = 0;
  go(State::RestoreConfirm);
  term_.print("It has ").num(importCount_).line(importCount_ == 1 ? " password." : " passwords.");
  if (store_.state() != StoreState::Blank) {
    say(Ink::Warn, "It replaces everything saved here now.");
  }
  term_.line(session_.importNeedsPin() ? "Its PIN becomes your PIN." : "It has no PIN, so you won't have one.");
  ask("Type YES to restore it: ");
}

void App::onRestoreConfirm(const char* s) {
  if (!confirmed(s, "Nothing was changed.")) return;
  job_ = Job::ImportCommit;
  term_.line("Restoring. Keep it plugged in.");
}

void App::jobImportCommit() {
  if (!session_.importCommit(scratch_.pin, scratch_.pinLen)) {
    led_.flashError();
    store_.scan();
    lock("Restoring failed while saving.");
    return;
  }
  term_.ink(Ink::Good, "Restored ").num(session_.vault().count).line(
      session_.vault().count == 1 ? " password." : " passwords.");
  show(State::Main);
}

}  // namespace zv
