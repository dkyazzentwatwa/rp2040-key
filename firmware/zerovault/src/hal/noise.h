// Raw noise from the ring oscillator and the ADC.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace zv {

void noiseBegin();
void noiseRead(uint8_t* out, size_t n);

}  // namespace zv
