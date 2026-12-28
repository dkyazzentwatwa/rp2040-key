// Device preferences that must work while locked. They are not encrypted, so
// nothing about the vault belongs here.
#pragma once
#include <stdint.h>

#include "../common/platform.h"
#include "../led/led.h"

namespace zv {

struct Prefs {
  bool color = false;   // terminal colours; not every app understands the codes
  bool ledGrb = false;  // LED byte order: GRB, or RGB
  uint8_t ledBrightness = kStatusBrightnessDefault;
  Lights lights;        // what `lights save` stored
  bool lightsAtBoot = false;
};

// Two sectors written in turn, so a power cut costs at most the last change.
class PrefsStore {
 public:
  explicit PrefsStore(Flash& flash) : flash_(flash) {}
  // Returns defaults if nothing valid is stored.
  Prefs load();
  bool save(const Prefs& p);
  // Erases everything in the region after the vault slots.
  bool eraseAll();

 private:
  const uint8_t* sector(size_t i) const;
  Flash& flash_;
  uint32_t seq_ = 0;
  size_t active_ = 0;
};

}  // namespace zv
