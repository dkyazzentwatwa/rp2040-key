#include "../firmware/zerovault/src/commands/base64.h"
#include "../firmware/zerovault/src/third_party/monocypher/monocypher.h"
#include "rig.h"

using namespace zv;

namespace {

std::unique_ptr<Rig> unlocked(FakeFlash& f, int extra = 0) {
  f.mem = rigImage(extra);
  auto r = std::make_unique<Rig>(f);
  CHECK(has(r->line(kRigPass), "== Main menu =="));
  return r;
}

std::string backupText(Rig& r) {
  r.menu();
  const std::string s = r.go({"4", "1"});
  const size_t a = s.find("-----BEGIN"), b = s.find("-----END");
  CHECK(a != std::string::npos && b != std::string::npos);
  return s.substr(a, s.find('\n', b) + 1 - a);
}

// The last password shown. It must have an empty line on both sides.
std::string bareLine(const std::string& s) {
  const auto l = lines(s);
  for (size_t i = l.size(); i-- > 0;) {
    if ((l[i] == "Password:" || l[i] == "Here is your new password:") && i + 3 < l.size() && l[i + 1].empty() &&
        l[i + 3].empty()) {
      return l[i + 2];
    }
  }
  return "";
}

size_t newlines(const std::string& s) { return static_cast<size_t>(std::count(s.begin(), s.end(), '\n')); }

}  // namespace

// ---- First run ------------------------------------------------------------------

TEST(first_run_with_a_pin) {
  FakeFlash f;
  Rig r(f, false);
  r.app.connected();
  r.settle();
  std::string s = r.last();
  CHECK(has(s, "== ZeroVault ==") && has(s, "1 Yes") && has(s, "2 No") && has(s, "3 Restore"));
  CHECK(has(r.line("9"), "type 1, 2, 3 or 4") && has(r.line("hello"), "type 1, 2, 3 or 4"));
  CHECK(has(r.line(""), "Welcome"));
  CHECK(has(r.line("1"), "no way to"));
  for (const char* bad : {"", "123", "help", "Demo", "erase"}) {
    r.line(bad);
    CHECK(!r.session.unlocked() && f.ops == 0);
  }
  CHECK(has(r.line(std::string(140, '7')), "too long"));
  r.line("4821");
  CHECK(has(r.line("4822"), "don't match") && f.ops == 0);
  r.line("4821");
  s = r.line(" 4821 ");
  CHECK(has(s, "All set") && has(s, "== Main menu ==") && has(s, "7 Lock"));
  CHECK(!has(r.all, "4821"));
  // There is a vault to start with, and the PIN is needed next time.
  CHECK(has(r.line("1"), "1 My passwords (0)"));
  Rig again(f, false);
  again.app.connected();
  again.settle();
  CHECK(has(again.last(), "PIN or password:") && !again.session.unlocked());
  CHECK(has(again.line("4821"), "Main menu"));
}

TEST(first_run_without_a_pin) {
  FakeFlash f;
  Rig r(f);
  std::string s = r.line("2");
  CHECK(has(s, "All set") && r.session.unlocked() && !has(s, "7 Lock"));
  CHECK(has(r.line("7"), "numbers above") && r.session.unlocked());
  r.add("Site", "me", "S3cret-pw");
  // Plugging it in goes straight to the menu.
  Rig again(f, false);
  again.app.connected();
  again.settle();
  s = again.last();
  CHECK(has(s, "== Main menu ==") && !has(s, "PIN"));
  CHECK(bareLine(again.find("Site")) == "S3cret-pw");
  // It still closes when idle, and Enter opens it.
  s = again.wait(301000);
  CHECK(!again.session.unlocked() && has(s, "Press Enter to open"));
  CHECK(has(again.line(""), "Main menu") && again.session.unlocked());

  // Setting a PIN later protects what is there.
  s = again.go({"6"});
  CHECK(has(s, "1 Set a PIN") && !has(s, "Remove"));
  again.line("1");
  again.line("9999");
  CHECK(has(again.line("9999"), "New PIN saved"));
  Rig third(f);
  CHECK(!third.session.unlocked());
  CHECK(has(third.line(""), "PIN or password") && has(third.line("1234"), "Wrong PIN"));
  third.wait(1000);
  CHECK(has(third.line("9999"), "Main menu"));
  CHECK(bareLine(third.find("Site")) == "S3cret-pw");

  // And it can be removed again, but only by someone who knows it.
  third.menu();
  CHECK(has(third.line("6"), "9 Remove your PIN"));
  third.line("9");
  CHECK(has(third.line("0000"), "Wrong PIN"));
  third.wait(1000);
  CHECK(has(third.line("9999"), "PIN removed"));
  Rig fourth(f);
  CHECK(fourth.session.unlocked());
}

TEST(no_random_typing_is_asked_for) {
  FakeFlash f;
  Rig r(f);
  r.create("1234");
  CHECK(!has(r.all, "andom"));
}

// ---- Locked screen ---------------------------------------------------------------

TEST(locked_screen_reveals_nothing) {
  FakeFlash f;
  f.mem = rigImage(5);
  Rig r(f);
  for (const char* c : {"", "help", "about", "lights", "2", "l", "red", "x", "0", "1", "3", "list", "erase", "no", "a"}) {
    r.line(c);
    r.wait(70000);  // some of those count as wrong PINs
  }
  CHECK(!r.session.unlocked());
  for (const char* secret : {"GitHub", "alice", "bank", "extra", "Hunter", "Work", "Money", "saved,", "Main menu"}) {
    CHECK(!has(r.all, secret));
  }
  CHECK(has(r.line(""), "== ZeroVault =="));
}

TEST(unlock_tolerates_keyboard_spaces_and_line_endings) {
  for (const std::string end : {"\r", "\n", "\r\n"}) {
    FakeFlash f;
    f.mem = rigImage();
    Rig r(f);
    CHECK(has(r.send(" " + kRigPass + " " + end), "Main menu"));
    const std::string s = r.send("1" + end);
    CHECK(has(s, "Money (1)") && s.find("My vaults") == s.rfind("My vaults"));
  }
}

TEST(wrong_pin_delays_grow) {
  FakeFlash f;
  f.mem = rigImage();
  Rig r(f);
  CHECK(has(r.line("wrong one"), "Wrong PIN"));
  CHECK(has(r.line(kRigPass), "Wait 1 s"));
  CHECK(!r.session.unlocked());
  uint32_t expected = 1;
  for (int i = 0; i < 9; i++) {
    r.wait(expected * 1000);
    CHECK(has(r.line("wrong one"), "Wrong PIN"));
    expected = expected * 2 > 64 ? 64 : expected * 2;
    CHECK(has(r.line(kRigPass), "Wait " + std::to_string(expected) + " s"));
  }
  // Survives the millisecond counter rolling over.
  r.hw.ms = 0xFFFFFF00u;
  r.app.step(r.out);
  r.wait(64000);
  CHECK(has(r.line(kRigPass), "Main menu"));
}

// ---- Vaults and passwords -----------------------------------------------------------

TEST(make_rename_and_delete_vaults) {
  FakeFlash f;
  auto r = unlocked(f);
  std::string s = r->line("1");
  CHECK(has(s, "1 My passwords (1)") && has(s, "2 Work (1)") && has(s, "3 Money (1)") && has(s, "N New vault"));
  r->line("n");
  CHECK(has(r->line(""), "type something") && has(r->line("work"), "already have one"));
  CHECK(has(r->line(std::string(25, 'x')), "limit is 24"));
  s = r->line("Games");
  CHECK(has(s, "== Games ==") && has(s, "No passwords in here yet") && has(s, "A Add"));
  r->line("R");
  CHECK(has(r->line("Money"), "already have one"));
  CHECK(has(r->line("GAMES"), "== GAMES =="));  // same name, new case
  CHECK(has(r->go({"d", "no"}), "Nothing was deleted"));
  CHECK(!has(r->go({"d", "yes"}), "GAMES"));

  // Deleting one with passwords says so, and takes only those.
  r->openVault("Work");
  s = r->line("d");
  CHECK(has(s, "Delete Work?") && has(s, "Its 1 password goes too"));
  CHECK(has(r->line("YES"), "Deleted."));
  CHECK(r->session.vault().count == 2);
  Rig again(f);
  again.line(kRigPass);
  CHECK(again.session.vault().count == 2 && !has(again.line("1"), "Work"));

  for (int i = 0; i < 18; i++) {
    again.menu();
    CHECK(has(again.go({"1", "n", "v" + std::to_string(i)}), "Saved."));
  }
  again.menu();
  CHECK(has(again.go({"1", "n"}), "20 vaults at most"));

  // Even with none left, everything keeps working.
  for (int i = 0; i < 20; i++) {
    again.menu();
    again.go({"1", "1", "d", "yes"});
  }
  CHECK(again.session.vault().count == 0);
  again.menu();
  CHECK(has(again.line("1"), "no vaults yet"));
  again.menu();
  CHECK(has(again.go({"3", "1", "s"}), "1 My passwords (0)"));
  CHECK(has(again.go({"1", "First", ""}), "Saved."));
}

TEST(add_and_open_a_password) {
  FakeFlash f;
  auto r = unlocked(f);
  std::string s = r->openVault("Work");
  CHECK(has(s, "== Work ==") && has(s, "1 GitHub\r\n   alice@example.com") && !has(s, "Hunter2"));
  r->line("a");
  CHECK(has(r->line(""), "type something"));
  CHECK(has(r->line(std::string(33, 'x')), "That is 33 long. The limit is 32."));
  CHECK(has(r->line("tab\there"), "can't use"));
  CHECK(has(r->line("My site"), "Username"));
  s = r->line("me");
  CHECK(has(s, "1 Make a strong one") && has(s, "3 I'll type my own"));
  CHECK(has(r->line("8"), "type 1, 2 or 3"));
  r->line("3");
  CHECK(has(r->line(""), "type something"));
  CHECK(has(r->line(std::string(65, 'p')), "That is 65 long. The limit is 64."));
  CHECK(has(r->line("arrow\x1b[Akey"), "Special keys"));
  s = r->line(" " + std::string(62, 'p') + " ");
  CHECK(has(s, "starts or ends with a space") && has(s, "Saved."));
  CHECK(has(s, "== My site ==") && has(s, "Username: me") && bareLine(s) == " " + std::string(62, 'p') + " ");
  // Going back pushes it off the screen and shows the list.
  s = r->line("0");
  CHECK(newlines(s) >= 40 && has(s, "== Work ==") && has(s, "2 My site") && !has(s, "ppp"));
}

TEST(add_with_a_made_up_password) {
  FakeFlash f;
  auto r = unlocked(f);
  r->openVault("Work");
  std::string s = r->go({"a", "Strong", "", "1"});
  const std::string strong = bareLine(s);
  CHECK(strong.size() == 16 && has(s, "Saved.") && !has(s, "Username:"));
  CHECK(strong.find_first_of("!#$%&()*+,-./:;<=>?@[]^_{}~") != std::string::npos);
  r->line("0");
  const std::string plain = bareLine(r->go({"a", "Plain", "", "2"}));
  CHECK(plain.size() == 16);
  for (char c : plain) CHECK(std::isalnum(static_cast<unsigned char>(c)));
  Rig again(f);
  again.line(kRigPass);
  CHECK(bareLine(again.find("Strong")) == strong && bareLine(again.find("Plain")) == plain);
}

TEST(edit_every_part) {
  FakeFlash f;
  auto r = unlocked(f);
  std::string s = r->find("GitHub");
  CHECK(has(s, "Vault: Work"));
  s = r->line("e");
  CHECK(newlines(s) >= 40 && has(s, "Change what in GitHub?") && !has(s, "Hunter2"));
  r->line("1");
  CHECK(has(r->line(""), "type something"));
  CHECK(has(r->line("GitLab"), "== GitLab =="));
  CHECK(has(r->go({"e", "2"}), "Now: alice@example.com"));
  CHECK(has(r->line("bob"), "Username: bob"));
  CHECK(!has(r->go({"e", "2", ""}), "Username:"));
  CHECK(has(r->go({"e", "4", "a note"}), "Note: a note"));
  CHECK(bareLine(r->go({"e", "3", "3", "typed-pw"})) == "typed-pw");
  CHECK(bareLine(r->go({"e", "3", "1"})).size() == 16);
  r->go({"e", "5"});
  CHECK(has(r->line("77"), "numbers above"));
  CHECK(has(r->line("3"), "Vault: Money"));
  CHECK(has(r->openVault("Money"), "GitLab") && !has(r->openVault("Work"), "GitLab"));
  CHECK(has(r->go({"0", "0", "2", "gitlab", "1"}), "Note: a note"));
}

TEST(delete_needs_yes) {
  FakeFlash f;
  auto r = unlocked(f);
  for (const char* no : {"", "y", "no", "GitHub", "cancel"}) {
    r->find("GitHub");
    CHECK(has(r->line("d"), "Delete GitHub?"));
    CHECK(has(r->line(no), "== GitHub ==") && r->session.vault().count == 3);
  }
  r->find("GitHub");
  CHECK(has(r->go({"d", "Yes"}), "Deleted.") && r->session.vault().count == 2);
  Rig again(f);
  again.line(kRigPass);
  CHECK(again.session.vault().count == 2);
}

TEST(search) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("2");
  CHECK(has(r->line(""), "part of a name"));
  std::string s = r->line("GIT");
  CHECK(has(s, "1 GitHub") && !has(s, "bank") && !has(s, "A Add"));
  CHECK(has(r->line("a"), "choices above"));
  CHECK(has(r->go({"0", "2", "money"}), "1 bank"));          // vault name
  CHECK(has(r->go({"0", "2", "example.com"}), "1 GitHub"));  // username
  CHECK(has(r->go({"0", "2", "hunter2"}), "Nothing found"));  // never passwords
  CHECK(has(r->go({"0", "2", "\xF0\x9F\x90\x98"}), "Zoo"));
  s = r->go({"0", "2", "a"});  // back from a password returns to the results
  CHECK(has(s, "1 bank") && has(s, "2 GitHub") && has(s, "3 Zoo"));
  CHECK(has(r->go({"2", "0"}), "== Search results ==") && has(r->line("0"), "Main menu"));
}

TEST(long_lists_have_pages) {
  FakeFlash f;
  auto r = unlocked(f, 19);
  std::string s = r->openVault("My passwords");
  CHECK(has(s, "M More (1-8 of 20)") && has(s, "8 extra 15") && !has(s, "9 extra"));
  s = r->line("m");
  CHECK(has(s, "M More (9-16 of 20)") && has(s, "9 extra 16"));
  CHECK(has(r->line("1"), "== extra 0 =="));  // numbers from the first page still work
  CHECK(has(r->line("0"), "9 extra 16"));     // and back returns to the same page
  CHECK(has(r->line("M"), "20 Zoo"));
  CHECK(has(r->line("m"), "1 extra 0"));
  for (const char* bad : {"21", "-1", "99999999999", "1 2", "zz"}) CHECK(has(r->line(bad), "choices above"));
}

TEST(vault_full) {
  FakeFlash f;
  auto r = unlocked(f, 97);
  r->openVault("Work");
  CHECK(has(r->line("a"), "It's full"));
  r->menu();
  CHECK(has(r->go({"3", "1", "s"}), "It's full"));
  r->find("GitHub");
  r->go({"d", "yes"});
  CHECK(has(r->add("again", "", "x"), "Saved."));
  CHECK(r->session.vault().count == 100);
}

TEST(password_maker) {
  FakeFlash f;
  auto r = unlocked(f);
  const long ops = f.ops;
  CHECK(has(r->line("3"), "1 Strong (16 characters)"));
  std::string s = r->line("1");
  const std::string first = bareLine(s);
  CHECK(first.size() == 16 && has(s, "S Save"));
  s = r->line("1");  // another one, with the first pushed away
  CHECK(newlines(s) > 40 && bareLine(s) != first);
  s = r->line("2");
  CHECK(bareLine(s).size() == 24);
  s = r->line("3");
  s = bareLine(s);
  CHECK(s.size() == 16);
  for (char c : s) CHECK(std::isalnum(static_cast<unsigned char>(c)));
  s = r->line("4");
  CHECK(std::count(s.begin(), s.end(), '-') < 5);
  s = bareLine(s);
  CHECK(std::count(s.begin(), s.end(), ' ') == 3);
  CHECK(f.ops == ops);
  // Saving keeps exactly the one on screen.
  CHECK(has(r->line("s"), "Which vault?"));
  r->go({"2", "From maker"});
  const std::string saved = r->line("me");
  CHECK(has(saved, "Saved.") && has(saved, "== From maker ==") && bareLine(saved) == s);
  CHECK(has(r->line("0"), "== Work =="));
  r->menu();
  CHECK(has(r->go({"3", "9"}), "from 0 to 4") && has(r->go({"1", "0"}), "== Make a password =="));
}

TEST(passwords_and_pins_are_never_echoed) {
  FakeFlash f;
  auto r = unlocked(f);
  r->all.clear();
  const auto slowly = [&](const std::string& s) {  // key by key, as in PuTTY
    for (char c : s) {
      r->send(std::string(1, c));
      r->wait(250);
    }
    return r->line("");
  };
  r->go({"6", "1"});
  slowly(kRigPass);
  slowly(kRigNew);
  CHECK(has(slowly(kRigNew), "New PIN saved"));
  r->openVault("Work");
  r->go({"a", "Site", "me", "3"});
  std::string typed;
  for (char c : std::string("S3cret-typed-pw")) typed += r->send(std::string(1, c)) + r->wait(250);
  CHECK(typed.empty());
  CHECK(!has(r->all, "violet") && !has(r->all, "quiet") && !has(r->all, "S3cret"));
  CHECK(bareLine(r->line("")) == "S3cret-typed-pw");  // shown once it is saved
  r->menu();
  CHECK(has(r->line("7"), "Locked."));
  CHECK(has(r->line(kRigPass), "Wrong PIN"));
  r->wait(2000);
  CHECK(has(r->line(kRigNew), "Main menu"));
  CHECK(bareLine(r->find("GitHub")) == "Hunter2-hunter2!");  // survived the change
}

// A phone app sends whole lines; the device must not repeat them. A person
// typing in PuTTY sees each key.
TEST(echo_only_for_single_keys) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("2");
  CHECK(!has(r->line("zebra"), "zebra"));
  r->go({"0", "2"});
  CHECK(r->send("zeb").empty());
  CHECK(r->wait(250) == "zeb");
  CHECK(r->send("x\x7f").empty() && r->wait(250).empty());
  CHECK(r->send("rx") .empty() && r->wait(250) == "rx");
  CHECK(r->send("\x7f") == "\b \b");
  CHECK(r->send("a\r\n").substr(0, 3) == "a\r\n");
}

// ---- Getting around ------------------------------------------------------------------

TEST(cancel_leaves_every_flow_without_saving) {
  const std::vector<std::vector<std::string>> flows = {
      {}, {"1"}, {"1", "n"}, {"1", "1"}, {"1", "1", "a"}, {"1", "1", "a", "L"}, {"1", "1", "a", "L", "u"},
      {"1", "1", "a", "L", "u", "3"}, {"1", "1", "r"}, {"1", "1", "d"}, {"1", "1", "1"}, {"1", "1", "1", "e"},
      {"1", "1", "1", "d"}, {"1", "1", "1", "e", "1"}, {"1", "1", "1", "e", "3"}, {"1", "1", "1", "e", "3", "3"},
      {"1", "1", "1", "e", "5"}, {"1", "1", "m"}, {"2"}, {"2", "a"}, {"2", "a", "1"}, {"3"}, {"3", "1"},
      {"3", "1", "s"}, {"3", "1", "s", "1"}, {"3", "1", "s", "1", "L"}, {"4"}, {"4", "2"}, {"5"}, {"5", "l"},
      {"6"}, {"6", "1"}, {"6", "1", kRigPass}, {"6", "1", kRigPass, kRigNew}, {"6", "2"}, {"6", "3"}, {"6", "8"},
      {"6", "9"}};
  FakeFlash f;
  auto r = unlocked(f, 12);
  const long ops = f.ops;
  const auto mem = f.mem;
  for (const auto& flow : flows) {
    for (const std::string word : {"cancel", " Cancel ", "\x03"}) {
      r->go(flow);
      std::string s;
      size_t steps = 0;
      do {
        s = word[0] == 3 ? r->send(word) : r->line(word);
        steps++;
      } while (!has(s, "== Main menu ==") && steps < 9);
      CHECK(has(s, "== Main menu ==") && steps <= flow.size() + 1);
      CHECK(!has(s, "Hunter2"));
    }
  }
  CHECK(f.ops == ops && f.mem == mem && r->session.vault().count == 15);
}

TEST(enter_shows_the_menu_again) {
  FakeFlash f;
  auto r = unlocked(f);
  CHECK(has(r->line(""), "== Main menu =="));
  const std::vector<std::pair<std::string, std::string>> menus = {
      {"1", "My vaults"}, {"3", "Make a password"}, {"4", "Backup"}, {"5", "Lights"}, {"6", "Settings"}};
  for (const auto& [key, name] : menus) {
    r->line(key);
    CHECK(has(r->line(""), "== " + name + " =="));
    CHECK(has(r->line("0"), "== Main menu =="));
  }
  CHECK(has(r->line("abc"), "numbers above") && has(r->line("0"), "Main menu"));
}

// ---- Locking ------------------------------------------------------------------------------

TEST(auto_lock) {
  FakeFlash f;
  auto r = unlocked(f);
  r->go({"6", "2"});
  CHECK(has(r->line("0"), "1 to 60") && has(r->line("61"), "1 to 60"));
  CHECK(has(r->line("2"), "2 Lock when idle: 2 min"));
  r->wait(119000);
  CHECK(r->session.unlocked());
  r->send("x");  // any key counts as activity
  r->wait(119000);
  CHECK(r->session.unlocked());
  r->line("");
  // Running lights and unread output are not activity.
  r->menu();
  r->go({"5", std::to_string(kModeCount)});
  std::string s = r->wait(121000);
  CHECK(!r->session.unlocked() && has(s, "Locked: nobody typed"));
  CHECK(r->led.lights().mode >= 0);
  r->line(kRigPass);

  // In the middle of a flow, with a password half typed and one on screen.
  r->openVault("Work");
  r->go({"a", "L", "u", "3"});
  r->send("half");
  CHECK(has(r->wait(121000), "Locked"));
  r->line(kRigPass);
  CHECK(r->session.vault().count == 3 && r->session.vault().autoLockMinutes == 2);
  r->find("GitHub");
  CHECK(newlines(r->wait(121000)) > 40);

  // A host that stops reading can't keep it open, not even with work queued.
  r->line(kRigPass);
  r->go({"6", "1"});
  r->out.stalled = true;
  for (char c : kRigPass + "\n") r->app.feed(static_cast<uint8_t>(c));
  for (int i = 0; i < 500; i++) {
    r->hw.ms += 250;
    r->app.step(r->out);
  }
  CHECK(!r->session.unlocked());
}

TEST(disconnect_locks_at_once) {
  FakeFlash f;
  auto r = unlocked(f);
  r->go({"1", "1", "a", "half done"});
  r->app.disconnected();
  CHECK(!r->session.unlocked());
  r->app.step(r->out);
  CHECK(r->last().empty());
  r->app.feed('x');  // ignored
  r->app.connected();
  r->settle();
  const std::string s = r->last();
  CHECK(has(s, "== ZeroVault ==") && has(s, "PIN or password:"));
  CHECK(has(r->line(kRigPass), "Main menu"));
  CHECK(r->session.vault().count == 3);
}

TEST(nothing_secret_stays_in_ram_after_lock) {
  FakeFlash f;
  auto r = unlocked(f);
  r->find("GitHub");
  r->go({"e", "3", "3"});
  r->line("typed-S3cret");
  r->menu();
  r->line("7");
  CHECK(!r->session.unlocked());
  const auto scan = [&](const void* p, size_t n) {
    const std::string raw(static_cast<const char*>(p), n);
    for (const char* s : {"Hunter2", "alice", "GitHub", "spaced", "violet", "S3cret", "Money"}) {
      if (has(raw, s)) return false;
    }
    return true;
  };
  CHECK(scan(&r->app, sizeof r->app) && scan(&r->session, sizeof r->session));
  r->line(kRigPass);
  r->app.wipeSecrets();
  CHECK(scan(&r->app, sizeof r->app) && scan(&r->session, sizeof r->session));
}

// ---- Backup and restore ---------------------------------------------------------------------

TEST(backup_and_restore) {
  FakeFlash f;
  auto r = unlocked(f, 97);
  const std::string text = backupText(*r);
  size_t longest = 0;
  for (const auto& l : lines(text)) longest = std::max(longest, l.size());
  CHECK(longest <= 64);
  CHECK(!has(text, "GitHub"));

  // Onto a brand new device.
  FakeFlash g;
  Rig fresh(g);
  fresh.line("3");
  std::string s = fresh.send(text);
  CHECK(has(s, "Got the whole backup") && has(s, "PIN of the backup"));
  CHECK(has(fresh.line("some wrong one"), "Wrong PIN"));
  fresh.wait(2000);
  CHECK(has(fresh.line(kRigPass), "It has 100 passwords"));
  CHECK(g.ops == 0);  // nothing written until confirmed
  CHECK(has(fresh.line("ok"), "Nothing was changed"));
  CHECK(g.ops == 0);
  fresh.line("3");
  fresh.send(text);
  fresh.line(kRigPass);
  CHECK(has(fresh.line("yes"), "Restored 100 passwords"));
  CHECK(bareLine(fresh.find("GitHub")) == "Hunter2-hunter2!");
  // The device made its own salt.
  CHECK(std::memcmp(fresh.store.header().salt, r->store.header().salt, kSaltSize) != 0);

  // Over an existing vault with a different PIN.
  r->menu();
  r->go({"6", "1", kRigPass, kRigNew, kRigNew, "0", "4", "2"});
  r->send(text);
  CHECK(has(r->line(kRigPass), "replaces everything"));
  CHECK(has(r->line("YES"), "Restored"));
  r->line("7");
  CHECK(has(r->line(kRigPass), "Main menu"));
}

TEST(backup_without_a_pin) {
  FakeFlash f;
  Rig r(f);
  r.create("");
  r.add("Site", "", "open-pw");
  r.menu();
  CHECK(has(r.go({"4", "1"}), "anyone who"));
  const std::string text = backupText(r);
  // It replaces a protected vault only after a warning, and asks for no PIN.
  FakeFlash g;
  auto other = unlocked(g);
  CHECK(!has(other->go({"4", "1"}), "anyone who"));
  other->go({"4", "2"});
  const std::string s = other->send(text);
  CHECK(has(s, "It has 1 password.") && has(s, "you won't have one") && has(s, "Type YES"));
  CHECK(has(other->line("yes"), "Restored 1 password."));
  Rig again(g);
  CHECK(again.session.unlocked() && bareLine(again.find("Site")) == "open-pw");
}

TEST(hostile_backups) {
  FakeFlash f;
  auto r = unlocked(f, 5);
  const std::string good = backupText(*r);
  const auto mem = f.mem;
  const long ops = f.ops;
  const auto attempt = [&](const std::string& text) {
    r->menu();
    r->go({"4", "2"});
    std::string s = r->send(text);
    s += r->wait(3000);  // a cut-off paste goes quiet
    if (!has(s, "== Backup ==")) s += r->line("cancel");
    CHECK(has(s, "== Backup =="));
    CHECK(!has(s, "Restored") && !has(s, "Got the whole backup"));
    CHECK(!has(s, "Please type"));  // leftovers were not taken as choices
    return s;
  };
  auto l = lines(good);
  const auto join = [](const std::vector<std::string>& v) {
    std::string s;
    for (const auto& x : v) s += x + "\r\n";
    return s;
  };
  attempt("hello\r\nworld\r\n-----END ZEROVAULT BACKUP V1-----\r\n");
  attempt("-----BEGIN ZEROVAULT BACKUP V2-----\r\n" + l[1] + "\r\n-----END ZEROVAULT BACKUP V2-----\r\n");
  attempt(l[0] + "\r\n-----END ZEROVAULT BACKUP V1-----\r\n");
  auto m = l;
  m.erase(m.begin() + 3);
  attempt(join(m));  // missing line
  m = l;
  std::swap(m[2], m[3]);
  attempt(join(m));  // swapped lines
  m = l;
  m[2][5] = m[2][5] == 'A' ? 'B' : 'A';
  attempt(join(m));  // changed character
  m = l;
  m[2] += "AAAA";
  attempt(join(m));  // line too long
  m = l;
  m[2] = "6";
  m[3] = "8";
  m[4] = "erase";
  attempt(join(m));
  m = l;
  m[2] = "=" + m[2].substr(1);
  attempt(join(m));
  m = l;
  m[2] = "\x1b[2J" + m[2];
  attempt(join(m));
  attempt(good.substr(0, good.size() / 2) + "\r\n");  // truncated
  std::string huge = l[0] + "\r\n";
  for (int i = 0; i < 600; i++) huge += std::string(64, 'A') + "\r\n";
  CHECK(has(attempt(huge + l[l.size() - 2] + "\r\n"), "too big"));
  std::mt19937 rnd(17);
  for (int i = 0; i < 60; i++) {
    std::string junk = good;
    for (int k = 0; k < 5; k++) junk[40 + rnd() % (junk.size() - 80)] = static_cast<char>(rnd());
    r->menu();
    r->go({"4", "2"});
    r->send(junk);
    r->wait(3000);
  }
  CHECK(f.ops == ops && f.mem == mem);
  CHECK(r->session.unlocked() && r->session.vault().count == 8);
}

// A correctly encrypted backup whose contents break the rules.
TEST(authenticated_but_invalid_backup) {
  const auto make = [](const std::string& pin, const std::string& label) {
    std::vector<uint8_t> blob(kBlobOverhead + 1024, 0);
    uint8_t* plain = blob.data() + kHeaderSize;
    plain[0] = 1, plain[2] = 1, plain[4] = 9, plain[6] = 2;
    uint8_t* e = plain + kPlainHeader;
    e[0] = 1;
    e[2] = static_cast<uint8_t>(label.size());
    std::memcpy(e + 3, label.data(), label.size());
    e[3 + label.size() + 1] = 1;  // password
    e[3 + label.size() + 2] = 'p';
    Header h = {};
    h.kdf = {8, 1};
    std::vector<uint64_t> work(kKdfWorkSize / 8);
    uint8_t key[32];
    deriveKey(key, pin.data(), pin.size(), h.salt, h.kdf, work.data());
    const uint8_t rnd16[16] = {};
    sealBlob(blob.data(), 1024, key, h, rnd16);
    std::string text = "-----BEGIN ZEROVAULT BACKUP V1-----\r\n";
    for (size_t i = 0; i < blob.size(); i += kB64LineBytes) {
      char out[kB64Line + 1];
      b64Encode(blob.data() + i, std::min(kB64LineBytes, blob.size() - i), out);
      text += std::string(out) + "\r\n";
    }
    return text + "-----END ZEROVAULT BACKUP V1-----\r\n";
  };
  FakeFlash f;
  auto r = unlocked(f);
  const long ops = f.ops;
  const auto attempt = [&](const std::string& pin, const std::string& label) {
    r->menu();
    r->go({"4", "2"});
    CHECK(has(r->send(make(pin, label)), "Got the whole backup"));
    return r->line(pin);
  };
  CHECK(has(attempt(kRigPass, "Fine"), "It has 1 password"));  // version 1.0 contents are welcome
  const std::string s = attempt(kRigPass, "\x1b[31mEVIL");
  CHECK(has(s, "not valid") && !has(s, "EVIL"));
  CHECK(has(attempt("help", "Fine"), "not valid"));  // could never be typed when locked
  CHECK(f.ops == ops && r->session.vault().count == 3);
}

TEST(base64_is_strict) {
  uint8_t out[kB64LineBytes];
  size_t n = 0;
  bool final = false;
  const auto dec = [&](const std::string& s) { return b64Decode(s.data(), s.size(), out, &n, &final); };
  CHECK(dec("Zm9vYmFy") && n == 6 && !final && std::memcmp(out, "foobar", 6) == 0);
  CHECK(dec("Zm9vYg==") && n == 4 && final);
  CHECK(dec("Zm9vYmE=") && n == 5 && final);
  for (const char* bad : {"", "A", "AAA", "Zm9vYh==", "Zm9vYmF=", "====", "A===", "Zg==Zg==", "Zm9 YmFy", "Zm9-YmFy"}) {
    CHECK(!dec(bad));
  }
  CHECK(!dec(std::string(68, 'A')));
  std::mt19937 r(5);
  for (size_t len = 1; len <= kB64LineBytes; len++) {
    uint8_t in[kB64LineBytes];
    for (auto& b : in) b = static_cast<uint8_t>(r());
    char text[kB64Line + 1];
    b64Encode(in, len, text);
    CHECK(dec(text) && n == len && std::memcmp(in, out, len) == 0);
  }
}

// ---- Erasing, damage and the demo ----------------------------------------------------------------

TEST(erase_needs_the_word) {
  FakeFlash f;
  f.mem = rigImage();
  Rig r(f);
  r.line("erase");
  CHECK(has(r.line("yes"), "Nothing was erased"));
  CHECK(has(r.line(kRigPass), "Main menu"));
  r.go({"6", "8"});
  CHECK(has(r.line(""), "Nothing was erased") && r.session.unlocked());
  r.menu();
  const std::string s = r.go({"6", "8", "ERASE"});
  CHECK(has(s, "Everything is erased") && has(s, "Welcome!"));
  CHECK(f.mem == std::vector<uint8_t>(kRegionSize, 0xFF));
  r.create(kRigNew);
}

TEST(damaged_and_foreign_storage) {
  FakeFlash f;
  f.mem = rigImage();
  FakeFlash src;
  auto donor = unlocked(src);
  const std::string text = backupText(*donor);
  for (bool foreign : {false, true}) {
    if (foreign) {
      std::mt19937 r(8);
      for (auto& b : f.mem) b = static_cast<uint8_t>(r());
    } else {
      f.mem[200] ^= 1;
      f.mem[kSlotSize + 200] ^= 1;
    }
    const auto before = f.mem;
    Rig r(f, false);
    r.app.connected();
    r.settle();
    const std::string s = r.last();
    CHECK(has(s, foreign ? "other data on it" : "can't be read") && has(s, "1 Erase") && has(s, "2 Restore"));
    for (const char* c : {"", "a", kRigPass.c_str(), "3", "1", "no", "demo", "7"}) r.line(c);
    CHECK(f.mem == before && !r.session.unlocked());  // never written by itself
    r.line("2");
    r.send(text);
    r.line(kRigPass);
    CHECK(has(r.line("yes"), "Restored 3 passwords"));
  }
}

TEST(demo_never_touches_flash) {
  FakeFlash f;
  f.mem = rigImage();
  Rig r(f);
  const long ops = f.ops;
  const auto mem = f.mem;
  std::string s = r.line("demo");
  CHECK(has(s, "DEMO: every password here is fake") && has(s, "[DEMO] Type a number:"));
  CHECK(!r.session.unlocked());
  r.all.clear();
  s = r.line("1");
  CHECK(has(s, "1 Email (2)") && has(s, "4 Fun (4)") && !has(s, "Work"));
  CHECK(bareLine(r.go({"4", "1"})) == "purr-purr-DEMO-42");
  r.go({"e", "3", "1"});
  r.go({"d", "yes"});
  CHECK(has(r.add("Mine", "u", "p", "New one"), "Saved."));
  r.menu();
  r.line("4");
  CHECK(has(r.line("1"), "switched off") && has(r.line("2"), "switched off"));
  r.menu();
  r.line("6");
  for (const char* c : {"1", "6", "8", "9"}) CHECK(has(r.line(c), "switched off"));
  r.go({"2", "9", "3", "77", "4", "5", "5"});
  r.menu();
  CHECK(has(r.go({"5", "2", "p"}), "switched off"));
  r.menu();
  for (const auto& l : lines(stripColor(r.all))) {
    if (has(l, "Type a number")) CHECK(has(l, "[DEMO] "));
  }
  s = r.line("7");
  CHECK(has(s, "You left the demo") && !has(s, "[DEMO]") && !r.app.ledGrb());
  CHECK(f.ops == ops && f.mem == mem);
  CHECK(has(r.line(kRigPass), "Main menu") && has(r.line("1"), "Work"));
  // From the settings it closes the real vault first.
  r.menu();
  const long before = f.ops;
  CHECK(has(r.go({"6", "6"}), "DEMO") && r.app.demo() && !r.session.unlocked());
  CHECK(!has(r.line("1"), "Work") && f.ops == before);
  r.menu();
  CHECK(has(r.line("7"), "PIN or password"));

  // On a brand new board, which stays brand new.
  FakeFlash g;
  Rig fresh(g);
  CHECK(has(fresh.line("4"), "DEMO"));
  CHECK(has(fresh.line("7"), "Welcome!") && g.ops == 0);
}

// ---- Screens ---------------------------------------------------------------------------------------

TEST(plain_text_unless_color_is_turned_on) {
  FakeFlash f;
  auto r = unlocked(f);
  for (const char* c : {"1", "1", "1", "0", "0", "0", "5", "0", "6", "7", "0", "9", "x"}) r->line(c);
  CHECK(!has(r->all, "\x1b"));
  r->menu();
  CHECK(has(r->go({"6", "5"}), "\x1b["));
  // A password has no color codes next to it, so it copies cleanly.
  CHECK(has(r->find("GitHub"), "\r\n\r\nHunter2-hunter2!\r\n\r\n"));
}

TEST(settings_persist) {
  FakeFlash f;
  auto r = unlocked(f);
  r->go({"6", "3"});
  CHECK(has(r->line("101"), "1 to 100"));
  CHECK(has(r->line("60"), "3 Status light: 60%"));
  CHECK(has(r->line("4"), "Swap red and green: yes") && has(r->line("5"), "Colored text: on"));
  Rig again(f);
  CHECK(again.app.term().color() && again.app.ledGrb());
}

TEST(lines_fit_a_phone) {
  FakeFlash f;
  Rig r(f);
  r.go({"9", "4", "1", "4", "1", "0", "0", "3", "1", "s", "1", "cancel", "cancel", "4", "1", "0", "5", "0", "6", "1", "2",
        "0", "9", "cancel", "7", "0", "7"});
  r.go({"1", "12", "help", "1234", "9999", "1234", "1234"});
  r.go({"1", "n", "", std::string(25, 'x'), "Email", "z", "a", "", "A", "u", "9", "3", " p ", "x", "e", "9", "1", "",
        "cancel", "2", "cancel", "4", "cancel", "5", "9", "0", "0", "d", "no", "0", "r", "Email", "cancel", "d", "no"});
  for (int i = 0; i < 9; i++) r.add("p" + std::to_string(i), "", "p");
  r.menu();
  r.go({"2", "", "p", "z", "0", "2", "zzz", "0", "3", "9", "1", "z", "2", "3", "4", "s", "9", "1", "cancel", "0"});
  r.go({"4", "9", "2", "junk", "-----END ZEROVAULT", "0"});
  r.go({"5", "99", "1", "c", "2", "c", "nope", "blue", "s", "77", "3", "b", "0", "9", "l", "red", "13", "**", "SOS", "p", "p",
        "x", "p", "0"});
  r.go({"6", "11", "2", "99", "7", "3", "0", "9", "4", "4", "5", "5", "7", "1", "bad", "cancel"});
  r.menu();
  r.go({"6", "8", "no", "0", "7", "help", "about", "nope", "nope", "demo", "7", "erase", "erase"});
  size_t total = 0;
  for (const auto& l : lines(stripColor(r.all))) {
    total++;
    if (countChars(l.data(), l.size()) > 40) std::printf("  wide: %s\n", l.c_str());
    CHECK(countChars(l.data(), l.size()) <= 40);
  }
  CHECK(total > 600);
}

TEST(lights_menu) {
  FakeFlash f;
  f.mem = rigImage();
  Rig r(f);
  const auto mode = [](const char* name) { return std::to_string(findMode(name) + 1); };
  std::string s = r.line("lights");  // works while locked
  CHECK(has(s, " 1 rainbow") && has(s, " 8 cyberpunk") && has(s, "14 show"));
  CHECK(has(r.line("c"), "Pick a light first") && has(r.line("p"), "Pick a light first"));
  CHECK(has(r.line(mode("rainbow")), "Playing rainbow") && has(r.line("c"), "its own colors"));
  CHECK(has(r.line(mode("breathe")), "Playing breathe"));
  r.go({"c", "blue", "s"});
  CHECK(has(r.line("11"), "1 to 10") && has(r.line("7"), "== Lights =="));
  r.line("b");
  CHECK(has(r.line("0"), "1 to 100"));
  r.line("30");
  CHECK(r.led.lights().customColor && r.led.lights().color == (Rgb{0, 0, 255}));
  CHECK(r.led.lights().speed == 7 && r.led.lights().brightness == 30);
  CHECK(has(r.go({"c", "nope"}), "don't know that color"));
  r.line("#ff8800");
  CHECK(r.led.lights().color == (Rgb{255, 0x88, 0}));
  CHECK(f.ops == 0);  // only P writes
  CHECK(has(r.line("p"), "Play when plugged in: yes"));
  Rig again(f);
  CHECK(again.led.lights() == r.led.lights());
  again.go({"lights", "p"});
  Rig third(f);
  CHECK(third.led.lights().mode == -1);
  third.go({"lights", mode("morse")});
  CHECK(has(third.line("a*b"), "letters or numbers") && has(third.line(std::string(33, 'A')), "letters or numbers"));
  third.line("SOS 73");
  CHECK(third.led.lights().mode == findMode("morse"));
  third.go({"l", "warm"});
  CHECK(third.led.lampIsOn() && third.led.lights().mode == -1);
  third.line(mode("show"));  // names each light as it starts
  CHECK(!third.led.lampIsOn());
  s = third.wait(12500);  // the refused lines above held it back a second
  CHECK(has(s, "~ breathe") && has(s, "~ candle"));
  CHECK(has(third.line("x"), "light is off") && third.led.lights().mode == -1);
  CHECK(has(third.line("0"), "PIN or password"));
}

TEST(failed_save_locks_and_keeps_the_old_vault) {
  FakeFlash f;
  auto r = unlocked(f);
  r->openVault("Work");
  r->go({"a", "Lost", ""});
  f.failWrites = true;
  const std::string s = r->line("1");
  CHECK(has(s, "Saving failed") && !r->session.unlocked());
  f.failWrites = false;
  r->line(kRigPass);
  CHECK(r->session.vault().count == 3);
}

// Random typing, with real choices mixed in, must never crash or hang.
TEST(fuzz_sessions) {
  const std::vector<std::string> words = {
      "0", "1", "1", "2", "2", "3", "4", "5", "6", "7", "8", "9", "13", "a", "b", "c", "d", "e", "l", "m", "n", "p", "r",
      "s", "x", "", "", "cancel", "yes", "Email", "GitHub", "blue", kRigPass, kRigPass, "demo", "lights", "help",
      "x\x1b[A", "\xC3\xA9", "a\tb", "-----BEGIN ZEROVAULT BACKUP V1-----"};
  std::mt19937 r(2024);
  for (int run = 0; run < 12; run++) {
    FakeFlash f;
    f.mem = rigImage(3);
    Rig rig(f);
    for (int i = 0; i < 700; i++) {
      rig.line(words[r() % words.size()]);
      if (r() % 40 == 0) rig.wait(r() % 330000);
      if (r() % 60 == 0) {
        rig.app.disconnected();
        rig.app.connected();
      }
    }
    CHECK(rig.store.scan() == StoreState::Ready);
    CHECK(rig.hw.busyDepth == 0);
  }
}

// CR+LF is one Enter, even when the CR runs something that clears the input.
TEST(crlf_never_submits_twice) {
  const auto screen = [](const std::string& end, const std::vector<std::string>& cmds) {
    FakeFlash f;
    f.mem = rigImage();
    Rig r(f);
    std::string s;
    for (const auto& c : cmds) s += r.send(c + end);
    return s;
  };
  for (const auto& cmds : std::vector<std::vector<std::string>>{
           {kRigPass, "7"}, {"erase", "ERASE", "2"}, {"demo", "7"}, {"wrong one here"}, {kRigPass, "2", "git", "1", ""},
           {kRigPass, "6", "1", kRigPass, kRigNew, kRigNew}, {kRigPass, "1", "1", "a", "cancel"}, {"about"}, {""}}) {
    const std::string cr = screen("\r", cmds);
    CHECK(screen("\r\n", cmds) == cr);
    CHECK(screen("\n", cmds) == cr);
  }
}
