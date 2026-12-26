// Entries: listing, showing, adding, editing, deleting, generating.
#include <string.h>

#include "../crypto/crypto.h"
#include "../vault/text.h"
#include "app.h"

namespace zv {
namespace {

constexpr uint16_t kPageSize = 10;

}  // namespace

// ---- Numbers on screen ----------------------------------------------------------

// Fixes which entry each number means, until the next list or find.
void App::buildMap(const char* find) {
  Vault& v = session_.vault();
  mapCount_ = 0;
  for (size_t i = 0; i < v.count; i++) {
    const Entry& e = v.entries[i];
    if (find) {
      const size_t n = strlen(find);
      if (!containsFold(e.label, strlen(e.label), find, n) &&
          !containsFold(e.user, strlen(e.user), find, n) &&
          !containsFold(e.tag, strlen(e.tag), find, n)) {
        continue;
      }
    }
    // Insertion sort by label.
    size_t at = mapCount_++;
    while (at > 0 && compareFold(v.byId(map_[at - 1])->label, e.label) > 0) {
      map_[at] = map_[at - 1];
      at--;
    }
    map_[at] = e.id;
  }
  listAt_ = 0;
}

Entry* App::pick(const char* args) {
  uint32_t n = 0;
  if (!parseNumber(args, &n)) {
    refuse("Use an entry number, like 'show 3'.");
  } else if (n == 0 || n > mapCount_) {
    refuse("There is no entry with that number.");
  } else if (Entry* e = session_.vault().byId(map_[n - 1])) {
    return e;
  } else {
    refuse("That entry was deleted.");
  }
  term_.line("Type 'list' to see the numbers.");
  ready();
  return nullptr;
}

void App::askArg(const Command* c, const char* question) {
  pending_ = c;
  state_ = State::AskArg;
  prompt(question);
}

void App::onAskArg(char* s) {
  const Command* c = pending_;
  pending_ = nullptr;
  if (!*s) {
    say(Ink::Dim, "Cancelled. Nothing was saved.");
    ready();
    return;
  }
  (this->*c->run)(s);
}

// ---- Listing ------------------------------------------------------------------------

void App::cmdList(char*) {
  buildMap(nullptr);
  if (mapCount_ == 0) {
    term_.line("No entries yet. Type 'add'.");
    ready();
    return;
  }
  listPage();
}

void App::cmdFind(char* args) {
  if (!*args) {
    askArg(findCommand("find"), "Search for: ");
    return;
  }
  buildMap(args);
  if (mapCount_ == 0) {
    term_.line("Nothing found. 'list' shows all.");
    ready();
    return;
  }
  listPage();
}

void App::listPage() {
  term_.nl();
  const uint16_t end = static_cast<uint16_t>(
      mapCount_ - listAt_ > kPageSize ? listAt_ + kPageSize : mapCount_);
  for (; listAt_ < end; listAt_++) {
    const Entry* e = session_.vault().byId(map_[listAt_]);
    term_.num(listAt_ + 1u, 3).print(" ").line(Ink::Title, e->label);
    if (e->user[0]) term_.print("    ").line(e->user);
  }
  if (listAt_ < mapCount_) {
    term_.nl().num(listAt_).print(" of ").num(mapCount_).line(" shown.");
    state_ = State::ListMore;
    prompt("Enter = more, or a command: ");
    return;
  }
  term_.nl().line(Ink::Dim, "show, reveal, edit, del + number");
  ready();
}

void App::onListMore(char* s, size_t n) {
  if (n == 0) {
    listPage();
    return;
  }
  if (equalsFold(trimSpaces(s), "q")) {
    ready();
    return;
  }
  state_ = State::Ready;
  route(s, n);
}

// ---- Showing --------------------------------------------------------------------------

void App::showField(const char* name, const char* value) {
  if (!*value) return;
  term_.ink(Ink::Dim, name).line(value);
}

void App::cmdShow(char* args) {
  if (!*args) {
    askArg(findCommand("show"), "Entry number: ");
    return;
  }
  const Entry* e = pick(args);
  if (!e) return;
  term_.nl().line(Ink::Title, e->label);
  showField("User: ", e->user);
  showField("Pass: ", "******** (hidden)");
  showField("Tag:  ", e->tag);
  showField("Note: ", e->note);
  term_.nl().print("To see the password: reveal ").line(args);
  ready();
}

// The secret stands alone on its line, with no colour codes around it, so it
// can be long-pressed and copied.
void App::showSecret(const char* s) {
  secretShown_ = true;
  state_ = State::Hide;
  term_.nl().line(s).nl();
}

void App::hideSecret() {
  if (!secretShown_) return;
  secretShown_ = false;
  term_.nl(60);
  say(Ink::Dim, "Pushed off screen, but scrolling back");
  say(Ink::Dim, "still shows it. Clear your terminal.");
}

void App::onHide(char* s, size_t n) {
  hideSecret();
  state_ = State::Ready;
  route(s, n);  // a command typed here still runs
}

void App::cmdReveal(char* args) {
  if (!*args) {
    askArg(findCommand("reveal"), "Entry number: ");
    return;
  }
  const Entry* e = pick(args);
  if (!e) return;
  term_.nl().print("Password for ").print(e->label).line(":");
  showSecret(e->password);
  term_.line("Clear your terminal and clipboard when");
  term_.line("you are done.");
  prompt("Press Enter to hide it: ");
}

// ---- Adding and editing -------------------------------------------------------------------

void App::cmdAdd(char*) {
  if (session_.vault().count >= kMaxEntries) {
    refuse("The vault is full (100 entries).");
    term_.line("Delete one first with 'del'.");
    ready();
    return;
  }
  wipeObj(scratch_.draft);
  entryId_ = 0;
  field_ = 0;
  term_.nl().line(Ink::Title, "New entry ('cancel' to stop)");
  askField();
}

void App::cmdEdit(char* args) {
  if (!*args) {
    askArg(findCommand("edit"), "Entry number: ");
    return;
  }
  const Entry* e = pick(args);
  if (!e) return;
  scratch_.draft = *e;
  entryId_ = e->id;
  field_ = 0;
  term_.nl().line(Ink::Title, "Edit entry ('cancel' to stop)");
  term_.line("Enter keeps a value, '-' clears it.");
  askField();
}

void App::askField() {
  state_ = State::EntryField;
  const Field f = static_cast<Field>(field_);
  if (entryId_ && f != Field::Password) {
    const char* now = fieldPtr(scratch_.draft, f);
    term_.ink(Ink::Dim, "Now: ").line(*now ? now : "(empty)");
  }
  if (f == Field::Password) {
    term_.line(entryId_ ? "Type a new one, '+' to generate one," : "Type one, or press Enter to");
    term_.line(entryId_ ? "or press Enter to keep it." : "generate one.");
    prompt("Password (hidden): ");
    return;
  }
  const bool optional = f != Field::Label;
  if (demo_) term_.ink(Ink::Warn, "[DEMO] ");
  term_.ink(Ink::Prompt, fieldName(f));
  term_.print(optional && !entryId_ ? " (optional): " : ": ");
}

void App::onEntryField(char* s, size_t n) {
  const Field f = static_cast<Field>(field_);
  if (f == Field::Password) {
    const bool wantsNew = strcmp(s, "+") == 0 || (n == 0 && !entryId_);
    if (wantsNew) {
      state_ = State::EntryGen;
      term_.line("Enter = 20 characters. Or a length,");
      term_.line("and 'nosym' or 'noambig', like: 16 nosym");
      prompt("Generate: ");
      return;
    }
    if (n == 0) {
      nextField();
      return;
    }
  } else {
    s = trimSpaces(s);
    n = strlen(s);
    if (entryId_ && n == 0) {
      nextField();
      return;
    }
    if (strcmp(s, "-") == 0) {
      if (f == Field::Label) {
        refuse("An entry needs a label.");
        askField();
        return;
      }
      n = 0;
    }
  }
  const FieldError err = setField(scratch_.draft, f, s, n);
  if (err == FieldError::None) {
    if (f == Field::Password) {
      term_.print("Got it: ").num(static_cast<uint32_t>(countChars(s, n))).line(" characters.");
      if (s[0] == ' ' || s[n - 1] == ' ') {
        say(Ink::Warn, "Note: it starts or ends with a space.");
      }
    }
    nextField();
    return;
  }
  led_.flashError();
  if (err == FieldError::Required) {
    say(Ink::Bad, "An entry needs a label.");
  } else if (err == FieldError::TooLong) {
    term_.ink(Ink::Bad, "Too long: ").num(static_cast<uint32_t>(n)).print(" bytes, limit ");
    term_.num(static_cast<uint32_t>(fieldMax(f))).line(".");
    term_.line("Not saved. Type a shorter one.");
  } else {
    say(Ink::Bad, "That had characters I can't store.");
  }
  askField();
}

bool App::parseGenOptions(char* args, PasswordOptions* o) {
  for (char* w = nextWord(&args); *w; w = nextWord(&args)) {
    uint32_t n = 0;
    if (parseNumber(w, &n)) {
      if (n < kGenMin || n > kGenMax) {
        refuse("Length must be 8 to 64.");
        return false;
      }
      o->length = n;
    } else if (equalsFold(w, "nosym")) {
      o->symbols = false;
    } else if (equalsFold(w, "noambig")) {
      o->ambiguous = false;
    } else {
      refuse("Options: a length, nosym, noambig.");
      return false;
    }
  }
  return true;
}

void App::onEntryGen(char* s) {
  PasswordOptions o;
  if (!parseGenOptions(s, &o)) {
    prompt("Generate: ");
    return;
  }
  wipe(scratch_.draft.password, sizeof scratch_.draft.password);
  generatePassword(rng_, o, scratch_.draft.password);
  term_.print("Generated ").num(static_cast<uint32_t>(o.length)).line(" characters.");
  nextField();
}

void App::nextField() {
  field_++;
  if (field_ < kFieldCount) askField();
  else finishEntry();
}

void App::finishEntry() {
  Vault& v = session_.vault();
  uint32_t number = 0;
  const bool adding = entryId_ == 0;
  if (adding) {
    const uint16_t id = v.add(scratch_.draft);
    // Give it a number right away without disturbing the others.
    if (mapCount_ < kMaxEntries) {
      map_[mapCount_++] = id;
      number = mapCount_;
    }
  } else {
    v.replace(entryId_, scratch_.draft);
  }
  clearScratch();
  if (!saveVault()) return;
  if (!adding) {
    say(Ink::Good, "Saved.");
  } else if (number) {
    term_.ink(Ink::Good, "Saved").print(" as number ").num(number).line(".");
  } else {
    term_.ink(Ink::Good, "Saved.").line(" 'list' shows its number.");
  }
  ready();
}

// ---- Deleting --------------------------------------------------------------------------------

void App::cmdDel(char* args) {
  if (!*args) {
    askArg(findCommand("del"), "Entry number: ");
    return;
  }
  const Entry* e = pick(args);
  if (!e) return;
  entryId_ = e->id;
  state_ = State::DelConfirm;
  term_.print("Delete ").ink(Ink::Title, e->label).line("?");
  term_.line("Type its label to confirm.");
  prompt("Label: ");
}

void App::onDelConfirm(const char* s) {
  const Entry* e = session_.vault().byId(entryId_);
  if (!e || strcmp(s, e->label) != 0) {
    term_.line("That doesn't match. Not deleted.");
    goHome();
    return;
  }
  session_.vault().remove(entryId_);
  clearScratch();
  if (!saveVault()) return;
  say(Ink::Good, "Deleted.");
  ready();
}

// ---- Generators --------------------------------------------------------------------------------

void App::cmdGen(char* args) {
  PasswordOptions o;
  if (!parseGenOptions(args, &o)) {
    ready();
    return;
  }
  char out[kGenMax + 1];
  generatePassword(rng_, o, out);
  showSecret(out);
  wipe(out, sizeof out);
  term_.line("Not saved. 'add' can make and save one.");
  prompt("Press Enter to hide it: ");
}

void App::cmdPhrase(char* args) {
  uint32_t words = 6;
  if (*args && (!parseNumber(args, &words) || words < kPhraseMin || words > kPhraseMax)) {
    refuse("Words must be 4 to 10.");
    ready();
    return;
  }
  char out[kPhraseBufSize];
  generatePhrase(rng_, words, out);
  showSecret(out);
  wipe(out, sizeof out);
  term_.line("Not saved.");
  prompt("Press Enter to hide it: ");
}

}  // namespace zv
