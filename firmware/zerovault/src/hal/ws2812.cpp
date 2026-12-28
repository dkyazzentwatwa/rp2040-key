#include "ws2812.h"

#include <hardware/clocks.h>
#include <hardware/pio.h>

namespace zv {
namespace {

// The program from Raspberry Pi's pico-examples (ws2812.pio, BSD-3-Clause),
// assembled. Copyright (c) 2020 Raspberry Pi (Trading) Ltd. License text:
// ../third_party/pico-examples/LICENSE.txt
// Each bit takes 10 cycles: 2 high, 5 data, 3 low.
constexpr uint16_t kProgram[] = {
    0x6221,  // out x, 1        side 0 [2]
    0x1123,  // jmp !x, 3       side 1 [1]
    0x1400,  // jmp 0           side 1 [4]
    0xa442,  // nop             side 0 [4]
};
constexpr pio_program kPio = {
    .instructions = kProgram, .length = 4, .origin = -1, .pio_version = 0};
constexpr float kBitRate = 800000.0f;
constexpr float kCyclesPerBit = 10.0f;

PIO gPio = nullptr;
uint gSm = 0;

}  // namespace

void ws2812Begin(unsigned pin) {
  uint offset = 0;
  if (!pio_claim_free_sm_and_add_program(&kPio, &gPio, &gSm, &offset)) {
    gPio = nullptr;
    return;
  }
  pio_gpio_init(gPio, pin);
  pio_sm_set_consecutive_pindirs(gPio, gSm, pin, 1, true);
  pio_sm_config c = pio_get_default_sm_config();
  sm_config_set_wrap(&c, offset, offset + 3);
  sm_config_set_sideset(&c, 1, false, false);
  sm_config_set_sideset_pins(&c, pin);
  sm_config_set_out_shift(&c, false, true, 24);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, static_cast<float>(clock_get_hz(clk_sys)) / (kBitRate * kCyclesPerBit));
  pio_sm_init(gPio, gSm, offset, &c);
  pio_sm_set_enabled(gPio, gSm, true);
}

void ws2812Send(uint8_t first, uint8_t second, uint8_t third) {
  if (!gPio || pio_sm_is_tx_fifo_full(gPio, gSm)) return;
  pio_sm_put(gPio, gSm,
             static_cast<uint32_t>(first) << 24 | static_cast<uint32_t>(second) << 16 |
                 static_cast<uint32_t>(third) << 8);
}

}  // namespace zv
