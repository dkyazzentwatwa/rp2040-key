// The USB library keeps the last few hundred bytes it sent and received, which
// can include a passphrase or a revealed password. This clears them.
#pragma once

namespace zv {

// Zeroes every USB buffer whose contents have been sent or read. Call it often.
void usbScrub();
// Throws away output that the host has not collected.
void usbDropOutput();

}  // namespace zv
