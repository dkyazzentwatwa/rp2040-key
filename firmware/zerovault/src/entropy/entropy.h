// Entropy pool and random generator.
//
// The RP2040 has no certified random number generator. This hashes together
// everything unpredictable we can observe: ring-oscillator and ADC noise, what
// the user types and when it arrives, and a seed saved inside the encrypted
// vault.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "../common/platform.h"

namespace zv {

class Rng {
 public:
  explicit Rng(Platform& hw) : hw_(hw) {}

  // Mixes data into the pool. The tag separates kinds of input.
  void mix(uint8_t tag, const void* data, size_t n);
  // Mixes in a fresh batch of hardware noise.
  void stir();
  // Mixes in 4 KiB of it, far more than needed even if most of it is
  // predictable. For power-on and before making a key.
  void gather();

  // Adds a typed byte and its arrival time. Hashing takes about 2 ms on the
  // device, so samples are collected and mixed in batches; otherwise pasting a
  // backup would take over a minute.
  void typed(uint8_t byte, uint32_t micros);
  // Mixes and clears collected samples. Call it when a line ends, and on lock.
  void flushTyped();

  // ChaCha20 output with fast key erasure: earlier output can't be recovered
  // from the state left behind.
  void bytes(void* out, size_t n);
  // Uniform in [0, n) by rejection sampling. n must be 1..65536.
  uint32_t uniform(uint32_t n);

  void wipeState();

 private:
  Platform& hw_;
  uint8_t pool_[32] = {};
  static constexpr size_t kSampleSize = 5;
  uint8_t samples_[24 * kSampleSize] = {};  // with the 5-byte prefix, one hash block
  size_t samplesUsed_ = 0;
};

struct PasswordOptions {
  size_t length = 16;
  bool symbols = true;
  bool ambiguous = false;  // allow 0 O 1 l I and |
};
constexpr size_t kGenMin = 8;
constexpr size_t kGenMax = 64;
constexpr size_t kPhraseMin = 4;
constexpr size_t kPhraseMax = 10;
constexpr size_t kPhraseBufSize = kPhraseMax * 10 + 1;

// Characters a password may be drawn from. Returns the count; out holds 96.
size_t passwordAlphabet(const PasswordOptions& o, char* out);

// Writes a NUL-terminated password; `out` holds kGenMax + 1 bytes.
void generatePassword(Rng& rng, const PasswordOptions& o, char* out);
// Writes words separated by single spaces; `out` holds kPhraseBufSize bytes.
size_t generatePhrase(Rng& rng, size_t words, char* out);

}  // namespace zv
