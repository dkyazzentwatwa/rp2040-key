// Two-slot (A/B) vault storage on top of a flash region.
//
// A save goes to the slot that is not current: erase it, program every page
// except the first, then program the first page, which holds the header. Until
// that last step the slot has no header and is ignored, so losing power at any
// moment leaves the previous vault in charge.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "../common/platform.h"
#include "../crypto/blob.h"

namespace zv {

constexpr size_t kSlotSize = 48 * 1024;
constexpr size_t kSlotCount = 2;
constexpr size_t kPrefsOffset = kSlotCount * kSlotSize;
constexpr size_t kPrefsSectors = 2;
constexpr size_t kRegionSize = 128 * 1024;
static_assert(kBlobMax <= kSlotSize);
static_assert(kPrefsOffset + kPrefsSectors * kFlashSector <= kRegionSize);

enum class StoreState : uint8_t {
  Blank,    // both slots erased: a new device
  Ready,    // at least one complete slot
  Damaged,  // ZeroVault data, but no complete slot
  Foreign,  // something else, for example files left by other firmware
};

class VaultStore {
 public:
  explicit VaultStore(Flash& flash) : flash_(flash) {}

  // Reads both slots and picks the newest complete one.
  StoreState scan();
  StoreState state() const { return state_; }

  // The current slot. Only valid in state Ready.
  const uint8_t* blob() const { return slot(active_); }
  size_t blobSize() const { return size_; }
  const Header& header() const { return header_; }

  // Writes a sealed blob to the inactive slot and verifies it by reading it
  // back. On success it becomes current. On failure the old slot still is.
  bool commit(const uint8_t* blob, size_t n);

  // After a passphrase change or restore: overwrite the other slot with the
  // current contents so nothing under the old passphrase remains.
  bool scrubOther(const uint8_t* blob, size_t n);

  // Erases both slots, the older one first.
  bool eraseAll();

 private:
  const uint8_t* slot(size_t i) const { return flash_.data() + i * kSlotSize; }
  bool eraseSlot(size_t i);
  bool writeSlot(size_t i, const uint8_t* blob, size_t n);

  Flash& flash_;
  StoreState state_ = StoreState::Blank;
  size_t active_ = 0;
  size_t size_ = 0;
  Header header_ = {};
};

}  // namespace zv
