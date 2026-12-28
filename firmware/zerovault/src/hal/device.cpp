#include "device.h"

#include <Arduino.h>
#include <pico/bootrom.h>
#include <pico/time.h>
#include <string.h>
#include <tusb.h>

#include "../commands/app.h"
#include "../led/led.h"
#include "../storage/prefs.h"
#include "../storage/session.h"
#include "flash_region.h"
#include "noise.h"
#include "usb_scrub.h"
#include "ws2812.h"

namespace zv {
namespace {

constexpr int32_t kLedPeriodMs = 10;
constexpr uint32_t kConnectSettleMs = 150;  // some apps toggle DTR while opening
constexpr uint32_t kStalledMs = 1000;
constexpr uint8_t kTagBoardId = 4;

LedEngine gLed;
bool gLedGrb = false;
volatile bool gLinkDropped = false;

void ledTick() {
  const Rgb c = gLed.render(millis());
  if (gLedGrb) ws2812Send(c.g, c.r, c.b);
  else ws2812Send(c.r, c.g, c.b);
}

// Runs only while the main loop is blocked, so the two never touch the LED
// engine at the same time.
bool busyTick(repeating_timer_t*) {
  ledTick();
  if (!Serial.dtr()) gLinkDropped = true;
  return true;
}

class BoardPlatform : public Platform {
 public:
  uint32_t millis() override { return ::millis(); }
  uint32_t micros() override { return ::micros(); }
  void hardwareNoise(uint8_t* out, size_t n) override { noiseRead(out, n); }
  void busyBegin(Busy why) override {
    gLed.setStatus(why == Busy::Saving ? LedEngine::Status::Saving : LedEngine::Status::Deriving);
    ledTick();
    running_ = add_repeating_timer_ms(-kLedPeriodMs, busyTick, nullptr, &timer_);
  }
  void busyEnd() override {
    if (running_) cancel_repeating_timer(&timer_);
    running_ = false;
    gLed.setStatus(LedEngine::Status::None);
  }
  uint32_t freeRam() override { return static_cast<uint32_t>(rp2040.getFreeHeap()); }

 private:
  repeating_timer_t timer_ = {};
  bool running_ = false;
};

class SerialOutput : public Output {
 public:
  size_t room() override {
    const int n = Serial.availableForWrite();
    return n > 0 ? static_cast<size_t>(n) : 0;
  }
  void write(const uint8_t* data, size_t n) override { Serial.write(data, n); }
};

FlashRegion gFlash;
BoardPlatform gPlatform;
SerialOutput gOutput;
VaultStore gStore(gFlash);
PrefsStore gPrefs(gFlash);
Rng gRng(gPlatform);
Session gSession(gStore, gRng, gPlatform);
App gApp(gStore, gPrefs, gSession, gRng, gLed, gPlatform);

bool gConnected = false;
void* gRomBootloader = nullptr;  // looked up early, while calls are still possible
uint32_t gUpSince = 0;

void serviceLink() {
  // False when DTR drops, and also on a USB reset, suspend or unplug.
  const bool ready = static_cast<bool>(Serial);
  const bool up = ready && !gLinkDropped;
  if (gConnected && !up) {
    gConnected = false;
    gApp.disconnected();
  }
  gLinkDropped = false;
  if (!ready) {
    gUpSince = millis();
  } else if (!gConnected && millis() - gUpSince >= kConnectSettleMs) {
    while (Serial.available()) Serial.read();  // typed before we were ready
    gConnected = true;
    gApp.connected();
  }
}

// Once locked, output the host isn't collecting must not linger: it may end
// with a revealed password.
void serviceUsbBuffers() {
  static int lastRoom = 0;
  static uint32_t movedAt = 0;
  const int room = Serial.availableForWrite();
  if (gSession.unlocked() || room != lastRoom || room >= CFG_TUD_CDC_TX_BUFSIZE) {
    lastRoom = room;
    movedAt = millis();
  } else if (millis() - movedAt >= kStalledMs) {
    movedAt = millis();
    usbDropOutput();
  }
  usbScrub();
}

// Reached when a computer asks for the bootloader over USB. The bootloader lets
// that computer read RAM, and RAM survives the restart. So clear all of it, not
// only the parts known to hold secrets, then go straight to the ROM. From the
// first store on this uses registers only, because the stack is wiped too.
[[noreturn]] void wipeRamAndEnterBootloader(uint32_t ledPins, uint32_t disabledInterfaces) {
  noInterrupts();
  register uint32_t pins asm("r0") = ledPins;
  register uint32_t disabled asm("r1") = disabledInterfaces;
  register uint32_t at asm("r2") = SRAM_BASE;
  register uint32_t end asm("r3") = SRAM_END;
  register uint32_t zero asm("r4") = 0;
  register void* rom asm("r5") = gRomBootloader;
  asm volatile(
      "1: stmia %[at]!, {%[zero]}\n"
      "   cmp %[at], %[end]\n"
      "   bne 1b\n"
      "   mov sp, %[end]\n"
      "   bx %[rom]\n"
      : [at] "+l"(at)
      : [end] "l"(end), [zero] "l"(zero), [rom] "l"(rom), "l"(pins), "l"(disabled)
      : "cc", "memory");
  __builtin_unreachable();
}

}  // namespace

void deviceSetup() {
  gRomBootloader = rom_func_lookup(ROM_FUNC_RESET_USB_BOOT);
  ws2812Begin(PIN_NEOPIXEL);
  noiseBegin();
  const char* id = rp2040.getChipID();
  gRng.mix(kTagBoardId, id, strlen(id));  // makes boards differ; not entropy
  gRng.gather();
  Serial.begin(115200);
  if (gFlash.valid()) gApp.begin();
}

void deviceLoop() {
  if (!gFlash.valid()) {
    // Built with the wrong flash option. Do nothing rather than risk writing
    // somewhere unexpected.
    Serial.println("Wrong build: choose the 128KB FS flash option.");
    delay(2000);
    return;
  }
  serviceLink();
  while (gConnected && gApp.readyForInput() && Serial.available() > 0) {
    const int b = Serial.read();
    if (b < 0) break;
    gApp.feed(static_cast<uint8_t>(b));
    gApp.step(gOutput);
  }
  gApp.step(gOutput);
  serviceUsbBuffers();
  gLedGrb = gApp.ledGrb();

  static uint32_t lastTick = 0;
  if (millis() - lastTick >= static_cast<uint32_t>(kLedPeriodMs)) {
    lastTick = millis();
    ledTick();
  }
}

}  // namespace zv

// The linker sends every call to these two functions here instead; see --wrap in
// the Makefile. There are two routes: opening the port at 1200 baud, and
// picotool's reset request.
extern "C" {
[[noreturn]] void __wrap_rom_reset_usb_boot(uint32_t pins, uint32_t disabled) {
  zv::wipeRamAndEnterBootloader(pins, disabled);
}
[[noreturn]] void __wrap_rom_reset_usb_boot_extra(int pin, uint32_t disabled, bool) {
  zv::wipeRamAndEnterBootloader(pin < 0 ? 0 : 1u << pin, disabled);
}
}
