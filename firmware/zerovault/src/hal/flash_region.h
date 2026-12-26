// The core's filesystem region, used as raw storage.
#pragma once
#include "../common/platform.h"

namespace zv {

class FlashRegion : public Flash {
 public:
  // False if the firmware was built without the 128 KiB filesystem option.
  bool valid() const;
  size_t size() const override;
  const uint8_t* data() const override;
  bool eraseSector(size_t offset) override;
  bool programPage(size_t offset, const uint8_t* page) override;
};

}  // namespace zv
