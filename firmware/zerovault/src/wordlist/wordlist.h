// EFF large wordlist (7,776 words), used by `phrase` and passphrase generation.
// (c) Electronic Frontier Foundation, Creative Commons Attribution.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace zv {

constexpr size_t kWordCount = 7776;
constexpr size_t kWordMaxLen = 9;

extern const char kWordText[];
extern const uint16_t kWordOffset[kWordCount + 1];

}  // namespace zv
