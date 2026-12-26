// The user interface: a non-blocking state machine over a line-based terminal.
//
//   app.cpp          connect, lock, timers, input routing
//   app_setup.cpp    first run, unlock, passphrases, wipe
//   app_entries.cpp  list, find, show, reveal, add, edit, del, gen, phrase
//   app_backup.cpp   backup and restore
//   app_device.cpp   settings, lamp, lights, status, help
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "../common/platform.h"
#include "../entropy/entropy.h"
#include "../led/led.h"
#include "../storage/prefs.h"
#include "../storage/session.h"
#include "../terminal/terminal.h"

namespace zv {

constexpr char kVersionText[] = "1.0.0";
constexpr size_t kPassphraseMin = 12;  // characters
constexpr size_t kPassphraseMax = 128;  // bytes
constexpr uint32_t kMaxDelaySeconds = 64;
constexpr char kEchoTip[] = "Tip: turn off local echo and logging.";

class App {
 public:
  App(VaultStore& store, PrefsStore& prefs, Session& session, Rng& rng, LedEngine& led,
      Platform& hw)
      : store_(store), prefsStore_(prefs), session_(session), rng_(rng), led_(led), hw_(hw) {}

  void begin();
  void connected();
  void disconnected();

  // True when the next input byte may be handed over. Output has priority, so
  // a prompt is always sent, and echo already right, before input is read.
  bool readyForInput() const { return job_ == Job::None && state_ != State::BackupOut && term_.idle(); }
  void feed(uint8_t b);
  // Call often. Runs timers and pending work, and sends queued output.
  void step(Output& out);

  // Clears every secret in RAM, the random state included. Called from an
  // interrupt just before a reboot into the bootloader.
  void wipeSecrets();

  bool demo() const { return demo_; }
  bool ledGrb() const { return prefs_.ledGrb; }
  Term& term() { return term_; }  // for tests

 private:
  enum class State : uint8_t {
    Offline,         // no terminal connected
    Welcome,         // first run
    Broken,          // storage holds something we can't open
    Entropy,
    NewPass,
    ReviewPhrase,    // offered a generated passphrase
    ConfirmPass,
    Locked,
    Ready,           // unlocked, waiting for a command
    ListMore,
    Hide,            // a secret is on screen; Enter clears it
    AskArg,
    EntryField,      // add and edit
    EntryGen,        // generator options inside add and edit
    DelConfirm,
    OldPass,
    BackupOut,
    RestorePaste,
    RestoreDrain,    // swallowing the rest of a bad paste
    RestorePass,
    RestoreConfirm,
    Settings,
    SettingValue,
    WipeConfirm,
  };
  // Slow work, started once the message announcing it has been sent.
  enum class Job : uint8_t { None, Unlock, Create, CheckOld, Change, ImportOpen, ImportCommit };
  enum class Goal : uint8_t { Create, Change, Restore };

  struct Command {
    const char* name;
    uint8_t number;  // menu number, 0 if it has none
    bool whenLocked;
    bool inDemo;
    const char* usage;
    const char* help;
    void (App::*run)(char* args);
  };
  static const Command kCommands[];
  static const size_t kCommandCount;
  static const Command* findCommand(const char* word);
  // True if this text would be taken as a command at the locked prompt.
  static bool looksLikeLockedCommand(const char* s);

  // app.cpp
  void banner();
  void home();              // the prompt that fits the current situation
  void goHome();            // clears scratch data, then home()
  void prompt(const char* s);
  void ready();
  Term& say(Ink c, const char* s) { return term_.line(c, s); }
  void lock(const char* why);
  void clearScratch();
  void dropSecrets();
  void handleLine();
  void route(char* s, size_t n);
  bool runCommand(char* s);
  void refuse(const char* s);
  void updateLed();
  void runJob();
  Echo echoMode() const;
  bool holdsSecrets() const;
  bool saveVault();
  bool isIdleHome() const;

  // app_setup.cpp
  void showWelcome();
  void showBroken();
  void onWelcome(char* s);
  void onBroken(char* s);
  void onLocked(char* s, size_t n);
  void askEntropy(Goal g);
  void onEntropy(const char* s, size_t n);
  void progressBar();
  void askNewPass();
  void onNewPass(char* s, size_t n);
  void offerPhrase();
  void onReviewPhrase(const char* s);
  void onConfirmPass(char* s, size_t n);
  void onOldPass(char* s, size_t n);
  void jobUnlock();
  void jobCreate();
  void jobCheckOld();
  void jobChange();
  void wrongPassphrase();
  bool delayed();
  void cmdPasswd(char*);
  void cmdLock(char*);
  void cmdWipe(char*);
  void onWipeConfirm(const char* s);
  void cmdDemo(char*);

  // app_entries.cpp
  void buildMap(const char* find);
  void listPage();
  void onListMore(char* s, size_t n);
  Entry* pick(const char* args);
  void askArg(const Command* c, const char* question);
  void onAskArg(char* s);
  void showField(const char* name, const char* value);
  void cmdList(char*);
  void cmdFind(char* args);
  void cmdShow(char* args);
  void cmdReveal(char* args);
  void showSecret(const char* s);
  void hideSecret();
  void onHide(char* s, size_t n);
  void cmdAdd(char*);
  void cmdEdit(char* args);
  void askField();
  void onEntryField(char* s, size_t n);
  void onEntryGen(char* s);
  void nextField();
  void finishEntry();
  void cmdDel(char* args);
  void onDelConfirm(const char* s);
  void cmdGen(char* args);
  void cmdPhrase(char* args);
  bool parseGenOptions(char* args, PasswordOptions* o);

  // app_backup.cpp
  void cmdBackup(char*);
  void streamBackup();
  void cmdRestore(char*);
  void beginRestore();
  void askPaste();
  void onPaste(char* s, size_t n);
  void pasteFailed(const char* why);
  void onDrain(const char* s);
  void onRestorePass(char* s, size_t n);
  void onRestoreConfirm(const char* s);
  void jobImportOpen();
  void jobImportCommit();

  // app_device.cpp
  void cmdHelp(char*);
  void cmdMenu(char*);
  void cmdAbout(char*);
  void cmdStatus(char*);
  void cmdColor(char* args);
  void cmdSettings(char*);
  void onSettings(char* s, size_t n);
  void onSettingValue(const char* s);
  bool savePrefs();
  void cmdLamp(char* args);
  void cmdLights(char* args);
  void startLights(int mode, char* args);
  void announceShow();

  VaultStore& store_;
  PrefsStore& prefsStore_;
  Session& session_;
  Rng& rng_;
  LedEngine& led_;
  Platform& hw_;
  Term term_;
  LineInput input_;
  Prefs prefs_;

  State state_ = State::Offline;
  Job job_ = Job::None;
  Goal goal_ = Goal::Create;
  bool demo_ = false;
  uint32_t lastActivity_ = 0;
  uint8_t wrongCount_ = 0;
  uint32_t wrongAt_ = 0;
  uint32_t bootMs_ = 0;
  uint32_t uptimeS_ = 0;
  uint32_t uptimeMark_ = 0;

  // What the numbers on screen refer to.
  uint16_t map_[kMaxEntries] = {};
  uint16_t mapCount_ = 0;
  uint16_t listAt_ = 0;

  const Command* pending_ = nullptr;  // waiting for its argument
  uint8_t setting_ = 0;
  uint16_t entryId_ = 0;  // being edited or deleted; 0 while adding
  uint8_t field_ = 0;
  bool secretShown_ = false;
  int showIndex_ = -1;

  size_t streamAt_ = 0;
  size_t pasteLen_ = 0;
  bool pasteStarted_ = false, pasteFinal_ = false;
  uint16_t importCount_ = 0;

  // Scratch secrets, wiped by clearScratch().
  struct Scratch {
    char pass[kPassphraseMax + 1];
    size_t passLen;
    char again[kPassphraseMax + 1];
    Entry draft;
  } scratch_ = {};
};

// Shared helpers.
char* trimSpaces(char* s);                       // in place, both ends
char* nextWord(char** rest);                     // splits at spaces, "" at the end
bool parseNumber(const char* s, uint32_t* out);  // digits only

}  // namespace zv
