#include "blob.h"

#include <string.h>

#include "../common/bytes.h"
#include "../third_party/monocypher/monocypher.h"

namespace zv {
namespace {

constexpr uint8_t kMagic[4] = {'Z', 'V', 'L', 'T'};
constexpr uint8_t kVersion = 1;
constexpr uint8_t kAlgorithm = 1;  // Argon2id + XChaCha20-Poly1305
constexpr uint8_t kLanes = 1;
constexpr uint8_t kFlagNoPin = 1;

// Offsets in the header.
constexpr size_t kOffVersion = 4;
constexpr size_t kOffAlgorithm = 5;
constexpr size_t kOffLanes = 6;
constexpr size_t kOffFlags = 7;
constexpr size_t kOffBlocks = 8;
constexpr size_t kOffPasses = 12;
constexpr size_t kOffSalt = 16;
constexpr size_t kOffSeq = 32;
constexpr size_t kOffNonce = 40;
constexpr size_t kOffCipherLen = 64;
constexpr size_t kOffReserved = 68;
static_assert(kOffReserved + 12 == kHeaderSize);

void writeHeader(uint8_t* p, const Header& h) {
  memset(p, 0, kHeaderSize);
  memcpy(p, kMagic, sizeof kMagic);
  p[kOffVersion] = kVersion;
  p[kOffAlgorithm] = kAlgorithm;
  p[kOffLanes] = kLanes;
  p[kOffFlags] = h.noPin ? kFlagNoPin : 0;
  putLe(p + kOffBlocks, h.kdf.blocks, 4);
  putLe(p + kOffPasses, h.kdf.passes, 4);
  memcpy(p + kOffSalt, h.salt, kSaltSize);
  putLe(p + kOffSeq, h.seq, 8);
  memcpy(p + kOffNonce, h.nonce, kNonceSize);
  putLe(p + kOffCipherLen, h.cipherLen, 4);
}

BlobStatus readHeader(const uint8_t* p, size_t n, Header& h) {
  if (n < sizeof kMagic || memcmp(p, kMagic, sizeof kMagic) != 0) return BlobStatus::NotABlob;
  if (n < kHeaderSize) return BlobStatus::Malformed;
  if (p[kOffVersion] != kVersion || p[kOffAlgorithm] != kAlgorithm || p[kOffLanes] != kLanes) {
    return BlobStatus::Unsupported;
  }
  h.kdf.blocks = static_cast<uint32_t>(getLe(p + kOffBlocks, 4));
  h.kdf.passes = static_cast<uint32_t>(getLe(p + kOffPasses, 4));
  memcpy(h.salt, p + kOffSalt, kSaltSize);
  h.seq = getLe(p + kOffSeq, 8);
  memcpy(h.nonce, p + kOffNonce, kNonceSize);
  h.cipherLen = static_cast<uint32_t>(getLe(p + kOffCipherLen, 4));

  h.noPin = p[kOffFlags] & kFlagNoPin;

  uint8_t reserved = p[kOffFlags] & static_cast<uint8_t>(~kFlagNoPin);
  for (size_t i = kOffReserved; i < kHeaderSize; i++) reserved |= p[i];
  const bool ok = reserved == 0 && kdfParamsOk(h.kdf) && h.cipherLen >= kPadStep &&
                  h.cipherLen <= kPlainMax && h.cipherLen % kPadStep == 0 &&
                  getLe(h.nonce, 8) == h.seq;
  return ok ? BlobStatus::Ok : BlobStatus::Malformed;
}

void checksum(uint8_t out[kChecksumSize], const uint8_t* p, size_t n) {
  crypto_blake2b(out, kChecksumSize, p, n);
}

}  // namespace

BlobStatus inspectBlob(const uint8_t* p, size_t n, Header* h, size_t* total) {
  Header header = {};
  const BlobStatus s = readHeader(p, n, header);
  if (s != BlobStatus::Ok) return s;
  const size_t body = kHeaderSize + header.cipherLen + kMacSize;
  if (body + kChecksumSize > n) return BlobStatus::Malformed;
  uint8_t sum[kChecksumSize];
  checksum(sum, p, body);
  if (memcmp(sum, p + body, kChecksumSize) != 0) return BlobStatus::BadChecksum;
  if (h) *h = header;
  if (total) *total = body + kChecksumSize;
  return BlobStatus::Ok;
}

size_t sealBlob(uint8_t* buf, size_t plainLen, const uint8_t key[kKeySize], Header& h,
                const uint8_t random16[16]) {
  putLe(h.nonce, h.seq, 8);
  memcpy(h.nonce + 8, random16, 16);
  h.cipherLen = static_cast<uint32_t>(plainLen);
  writeHeader(buf, h);
  uint8_t* text = buf + kHeaderSize;
  uint8_t* mac = text + plainLen;
  crypto_aead_lock(text, mac, key, h.nonce, buf, kHeaderSize, text, plainLen);
  const size_t body = kHeaderSize + plainLen + kMacSize;
  checksum(buf + body, buf, body);
  return body + kChecksumSize;
}

bool openBlob(const uint8_t* blob, const Header& h, const uint8_t key[kKeySize], uint8_t* plain) {
  const uint8_t* text = blob + kHeaderSize;
  if (crypto_aead_unlock(plain, text + h.cipherLen, key, h.nonce, blob, kHeaderSize, text,
                         h.cipherLen) != 0) {
    wipe(plain, h.cipherLen);
    return false;
  }
  return true;
}

}  // namespace zv
