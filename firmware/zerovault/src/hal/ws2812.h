// One WS2812 LED, driven by a PIO state machine.
#pragma once
#include <stdint.h>

namespace zv {

void ws2812Begin(unsigned pin);
// Sends three bytes in wire order. Never blocks; safe from an interrupt.
void ws2812Send(uint8_t first, uint8_t second, uint8_t third);

}  // namespace zv
