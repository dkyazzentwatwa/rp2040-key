#include "entropy.h"

#include <string.h>

#include <initializer_list>

#include "../crypto/crypto.h"
#include "../third_party/monocypher/monocypher.h"
#include "../wordlist/wordlist.h"

namespace zv {
namespace {

constexpr uint8_t kTagNoise = 1;
constexpr uint8_t kTagTyped = 2;

constexpr char kLower[] = "abcdefghijklmnopqrstuvwxyz";
constexpr char kUpper[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr char kDigits[] = "0123456789";
constexpr char kSymbols[] = "!#$%&()*+,-./:;<=>?@[]^_{|}~";
constexpr char kAmbiguous[] = "0O1lI|";

}  // namespace

void Rng::mix(uint8_t tag, const void* data, size_t n) {
  crypto_blake2b_ctx ctx;
  const uint8_t head[5] = {tag, static_cast<uint8_t>(n), static_cast<uint8_t>(n >> 8),
                           static_cast<uint8_t>(n >> 16), static_cast<uint8_t>(n >> 24)};
  crypto_blake2b_keyed_init(&ctx, sizeof pool_, pool_, sizeof pool_);
  crypto_blake2b_update(&ctx, head, sizeof head);
  crypto_blake2b_update(&ctx, static_cast<const uint8_t*>(data), n);
  crypto_blake2b_final(&ctx, pool_);  // wipes ctx
}

void Rng::stir() {
  flushTyped();
  uint8_t noise[64];
  hw_.hardwareNoise(noise, sizeof noise);
  mix(kTagNoise, noise, sizeof noise);
  wipe(noise, sizeof noise);
}

void Rng::typed(uint8_t byte, uint32_t micros) {
  uint8_t* p = samples_ + samplesUsed_;
  p[0] = byte;
  for (int i = 0; i < 4; i++) p[1 + i] = static_cast<uint8_t>(micros >> (8 * i));
  samplesUsed_ += kSampleSize;
  if (samplesUsed_ == sizeof samples_) flushTyped();
}

void Rng::flushTyped() {
  if (samplesUsed_ == 0) return;
  mix(kTagTyped, samples_, samplesUsed_);
  wipe(samples_, sizeof samples_);
  samplesUsed_ = 0;
}

uint32_t estimateLineBits(const char* s, size_t n) {
  // One bit per character that is not a repeat of the last two and does not
  // continue a run such as "abc" or "321". Then no more than two bits per
  // distinct character in the line. People are bad at being random.
  bool seen[256] = {};
  uint32_t bits = 0, distinct = 0;
  for (size_t i = 0; i < n; i++) {
    const uint8_t c = static_cast<uint8_t>(s[i]);
    if (!seen[c]) {
      seen[c] = true;
      distinct++;
    }
    const int d1 = i >= 1 ? c - static_cast<uint8_t>(s[i - 1]) : 99;
    const int d2 = i >= 2 ? static_cast<uint8_t>(s[i - 1]) - static_cast<uint8_t>(s[i - 2]) : 98;
    const bool repeat = d1 == 0 || (i >= 2 && s[i] == s[i - 2]);
    const bool run = d1 == d2 && d1 >= -1 && d1 <= 1;
    if (!repeat && !run) bits++;
  }
  return bits < distinct * 2 ? bits : distinct * 2;
}

uint32_t Rng::creditLine(const char* s, size_t n) {
  uint8_t h[4];
  crypto_blake2b(h, sizeof h, reinterpret_cast<const uint8_t*>(s), n);
  uint32_t tag;
  memcpy(&tag, h, sizeof tag);
  const size_t cap = sizeof seenLines_ / sizeof seenLines_[0];
  const size_t known = seenCount_ < cap ? seenCount_ : cap;
  for (size_t i = 0; i < known; i++) {
    if (seenLines_[i] == tag) return 0;
  }
  seenLines_[seenCount_++ % cap] = tag;
  uint32_t bits = estimateLineBits(s, n);
  if (bits > kEntropyMaxBitsPerLine) bits = kEntropyMaxBitsPerLine;
  credit_ += bits;
  if (credit_ > kEntropyTargetBits) credit_ = kEntropyTargetBits;
  return bits;
}

void Rng::bytes(void* out, size_t n) {
  stir();
  uint8_t* p = static_cast<uint8_t*>(out);
  static constexpr uint8_t kNonce[8] = {};
  while (n) {
    // The first 32 bytes of each block replace the key; the rest is output.
    uint8_t block[64];
    crypto_chacha20_djb(block, nullptr, sizeof block, pool_, kNonce, 0);
    memcpy(pool_, block, sizeof pool_);
    const size_t take = n < 32 ? n : 32;
    memcpy(p, block + 32, take);
    wipe(block, sizeof block);
    p += take;
    n -= take;
  }
}

uint32_t Rng::uniform(uint32_t n) {
  const uint32_t limit = 65536u - 65536u % n;  // largest multiple of n
  uint16_t v;
  do {
    bytes(&v, sizeof v);
  } while (v >= limit);
  const uint32_t r = v % n;
  wipe(&v, sizeof v);
  return r;
}

void Rng::wipeState() {
  wipe(pool_, sizeof pool_);
  wipe(samples_, sizeof samples_);
  samplesUsed_ = 0;
  wipe(seenLines_, sizeof seenLines_);
  credit_ = 0;
  seenCount_ = 0;
}

size_t passwordAlphabet(const PasswordOptions& o, char* out) {
  size_t n = 0;
  for (const char* set : {kLower, kUpper, kDigits, kSymbols}) {
    if (set == kSymbols && !o.symbols) continue;
    for (const char* c = set; *c; c++) {
      if (o.ambiguous || !strchr(kAmbiguous, *c)) out[n++] = *c;
    }
  }
  return n;
}

void generatePassword(Rng& rng, const PasswordOptions& o, char* out) {
  char alphabet[96];
  const uint32_t size = static_cast<uint32_t>(passwordAlphabet(o, alphabet));
  // Many sites want one character of each kind. Drawing whole passwords until
  // one qualifies keeps every qualifying password equally likely.
  for (;;) {
    bool lower = false, upper = false, digit = false, symbol = !o.symbols;
    for (size_t i = 0; i < o.length; i++) {
      const char c = alphabet[rng.uniform(size)];
      out[i] = c;
      if (c >= 'a' && c <= 'z') lower = true;
      else if (c >= 'A' && c <= 'Z') upper = true;
      else if (c >= '0' && c <= '9') digit = true;
      else symbol = true;
    }
    if (lower && upper && digit && symbol) break;
  }
  out[o.length] = '\0';
}

size_t generatePhrase(Rng& rng, size_t words, char* out) {
  size_t n = 0;
  for (size_t i = 0; i < words; i++) {
    const uint32_t w = rng.uniform(kWordCount);
    const size_t len = static_cast<size_t>(kWordOffset[w + 1] - kWordOffset[w]);
    if (i) out[n++] = ' ';
    memcpy(out + n, kWordText + kWordOffset[w], len);
    n += len;
  }
  out[n] = '\0';
  return n;
}

}  // namespace zv
