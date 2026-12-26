#include "flash_region.h"

#include <Arduino.h>
#include <hardware/flash.h>

#include "../storage/storage.h"

// Set by the linker from the board's flash menu option. The firmware image is
// limited to the space below _FS_start, so the two can't overlap.
extern "C" {
extern uint8_t _FS_start;
extern uint8_t _FS_end;
}

namespace zv {
namespace {

static_assert(kFlashSector == FLASH_SECTOR_SIZE && kFlashPage == FLASH_PAGE_SIZE);

uint32_t regionOffset() {  // from the start of flash
  return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&_FS_start) - XIP_BASE);
}

// While flash is being changed nothing may run from it: not an interrupt, not
// the other core. One sector or page at a time keeps the gaps short, so USB
// and the LED carry on in between.
class FlashLock {
 public:
  FlashLock() {
    noInterrupts();
    rp2040.idleOtherCore();
  }
  ~FlashLock() {
    rp2040.resumeOtherCore();
    interrupts();
  }
  FlashLock(const FlashLock&) = delete;
  FlashLock& operator=(const FlashLock&) = delete;
};

}  // namespace

bool FlashRegion::valid() const { return size() == kRegionSize && regionOffset() % kFlashSector == 0; }

size_t FlashRegion::size() const { return static_cast<size_t>(&_FS_end - &_FS_start); }

const uint8_t* FlashRegion::data() const { return &_FS_start; }

bool FlashRegion::eraseSector(size_t offset) {
  if (!valid() || offset % kFlashSector != 0 || offset >= kRegionSize) return false;
  const FlashLock lock;
  flash_range_erase(regionOffset() + offset, kFlashSector);
  return true;
}

bool FlashRegion::programPage(size_t offset, const uint8_t* page) {
  if (!valid() || offset % kFlashPage != 0 || offset >= kRegionSize) return false;
  const FlashLock lock;
  flash_range_program(regionOffset() + offset, page, kFlashPage);
  return true;
}

}  // namespace zv
