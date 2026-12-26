// Base64 for backups: strict, one line at a time.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace zv {

constexpr size_t kB64Line = 64;                     // characters per line
constexpr size_t kB64LineBytes = kB64Line / 4 * 3;  // 48

// Writes NUL-terminated text; `out` holds kB64Line + 1. n <= kB64LineBytes.
size_t b64Encode(const uint8_t* in, size_t n, char* out);

// Decodes one line of at most kB64Line characters into at most kB64LineBytes
// bytes. Refuses anything not in canonical form. Sets *final if the line ends
// with padding, after which no more data may follow.
bool b64Decode(const char* in, size_t n, uint8_t* out, size_t* outLen, bool* final);

}  // namespace zv
