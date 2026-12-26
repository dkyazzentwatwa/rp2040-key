#include "prefs.h"

#include <string.h>

#include "../common/bytes.h"
#include "../third_party/monocypher/monocypher.h"
#include "storage.h"

namespace zv {
namespace {

constexpr uint8_t kMagic[4] = {'Z', 'V', 'P', 'R'};
constexpr uint8_t kVersion = 1;
constexpr size_t kModeNameSize = 12;
constexpr size_t kBody = 40;
constexpr size_t kSum = 16;

void encode(uint8_t* p, const Prefs& v, uint32_t seq) {
  memset(p, 0, kBody);
  memcpy(p, kMagic, 4);
  p[4] = kVersion;
  putLe(p + 8, seq, 4);
  p[12] = v.color;
  p[13] = v.ledGrb;
  p[14] = v.ledBrightness;
  p[15] = v.lightsAtBoot;
  p[16] = v.lights.customColor;
  p[17] = v.lights.color.r;
  p[18] = v.lights.color.g;
  p[19] = v.lights.color.b;
  p[20] = v.lights.speed;
  p[21] = v.lights.brightness;
  // By name, so adding modes never changes what is stored.
  if (v.lights.mode >= 0) {
    strncpy(reinterpret_cast<char*>(p + 22), kModes[v.lights.mode].name, kModeNameSize - 1);
  }
  crypto_blake2b(p + kBody, kSum, p, kBody);
}

bool decode(const uint8_t* p, Prefs& v, uint32_t& seq) {
  uint8_t sum[kSum];
  crypto_blake2b(sum, kSum, p, kBody);
  if (memcmp(p, kMagic, 4) != 0 || p[4] != kVersion || memcmp(sum, p + kBody, kSum) != 0) {
    return false;
  }
  const auto percent = [](uint8_t x) { return x >= 1 && x <= 100; };
  if (!percent(p[14]) || !percent(p[21]) || p[20] < 1 || p[20] > 10) return false;
  seq = static_cast<uint32_t>(getLe(p + 8, 4));
  v.color = p[12];
  v.ledGrb = p[13];
  v.ledBrightness = p[14];
  v.lightsAtBoot = p[15];
  v.lights.customColor = p[16];
  v.lights.color = {p[17], p[18], p[19]};
  v.lights.speed = p[20];
  v.lights.brightness = p[21];
  char name[kModeNameSize] = {};
  memcpy(name, p + 22, kModeNameSize - 1);
  v.lights.mode = findMode(name);
  return true;
}

}  // namespace

const uint8_t* PrefsStore::sector(size_t i) const {
  return flash_.data() + kPrefsOffset + i * kFlashSector;
}

Prefs PrefsStore::load() {
  Prefs best;
  bool found = false;
  for (size_t i = 0; i < kPrefsSectors; i++) {
    Prefs p;
    uint32_t seq = 0;
    if (decode(sector(i), p, seq) && (!found || seq > seq_)) {
      best = p;
      seq_ = seq;
      active_ = i;
      found = true;
    }
  }
  return best;
}

bool PrefsStore::save(const Prefs& p) {
  uint8_t page[kFlashPage];
  memset(page, 0xFF, sizeof page);
  encode(page, p, seq_ + 1);
  const size_t target = 1 - active_;
  const size_t off = kPrefsOffset + target * kFlashSector;
  if (!flash_.eraseSector(off) || !flash_.programPage(off, page) ||
      memcmp(sector(target), page, sizeof page) != 0) {
    return false;
  }
  active_ = target;
  seq_++;
  return true;
}

bool PrefsStore::eraseAll() {
  bool ok = true;
  for (size_t off = kPrefsOffset; off < kRegionSize; off += kFlashSector) {
    ok = flash_.eraseSector(off) && ok;
  }
  seq_ = 0;
  active_ = 0;
  return ok;
}

}  // namespace zv
