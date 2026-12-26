// ZeroVault: a DIY password manager for the Waveshare RP2040-Zero.
// Everything happens in src/. Build with `make firmware`; see README.md.
#include "src/hal/device.h"

void setup() { zv::deviceSetup(); }

void loop() { zv::deviceLoop(); }
