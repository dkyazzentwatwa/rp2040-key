#include "text.h"

namespace zv {
namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; }

}  // namespace

size_t decodeUtf8(const char* s, size_t n, uint32_t* cp) {
  if (n == 0) return 0;
  const uint8_t b0 = static_cast<uint8_t>(s[0]);
  if (b0 < 0x80) {
    *cp = b0;
    return 1;
  }
  size_t len;
  uint32_t v, min;
  if ((b0 & 0xE0) == 0xC0) {
    len = 2, v = b0 & 0x1Fu, min = 0x80;
  } else if ((b0 & 0xF0) == 0xE0) {
    len = 3, v = b0 & 0x0Fu, min = 0x800;
  } else if ((b0 & 0xF8) == 0xF0) {
    len = 4, v = b0 & 0x07u, min = 0x10000;
  } else {
    return 0;
  }
  if (n < len) return 0;
  for (size_t i = 1; i < len; i++) {
    const uint8_t b = static_cast<uint8_t>(s[i]);
    if ((b & 0xC0) != 0x80) return 0;
    v = (v << 6) | (b & 0x3Fu);
  }
  if (v < min || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return 0;
  *cp = v;
  return len;
}

bool isPrintable(uint32_t cp) {
  if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) return false;
  if (cp < 0xAD) return true;
  if (cp == 0xAD || cp == 0x061C || cp == 0x180E) return false;   // soft hyphen, bidi, separator
  if (cp >= 0x200B && cp <= 0x200F && cp != 0x200D) return false; // zero width, direction marks
  if (cp >= 0x2028 && cp <= 0x202E) return false;                 // line separators, bidi
  if (cp >= 0x2060 && cp <= 0x206F) return false;                 // invisible operators, bidi
  if (cp == 0xFEFF || (cp >= 0xFFF9 && cp <= 0xFFFB)) return false;
  if (cp >= 0xE0000 && cp <= 0xE007F) return false;               // invisible tag characters
  return (cp & 0xFFFE) != 0xFFFE && !(cp >= 0xFDD0 && cp <= 0xFDEF);
}

bool isCleanText(const char* s, size_t n) {
  while (n) {
    uint32_t cp;
    const size_t len = decodeUtf8(s, n, &cp);
    if (len == 0 || !isPrintable(cp)) return false;
    s += len;
    n -= len;
  }
  return true;
}

size_t countChars(const char* s, size_t n) {
  size_t count = 0;
  while (n) {
    uint32_t cp;
    size_t len = decodeUtf8(s, n, &cp);
    if (len == 0) len = 1;
    s += len;
    n -= len;
    count++;
  }
  return count;
}

bool containsFold(const char* hay, size_t hayLen, const char* needle, size_t needleLen) {
  if (needleLen > hayLen) return false;
  for (size_t i = 0; i + needleLen <= hayLen; i++) {
    size_t j = 0;
    while (j < needleLen && lower(hay[i + j]) == lower(needle[j])) j++;
    if (j == needleLen) return true;
  }
  return false;
}

int compareFold(const char* a, const char* b) {
  while (*a && lower(*a) == lower(*b)) a++, b++;
  return static_cast<int>(static_cast<uint8_t>(lower(*a))) -
         static_cast<int>(static_cast<uint8_t>(lower(*b)));
}

bool equalsFold(const char* a, const char* b) { return compareFold(a, b) == 0; }

}  // namespace zv
