#include "usb_scrub.h"

#include <Arduino.h>
#include <string.h>
#include <tusb.h>

#include <device/usbd_pvt.h>

// The buffers are private to the USB library, so note where they are as it sets
// them up. The linker sends these two calls here; see --wrap in the Makefile.
namespace {

constexpr size_t kMaxBuffers = 8;

struct Fifo {
  tu_fifo_t* fifo;
  void* buffer;
  size_t size;
};
Fifo gFifos[kMaxBuffers];
size_t gFifoCount = 0;
struct Packet {
  uint8_t* buffer;
  uint8_t port, endpoint;
};
Packet gPackets[kMaxBuffers];
size_t gPacketCount = 0;

}  // namespace

extern "C" {
bool __real_tu_fifo_config(tu_fifo_t* f, void* buffer, uint16_t depth, uint16_t itemSize, bool overwritable);
bool __wrap_tu_fifo_config(tu_fifo_t* f, void* buffer, uint16_t depth, uint16_t itemSize, bool overwritable) {
  size_t i = 0;
  while (i < gFifoCount && gFifos[i].fifo != f) i++;
  if (i < kMaxBuffers) {
    gFifos[i] = {f, buffer, static_cast<size_t>(depth) * itemSize};
    if (i == gFifoCount) gFifoCount++;
  }
  return __real_tu_fifo_config(f, buffer, depth, itemSize, overwritable);
}

bool __real_usbd_edpt_xfer(uint8_t port, uint8_t endpoint, uint8_t* buffer, uint16_t bytes);
bool __wrap_usbd_edpt_xfer(uint8_t port, uint8_t endpoint, uint8_t* buffer, uint16_t bytes) {
  if (tu_edpt_number(endpoint) != 0 && buffer) {  // endpoint 0 only carries control requests
    size_t i = 0;
    while (i < gPacketCount && gPackets[i].buffer != buffer) i++;
    if (i == gPacketCount && i < kMaxBuffers) gPackets[gPacketCount++] = {buffer, port, endpoint};
  }
  return __real_usbd_edpt_xfer(port, endpoint, buffer, bytes);
}
}

namespace zv {

void usbScrub() {
  // USB work happens in interrupts, so nothing can change underneath.
  noInterrupts();
  for (size_t i = 0; i < gFifoCount; i++) {
    if (tu_fifo_empty(gFifos[i].fifo)) memset(gFifos[i].buffer, 0, gFifos[i].size);
  }
  // A received packet stays in its buffer until the library handles the event.
  // One being sent may not have reached the USB hardware yet: the library holds
  // some back to avoid RP2040 erratum E15. So leave both alone until then.
  if (!tud_task_event_ready()) {
    for (size_t i = 0; i < gPacketCount; i++) {
      const Packet& p = gPackets[i];
      const bool sending = tu_edpt_dir(p.endpoint) == TUSB_DIR_IN && usbd_edpt_busy(p.port, p.endpoint);
      if (!sending) memset(p.buffer, 0, CFG_TUD_CDC_EP_BUFSIZE);
    }
  }
  interrupts();
}

void usbDropOutput() {
  noInterrupts();
  tud_cdc_write_clear();
  for (size_t i = 0; i < gPacketCount; i++) {
    const Packet& p = gPackets[i];
    if (tu_edpt_dir(p.endpoint) == TUSB_DIR_IN) memset(p.buffer, 0, CFG_TUD_CDC_EP_BUFSIZE);
  }
  interrupts();
  usbScrub();
}

}  // namespace zv
