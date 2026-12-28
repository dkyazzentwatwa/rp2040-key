// Vaults, the passwords in them, search, and making new passwords.
#include <string.h>

#include "../crypto/crypto.h"
#include "../vault/text.h"
#include "app.h"

namespace zv {
namespace {

constexpr uint16_t kPageSize = 8;

}  // namespace

// ---- Vaults ----------------------------------------------------------------------

size_t App::listVaults() {
  const Vault& v = session_.vault();
  vaultCount_ = 0;
  for (size_t g = 0; g < kMaxGroups; g++) {
    if (!v.groupUsed(g)) continue;
    vaultMap_[vaultCount_++] = static_cast<uint8_t>(g);
    term_.num(vaultCount_).print(" ").print(v.groups[g]).print(" (");
    term_.num(static_cast<uint32_t>(v.groupSize(g))).line(")");
  }
  return vaultCount_;
}

int App::vaultAt(uint32_t number) const {
  return number >= 1 && number <= vaultCount_ ? vaultMap_[number - 1] : -1;
}

void App::showVaults() {
  clearScratch();
  title("My vaults");
  if (listVaults() == 0) term_.line("You have no vaults yet.");
  term_.nl().line("N New vault");
  term_.line("0 Back");
  ask("Type a number to open, or N: ");
}

void App::onVaults(Pick p) {
  const int g = vaultAt(p.number);
  if (g >= 0) {
    group_ = g;
    page_ = 0;
    show(State::Items);
  } else if (p.letter == 'n') {
    if (vaultCount_ >= kMaxGroups) refuse("You can have 20 vaults at most.");
    else askVaultName(-1);
  } else {
    refuse("Please type one of the choices above.");
  }
}

// For a new vault, or to rename one.
void App::askVaultName(int group) {
  renaming_ = group >= 0;
  go(State::VaultName);
  if (!renaming_) term_.line("Like Email, Work or Games.");
  ask(renaming_ ? "New name: " : "Name for the vault: ");
}

void App::onVaultName(const char* s) {
  Vault& v = session_.vault();
  const int same = v.findGroup(s);
  if (same >= 0 && !(renaming_ && same == group_)) {
    refuse("You already have one with that name.");
    return;
  }
  const size_t n = strlen(s);
  // Checked before anything changes.
  if (fieldProblem(n == 0 ? FieldError::Required : n > kGroupMax ? FieldError::TooLong
                   : isCleanText(s, n) ? FieldError::None : FieldError::BadText, n, kGroupMax)) {
    return;
  }
  if (renaming_) v.renameGroup(static_cast<size_t>(group_), s);
  else group_ = v.addGroup(s);
  if (!saveVault()) return;
  say(Ink::Good, "Saved.");
  page_ = 0;
  show(State::Items);
}

void App::onDeleteVault(const char* s) {
  if (!confirmed(s, "Nothing was deleted.")) return;
  session_.vault().removeGroup(static_cast<size_t>(group_));
  if (!saveVault()) return;
  say(Ink::Good, "Deleted.");
  show(State::Vaults);
}

// ---- Lists of passwords --------------------------------------------------------------

void App::onSearch(const char* s) {
  const size_t n = strlen(s);
  if (n == 0 || n >= sizeof search_) {
    refuse(n ? "That is too long." : "Type part of a name, or 'cancel'.");
    return;
  }
  memcpy(search_, s, n + 1);
  group_ = -1;
  page_ = 0;
  show(State::Items);
}

// Everything in group_, or everything matching search_, sorted by name.
void App::buildItems() {
  Vault& v = session_.vault();
  itemCount_ = 0;
  for (size_t i = 0; i < v.count; i++) {
    const Entry& e = v.entries[i];
    const auto matches = [&](const char* text) {
      return containsFold(text, strlen(text), search_, strlen(search_));
    };
    if (group_ >= 0 ? e.group != group_
                    : !matches(e.label) && !matches(e.user) && !matches(v.groups[e.group])) {
      continue;
    }
    size_t at = itemCount_++;
    while (at > 0 && compareFold(v.byId(itemMap_[at - 1])->label, e.label) > 0) {
      itemMap_[at] = itemMap_[at - 1];
      at--;
    }
    itemMap_[at] = e.id;
  }
  if (page_ >= itemCount_) page_ = 0;
}

void App::showItems() {
  Vault& v = session_.vault();
  clearScratch();
  buildItems();
  title(group_ < 0 ? "Search results" : v.groups[group_]);
  if (itemCount_ == 0) {
    term_.line(group_ < 0 ? "Nothing found." : "No passwords in here yet.");
  }
  const uint16_t end = static_cast<uint16_t>(itemCount_ - page_ > kPageSize ? page_ + kPageSize : itemCount_);
  for (uint16_t i = page_; i < end; i++) {
    const Entry* e = v.byId(itemMap_[i]);
    term_.num(i + 1u).print(" ").line(Ink::Title, e->label);
    if (e->user[0]) term_.print("   ").line(e->user);
  }
  term_.nl();
  if (itemCount_ > kPageSize) {
    term_.print("M More (").num(page_ + 1u).print("-").num(end).print(" of ").num(itemCount_).line(")");
  }
  if (group_ >= 0) {
    term_.line("A Add a password");
    term_.line("R Rename this vault");
    term_.line("D Delete this vault");
  }
  term_.line("0 Back");
  ask(itemCount_ ? "Type a number or letter: "
                 : group_ < 0 ? "Type 0 to go back: " : "Type a letter: ");
}

void App::onItems(Pick p) {
  if (p.number >= 1 && p.number <= itemCount_) {
    itemId_ = itemMap_[p.number - 1];
    show(State::Item);
    return;
  }
  if (p.letter == 'm' && itemCount_ > kPageSize) {
    page_ = static_cast<uint16_t>(page_ + kPageSize);  // starts over after the last page
    show(State::Items);
    return;
  }
  if (group_ >= 0) {
    switch (p.letter) {
      case 'a':
        if (!vaultFull()) {
          fromGenerator_ = false;
          startAdd(false);
        }
        return;
      case 'r': askVaultName(group_); return;
      case 'd': {
        go(State::DeleteVault);
        const uint32_t n = static_cast<uint32_t>(session_.vault().groupSize(static_cast<size_t>(group_)));
        term_.print("Delete ").print(session_.vault().groups[group_]).line("?");
        if (n) {
          term_.ink(Ink::Bad, "Its ").num(n).line(Ink::Bad, n == 1 ? " password goes too." : " passwords go too.");
        }
        ask("Type YES to delete it: ");
        return;
      }
      default: break;
    }
  }
  refuse("Please type one of the choices above.");
}

// ---- One password -------------------------------------------------------------------------

// Alone on its line, with no colour codes around it, so it is easy to copy.
void App::showSecret(const char* s) {
  secretShown_ = true;
  term_.nl().line(s).nl();
}

void App::showItem() {
  clearScratch();
  const Vault& v = session_.vault();
  const Entry* e = session_.vault().byId(itemId_);
  if (!e) {
    show(State::Items);
    return;
  }
  title(e->label);
  if (group_ < 0) term_.print("Vault: ").line(v.groups[e->group]);
  if (e->user[0]) term_.print("Username: ").line(e->user);
  if (e->note[0]) term_.print("Note: ").line(e->note);
  term_.line("Password:");
  showSecret(e->password);
  term_.line("E Edit");
  term_.line("D Delete");
  term_.line("0 Back (hides the password)");
  ask("Type a letter or 0: ");
}

void App::onItem(Pick p) {
  if (p.letter == 'e') {
    show(State::EditItem);
  } else if (p.letter == 'd') {
    go(State::DeleteItem);
    term_.print("Delete ").print(session_.vault().byId(itemId_)->label).line("?");
    ask("Type YES to delete it: ");
  } else {
    refuse("Please type E, D or 0.");
  }
}

void App::onDeleteItem(const char* s) {
  if (!confirmed(s, "Nothing was deleted.")) return;
  session_.vault().remove(itemId_);
  itemId_ = 0;
  if (!saveVault()) return;
  say(Ink::Good, "Deleted.");
  show(State::Items);
}

// ---- Adding and editing ------------------------------------------------------------------------

bool App::vaultFull() {
  if (session_.vault().count < kMaxEntries) return false;
  refuse("It's full: 100 passwords at most.");
  return true;
}

void App::startAdd(bool keepPassword) {
  itemId_ = 0;
  if (!keepPassword) clearScratch();
  scratch_.draft.group = static_cast<uint8_t>(group_);
  go(State::ItemField);
  term_.nl().line("New password ('cancel' to stop)");
  askField(Field::Label);
}

void App::askField(Field f) {
  field_ = f;
  go(State::ItemField);
  const bool editing = itemId_ != 0;
  if (editing) {
    const char* now = fieldPtr(scratch_.draft, f);
    term_.print("Now: ").line(*now ? now : "(empty)");
    if (f != Field::Label) term_.line("Enter by itself clears it.");
  }
  switch (f) {
    case Field::Label: ask(editing ? "New name: " : "Name (like Gmail): "); break;
    case Field::User: ask(editing ? "New username: " : "Username (Enter to skip): "); break;
    default: ask("New note: "); break;
  }
}

// Reports a problem and asks again. Returns false if there was none.
bool App::fieldProblem(FieldError e, size_t n, size_t max) {
  switch (e) {
    case FieldError::None: return false;
    case FieldError::Required: refuse("Please type something, or 'cancel'."); break;
    case FieldError::BadText: refuse("That had characters I can't use."); break;
    case FieldError::TooLong:
      term_.print("That is ").num(static_cast<uint32_t>(n)).print(" long. The limit is ");
      term_.num(static_cast<uint32_t>(max)).line(".");
      refuse("Please type a shorter one.");
      break;
  }
  return true;
}

void App::onItemField(const char* s) {
  const size_t n = strlen(s);
  if (fieldProblem(setField(scratch_.draft, field_, s, n), n, fieldMax(field_))) return;
  if (itemId_) saveItem();
  else if (field_ == Field::Label) askField(Field::User);
  else if (scratch_.draft.password[0]) saveItem();  // it came from the generator
  else show(State::HowPassword);
}

void App::showHowPassword() {
  term_.nl().line("Password:");
  term_.line("1 Make a strong one for me");
  term_.line("2 Make one without symbols");
  term_.line("3 I'll type my own");
  ask("Type a number: ");
}

void App::onHowPassword(Pick p) {
  if (p.number == 1 || p.number == 2) {
    PasswordOptions o;
    o.symbols = p.number == 1;
    wipe(scratch_.draft.password, sizeof scratch_.draft.password);
    generatePassword(rng_, o, scratch_.draft.password);
    saveItem();
  } else if (p.number == 3) {
    go(State::ItemPassword);
    ask("Password: ");
  } else {
    refuse("Please type 1, 2 or 3.");
  }
}

void App::onItemPassword(const char* s, size_t n) {
  if (fieldProblem(setField(scratch_.draft, Field::Password, s, n), n, kPasswordMax)) return;
  if (s[0] == ' ' || s[n - 1] == ' ') say(Ink::Warn, "Note: it starts or ends with a space.");
  saveItem();
}

// Stores the draft, new or changed, and shows the result.
void App::saveItem() {
  Vault& v = session_.vault();
  if (itemId_) v.replace(itemId_, scratch_.draft);
  else itemId_ = v.add(scratch_.draft);
  clearScratch();
  if (!saveVault()) return;
  say(Ink::Good, "Saved.");
  show(State::Item);
}

void App::showEditItem() {
  clearScratch();
  const Entry* e = session_.vault().byId(itemId_);
  scratch_.draft = *e;
  fromGenerator_ = false;
  term_.nl().print("Change what in ").print(e->label).line("?");
  term_.line("1 Name");
  term_.line("2 Username");
  term_.line("3 Password");
  term_.line("4 Note");
  term_.line("5 Move to another vault");
  term_.line("0 Back");
  ask("Type a number: ");
}

void App::onEditItem(Pick p) {
  switch (p.number) {
    case 1: askField(Field::Label); break;
    case 2: askField(Field::User); break;
    case 3: show(State::HowPassword); break;
    case 4: askField(Field::Note); break;
    case 5: show(State::PickVault); break;
    default: refuse("Please type a number from 0 to 5."); break;
  }
}

void App::showPickVault() {
  term_.nl().line("Which vault?");
  listVaults();
  term_.line("0 Back");
  ask("Type a number: ");
}

void App::onPickVault(Pick p) {
  const int g = vaultAt(p.number);
  if (g < 0) {
    refuse("Please type one of the numbers above.");
    return;
  }
  if (group_ >= 0 || fromGenerator_) {  // search results stay search results
    group_ = g;
    page_ = 0;
  }
  if (fromGenerator_) {
    startAdd(true);
  } else {
    scratch_.draft.group = static_cast<uint8_t>(g);
    saveItem();
  }
}

// ---- Making a password ------------------------------------------------------------------------------

void App::showGenerate() {
  clearScratch();
  title("Make a password");
  term_.line("1 Strong (16 characters)");
  term_.line("2 Extra long (24 characters)");
  term_.line("3 No symbols (16 characters)");
  term_.line("4 Easy to type (4 words)");
  term_.line("0 Back");
  ask("Type a number: ");
}

void App::onGenerate(Pick p) {
  if (p.number < 1 || p.number > 4) {
    refuse("Please type a number from 0 to 4.");
    return;
  }
  go(State::Generated);
  char* out = scratch_.draft.password;
  wipe(out, kPasswordMax + 1);
  if (p.number == 4) {
    static_assert(kPhraseMin * 10 <= kPasswordMax);
    generatePhrase(rng_, kPhraseMin, out);
  } else {
    PasswordOptions o;
    if (p.number == 2) o.length = 24;
    o.symbols = p.number != 3;
    generatePassword(rng_, o, out);
  }
  term_.nl().line("Here is your new password:");
  showSecret(out);
  term_.line("S Save it in a vault");
  term_.line("1-4 Make another");
  term_.line("0 Back (forgets it)");
  ask("Type S or a number: ");
}

void App::onGenerated(Pick p) {
  if (p.letter != 's') {
    if (p.number) onGenerate(p);
    else refuse("Please type S, 0, or 1 to 4.");
    return;
  }
  if (vaultFull()) return;
  fromGenerator_ = true;
  Vault& v = session_.vault();
  bool any = false;
  for (size_t g = 0; g < kMaxGroups; g++) any = any || v.groupUsed(g);
  if (!any) v.addGroup(kDefaultGroup);
  show(State::PickVault);
}

}  // namespace zv
