// Interfaces between the portable logic and the hardware.
// The firmware implements them in src/hal, the tests in tests/fakes.h.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace zv {

constexpr size_t kFlashSector = 4096;
constexpr size_t kFlashPage = 256;

// A region of NOR flash that belongs to ZeroVault. Offsets are relative to the
// start of the region, so nothing above this layer can address the firmware.
class Flash {
 public:
  virtual ~Flash() = default;
  virtual size_t size() const = 0;
  // Memory-mapped contents.
  virtual const uint8_t* data() const = 0;
  virtual bool eraseSector(size_t offset) = 0;
  // `offset` is page aligned and `page` holds kFlashPage bytes in RAM.
  virtual bool programPage(size_t offset, const uint8_t* page) = 0;
};

// Where terminal output goes. write() must not block: it is never handed more
// than room() bytes.
class Output {
 public:
  virtual ~Output() = default;
  virtual size_t room() = 0;
  virtual void write(const uint8_t* data, size_t n) = 0;
};

// Why the main loop is about to block. Shown on the LED.
enum class Busy : uint8_t { Deriving, Saving };

class Platform {
 public:
  virtual ~Platform() = default;
  virtual uint32_t millis() = 0;
  virtual uint32_t micros() = 0;
  // Raw, unconditioned noise. Never used directly, only mixed into the pool.
  virtual void hardwareNoise(uint8_t* out, size_t n) = 0;
  // Bracket for work that blocks the main loop (key derivation, flash). The
  // hardware keeps the LED animated from a timer in between.
  virtual void busyBegin(Busy why) = 0;
  virtual void busyEnd() = 0;
  virtual uint32_t freeRam() = 0;
};

}  // namespace zv
