#include "storage.h"

#include <string.h>

namespace zv {
namespace {

bool isErased(const uint8_t* p, size_t n) {
  for (size_t i = 0; i < n; i++) {
    if (p[i] != 0xFF) return false;
  }
  return true;
}

}  // namespace

StoreState VaultStore::scan() {
  bool found = false, ours = false, blank = true;
  for (size_t i = 0; i < kSlotCount; i++) {
    Header h = {};
    size_t n = 0;
    const BlobStatus s = inspectBlob(slot(i), kSlotSize, &h, &n);
    if (s == BlobStatus::Ok && (!found || h.seq > header_.seq)) {
      found = true;
      active_ = i;
      size_ = n;
      header_ = h;
    }
    ours = ours || s != BlobStatus::NotABlob;
    blank = blank && isErased(slot(i), kSlotSize);
  }
  if (!found) {
    active_ = 0;
    size_ = 0;
    header_ = {};
  }
  state_ = found ? StoreState::Ready
           : blank ? StoreState::Blank
           : ours  ? StoreState::Damaged
                   : StoreState::Foreign;
  return state_;
}

bool VaultStore::eraseSlot(size_t i) {
  // First sector first: that removes the header and salt before anything else.
  for (size_t off = 0; off < kSlotSize; off += kFlashSector) {
    if (isErased(slot(i) + off, kFlashSector)) continue;
    if (!flash_.eraseSector(i * kSlotSize + off)) return false;
  }
  return isErased(slot(i), kSlotSize);
}

bool VaultStore::writeSlot(size_t i, const uint8_t* blob, size_t n) {
  if (n < kFlashPage || n > kSlotSize || !eraseSlot(i)) return false;
  const size_t base = i * kSlotSize;
  for (size_t off = kFlashPage; off < n; off += kFlashPage) {
    if (n - off >= kFlashPage) {
      if (!flash_.programPage(base + off, blob + off)) return false;
    } else {
      uint8_t page[kFlashPage];
      memset(page, 0xFF, sizeof page);
      memcpy(page, blob + off, n - off);
      if (!flash_.programPage(base + off, page)) return false;
    }
  }
  if (!flash_.programPage(base, blob)) return false;
  return memcmp(slot(i), blob, n) == 0;
}

bool VaultStore::commit(const uint8_t* blob, size_t n) {
  Header h = {};
  size_t total = 0;
  if (inspectBlob(blob, n, &h, &total) != BlobStatus::Ok || total != n) return false;
  const size_t target = state_ == StoreState::Ready ? 1 - active_ : 0;
  if (!writeSlot(target, blob, n)) return false;
  if (inspectBlob(slot(target), kSlotSize, &h, &total) != BlobStatus::Ok) return false;
  active_ = target;
  size_ = total;
  header_ = h;
  state_ = StoreState::Ready;
  return true;
}

bool VaultStore::scrubOther(const uint8_t* blob, size_t n) {
  return state_ == StoreState::Ready && writeSlot(1 - active_, blob, n);
}

bool VaultStore::eraseAll() {
  const size_t first = state_ == StoreState::Ready ? 1 - active_ : 1;
  const bool a = eraseSlot(first);
  const bool b = eraseSlot(1 - first);
  scan();
  return a && b;
}

}  // namespace zv
