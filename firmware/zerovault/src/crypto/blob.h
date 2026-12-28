// The encrypted container used for both flash slots and backups.
//
//   header      80 bytes, authenticated as additional data
//   ciphertext  a multiple of 1 KiB, XChaCha20
//   MAC         16 bytes, Poly1305
//   checksum    32 bytes, BLAKE2b over everything above
//
// The checksum has no key. It lets a locked device recognise a complete slot
// at boot; only the MAC says whether the contents can be trusted.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "crypto.h"

namespace zv {

constexpr size_t kHeaderSize = 80;
constexpr size_t kNonceSize = 24;
constexpr size_t kMacSize = 16;
constexpr size_t kChecksumSize = 32;
constexpr size_t kPadStep = 1024;
constexpr size_t kPlainMax = 25 * kPadStep;
constexpr size_t kBlobOverhead = kHeaderSize + kMacSize + kChecksumSize;
constexpr size_t kBlobMax = kBlobOverhead + kPlainMax;

struct Header {
  KdfParams kdf;
  uint8_t salt[kSaltSize];
  uint64_t seq;
  uint8_t nonce[kNonceSize];
  uint32_t cipherLen;
  bool noPin;  // sealed with an empty passphrase, so it opens without asking
};

enum class BlobStatus : uint8_t {
  Ok,
  NotABlob,     // no ZeroVault magic
  Unsupported,  // our magic, but a version or algorithm we don't know
  Malformed,    // header fields out of bounds, or truncated
  BadChecksum,  // incomplete or altered
};

// Validates the header, the length and the checksum without the key.
// `n` may be larger than the blob, as it is for a flash slot.
BlobStatus inspectBlob(const uint8_t* p, size_t n, Header* h, size_t* total);

// Encrypts in place. The caller has put `plainLen` bytes at buf + kHeaderSize;
// buf must hold kBlobOverhead + plainLen bytes. The nonce is built from
// h.seq and 16 random bytes, and written back into `h`. Returns the total size.
size_t sealBlob(uint8_t* buf, size_t plainLen, const uint8_t key[kKeySize],
                Header& h, const uint8_t random16[16]);

// Decrypts a blob that inspectBlob() accepted. `plain` may equal
// blob + kHeaderSize. Returns false, leaving `plain` zeroed, if the key is
// wrong or anything was altered.
bool openBlob(const uint8_t* blob, const Header& h, const uint8_t key[kKeySize],
              uint8_t* plain);

}  // namespace zv
