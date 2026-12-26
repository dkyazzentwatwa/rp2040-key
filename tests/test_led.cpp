#include <algorithm>

#include "../firmware/zerovault/src/led/led.h"
#include "../firmware/zerovault/src/storage/prefs.h"
#include "fakes.h"
#include "test.h"

using namespace zv;

namespace {

// Counts flashes the way WCAG 2.3 does: a flash is a rise and a fall of at
// least 10% of full brightness. `full` is the brightest value the signal can
// take. Returns the most flashes in any one-second window.
int worstFlashes(const std::vector<double>& v, double full, uint32_t stepMs) {
  std::vector<size_t> turns;  // where each qualifying swing completed
  double low = v[0], high = v[0];
  int dir = 0;
  for (size_t i = 1; i < v.size(); i++) {
    if (dir >= 0 && v[i] > high) high = v[i];
    if (dir <= 0 && v[i] < low) low = v[i];
    if (dir <= 0 && v[i] - low >= full * 0.1) {
      turns.push_back(i);
      dir = 1;
      high = v[i];
    } else if (dir >= 0 && high - v[i] >= full * 0.1) {
      turns.push_back(i);
      dir = -1;
      low = v[i];
    }
  }
  size_t worst = 0, from = 0;
  for (size_t to = 0; to < turns.size(); to++) {
    while ((turns[to] - turns[from]) * stepMs >= 1000) from++;
    worst = std::max(worst, to - from + 1);
  }
  return static_cast<int>(worst / 2);
}

// Checks brightness and every colour channel, so red/blue swaps count too.
int worstFlashes(const std::vector<Rgb>& f, uint32_t stepMs) {
  std::vector<double> lum, r, g, b;
  for (const Rgb& c : f) {
    lum.push_back(0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b);
    r.push_back(c.r), g.push_back(c.g), b.push_back(c.b);
  }
  int worst = 0;
  for (const auto* v : {&lum, &r, &g, &b}) {
    // Relative to this mode's own peak: stricter than an absolute scale, and
    // right for a dark room.
    const double peak = *std::max_element(v->begin(), v->end());
    if (peak >= 5) worst = std::max(worst, worstFlashes(*v, peak, stepMs));
  }
  return worst;
}

std::vector<Rgb> record(LedEngine& e, uint32_t start, uint32_t seconds, uint32_t step = 10) {
  std::vector<Rgb> f;
  for (uint32_t t = 0; t < seconds * 1000; t += step) f.push_back(e.render(start + t));
  return f;
}

Lights lights(int mode, int speed = 5, int brightness = 100) {
  Lights l;
  l.mode = mode;
  l.speed = static_cast<uint8_t>(speed);
  l.brightness = static_cast<uint8_t>(brightness);
  return l;
}

bool withinLimits(const Rgb& c) {
  return c.r <= kLedMaxChannel && c.g <= kLedMaxChannel && c.b <= kLedMaxChannel &&
         uint32_t{c.r} + c.g + c.b <= kLedMaxSum + 1;
}

}  // namespace

TEST(flash_counter_itself_works) {
  std::vector<double> v;
  for (int i = 0; i < 500; i++) v.push_back(i / 10 % 2 ? 100 : 0);  // 100 ms on, 100 ms off
  CHECK(worstFlashes(v, 100, 10) == 5);
  v.assign(500, 50);
  CHECK(worstFlashes(v, 100, 10) == 0);
}

TEST(no_mode_flashes_more_than_three_times_a_second) {
  for (size_t m = 0; m < kModeCount; m++) {
    for (int speed = 1; speed <= 10; speed++) {
      for (const char* text : {"HELLO", "EEEE EEEE", "5H5S I"}) {
        const bool isMorse = std::string(kModes[m].name) == "morse";
        if (!isMorse && std::string(text) != "HELLO") continue;
        LedEngine e;
        e.startLights(lights(static_cast<int>(m), speed), text);
        const auto f = record(e, 0, 150);
        const int worst = worstFlashes(f, 10);
        if (worst > 3) std::printf("  %s at speed %d: %d flashes/s\n", kModes[m].name, speed, worst);
        CHECK(worst <= 3);
        CHECK(std::all_of(f.begin(), f.end(), withinLimits));
      }
    }
  }
}

TEST(modes_look_alive) {
  for (size_t m = 0; m < kModeCount; m++) {
    LedEngine e;
    e.startLights(lights(static_cast<int>(m), 5, 40));
    const auto f = record(e, 0, 70);
    CHECK(std::count(f.begin(), f.end(), f[0]) < static_cast<long>(f.size()));
    CHECK(std::any_of(f.begin(), f.end(), [](Rgb c) { return c.r + c.g + c.b > 15; }));
  }
}

TEST(brightness_is_capped_for_everything) {
  LedEngine e;
  e.lampOn({255, 255, 255}, 100);
  CHECK(withinLimits(e.render(0)));
  e.lampOn({255, 0, 0}, 100);
  CHECK(e.render(1).r == kLedMaxChannel);
  e.lampOff();
  e.setStatusBrightness(100);
  for (auto s : {LedEngine::Status::Entropy, LedEngine::Status::Deriving, LedEngine::Status::Saving}) {
    e.setStatus(s);
    const auto f = record(e, 100, 10);
    CHECK(std::all_of(f.begin(), f.end(), withinLimits));
    CHECK(worstFlashes(f, 10) <= 3);
  }
}

TEST(timer_rollover_is_seamless) {
  for (size_t m = 0; m < kModeCount; m++) {
    LedEngine a, b;
    a.startLights(lights(static_cast<int>(m)));
    b.startLights(lights(static_cast<int>(m)));
    CHECK(record(a, 0, 30) == record(b, 0xFFFFFFFFu - 9999, 30));
  }
}

TEST(status_overrides_lights_and_lights_resume) {
  LedEngine a, b;
  a.setStatusBrightness(100);
  a.startLights(lights(findMode("sunset")));
  b.startLights(lights(findMode("sunset")));
  uint32_t t = 0;
  for (; t < 3000; t += 10) CHECK(a.render(t) == b.render(t));
  a.setStatus(LedEngine::Status::Saving);
  Rgb c = a.render(t);
  CHECK(c.r > 40 && c.g > 5 && c.b == 0);  // amber
  for (uint32_t i = 0; i < 100; i++) a.render(t += 10);
  a.setStatus(LedEngine::Status::Deriving);
  bool purple = false;
  for (uint32_t i = 0; i < 160; i++) {
    c = a.render(t += 10);
    purple = purple || (c.b > 40 && c.r > 10 && c.g == 0);
  }
  CHECK(purple);
  a.setStatus(LedEngine::Status::None);
  // Picks up exactly where it stopped.
  for (uint32_t i = 0; i < 500; i++) CHECK(a.render(t += 10) == b.render(3000 + i * 10));

  a.flashError();
  c = a.render(t += 10);
  CHECK(c.r > 40 && c.g == 0 && c.b == 0);
  std::vector<Rgb> f;
  a.stopLights();
  a.setBase(LedEngine::Base::Locked);
  a.flashError();
  for (int i = 0; i < 300; i++) f.push_back(a.render(t += 10));
  CHECK(worstFlashes(f, 10) <= 3);
  CHECK(f.back().b > 0 && f.back().r == 0);  // back to blue
  a.setBase(LedEngine::Base::Unlocked);
  c = a.render(t);
  CHECK(c.g > 0 && c.r == 0 && c.b == 0);
}

TEST(speed_changes_do_not_jump) {
  LedEngine e;
  e.startLights(lights(findMode("breathe")));
  Rgb prev = e.render(0);
  for (uint32_t t = 10; t < 60000; t += 10) {
    if (t % 1000 == 0) e.adjustLights(static_cast<uint8_t>(1 + t / 1000 % 10), 100);
    const Rgb c = e.render(t);
    CHECK(std::abs(c.b - prev.b) <= 3);
    prev = c;
  }
}

TEST(mode_table_is_sound) {
  CHECK(std::string(kModes[kModeCount - 1].name) == "show");
  for (size_t i = 0; i < kModeCount; i++) {
    CHECK(findMode(kModes[i].name) == static_cast<int>(i));
    CHECK(std::strlen(kModes[i].name) < 11);
  }
  CHECK(findMode("nope") == -1);
  for (const char* m : {"rainbow", "breathe", "candle", "fire", "ocean", "aurora", "sunset", "cyberpunk",
                        "matrix", "heartbeat", "police", "morse", "party", "show"}) {
    CHECK(findMode(m) >= 0);
  }
  CHECK(isMorseText("SOS 911?") && !isMorseText("") && !isMorseText("   ") && !isMorseText("a*b"));
}

TEST(morse_timing) {
  // "ET" is dit, letter gap (3), dah.
  LedEngine e;
  e.startLights(lights(findMode("morse")), "ET");
  std::vector<int> runs;
  bool on = true;
  int n = 0;
  for (uint32_t t = 0; t < 280 * 17; t += 10) {
    const bool now = e.render(t).g > 0;
    if (now != on) {
      runs.push_back(n);
      n = 0;
      on = now;
    }
    n++;
  }
  CHECK(runs.size() >= 3);
  CHECK(std::abs(runs[0] - 28) <= 1 && std::abs(runs[1] - 84) <= 1 && std::abs(runs[2] - 84) <= 1);
}

TEST(prefs_survive_power_loss) {
  FakeFlash f;
  PrefsStore a(f);
  Prefs p = a.load();
  CHECK(p.color && p.lights.mode == -1 && !p.lightsAtBoot);
  p.color = false;
  p.lights.mode = findMode("candle");
  p.lightsAtBoot = true;
  for (int i = 1; i <= 5; i++) {
    p.ledBrightness = static_cast<uint8_t>(i);
    CHECK(a.save(p));
  }
  for (int at = 0; at < 2; at++) {
    for (auto cut : {FakeFlash::Cut::Before, FakeFlash::Cut::Partial}) {
      FakeFlash g;
      g.mem = f.mem;
      PrefsStore s(g);
      Prefs q = s.load();
      CHECK(q.ledBrightness == 5 && q.lights.mode == findMode("candle") && q.lightsAtBoot && !q.color);
      q.ledBrightness = 77;
      g.cut = cut;
      g.cutAt = g.ops + at;
      try {
        s.save(q);
      } catch (const PowerLoss&) {
      }
      const int after = PrefsStore(g).load().ledBrightness;
      CHECK(after == 5 || after == 77);
    }
  }
  std::fill(f.mem.begin() + kPrefsOffset, f.mem.end(), uint8_t{0x42});
  CHECK(PrefsStore(f).load().ledBrightness == kStatusBrightnessDefault);
}
