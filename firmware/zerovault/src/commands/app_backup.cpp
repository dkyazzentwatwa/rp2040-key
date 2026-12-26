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

void App::cmdBackup(char*) {
  term_.nl().line("Encrypted with your passphrase. Copy");
  term_.line("everything, BEGIN and END included.").nl();
  term_.line(kBegin);
  streamAt_ = 0;
  state_ = State::BackupOut;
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
  say(Ink::Good, "Backup printed.");
  term_.line("It opens only with the passphrase you");
  term_.line("use now, even if you change it later.");
  ready();
}

void App::cmdRestore(char*) { askEntropy(Goal::Restore); }

void App::askPaste() {
  goal_ = Goal::Restore;
  clearScratch();
  state_ = State::RestorePaste;
  updateLed();
  term_.nl().line(Ink::Title, "Restore a backup");
  term_.line("Paste all of it, from the BEGIN line to");
  term_.line("the END line. 'cancel' to stop.");
}

void App::pasteFailed(const char* why) {
  refuse(why);
  term_.line("Nothing was changed.");
  session_.importDiscard();
  // The rest of the paste is still arriving. Without this it would be taken
  // for commands.
  state_ = State::RestoreDrain;
}

void App::onDrain(const char* s) {
  if (strstr(s, "END ZEROVAULT")) goHome();
}

void App::onPaste(char* s, size_t) {
  const char* t = trimSpaces(s);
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
    if (status == BlobStatus::Ok) {
      state_ = State::RestorePass;
      term_.line("Backup received and complete.");
      if (!session_.unlocked()) say(Ink::Warn, kEchoTip);
      prompt("Backup's passphrase (hidden): ");
      return;
    }
    refuse(status == BlobStatus::Unsupported ? "This backup version isn't supported."
                                             : "The backup is incomplete or damaged.");
    term_.line("Nothing was changed. Copy it again.");
    goHome();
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

void App::onRestorePass(char* s, size_t) {
  const char* t = trimSpaces(s);
  const size_t len = strlen(t);
  if (delayed() || len == 0 || len > kPassphraseMax) {
    if (len > kPassphraseMax) refuse("Too long: 128 characters at most.");
    prompt("Backup's passphrase (hidden): ");
    return;
  }
  memcpy(scratch_.pass, t, len + 1);
  scratch_.passLen = len;
  job_ = Job::ImportOpen;
  term_.line("Checking...");
}

void App::jobImportOpen() {
  const OpenResult r = session_.importOpen(scratch_.pass, scratch_.passLen, &importCount_);
  if (r == OpenResult::WrongPassphrase) {
    wrongPassphrase();
    prompt("Backup's passphrase (hidden): ");
    return;
  }
  if (r != OpenResult::Ok || looksLikeLockedCommand(scratch_.pass)) {
    refuse("The backup's contents are not valid.");
    term_.line("Nothing was changed.");
    goHome();
    return;
  }
  wrongCount_ = 0;
  state_ = State::RestoreConfirm;
  term_.nl().print("The backup opened: ").num(importCount_).line(importCount_ == 1 ? " entry." : " entries.");
  if (session_.unlocked()) {
    term_.ink(Ink::Warn, "It replaces your ").num(session_.vault().count).line(" current entries.");
  } else if (store_.state() != StoreState::Blank) {
    say(Ink::Warn, "It replaces what is stored here.");
  }
  term_.line("Its passphrase becomes the passphrase");
  term_.line("for this device.");
  prompt("Type RESTORE to go ahead: ");
}

void App::onRestoreConfirm(const char* s) {
  if (strcmp(s, "RESTORE") != 0) {
    term_.line("Not restored. Nothing was changed.");
    goHome();
    return;
  }
  job_ = Job::ImportCommit;
  term_.line("Restoring. Keep it plugged in.");
}

void App::jobImportCommit() {
  if (!session_.importCommit(scratch_.pass, scratch_.passLen)) {
    led_.flashError();
    store_.scan();
    lock("Restore failed: flash write error.");
    return;
  }
  clearScratch();
  buildMap(nullptr);
  updateLed();
  term_.ink(Ink::Good, "Restored ").num(session_.vault().count).line(
      session_.vault().count == 1 ? " entry." : " entries.");
  cmdMenu(nullptr);
}

}  // namespace zv
