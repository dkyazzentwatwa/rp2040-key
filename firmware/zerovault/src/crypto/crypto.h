// Key derivation and wiping. Thin wrappers around Monocypher; no primitives
// are implemented here.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace zv {

constexpr size_t kKeySize = 32;
constexpr size_t kSaltSize = 16;

struct KdfParams {
  uint32_t blocks;  // memory, in KiB
  uint32_t passes;
};

// Limits enforced on every header we read, before any work is done. They keep
// a corrupt or hostile header from exhausting memory or hanging the device.
constexpr uint32_t kKdfMinBlocks = 8;
constexpr uint32_t kKdfMaxBlocks = 128;
constexpr uint32_t kKdfMinPasses = 1;
constexpr uint32_t kKdfMaxPasses = 400;
constexpr size_t kKdfWorkSize = size_t{kKdfMaxBlocks} * 1024;

// What this firmware uses when it creates a key.
constexpr uint32_t kKdfNewBlocks = 128;
constexpr uint32_t kKdfNewMinPasses = 8;
constexpr uint32_t kKdfTargetMs = 1500;
// Without a PIN there is nothing to slow down guessing of.
constexpr KdfParams kKdfNoPin = {kKdfMinBlocks, kKdfMinPasses};

bool kdfParamsOk(const KdfParams& p);

// Argon2id. `work` must be kKdfWorkSize bytes and 8-byte aligned.
// Returns false, with `key` zeroed, if the parameters are out of bounds.
bool deriveKey(uint8_t key[kKeySize], const char* pass, size_t passLen,
               const uint8_t salt[kSaltSize], const KdfParams& p, void* work);

// Passes needed to reach kKdfTargetMs, given a timed run of `trialPasses`.
uint32_t choosePasses(uint32_t trialPasses, uint32_t trialMicros);

void wipe(void* p, size_t n);

template <typename T>
void wipeObj(T& v) {
  wipe(&v, sizeof v);
}

}  // namespace zv
