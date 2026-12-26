#include "crypto.h"

#include "../third_party/monocypher/monocypher.h"

namespace zv {

bool kdfParamsOk(const KdfParams& p) {
  return p.blocks >= kKdfMinBlocks && p.blocks <= kKdfMaxBlocks &&
         p.passes >= kKdfMinPasses && p.passes <= kKdfMaxPasses;
}

bool deriveKey(uint8_t key[kKeySize], const char* pass, size_t passLen,
               const uint8_t salt[kSaltSize], const KdfParams& p, void* work) {
  if (!kdfParamsOk(p)) {
    wipe(key, kKeySize);
    return false;
  }
  crypto_argon2_config config = {};
  config.algorithm = CRYPTO_ARGON2_ID;
  config.nb_blocks = p.blocks;
  config.nb_passes = p.passes;
  config.nb_lanes = 1;
  crypto_argon2_inputs inputs = {};
  inputs.pass = reinterpret_cast<const uint8_t*>(pass);
  inputs.pass_size = static_cast<uint32_t>(passLen);
  inputs.salt = salt;
  inputs.salt_size = kSaltSize;
  // Monocypher wipes the work area itself before returning.
  crypto_argon2(key, kKeySize, work, config, inputs, crypto_argon2_no_extras);
  return true;
}

uint32_t choosePasses(uint32_t trialPasses, uint32_t trialMicros) {
  if (trialMicros == 0) trialMicros = 1;
  const uint64_t passes =
      (uint64_t{kKdfTargetMs} * 1000 * trialPasses + trialMicros / 2) / trialMicros;
  if (passes < kKdfNewMinPasses) return kKdfNewMinPasses;
  if (passes > kKdfMaxPasses) return kKdfMaxPasses;
  return static_cast<uint32_t>(passes);
}

void wipe(void* p, size_t n) { crypto_wipe(p, n); }

}  // namespace zv
