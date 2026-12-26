#include "led.h"

#include <string.h>

#include "../vault/text.h"

namespace zv {
namespace {

constexpr uint32_t kFull = 65535;

// Photosensitivity: no mode may flash more than 3 times a second. The fastest
// speed multiplies time by 1.6, so a mode that repeats every P milliseconds at
// normal speed needs P >= 1000 * 1.6 / 3 = 534 for each flash in its cycle.
// tests/test_led.cpp measures the real output of every mode at every speed.
constexpr uint32_t kSpeed256[11] = {0, 64, 96, 140, 192, 256, 282, 310, 341, 375, 410};

// ---- Small integer maths -------------------------------------------------

uint32_t mul(uint32_t a, uint32_t b) {  // both 0..65535, as fractions
  return static_cast<uint32_t>((uint64_t{a} * b + kFull / 2) / kFull);
}

uint32_t mix(uint32_t a, uint32_t b, uint32_t f) { return mul(a, kFull - f) + mul(b, f); }

uint32_t smooth(uint32_t x) {  // 3x^2 - 2x^3
  const uint32_t x2 = mul(x, x);
  return 3 * x2 - 2 * mul(x2, x);
}

uint32_t frac(uint64_t t, uint32_t period) {
  return static_cast<uint32_t>(t % period * kFull / period);
}

uint32_t wave(uint64_t t, uint32_t period) {  // smooth 0 -> 1 -> 0
  const uint32_t f = frac(t, period);
  return smooth(f < kFull / 2 ? f * 2 : (kFull - f) * 2);
}

uint32_t hash(uint64_t n, uint32_t salt) {  // visual noise only
  uint32_t x = static_cast<uint32_t>(n) * 0x9E3779B1u ^ static_cast<uint32_t>(n >> 32) ^
               salt * 0x85EBCA6Bu;
  x = (x ^ (x >> 15)) * 0x2C1B3C6Du;
  x = (x ^ (x >> 12)) * 0x297A2D39u;
  return x ^ (x >> 15);
}

// Random values every `period` ms, joined smoothly.
uint32_t drift(uint64_t t, uint32_t period, uint32_t salt) {
  const uint64_t i = t / period;
  return mix(hash(i, salt) & kFull, hash(i + 1, salt) & kFull, smooth(frac(t, period)));
}

Color16 widen(Rgb c) { return {c.r * 257u, c.g * 257u, c.b * 257u}; }

Color16 scale(Color16 c, uint32_t level) {
  return {mul(c.r, level), mul(c.g, level), mul(c.b, level)};
}

Color16 blend(Rgb a, Rgb b, uint32_t f) {
  const Color16 x = widen(a), y = widen(b);
  return {mix(x.r, y.r, f), mix(x.g, y.g, f), mix(x.b, y.b, f)};
}

Color16 hue(uint32_t h) {  // 0..65535 around the wheel
  const uint32_t x = (h & kFull) * 6;
  const uint32_t up = x & kFull, down = kFull - up;
  switch (x >> 16) {
    case 0: return {kFull, up, 0};
    case 1: return {down, kFull, 0};
    case 2: return {0, kFull, up};
    case 3: return {0, down, kFull};
    case 4: return {up, 0, kFull};
    default: return {kFull, 0, down};
  }
}

// ---- Light modes -----------------------------------------------------------

Color16 rainbow(const ModeInput& in) { return hue(frac(in.t, 8000)); }

Color16 breathe(const ModeInput& in) {
  return scale(widen(in.color), kFull / 20 + mul(wave(in.t, 5000), kFull - kFull / 20));
}

Color16 candle(const ModeInput& in) {
  return scale(widen(in.color), kFull * 6 / 10 + drift(in.t, 700, 1) * 4 / 10);
}

Color16 fire(const ModeInput& in) {
  // Hotter means brighter and more yellow, so there is one peak per flicker.
  const uint32_t heat = drift(in.t, 340, 2);
  return scale(blend({255, 40, 0}, {255, 150, 20}, heat), kFull * 45 / 100 + mul(heat, kFull * 55 / 100));
}

Color16 ocean(const ModeInput& in) {
  return scale(blend({0, 30, 255}, {0, 200, 170}, drift(in.t, 4000, 3)),
               kFull * 6 / 10 + drift(in.t, 5500, 4) * 4 / 10);
}

Color16 palette(const Rgb* colors, uint32_t n, uint64_t t, uint32_t step) {
  const uint32_t i = static_cast<uint32_t>(t / step % n);
  return blend(colors[i], colors[(i + 1) % n], smooth(frac(t, step)));
}

Color16 aurora(const ModeInput& in) {
  static constexpr Rgb kSky[] = {{20, 255, 60}, {0, 190, 160}, {150, 30, 220}, {0, 190, 160}};
  return scale(palette(kSky, 4, in.t, 5000), kFull * 55 / 100 + drift(in.t, 4500, 5) * 45 / 100);
}

Color16 sunset(const ModeInput& in) {
  static constexpr Rgb kSky[] = {{255, 140, 20}, {255, 90, 60}, {255, 60, 130},
                                 {170, 40, 190}, {80, 20, 130}, {170, 60, 60}};
  return palette(kSky, 6, in.t, 10000);
}

Color16 cyberpunk(const ModeInput& in) {
  constexpr Rgb kMagenta = {255, 0, 200}, kCyan = {0, 230, 255};
  const uint32_t t = static_cast<uint32_t>(in.t % 3200);
  if (t < 1200) return widen(kMagenta);
  if (t < 2300) return widen(kCyan);
  return blend(kCyan, kMagenta, smooth((t - 2300) * kFull / 900));
}

Color16 matrix(const ModeInput& in) {
  constexpr uint32_t kCell = 800;
  const uint64_t cell = in.t / kCell;
  const uint32_t f = frac(in.t, kCell);
  const uint32_t rise = kFull / 6;
  const uint32_t env = f < rise ? f * 6 : kFull - (f - rise) * 6 / 5;
  const uint32_t r = hash(cell, 6);
  const bool glint = r % 5 == 0;
  const Rgb color = glint ? Rgb{170, 255, 170} : Rgb{0, 255, 40};
  const uint32_t peak = glint ? kFull : kFull * 5 / 10 + (r >> 16) / 5;
  return scale(widen(color), kFull * 2 / 10 + mul(smooth(env), peak - kFull * 2 / 10));
}

Color16 heartbeat(const ModeInput& in) {
  const uint32_t t = static_cast<uint32_t>(in.t % 1650);
  uint32_t level = 0;
  if (t < 300) level = wave(t, 300);
  else if (t >= 380 && t < 760) level = wave(t - 380, 380) * 7 / 10;
  return scale(widen(in.color), kFull / 12 + mul(level, kFull - kFull / 12));
}

Color16 police(const ModeInput& in) {
  // No dark gap: that would make every colour its own flash.
  return in.t % 1100 < 550 ? widen({255, 0, 0}) : widen({0, 0, 255});
}

const char* morseCode(char c) {
  static constexpr const char* kLetters[] = {
      ".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-", ".-..", "--",
      "-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--.."};
  static constexpr const char* kDigits[] = {"-----", ".----", "..---", "...--", "....-",
                                            ".....", "-....", "--...", "---..", "----."};
  if (c >= 'a' && c <= 'z') return kLetters[c - 'a'];
  if (c >= 'A' && c <= 'Z') return kLetters[c - 'A'];
  if (c >= '0' && c <= '9') return kDigits[c - '0'];
  switch (c) {
    case '.': return ".-.-.-";
    case ',': return "--..--";
    case '?': return "..--..";
    case '/': return "-..-.";
    case '-': return "-....-";
    case ' ': return "";
    default: return nullptr;
  }
}

Color16 morse(const ModeInput& in) {
  constexpr uint32_t kDit = 280;
  constexpr uint32_t kEndGap = 10;
  // First pass finds the length, second finds where we are in it.
  uint32_t total = 0;
  for (int pass = 0; pass < 2; pass++) {
    const uint32_t now = pass ? static_cast<uint32_t>(in.t / kDit % total) : 0;
    uint32_t at = 0;
    for (const char* c = in.morse; *c; c++) {
      const char* code = morseCode(*c);
      if (!code || !*code) {
        at += 4;  // with the 3 after a letter, 7 between words
        continue;
      }
      for (; *code; code++) {
        const uint32_t on = *code == '-' ? 3 : 1;
        if (pass && now >= at && now < at + on) return widen(in.color);
        at += on + 1;
      }
      at += 2;
    }
    total = at + kEndGap;
  }
  return {0, 0, 0};
}

Color16 party(const ModeInput& in) {
  // Each hue lands 77 to 197 degrees away from the last, so it always jumps.
  const uint64_t i = in.t / 650;
  const uint32_t degrees = static_cast<uint32_t>((i * 137 + hash(i, 7) % 60) % 360);
  return hue(degrees * kFull / 360);
}

Color16 show(const ModeInput& in) {
  const uint64_t step = in.t / kShowStepMs;
  const LightMode& m = kModes[step % (kModeCount - 1)];
  return m.render({in.t % kShowStepMs, m.color, "HI"});
}

}  // namespace

const LightMode kModes[] = {
    {"rainbow", "smooth hue cycle", {}, false, rainbow},
    {"breathe", "slow fade, any color", {60, 120, 255}, true, breathe},
    {"candle", "warm flicker", {255, 130, 30}, true, candle},
    {"fire", "red and orange flicker", {}, false, fire},
    {"ocean", "blues and teals", {}, false, ocean},
    {"aurora", "green, teal, purple", {}, false, aurora},
    {"sunset", "orange, pink, purple", {}, false, sunset},
    {"cyberpunk", "magenta and cyan", {}, false, cyberpunk},
    {"matrix", "green with glints", {}, false, matrix},
    {"heartbeat", "double pulse", {255, 0, 20}, true, heartbeat},
    {"police", "red and blue", {}, false, police},
    {"morse", "blinks your text", {255, 255, 255}, true, morse},
    {"party", "random color jumps", {}, false, party},
    {"show", "plays every mode", {}, false, show},  // must stay last
};
const size_t kModeCount = sizeof kModes / sizeof kModes[0];

int findMode(const char* name) {
  for (size_t i = 0; i < kModeCount; i++) {
    if (equalsFold(kModes[i].name, name)) return static_cast<int>(i);
  }
  return -1;
}

const char kColorNames[] =
    "red orange amber yellow green teal\r\n  cyan blue purple magenta pink\r\n  white warm";

bool parseColor(const char* s, Rgb* out) {
  static constexpr struct {
    const char* name;
    Rgb c;
  } kNamed[] = {
      {"red", {255, 0, 0}},     {"orange", {255, 110, 0}}, {"amber", {255, 160, 0}},
      {"yellow", {255, 220, 0}}, {"green", {0, 255, 0}},   {"teal", {0, 170, 140}},
      {"cyan", {0, 255, 255}},  {"blue", {0, 0, 255}},     {"purple", {140, 0, 255}},
      {"magenta", {255, 0, 200}}, {"pink", {255, 90, 150}}, {"white", {255, 255, 255}},
      {"warm", {255, 170, 90}},
  };
  for (const auto& n : kNamed) {
    if (equalsFold(n.name, s)) {
      *out = n.c;
      return true;
    }
  }
  if (*s == '#') s++;
  if (strlen(s) != 6) return false;
  uint32_t v = 0;
  for (; *s; s++) {
    uint32_t d;
    if (*s >= '0' && *s <= '9') d = static_cast<uint32_t>(*s - '0');
    else if (*s >= 'a' && *s <= 'f') d = static_cast<uint32_t>(*s - 'a' + 10);
    else if (*s >= 'A' && *s <= 'F') d = static_cast<uint32_t>(*s - 'A' + 10);
    else return false;
    v = v << 4 | d;
  }
  *out = {static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
  return true;
}

bool isMorseText(const char* s) {
  bool any = false;
  for (; *s; s++) {
    const char* code = morseCode(*s);
    if (!code) return false;
    any = any || *code;
  }
  return any;
}

void LedEngine::setStatus(Status s) {
  if (s != status_) statusMs_ = 0;
  status_ = s;
}

void LedEngine::flashError() { errorMs_ = 1000; }

void LedEngine::startLights(const Lights& l, const char* morse) {
  lights_ = l;
  lamp_ = false;
  lightTicks_ = 0;
  if (morse) {
    strncpy(morse_, morse, kMorseMax);
    morse_[kMorseMax] = '\0';
  }
}

void LedEngine::adjustLights(uint8_t speed, uint8_t brightness) {
  lights_.speed = speed;
  lights_.brightness = brightness;
}

void LedEngine::lampOn(Rgb color, uint8_t brightness) {
  lamp_ = true;
  lampColor_ = color;
  lampBrightness_ = brightness;
  lights_.mode = -1;
}

int LedEngine::showIndex() const {
  if (lights_.mode != static_cast<int>(kModeCount) - 1) return -1;
  return static_cast<int>((lightTicks_ >> 8) / kShowStepMs % (kModeCount - 1));
}

Rgb LedEngine::render(uint32_t nowMs) {
  const uint32_t dt = started_ ? nowMs - last_ : 0;
  started_ = true;
  last_ = nowMs;
  statusMs_ += dt;
  const uint32_t error = errorMs_;
  errorMs_ = error > dt ? error - dt : 0;

  Color16 c = {0, 0, 0};
  uint32_t percent = statusBrightness_;
  if (error) {
    // Two blinks in a second.
    if (error > 750 || (error <= 500 && error > 250)) c = widen({255, 0, 0});
  } else if (status_ == Status::Saving) {
    if (statusMs_ % 800 < 400) c = widen({255, 130, 0});
  } else if (status_ == Status::Deriving || status_ == Status::Entropy) {
    c = scale(widen({150, 0, 255}), kFull / 8 + mul(wave(statusMs_, 1600), kFull * 7 / 8));
  } else if (lamp_) {
    c = widen(lampColor_);
    percent = lampBrightness_;
  } else if (lights_.mode >= 0) {
    const LightMode& m = kModes[lights_.mode];
    const bool isShow = m.render == show;
    lightTicks_ += uint64_t{dt} * (isShow ? 256 : kSpeed256[lights_.speed]);
    c = m.render({lightTicks_ >> 8, lights_.customColor && m.usesColor ? lights_.color : m.color,
                  morse_});
    percent = lights_.brightness;
  } else if (base_ == Base::Locked) {
    c = widen({0, 0, 160});
  } else if (base_ == Base::Unlocked) {
    c = widen({0, 160, 0});
  }

  // Gamma (about 2.2, as a mix of x^2 and x^3), then brightness and limits.
  uint32_t ch[3] = {c.r, c.g, c.b};
  uint32_t sum = 0;
  for (uint32_t& v : ch) {
    const uint32_t v2 = mul(v, v);
    v = mix(v2, mul(v2, v), kFull / 5) * percent / 100 * kLedMaxChannel;  // 16.16
    sum += v;
  }
  const uint32_t limit = kLedMaxSum << 16;
  if (sum > limit) {
    for (uint32_t& v : ch) v = static_cast<uint32_t>(uint64_t{v} * limit / sum);
  }
  return {static_cast<uint8_t>((ch[0] + 32768) >> 16), static_cast<uint8_t>((ch[1] + 32768) >> 16),
          static_cast<uint8_t>((ch[2] + 32768) >> 16)};
}

}  // namespace zv
