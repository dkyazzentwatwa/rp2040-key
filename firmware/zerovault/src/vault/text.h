// Text rules shared by everything a user can type or restore.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace zv {

// Decodes one UTF-8 character. Returns its length in bytes, or 0 if the bytes
// are not valid, complete UTF-8.
size_t decodeUtf8(const char* s, size_t n, uint32_t* cp);

// False for control characters (C0, DEL, C1) and for invisible or
// direction-changing characters that could disguise what a terminal shows.
bool isPrintable(uint32_t cp);

// True if every character is valid UTF-8 and printable.
bool isCleanText(const char* s, size_t n);

// Characters, not bytes. Invalid bytes count as one each.
size_t countChars(const char* s, size_t n);

// ASCII case-insensitive search. Other characters must match exactly.
bool containsFold(const char* hay, size_t hayLen, const char* needle, size_t needleLen);
int compareFold(const char* a, const char* b);
bool equalsFold(const char* a, const char* b);

}  // namespace zv
