// The user interface: numbered menus over a line-based terminal. A non-blocking
// state machine, where every state is one screen or one question.
//
//   app.cpp         connect, lock, timers, input routing, main menu
//   app_setup.cpp   first run, PIN, unlocking, erasing, demo
//   app_vaults.cpp  vaults, passwords, search, password generator
//   app_backup.cpp  backup and restore
//   app_device.cpp  settings, lights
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

constexpr char kVersionText[] = "2.0.0";
constexpr size_t kPinMin = 4;    // characters
constexpr size_t kPinMax = 128;  // bytes
constexpr uint32_t kMaxDelaySeconds = 64;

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
    Offline,  // no terminal connected

    // Menus. "0" goes back and an empty line shows the menu again.
    Welcome,     // first run
    Broken,      // storage holds something we can't open
    Main,
    Vaults,
    Items,       // the passwords in one vault, or search results
    Item,        // one password, on screen
    EditItem,
    PickVault,   // where to save or move a password
    HowPassword, // make one, or type one
    Generate,
    Generated,   // a new password, on screen
    Backup,
    Settings,
    Lights,
    LastMenu = Lights,

    // Questions. "cancel" goes back.
    Locked,
    NewPin,
    AgainPin,
    OldPin,
    EraseConfirm,
    VaultName,
    SearchFor,
    ItemField,
    ItemPassword,
    DeleteItem,
    DeleteVault,
    BackupOut,
    RestorePaste,
    RestoreDrain,  // swallowing the rest of a bad paste
    RestorePin,
    RestoreConfirm,
    SettingValue,
    LightValue,
  };
  // Slow work, started once the message announcing it has been sent.
  enum class Job : uint8_t { None, Unlock, Create, CheckOld, Change, ImportOpen, ImportCommit };
  enum class Goal : uint8_t { Create, Change, Remove };  // what the PIN questions are for

  // A menu answer: a number, a lower-case letter, or neither.
  struct Pick {
    uint32_t number = 0;
    char letter = '\0';
  };
  static Pick parsePick(const char* s);

  // app.cpp
  static bool isMenu(State s) { return s > State::Offline && s <= State::LastMenu; }
  void go(State s);    // changes state, and pushes a visible password off screen
  void show(State s);  // goes to a menu and prints it
  void back();
  void home();         // the screen that fits the current situation
  void title(const char* s);
  void ask(const char* question);  // prints a prompt and remembers it
  void askAgain() { ask(prompt_); }
  void refuse(const char* problem);  // says what is wrong and asks again
  void say(Ink c, const char* s) { term_.line(c, s); }
  void banner();
  void lock(const char* why);
  void clearScratch();
  void dropSecrets();
  void handleLine();
  void route(char* s);
  bool confirmed(const char* s, const char* otherwise);
  void updateLed();
  void runJob();
  Echo echoMode() const;
  bool open() const { return session_.unlocked() || demo_; }
  bool holdsSecrets() const;
  bool saveVault();
  void showMain();
  void onMain(Pick p);

  // app_setup.cpp
  void showWelcome();
  void onWelcome(Pick p, const char* s);
  void showBroken();
  void onBroken(Pick p, const char* s);
  void showLocked();
  static bool isLockedWord(const char* s);
  bool runLockedWord(const char* s);
  void onLocked(const char* s);
  void askNewPin(Goal g);
  void onNewPin(const char* s);
  void onAgainPin(const char* s);
  void askOldPin(Goal g);
  void onOldPin(const char* s);
  bool takePin(const char* s);  // into scratch_.pin
  void unlock();
  void jobUnlock();
  void jobCreate();
  void jobCheckOld();
  void jobChange();
  void wrongPin();
  bool delayed();
  void askErase();
  void onErase(const char* s);
  void startDemo();

  // app_vaults.cpp
  size_t listVaults();
  int vaultAt(uint32_t number) const;
  void showVaults();
  void onVaults(Pick p);
  void askVaultName(int group);
  void onVaultName(const char* s);
  void onSearch(const char* s);
  void buildItems();
  void showItems();
  void onItems(Pick p);
  void showItem();
  void onItem(Pick p);
  void onDeleteItem(const char* s);
  void onDeleteVault(const char* s);
  void showSecret(const char* s);
  void startAdd(bool keepPassword);
  bool vaultFull();
  void askField(Field f);
  void onItemField(const char* s);
  void onItemPassword(const char* s, size_t n);
  void showHowPassword();
  void onHowPassword(Pick p);
  void passwordReady();
  void saveItem();
  void showEditItem();
  void onEditItem(Pick p);
  void showPickVault();
  void onPickVault(Pick p);
  void showGenerate();
  void onGenerate(Pick p);
  void onGenerated(Pick p);
  bool fieldProblem(FieldError e, size_t n, size_t max);

  // app_backup.cpp
  void showBackup();
  void onBackup(Pick p);
  void startBackup();
  void streamBackup();
  void askPaste();
  void onPaste(char* s);
  void pasteFailed(const char* why);
  void onDrain(const char* s);
  void onRestorePin(const char* s);
  void onRestoreConfirm(const char* s);
  void jobImportOpen();
  void jobImportCommit();

  // app_device.cpp
  void showSettings();
  void onSettings(Pick p);
  void onSettingValue(const char* s);
  void about();
  bool savePrefs();
  void applyPrefs();
  void showLights();
  void onLights(Pick p);
  void askLight(char what);
  void onLightValue(const char* s);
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
  const char* prompt_ = "";
  bool demo_ = false;
  bool secretShown_ = false;
  uint32_t lastActivity_ = 0;
  uint8_t wrongCount_ = 0;
  uint32_t wrongAt_ = 0;

  // What the numbers on screen mean, until the list is shown again.
  uint8_t vaultMap_[kMaxGroups] = {};
  uint8_t vaultCount_ = 0;
  uint16_t itemMap_[kMaxEntries] = {};
  uint16_t itemCount_ = 0;
  uint16_t page_ = 0;

  int group_ = -1;        // the vault being looked at, or -1 for search results
  uint16_t itemId_ = 0;   // the password being looked at; 0 while adding
  bool renaming_ = false;
  bool fromGenerator_ = false;
  Field field_ = Field::Label;
  uint8_t setting_ = 0;
  char light_ = '\0';
  int showIndex_ = -1;

  size_t streamAt_ = 0;
  size_t pasteLen_ = 0;
  bool pasteStarted_ = false, pasteFinal_ = false;
  uint16_t importCount_ = 0;

  // Scratch secrets, wiped by clearScratch().
  struct Scratch {
    char pin[kPinMax + 1];
    size_t pinLen;
    Entry draft;
  } scratch_ = {};
  char search_[kLabelMax + 1] = {};
};

// Shared helpers.
char* trimSpaces(char* s);                       // in place, both ends
bool parseNumber(const char* s, uint32_t* out);  // digits only

}  // namespace zv
