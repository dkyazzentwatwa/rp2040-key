// A whole simulated device with a terminal attached.
#pragma once
#include <algorithm>
#include <memory>

#include "../firmware/zerovault/src/commands/app.h"
#include "../firmware/zerovault/src/vault/text.h"
#include "fakes.h"
#include "test.h"

class CaptureOutput : public zv::Output {
 public:
  std::string text;
  size_t roomPerCall = 64;  // like a USB buffer
  bool stalled = false;     // the host stopped reading
  size_t room() override { return stalled ? 0 : roomPerCall; }
  void write(const uint8_t* d, size_t n) override {
    if (n > roomPerCall) std::abort();
    text.append(reinterpret_cast<const char*>(d), n);
  }
};

struct Rig {
  FakeFlash& flash;
  FakePlatform hw;
  zv::VaultStore store{flash};
  zv::PrefsStore prefs{flash};
  zv::Rng rng{hw};
  zv::Session session{store, rng, hw};
  zv::LedEngine led;
  zv::App app{store, prefs, session, rng, led, hw};
  CaptureOutput out;
  std::string all;  // everything ever printed

  explicit Rig(FakeFlash& f, bool connect = true) : flash(f) {
    app.begin();
    if (connect) {
      app.connected();
      settle();
      last();
    }
  }

  void settle() {
    for (int i = 0; i < 20000; i++) {
      app.step(out);
      if (app.readyForInput()) break;
    }
    CHECK(app.readyForInput());
    CHECK(!app.term().takeOverflow());
  }
  std::string last() {
    std::string s;
    s.swap(out.text);
    all += s;
    return s;
  }
  // Sends raw bytes and returns what was printed.
  std::string send(const std::string& bytes) {
    for (char c : bytes) {
      settle();
      app.feed(static_cast<uint8_t>(c));
    }
    settle();
    return last();
  }
  std::string line(const std::string& s) { return send(s + "\r\n"); }
  // Lets time pass in small steps.
  std::string wait(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 250) {
      hw.ms += 250;
      led.render(hw.ms);
      app.step(out);
    }
    settle();
    return last();
  }
  // Sends several lines and returns what the last one printed.
  std::string go(const std::vector<std::string>& all_lines) {
    std::string s;
    for (const auto& l : all_lines) s = line(l);
    return s;
  }
  // First run. An empty PIN means none.
  void create(const std::string& pin) {
    if (pin.empty()) line("2");
    else go({"1", pin, pin});
    CHECK(session.unlocked());
  }
  // From any unlocked screen back to the main menu.
  void menu() {
    for (int i = 0; i < 6; i++) line("cancel");
    CHECK(session.unlocked() || app.demo());
  }
  // The number shown in front of a name, on the last screen printed.
  static std::string numberOf(const std::string& screen, const std::string& name);
  // Opens a vault by name, making it if needed.
  std::string openVault(const std::string& name) {
    menu();
    const std::string n = numberOf(line("1"), name);
    return n.empty() ? go({"n", name}) : line(n);
  }
  std::string add(const std::string& label, const std::string& user, const std::string& pw,
                  const std::string& vault = "My passwords") {
    openVault(vault);
    return go({"a", label, user, "3", pw});
  }
  // Finds a password by searching, and opens it.
  std::string find(const std::string& label) {
    menu();
    const std::string n = numberOf(go({"2", label}), label);
    CHECK(!n.empty());
    return line(n);
  }
};

inline std::string stripColor(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '\x1b') {
      while (i < s.size() && s[i] != 'm') i++;
    } else {
      o += s[i];
    }
  }
  return o;
}

// Looks at the text both with and without colour codes.
inline bool has(const std::string& s, const std::string& part) {
  return s.find(part) != std::string::npos || stripColor(s).find(part) != std::string::npos;
}

inline std::vector<std::string> lines(const std::string& s) {
  std::vector<std::string> v(1);
  for (char c : s) {
    if (c == '\n') v.emplace_back();
    else if (c != '\r') v.back() += c;
  }
  return v;
}

inline std::string Rig::numberOf(const std::string& screen, const std::string& name) {
  for (const auto& l : lines(stripColor(screen))) {
    const size_t space = l.find(' ');
    if (space == std::string::npos || l.find_first_not_of("0123456789") != space) continue;
    const std::string rest = l.substr(space + 1);
    if (rest == name || rest.compare(0, name.size() + 2, name + " (") == 0) return l.substr(0, space);
  }
  return "";
}

const std::string kRigPass = "violet tractor onion 42";
const std::string kRigNew = "seven quiet lamps humming";

// Flash with a vault holding a few entries.
inline std::vector<uint8_t> rigImage(int extra = 0) {
  FakeFlash f;
  auto r = std::make_unique<Rig>(f);
  r->create(kRigPass);
  r->add("GitHub", "alice@example.com", "Hunter2-hunter2!", "Work");
  r->add("bank", "alice", "  spaced pw ", "Money");
  r->add("Zoo \xF0\x9F\x90\x98", "", "p\xC3\xA4ss\xE2\x82\xAC");
  for (int i = 0; i < extra; i++) r->add("extra " + std::to_string(i), "u" + std::to_string(i), "x-pw-x");
  return f.mem;
}
