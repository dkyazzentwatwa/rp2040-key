#include "noise.h"

#include <hardware/adc.h>
#include <hardware/structs/rosc.h>
#include <pico/time.h>

namespace zv {
namespace {

constexpr unsigned kFirstAdcPin = 26;
constexpr unsigned kAdcInputs = 5;  // GP26 to GP29, left floating, and the temperature sensor

}  // namespace

void noiseBegin() {
  adc_init();
  adc_set_temp_sensor_enabled(true);
  for (unsigned i = 0; i < kAdcInputs - 1; i++) adc_gpio_init(kFirstAdcPin + i);
}

// Neither source is trusted on its own. The caller hashes this into a pool.
void noiseRead(uint8_t* out, size_t n) {
  for (size_t i = 0; i < n; i++) {
    uint32_t bits = 0;
    for (int b = 0; b < 8; b++) {
      bits = bits << 1 | (rosc_hw->randombit & 1u);
      busy_wait_us_32(1);  // neighbouring samples of the oscillator are related
    }
    adc_select_input(static_cast<uint>(i % kAdcInputs));
    out[i] = static_cast<uint8_t>(bits ^ adc_read());
  }
}

}  // namespace zv
