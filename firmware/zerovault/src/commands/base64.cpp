#include "base64.h"

namespace zv {
namespace {

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

}  // namespace

size_t b64Encode(const uint8_t* in, size_t n, char* out) {
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    const size_t have = n - i < 3 ? n - i : 3;
    const uint32_t v = static_cast<uint32_t>(in[i]) << 16 |
                       (have > 1 ? static_cast<uint32_t>(in[i + 1]) << 8 : 0) |
                       (have > 2 ? static_cast<uint32_t>(in[i + 2]) : 0);
    out[o++] = kAlphabet[v >> 18];
    out[o++] = kAlphabet[(v >> 12) & 63];
    out[o++] = have > 1 ? kAlphabet[(v >> 6) & 63] : '=';
    out[o++] = have > 2 ? kAlphabet[v & 63] : '=';
  }
  out[o] = '\0';
  return o;
}

bool b64Decode(const char* in, size_t n, uint8_t* out, size_t* outLen, bool* final) {
  *outLen = 0;
  *final = false;
  if (n == 0 || n % 4 != 0 || n > kB64Line) return false;
  size_t o = 0;
  for (size_t i = 0; i < n; i += 4) {
    const bool last = i + 4 == n;
    size_t pad = 0;
    if (last && in[i + 3] == '=') pad = in[i + 2] == '=' ? 2 : 1;
    uint32_t v = 0;
    for (size_t k = 0; k < 4; k++) {
      const int d = k >= 4 - pad ? 0 : value(in[i + k]);
      if (d < 0) return false;
      v = v << 6 | static_cast<uint32_t>(d);
    }
    if ((pad == 1 && (v & 0xFF)) || (pad == 2 && (v & 0xFFFF))) return false;
    out[o++] = static_cast<uint8_t>(v >> 16);
    if (pad < 2) out[o++] = static_cast<uint8_t>(v >> 8);
    if (pad < 1) out[o++] = static_cast<uint8_t>(v);
    *final = pad != 0;
  }
  *outLen = o;
  return true;
}

}  // namespace zv
