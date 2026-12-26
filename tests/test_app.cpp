#include "../firmware/zerovault/src/commands/base64.h"
#include "../firmware/zerovault/src/third_party/monocypher/monocypher.h"
#include "rig.h"

using namespace zv;

namespace {

std::unique_ptr<Rig> unlocked(FakeFlash& f, int extra = 0) {
  f.mem = rigImage(extra);
  auto r = std::make_unique<Rig>(f);
  const std::string s = r->line(kRigPass);
  CHECK(has(s, "Unlocked."));
  return r;
}

std::string backupText(Rig& r) {
  const std::string s = r.line("backup");
  const size_t a = s.find("-----BEGIN"), b = s.find("-----END");
  CHECK(a != std::string::npos && b != std::string::npos);
  return s.substr(a, s.find('\n', b) + 1 - a);
}

// The number `list` shows in front of a label.
std::string numberOf(Rig& r, const std::string& label) {
  std::string text = stripColor(r.line("list"));
  while (has(text, "Enter = more")) {
    r.app.feed('\r');
    r.settle();
    const std::string more = stripColor(r.last());
    if (!has(more, "Enter = more")) {
      text = text.substr(0, text.find("Enter = more")) + more;
      break;
    }
    text = text.substr(0, text.find("Enter = more")) + more;
  }
  for (const auto& l : lines(text)) {
    if (l.size() > 4 && l.substr(4) == label) return std::to_string(std::stoi(l.substr(0, 3)));
  }
  CHECK(false);
  return "0";
}

}  // namespace

TEST(first_run) {
  FakeFlash f;
  Rig r(f, false);
  r.app.connected();
  r.settle();
  std::string s = r.last();
  CHECK(has(s, "ZeroVault") && has(s, "not audited") && has(s, "restore"));
  s = r.line("");
  CHECK(has(s, "Collecting randomness") && has(s, "0%"));
  s = r.line("aaaaaaaaaaaaaaaaaaaa");
  CHECK(has(s, "Too simple"));
  r.entropy();
  CHECK(has(r.all, "100%") && has(r.all, "no reset") && has(r.all, "local echo and logging"));
  for (const char* bad : {"short", "", " leading space is bad", "trailing space is bad ",
                          "lights are nice today", "aaaaaaaaaaaaaaaa"}) {
    const long ops = f.ops;
    r.line(bad);
    CHECK(!r.session.unlocked() && f.ops == ops);
  }
  CHECK(has(r.line(std::string(140, 'x') + "abcdefgh"), "Too long"));
  r.line(kRigPass);
  CHECK(has(r.line("something different"), "don't match"));
  CHECK(!r.session.unlocked());
  r.line(kRigPass);
  s = r.line(kRigPass);
  CHECK(has(s, "Vault created") && r.session.unlocked());
  CHECK(!has(r.all, kRigPass));
  CHECK(r.store.state() == StoreState::Ready);
}

TEST(first_run_generated_phrase) {
  FakeFlash f;
  Rig r(f);
  r.line("");
  r.entropy();
  std::string s = stripColor(r.line("Generate "));
  CHECK(has(s, "Write this down"));
  const auto phrase = [](const std::string& text) {
    for (const auto& l : lines(text)) {
      if (std::count(l.begin(), l.end(), ' ') == 5 && !has(l, ":") && !has(l, "'")) return l;
    }
    return std::string();
  };
  const std::string first = phrase(s);
  s = stripColor(r.line("again"));
  const std::string second = phrase(s);
  CHECK(!first.empty() && !second.empty() && first != second);
  s = r.line("");
  CHECK(std::count(s.begin(), s.end(), '\n') > 50);  // pushed off screen
  r.line(second);
  CHECK(r.session.unlocked());
  r.line("lock");
  CHECK(has(r.line(second), "Unlocked"));
}

TEST(locked_prompt_reveals_nothing) {
  FakeFlash f;
  f.mem = rigImage(5);
  Rig r(f);
  for (const char* c : {"", "help", "about", "lights", "lamp red", "lamp off", "color off", "color on",
                        "lights 2", "lights off", "list", "show 1", "status", "find git", "reveal 1"}) {
    r.line(c);
    r.wait(70000);  // some of those count as wrong passphrases
  }
  CHECK(!r.session.unlocked());
  for (const char* secret : {"GitHub", "alice", "bank", "extra", "entries", "Hunter", "free"}) {
    CHECK(!has(r.all, secret) || std::string(secret) == "entries");
  }
  CHECK(!has(stripColor(r.all), "8 entries"));
  // The banner comes back on Enter.
  CHECK(has(r.line(""), "=== ZeroVault ==="));
  CHECK(has(r.line("HELP"), "lamp"));
}

TEST(unlock_tolerates_keyboard_spaces_and_line_endings) {
  for (const std::string end : {"\r", "\n", "\r\n"}) {
    FakeFlash f;
    f.mem = rigImage();
    Rig r(f);
    CHECK(has(r.send(" " + kRigPass + " " + end), "Unlocked. "));
    const std::string s = stripColor(r.send("list" + end));
    const size_t first = s.find("bank");
    CHECK(first != std::string::npos && s.find("bank", first + 1) == std::string::npos);
  }
}

TEST(wrong_passphrase_delays_grow) {
  FakeFlash f;
  f.mem = rigImage();
  Rig r(f);
  CHECK(has(r.line("wrong passphrase"), "Wrong passphrase"));
  CHECK(has(r.line(kRigPass), "Wait 1 s"));
  CHECK(!r.session.unlocked());
  uint32_t expected = 1;
  for (int i = 0; i < 9; i++) {
    r.wait(expected * 1000);
    CHECK(has(r.line("wrong passphrase"), "Wrong passphrase"));
    expected = expected * 2 > 64 ? 64 : expected * 2;
    CHECK(has(r.line(kRigPass), "Wait " + std::to_string(expected) + " s"));
  }
  // Survives the millisecond counter rolling over.
  r.hw.ms = 0xFFFFFF00u;
  r.app.step(r.out);
  r.wait(64000);
  CHECK(has(r.line(kRigPass), "Unlocked"));
}

TEST(list_find_and_stable_numbers) {
  FakeFlash f;
  auto r = unlocked(f, 23);
  std::string s = stripColor(r->line("list"));
  CHECK(has(s, "10 of 26 shown"));
  CHECK(has(s, "  1 bank") && has(s, "    alice"));
  s = stripColor(r->line(""));
  CHECK(has(s, "20 of 26") && has(s, " 11 "));
  s = stripColor(r->line("show 1"));  // a command works at the paging prompt
  CHECK(has(s, "bank") && has(s, "******** (hidden)") && !has(s, "spaced"));

  s = stripColor(r->line("find GIT"));
  CHECK(has(s, "  1 GitHub") && !has(s, "bank"));
  CHECK(has(r->line("show 1"), "GitHub"));
  CHECK(has(stripColor(r->line("find MONEY")), "bank"));      // tag
  CHECK(has(stripColor(r->line("find example.com")), "GitHub"));  // username
  CHECK(has(r->line("find hunter2"), "Nothing found"));        // never searches passwords
  CHECK(has(r->line("find \xF0\x9F\x90\x98"), "Zoo"));

  // Deleting does not renumber what is on screen.
  s = stripColor(r->line("list"));
  r->line("q");
  r->line("del 2");
  CHECK(has(r->line("extra 0"), "Deleted"));
  CHECK(has(r->line("show 2"), "was deleted"));
  CHECK(has(r->line("show 3"), "extra 1"));
  CHECK(has(r->add("aaa new", "", "pw"), "as number 27"));
  CHECK(has(r->line("show 27"), "aaa new"));
  CHECK(has(r->line("show 3"), "extra 1"));
  for (const char* bad : {"show 0", "show 28", "show x", "show -1", "show 99999999999", "reveal 1 2"}) {
    CHECK(has(r->line(bad), "Type 'list'"));
  }
}

TEST(reveal_prints_a_bare_line_then_hides_it) {
  FakeFlash f;
  auto r = unlocked(f);
  CHECK(r->app.term().color());
  std::string s = r->line("reveal " + numberOf(*r, "GitHub"));
  CHECK(has(s, "\r\n\r\nHunter2-hunter2!\r\n"));
  s = r->line("");
  CHECK(std::count(s.begin(), s.end(), '\n') >= 60 && has(s, "scrolling back"));
  s = r->line("reveal " + numberOf(*r, "bank"));
  CHECK(has(s, "\r\n  spaced pw \r\n"));
  s = r->line("status");  // typing a command hides it first, then runs
  CHECK(std::count(s.begin(), s.end(), '\n') >= 60 && has(s, "Uptime"));
}

TEST(passwords_and_passphrases_are_never_echoed) {
  FakeFlash f;
  auto r = unlocked(f);
  r->all.clear();
  r->add("Site", "me", "S3cret-typed-pw", "t", "n");
  CHECK(has(r->all, "Got it: 15 characters"));
  r->line("passwd");
  r->line(kRigPass);
  r->line(kRigNew);
  CHECK(has(r->line(kRigNew), "Passphrase changed"));
  CHECK(!has(r->all, "S3cret") && !has(r->all, "violet") && !has(r->all, "quiet"));
  r->line("lock");
  CHECK(has(r->line(kRigPass), "Wrong passphrase"));
  r->wait(2000);
  CHECK(has(r->line(kRigNew), "Unlocked"));
  // Everything survived the change.
  CHECK(has(r->line("reveal " + numberOf(*r, "Site")), "S3cret-typed-pw"));
}

TEST(passwd_checks_the_current_passphrase) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("passwd");
  CHECK(has(r->line("not the current one"), "Wrong passphrase"));
  CHECK(has(r->all += r->last(), "not changed"));
  r->line("passwd");
  CHECK(has(r->line(kRigPass), "Wait"));
}

TEST(add_validates_every_field) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("add");
  CHECK(has(r->line(""), "needs a label"));
  CHECK(has(r->line(std::string(33, 'x')), "Too long: 33 bytes, limit 32"));
  CHECK(has(r->line("tab\there"), "can't use"));
  r->line("My label");
  r->line("user");
  std::string s = r->line(std::string(65, 'p'));
  CHECK(has(s, "Too long: 65 bytes, limit 64") && has(s, "Password (hidden)"));
  CHECK(has(r->line("arrow\x1b[Akey"), "Special keys"));
  CHECK(has(r->line(std::string(64, 'p')), "Got it: 64"));
  r->line("");
  CHECK(has(r->line(""), "Saved"));
  s = r->line("reveal " + numberOf(*r, "My label"));
  CHECK(has(s, "\r\n" + std::string(64, 'p') + "\r\n"));
}

TEST(add_and_edit_can_generate) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("add");
  r->line("Gen");
  r->line("");
  CHECK(has(r->line(""), "Enter = 20"));
  CHECK(has(r->line("7"), "8 to 64"));
  CHECK(has(r->line("12 nosym noambig"), "Generated 12"));
  r->line("");
  r->line("");
  const Vault& v = r->session.vault();
  std::string pw = v.entries[v.count - 1].password;
  CHECK(pw.size() == 12 && pw.find_first_of("!#$%0O1lI|") == std::string::npos);
  r->line("edit " + numberOf(*r, "Gen"));
  r->line("");
  r->line("");
  r->line("+");
  CHECK(has(r->line(""), "Generated 20"));
  r->line("");
  CHECK(has(r->line(""), "Saved"));
  CHECK(std::string(v.entries[v.count - 1].password).size() == 20);
}

TEST(edit_keeps_and_clears) {
  FakeFlash f;
  auto r = unlocked(f);
  r->all.clear();
  std::string s = r->line("edit " + numberOf(*r, "GitHub"));
  CHECK(has(s, "GitHub"));
  s = r->line("-");
  CHECK(has(s, "needs a label"));
  s = r->line("GitHub 2");
  CHECK(has(s, "alice@example.com"));
  r->line("");
  CHECK(has(r->line(""), "dev"));   // password kept
  CHECK(has(r->line("-"), "work account"));
  CHECK(has(r->line("new note"), "Saved."));
  CHECK(!has(r->all, "Hunter2"));
  r->line("lock");
  r->line(kRigPass);
  s = stripColor(r->line("show " + numberOf(*r, "GitHub 2")));
  CHECK(has(s, "alice@example.com") && has(s, "new note") && !has(s, "Tag:"));
  CHECK(has(r->line("reveal " + numberOf(*r, "GitHub 2")), "Hunter2-hunter2!"));
}

TEST(cancel_leaves_every_flow_without_saving) {
  const std::vector<std::vector<std::string>> flows = {
      {"add"}, {"add", "L"}, {"add", "L", "u"}, {"add", "L", "u", ""}, {"add", "L", "u", "pw"},
      {"add", "L", "u", "pw", "t"}, {"edit 1"}, {"edit 1", "X"}, {"edit 1", "X", "Y", "+"},
      {"edit 1", "X", "Y", "Z", "t"}, {"del 1"}, {"passwd"}, {"passwd", kRigPass},
      {"passwd", kRigPass, kRigNew}, {"passwd", kRigPass, "generate"}, {"restore"}, {"wipe"},
      {"settings"}, {"settings", "1"}, {"3"}, {"find"}, {"list"}, {"reveal 1"}};
  FakeFlash f;
  auto r = unlocked(f, 12);
  r->entropy();
  const long ops = f.ops;
  const auto mem = f.mem;
  for (const auto& flow : flows) {
    for (const char* word : {"cancel", " Cancel ", "\x03"}) {
      for (const auto& l : flow) r->line(l);
      const std::string s = word[0] == 3 ? r->send(word) : r->line(word);
      CHECK(has(s, "Cancelled") || has(s, "Nothing to cancel"));
      CHECK(has(stripColor(s), "vault> "));
      CHECK(has(r->line("status"), "Entries:   15"));
    }
  }
  CHECK(f.ops == ops && f.mem == mem);
}

TEST(delete_needs_the_exact_label) {
  FakeFlash f;
  auto r = unlocked(f);
  const std::string n = numberOf(*r, "GitHub");
  r->line("del " + n);
  CHECK(has(r->line("github"), "Not deleted"));
  r->line("del " + n);
  CHECK(has(r->line(""), "Not deleted"));
  r->line("del " + n);
  CHECK(has(r->line("GitHub"), "Deleted."));
  r->line("lock");
  CHECK(has(r->line(kRigPass), "Unlocked. "));
  CHECK(r->session.vault().count == 2);
}

TEST(vault_full) {
  FakeFlash f;
  auto r = unlocked(f, 97);
  CHECK(has(r->line("status"), "Entries:   100 (0 free)"));
  CHECK(has(r->line("add"), "full"));
  r->line("list");
  r->line("q");
  r->line("del 1");
  r->line("bank");
  CHECK(has(r->add("again", "", "x"), "'list' shows its number"));
}

TEST(generators_from_the_prompt) {
  FakeFlash f;
  auto r = unlocked(f);
  const auto bare = [&](const std::string& cmd) {
    const auto l = lines(r->line(cmd));
    r->line("");
    for (size_t i = 1; i < l.size(); i++) {
      if (l[i - 1].empty() && !l[i].empty() && l[i + 1].empty()) return l[i];
    }
    return std::string();
  };
  CHECK(bare("gen").size() == 20);
  CHECK(bare("gen 64").size() == 64);
  CHECK(bare("8 32 nosym").size() == 32);
  const std::string p = bare("phrase 8");
  CHECK(std::count(p.begin(), p.end(), ' ') == 7);
  CHECK(std::count_if(p.begin(), p.end(), [](char c) { return c == ' '; }) == 7);
  for (const char* bad : {"gen 7", "gen 65", "gen banana", "phrase 3", "phrase 11", "phrase x"}) {
    CHECK(has(stripColor(r->line(bad)), "vault> "));
  }
}

TEST(auto_lock) {
  FakeFlash f;
  auto r = unlocked(f);
  r->wait(119000);
  CHECK(r->session.unlocked());
  r->send("x");  // any key counts as activity
  r->wait(119000);
  CHECK(r->session.unlocked());
  r->line("");
  // Running lights and unread output are not activity.
  r->line("lights show");
  std::string s = r->wait(121000);
  CHECK(!r->session.unlocked() && has(s, "Locked: no activity"));
  CHECK(r->led.lights().mode >= 0);
  r->line(kRigPass);

  // In the middle of a flow, with a password half typed and one on screen.
  r->line("add");
  r->line("L");
  r->send("half");
  CHECK(has(r->wait(121000), "Locked"));
  r->line(kRigPass);
  CHECK(r->session.vault().count == 3);
  r->line("reveal 1");
  s = r->wait(121000);
  CHECK(std::count(s.begin(), s.end(), '\n') > 55);

  // A host that stops reading can't keep it open, not even with work queued.
  r->line(kRigPass);
  r->line("passwd");
  r->out.stalled = true;
  for (char c : kRigPass + "\n") r->app.feed(static_cast<uint8_t>(c));
  for (int i = 0; i < 500; i++) {
    r->hw.ms += 250;
    r->app.step(r->out);
  }
  CHECK(!r->session.unlocked());
}

TEST(auto_lock_setting_is_stored_in_the_vault) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("settings");
  r->line("1");
  CHECK(has(r->line("0"), "1 to 60") && has(r->line("61"), "1 to 60"));
  CHECK(has(r->line("5"), "Saved"));
  r->line("");
  r->wait(290000);
  CHECK(r->session.unlocked());
  r->wait(20000);
  CHECK(!r->session.unlocked());
  r->line(kRigPass);
  CHECK(has(r->line("status"), "Auto-lock: 5 min"));
}

TEST(disconnect_locks_at_once) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("add");
  r->line("half done");
  r->app.disconnected();
  CHECK(!r->session.unlocked());
  r->app.step(r->out);
  CHECK(r->last().empty());
  r->app.feed('x');  // ignored
  r->app.connected();
  r->settle();
  const std::string s = r->last();
  CHECK(has(s, "=== ZeroVault ===") && has(s, "Passphrase:"));
  CHECK(has(r->line(kRigPass), "Unlocked"));
  CHECK(r->session.vault().count == 3);
}

TEST(nothing_secret_stays_in_ram_after_lock) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("reveal " + numberOf(*r, "GitHub"));
  r->line("");
  r->line("edit 1");
  r->line("lock");  // becomes the label, so leave properly
  r->line("cancel");
  r->line("lock");
  const auto scan = [&](const void* p, size_t n) {
    const std::string raw(static_cast<const char*>(p), n);
    for (const char* s : {"Hunter2", "alice", "GitHub", "spaced", "violet"}) {
      if (has(raw, s)) return false;
    }
    return true;
  };
  CHECK(scan(&r->app, sizeof r->app) && scan(&r->session, sizeof r->session));
  r->line(kRigPass);
  r->app.wipeSecrets();
  CHECK(scan(&r->app, sizeof r->app) && scan(&r->session, sizeof r->session));
}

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
  fresh.line("restore");
  fresh.entropy();
  std::string s = fresh.send(text);
  CHECK(has(s, "received and complete"));
  CHECK(has(fresh.line("some wrong passphrase"), "Wrong passphrase"));
  fresh.wait(2000);
  s = fresh.line(kRigPass);
  CHECK(has(s, "100 entries"));
  CHECK(g.ops == 0);  // nothing written until confirmed
  CHECK(has(fresh.line("restore"), "Not restored"));
  CHECK(g.ops == 0);
  fresh.line("restore");
  fresh.send(text);
  fresh.line(kRigPass);
  CHECK(has(fresh.line("RESTORE"), "Restored 100 entries"));
  CHECK(has(fresh.line("reveal " + numberOf(fresh, "GitHub")), "Hunter2-hunter2!"));
  // The device made its own salt.
  CHECK(std::memcmp(fresh.store.header().salt, r->store.header().salt, kSaltSize) != 0);

  // Over an existing vault with a different passphrase.
  r->line("passwd");
  r->line(kRigPass);
  r->line(kRigNew);
  r->line(kRigNew);
  r->entropy();
  r->line("restore");
  r->entropy();
  r->send(text);
  CHECK(has(r->line(kRigPass), "current entries"));
  CHECK(has(r->line("RESTORE"), "Restored"));
  r->line("lock");
  CHECK(has(r->line(kRigPass), "Unlocked"));
}

TEST(hostile_backups) {
  FakeFlash f;
  auto r = unlocked(f, 5);
  const std::string good = backupText(*r);
  r->line("restore");
  r->entropy();
  r->line("cancel");
  const auto mem = f.mem;
  const long ops = f.ops;
  const auto attempt = [&](const std::string& text) {
    r->line("restore");
    std::string s = r->send(text);
    s += r->wait(3000);  // a cut-off paste goes quiet
    if (!has(stripColor(s), "vault> ")) s += r->line("cancel");
    CHECK(has(stripColor(s), "vault> "));
    CHECK(!has(s, "Restored") && !has(s, "received and complete"));
    CHECK(!has(s, "don't know that command"));  // leftovers were not run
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
  m[2] = "wipe";
  m[3] = "ERASE";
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
    r->line("restore");
    r->send(junk);
    r->wait(3000);
    r->line("cancel");
  }
  CHECK(f.ops == ops && f.mem == mem);
  CHECK(r->session.unlocked() && r->session.vault().count == 8);
}

// A correctly encrypted backup whose contents break the rules.
TEST(authenticated_but_invalid_backup) {
  std::vector<uint8_t> blob(kBlobOverhead + 1024, 0);
  uint8_t* plain = blob.data() + kHeaderSize;
  const char evil[] = "\x1b[31mEVIL";
  plain[0] = 1, plain[2] = 1, plain[4] = 9, plain[6] = 2;
  uint8_t* e = plain + kPlainHeader;
  e[0] = 1;
  e[2] = sizeof evil - 1;
  std::memcpy(e + 3, evil, sizeof evil - 1);
  Header h = {};
  h.kdf = {8, 1};
  std::vector<uint64_t> work(kKdfWorkSize / 8);
  uint8_t key[32];
  deriveKey(key, kRigPass.data(), kRigPass.size(), h.salt, h.kdf, work.data());
  const uint8_t rnd16[16] = {};
  sealBlob(blob.data(), 1024, key, h, rnd16);
  std::string text = "-----BEGIN ZEROVAULT BACKUP V1-----\r\n";
  for (size_t i = 0; i < blob.size(); i += kB64LineBytes) {
    char out[kB64Line + 1];
    b64Encode(blob.data() + i, std::min(kB64LineBytes, blob.size() - i), out);
    text += std::string(out) + "\r\n";
  }
  text += "-----END ZEROVAULT BACKUP V1-----\r\n";
  FakeFlash f;
  auto r = unlocked(f);
  r->line("restore");
  r->entropy();
  const long ops = f.ops;
  CHECK(has(r->send(text), "received and complete"));
  const std::string s = r->line(kRigPass);
  CHECK(has(s, "not valid") && !has(s, "EVIL"));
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

TEST(wipe_needs_the_word) {
  FakeFlash f;
  f.mem = rigImage();
  Rig r(f);
  r.line("wipe");
  CHECK(has(r.line("erase"), "Not erased"));
  CHECK(has(r.line(kRigPass), "Unlocked"));
  r.line("wipe");
  const std::string s = r.line("ERASE");
  CHECK(has(s, "Everything erased") && has(s, "New device"));
  CHECK(f.mem == std::vector<uint8_t>(kRegionSize, 0xFF));
  r.create(kRigNew);
}

TEST(damaged_and_foreign_storage) {
  FakeFlash f;
  f.mem = rigImage();
  const auto good = f.mem;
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
    std::string s = r.last();
    CHECK(has(s, foreign ? "not empty" : "can't be read") && has(s, "restore") && has(s, "wipe"));
    for (const char* c : {"", "add", kRigPass.c_str(), "demo", "list"}) r.line(c);
    CHECK(f.mem == before && !r.session.unlocked());  // never written by itself
    r.line("restore");
    r.entropy();
    r.send(text);
    r.line(kRigPass);
    CHECK(has(r.line("RESTORE"), "Restored 3 entries"));
  }
  f.mem = good;
}

TEST(demo_mode_never_touches_flash) {
  FakeFlash f;
  f.mem = rigImage();
  Rig r(f);
  const long ops = f.ops;
  const auto mem = f.mem;
  std::string s = stripColor(r.line("demo"));
  CHECK(has(s, "DEMO MODE") && has(s, "[DEMO] vault> "));
  CHECK(!r.session.unlocked());
  s = stripColor(r.line("list"));
  CHECK(has(s, "Example Mail") && !has(s, "GitHub") && has(s, "[DEMO]"));
  r.line("q");
  CHECK(has(r.line("reveal 1"), "purr-purr-DEMO-42"));
  r.line("");
  CHECK(has(r.add("Mine", "u", "p"), "Saved"));
  r.line("edit 1");
  for (int i = 0; i < 5; i++) r.line("");
  r.line("del 1");
  CHECK(has(r.line("Cat Video Club"), "Deleted"));
  r.line("settings");
  r.line("1");
  r.line("9");
  r.line("2");
  r.line("4");
  r.line("");
  r.line("gen");
  r.line("");
  for (const char* c : {"passwd", "backup", "restore", "wipe", "demo"}) {
    CHECK(has(r.line(c), "Not available in demo"));
  }
  r.line("lights save on");
  for (const auto& l : lines(stripColor(r.all))) {
    if (has(l, "vault> ")) CHECK(has(l, "[DEMO] vault> "));
  }
  s = r.line("lock");
  CHECK(has(s, "Left demo") && !has(stripColor(s), "[DEMO]"));
  CHECK(f.ops == ops && f.mem == mem);
  CHECK(has(r.line(kRigPass), "Unlocked"));
  CHECK(has(stripColor(r.line("list")), "GitHub"));
  CHECK(has(r.line("demo"), "only starts while locked"));
  CHECK(r.session.unlocked() && !r.app.demo());
}

TEST(readable_without_color) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("color off");
  r->all.clear();
  for (const char* c : {"menu", "help", "list", "show 1", "status", "about", "lights", "settings", ""}) r->line(c);
  CHECK(!has(r->all, "\x1b"));
}

TEST(settings_persist_but_color_command_does_not) {
  FakeFlash f;
  auto r = unlocked(f);
  r->line("settings");
  r->line("2");
  r->line("3");
  CHECK(has(r->line("101"), "1 to 100"));
  r->line("60");
  r->line("4");
  r->line("");
  Rig again(f);
  CHECK(!again.app.term().color() && again.app.ledGrb());
  again.line("color on");
  Rig third(f);
  CHECK(!third.app.term().color());
}

TEST(lines_fit_a_phone) {
  FakeFlash f;
  Rig r(f);
  r.create(kRigPass);
  r.entropy();
  for (const char* c :
       {"menu", "help", "about", "status", "add", "cancel", "lights", "lights 1", "lights rainbow red",
        "lights morse *", "lights 99", "lamp", "lamp red", "settings", "9", "", "wipe", "no", "passwd",
        "wrong", "gen banana", "gen 8", "", "phrase 99", "list", "find", "x", "show", "0", "bogus",
        "restore", "junk", "-----END ZEROVAULT", "lights save on", "lights bright 0", "lights speed 77"}) {
    r.line(c);
  }
  r.add("L", "u", " pw ");
  r.line("edit 1");
  r.line("");
  r.line("");
  r.line("+");
  r.line("cancel");
  r.line("del 1");
  r.line("no");
  r.line("lock");
  r.line("help");
  r.line("demo");
  r.line("lock");
  size_t total = 0;
  for (const auto& l : lines(stripColor(r.all))) {
    total++;
    if (countChars(l.data(), l.size()) > 40) std::printf("  wide: %s\n", l.c_str());
    CHECK(countChars(l.data(), l.size()) <= 40);
  }
  CHECK(total > 200);
}

TEST(lights_commands) {
  FakeFlash f;
  f.mem = rigImage();
  Rig r(f);
  CHECK(has(r.line("lights breathe blue 7 30"), "Playing breathe"));
  CHECK(r.led.lights().customColor && r.led.lights().color == (Rgb{0, 0, 255}));
  CHECK(r.led.lights().speed == 7 && r.led.lights().brightness == 30);
  CHECK(has(r.line("lights 1 red"), "ignored yours"));
  CHECK(has(r.line("lights next"), "breathe"));
  CHECK(has(r.line("lights fire 0"), "Use: lights"));
  CHECK(has(r.line("lights breathe 5 101"), "Use: lights"));
  CHECK(has(r.line("lights breathe #ff8800"), "Playing"));
  CHECK(r.led.lights().color == (Rgb{255, 0x88, 0}));
  CHECK(has(r.line("lights morse SOS 73"), "Playing morse"));
  CHECK(has(r.line("lights morse a*b"), "letters or digits"));
  CHECK(has(r.line("lights morse " + std::string(33, 'A')), "letters or digits"));
  const long ops = f.ops;
  r.line("lights 5 2 80");
  CHECK(f.ops == ops);  // only `save` writes
  CHECK(has(r.line("lights save on"), "Plays at power-on"));
  CHECK(f.ops > ops);
  Rig again(f);
  CHECK(again.led.lights() == r.led.lights());
  again.line("lights off");
  again.line("lights save");
  Rig third(f);
  CHECK(third.led.lights().mode == -1);
  // `show` announces each preset.
  third.line("lights show");
  const std::string s = third.wait(11000);
  CHECK(has(s, "~ breathe") && has(s, "~ candle"));
  CHECK(has(r.line("lamp warm 60"), "Lamp on") && r.led.lampIsOn());
  CHECK(has(r.line("lamp off"), "Lamp off") && !r.led.lampIsOn());
  CHECK(has(r.line("lamp nope"), "don't know that color"));
}

TEST(failed_save_locks_and_keeps_the_old_vault) {
  FakeFlash f;
  auto r = unlocked(f);
  f.failWrites = true;
  const std::string s = r->add("Lost", "", "pw");
  CHECK(has(s, "Save failed") && !r->session.unlocked());
  f.failWrites = false;
  r->line(kRigPass);
  CHECK(r->session.vault().count == 3);
}

// Random typing, with real commands mixed in, must never crash or hang.
TEST(fuzz_sessions) {
  const std::vector<std::string> words = {
      "add", "edit 1", "del 1", "list", "show 1", "reveal 2", "cancel", "", "gen", "phrase", "settings",
      "1", "2", "3", "4", "lock", kRigPass, "demo", "backup", "restore", "passwd", "lights show", "+", "-",
      "find a", "GitHub", "bank", "color off", "color on", "help", "menu", "wipe", "5", "x\x1b[A", "\xC3\xA9", "a\tb"};
  std::mt19937 r(2024);
  for (int run = 0; run < 6; run++) {
    FakeFlash f;
    f.mem = rigImage(3);
    Rig rig(f);
    for (int i = 0; i < 500; i++) {
      rig.line(words[r() % words.size()]);
      if (r() % 20 == 0) rig.wait(r() % 130000);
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
           {kRigPass, "lock"}, {"wipe", "ERASE"}, {"demo", "lock"}, {"wrong one here"}, {kRigPass, "reveal 1", ""},
           {kRigPass, "passwd", kRigPass, kRigNew, kRigNew}, {kRigPass, "add", "cancel"}, {"about"}, {""}}) {
    const std::string cr = screen("\r", cmds);
    CHECK(screen("\r\n", cmds) == cr);
    CHECK(screen("\n", cmds) == cr);
  }
}
