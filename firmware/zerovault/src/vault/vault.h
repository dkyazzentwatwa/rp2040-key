// Entries in RAM, their validation, and the plaintext serialization.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "../crypto/blob.h"

namespace zv {

constexpr size_t kMaxEntries = 100;
constexpr size_t kLabelMax = 32;
constexpr size_t kUserMax = 64;
constexpr size_t kPasswordMax = 64;
constexpr size_t kTagMax = 16;
constexpr size_t kNoteMax = 64;
constexpr size_t kSeedSize = 32;

constexpr uint16_t kAutoLockMin = 1;  // minutes
constexpr uint16_t kAutoLockMax = 60;
constexpr uint16_t kAutoLockDefault = 2;

// All fields are NUL terminated and contain clean UTF-8.
struct Entry {
  uint16_t id;  // stable for the life of the entry, never 0
  char label[kLabelMax + 1];
  char user[kUserMax + 1];
  char password[kPasswordMax + 1];
  char tag[kTagMax + 1];
  char note[kNoteMax + 1];
};

enum class Field : uint8_t { Label, User, Password, Tag, Note };
constexpr size_t kFieldCount = 5;

enum class FieldError : uint8_t { None, Required, TooLong, BadText };

size_t fieldMax(Field f);
const char* fieldName(Field f);
char* fieldPtr(Entry& e, Field f);
const char* fieldPtr(const Entry& e, Field f);

// Checks and stores a value. Nothing is changed unless it returns None.
FieldError setField(Entry& e, Field f, const char* s, size_t n);
FieldError checkField(Field f, const char* s, size_t n);

// Trivially copyable on purpose: it lives in static buffers and is wiped as
// plain memory.
struct Vault {
  Entry entries[kMaxEntries];
  uint16_t count;
  uint16_t nextId;
  uint16_t autoLockMinutes;
  uint8_t seed[kSeedSize];  // carries randomness across power cycles

  void init();
  Entry* byId(uint16_t id);
  // Copies `e` with a new id. Returns the id, or 0 if the vault is full.
  uint16_t add(const Entry& e);
  bool replace(uint16_t id, const Entry& e);
  bool remove(uint16_t id);

  // Fills out with padded plaintext; `out` holds kPlainMax bytes.
  // Returns the padded length, a multiple of kPadStep.
  size_t serialize(uint8_t* out) const;
  // Strict parser for authenticated but still untrusted plaintext. On failure
  // the vault is wiped.
  bool deserialize(const uint8_t* p, size_t n);
};

constexpr size_t kPlainHeader = 2 + 2 + 2 + 2 + kSeedSize;
constexpr size_t kEntryOverhead = 2 + kFieldCount;
static_assert(kPlainHeader + kMaxEntries * (kEntryOverhead + kLabelMax + kUserMax + kPasswordMax +
                                            kTagMax + kNoteMax) <= kPlainMax);

}  // namespace zv
