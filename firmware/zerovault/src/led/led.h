// The single RGB LED: status colours, lamp and light modes.
//
// Light modes are pure functions of elapsed time. To add one, write a function
// in led.cpp and add one line to kModes.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace zv {

struct Rgb {
  uint8_t r, g, b;
  bool operator==(const Rgb&) const = default;
};

// Hard output limits, applied last to everything. Full white on this LED runs
// warm and is unpleasant to look at.
constexpr uint32_t kLedMaxChannel = 96;
constexpr uint32_t kLedMaxSum = 192;

constexpr uint8_t kStatusBrightnessDefault = 25;  // percent
constexpr uint8_t kLightBrightnessDefault = 40;
constexpr uint8_t kLightSpeedDefault = 5;
constexpr size_t kMorseMax = 32;

// 16-bit perceptual colour, before gamma.
struct Color16 {
  uint32_t r, g, b;
};

struct ModeInput {
  uint64_t t;         // milliseconds since the mode started, scaled by speed
  Rgb color;          // the chosen or default colour
  const char* morse;  // text for the morse mode
};

struct LightMode {
  const char* name;
  const char* about;
  Rgb color;       // default colour
  bool usesColor;  // whether the user may choose another
  Color16 (*render)(const ModeInput& in);
};

extern const LightMode kModes[];
extern const size_t kModeCount;
constexpr uint32_t kShowStepMs = 5000;

int findMode(const char* name);  // -1 if unknown

bool parseColor(const char* s, Rgb* out);  // a name, RRGGBB or #RRGGBB
extern const char kColorNames[];           // for help text

// True if the text can be sent: letters, digits, spaces and . , ? / -
bool isMorseText(const char* s);

struct Lights {
  int mode = -1;  // index into kModes, or -1
  bool customColor = false;
  Rgb color = {};
  uint8_t speed = kLightSpeedDefault;            // 1..10
  uint8_t brightness = kLightBrightnessDefault;  // 1..100
  bool operator==(const Lights&) const = default;
};

class LedEngine {
 public:
  enum class Base : uint8_t { Off, Locked, Unlocked };
  enum class Status : uint8_t { None, Entropy, Deriving, Saving };

  void setBase(Base b) { base_ = b; }
  void setStatus(Status s);
  void flashError();
  void setStatusBrightness(uint8_t percent) { statusBrightness_ = percent; }

  void startLights(const Lights& l, const char* morse = nullptr);
  void adjustLights(uint8_t speed, uint8_t brightness);
  void stopLights() { lights_.mode = -1; }
  const Lights& lights() const { return lights_; }

  void lampOn(Rgb color, uint8_t brightness);
  void lampOff() { lamp_ = false; }
  bool lampIsOn() const { return lamp_; }

  // For the `show` mode: which preset is playing, or -1.
  int showIndex() const;

  // Advances time and returns the value for the LED, limits applied.
  Rgb render(uint32_t nowMs);

 private:
  Base base_ = Base::Off;
  Status status_ = Status::None;
  uint8_t statusBrightness_ = kStatusBrightnessDefault;
  Lights lights_;
  char morse_[kMorseMax + 1] = "HELLO";
  bool lamp_ = false;
  Rgb lampColor_ = {};
  uint8_t lampBrightness_ = 0;

  // Time is accumulated from differences, so the 49-day rollover of the
  // millisecond counter causes no jump.
  bool started_ = false;
  uint32_t last_ = 0;
  uint64_t lightTicks_ = 0;  // milliseconds * 256, scaled by speed
  uint32_t statusMs_ = 0;
  uint32_t errorMs_ = 0;  // time left in the error flash
};

}  // namespace zv
