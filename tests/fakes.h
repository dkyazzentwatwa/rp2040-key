// Simulated hardware for the native tests.
#pragma once
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "../firmware/zerovault/src/common/platform.h"
#include "../firmware/zerovault/src/storage/session.h"

struct PowerLoss {};

// NOR flash: erase sets bits, programming can only clear them. Can lose power
// at any operation, with that operation left half done.
class FakeFlash : public zv::Flash {
 public:
  enum class Cut { Before, Partial };
  std::vector<uint8_t> mem = std::vector<uint8_t>(zv::kRegionSize, 0xFF);
  long ops = 0;        // erase and program operations so far
  long cutAt = -1;     // lose power at this operation
  Cut cut = Cut::Before;
  bool failWrites = false;  // operations report success but do nothing useful
  std::mt19937 rnd{1234};

  size_t size() const override { return mem.size(); }
  const uint8_t* data() const override { return mem.data(); }

  bool eraseSector(size_t off) override {
    check(off, zv::kFlashSector);
    if (ops++ == cutAt) {
      if (cut == Cut::Partial) {
        // Bits drift towards 1 at random when an erase is interrupted.
        for (size_t i = 0; i < zv::kFlashSector; i++) mem[off + i] |= static_cast<uint8_t>(rnd());
      }
      throw PowerLoss{};
    }
    if (!failWrites) std::memset(&mem[off], 0xFF, zv::kFlashSector);
    return true;
  }

  bool programPage(size_t off, const uint8_t* page) override {
    check(off, zv::kFlashPage);
    size_t n = zv::kFlashPage;
    const bool lose = ops++ == cutAt;
    if (lose) n = cut == Cut::Partial ? rnd() % zv::kFlashPage : 0;
    for (size_t i = 0; i < n && !failWrites; i++) mem[off + i] &= page[i];
    if (lose) throw PowerLoss{};
    return true;
  }

 private:
  void check(size_t off, size_t unit) const {
    if (off % unit || off + unit > mem.size()) {
      std::fprintf(stderr, "flash access out of range: %zu\n", off);
      std::abort();
    }
  }
};

class FakePlatform : public zv::Platform {
 public:
  uint32_t ms = 1000;
  uint32_t us = 0;
  int busyDepth = 0;
  int busyCount = 0;
  std::mt19937 rnd{42};

  uint32_t millis() override { return ms; }
  // Jumps a second per call, so calibration always picks the fewest passes.
  uint32_t micros() override { return us += 1000000; }
  void hardwareNoise(uint8_t* out, size_t n) override {
    for (size_t i = 0; i < n; i++) out[i] = static_cast<uint8_t>(rnd());
  }
  void busyBegin(zv::Busy) override { busyDepth++, busyCount++; }
  void busyEnd() override { busyDepth--; }
  uint32_t freeRam() override { return 50000; }
};

// A device whose RAM can be thrown away while its flash survives.
struct Device {
  FakeFlash& flash;
  FakePlatform hw;
  zv::VaultStore store{flash};
  zv::Rng rng{hw};
  zv::Session session{store, rng, hw};
  explicit Device(FakeFlash& f) : flash(f) { store.scan(); }

  zv::OpenResult unlock(const std::string& pass) {
    bool saved = false;
    const auto r = session.unlock(pass.data(), pass.size(), &saved);
    return r;
  }
  bool create(const std::string& pass) { return session.create(pass.data(), pass.size()); }
};

inline zv::Entry makeEntry(const std::string& label, const std::string& user,
                           const std::string& password, const std::string& tag = "",
                           const std::string& note = "") {
  zv::Entry e = {};
  using zv::Field;
  const auto set = [&e](Field f, const std::string& s) {
    if (zv::setField(e, f, s.data(), s.size()) != zv::FieldError::None) std::abort();
  };
  set(Field::Label, label);
  set(Field::User, user);
  set(Field::Password, password);
  set(Field::Tag, tag);
  set(Field::Note, note);
  return e;
}
