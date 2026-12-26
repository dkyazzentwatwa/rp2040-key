#include "vault.h"

#include <string.h>

#include "../common/bytes.h"
#include "text.h"

namespace zv {
namespace {

constexpr uint16_t kFormat = 1;
constexpr Field kFields[kFieldCount] = {Field::Label, Field::User, Field::Password, Field::Tag,
                                        Field::Note};

bool isRequired(Field f) { return f == Field::Label || f == Field::Password; }

}  // namespace

size_t fieldMax(Field f) {
  switch (f) {
    case Field::Label: return kLabelMax;
    case Field::User: return kUserMax;
    case Field::Password: return kPasswordMax;
    case Field::Tag: return kTagMax;
    case Field::Note: return kNoteMax;
  }
  return 0;
}

const char* fieldName(Field f) {
  switch (f) {
    case Field::Label: return "Label";
    case Field::User: return "Username";
    case Field::Password: return "Password";
    case Field::Tag: return "Tag";
    case Field::Note: return "Note";
  }
  return "";
}

char* fieldPtr(Entry& e, Field f) {
  switch (f) {
    case Field::Label: return e.label;
    case Field::User: return e.user;
    case Field::Password: return e.password;
    case Field::Tag: return e.tag;
    case Field::Note: break;
  }
  return e.note;
}

const char* fieldPtr(const Entry& e, Field f) { return fieldPtr(const_cast<Entry&>(e), f); }

FieldError checkField(Field f, const char* s, size_t n) {
  if (n == 0) return isRequired(f) ? FieldError::Required : FieldError::None;
  if (n > fieldMax(f)) return FieldError::TooLong;
  return isCleanText(s, n) ? FieldError::None : FieldError::BadText;
}

FieldError setField(Entry& e, Field f, const char* s, size_t n) {
  const FieldError err = checkField(f, s, n);
  if (err != FieldError::None) return err;
  char* dst = fieldPtr(e, f);
  wipe(dst, fieldMax(f) + 1);
  if (n) memcpy(dst, s, n);
  return FieldError::None;
}

void Vault::init() {
  wipe(this, sizeof *this);
  nextId = 1;
  autoLockMinutes = kAutoLockDefault;
}

Entry* Vault::byId(uint16_t id) {
  if (id == 0) return nullptr;
  for (size_t i = 0; i < count; i++) {
    if (entries[i].id == id) return &entries[i];
  }
  return nullptr;
}

uint16_t Vault::add(const Entry& e) {
  if (count >= kMaxEntries) return 0;
  // Ids advance rather than being reused at once, so a number on screen that
  // pointed at a deleted entry can't silently point at a new one.
  while (nextId == 0 || byId(nextId)) nextId++;
  entries[count] = e;
  entries[count].id = nextId;
  count++;
  return nextId++;
}

bool Vault::replace(uint16_t id, const Entry& e) {
  Entry* old = byId(id);
  if (!old) return false;
  *old = e;
  old->id = id;
  return true;
}

bool Vault::remove(uint16_t id) {
  Entry* e = byId(id);
  if (!e) return false;
  Entry* last = &entries[count - 1];
  for (; e != last; e++) *e = e[1];
  wipe(last, sizeof *last);
  count--;
  return true;
}

size_t Vault::serialize(uint8_t* out) const {
  uint8_t* p = out;
  const auto put = [&p](uint64_t v, size_t n) {
    putLe(p, v, n);
    p += n;
  };
  put(kFormat, 2);
  put(count, 2);
  put(nextId, 2);
  put(autoLockMinutes, 2);
  memcpy(p, seed, kSeedSize);
  p += kSeedSize;
  for (size_t i = 0; i < count; i++) {
    const Entry& e = entries[i];
    put(e.id, 2);
    for (Field f : kFields) {
      const char* s = fieldPtr(e, f);
      const size_t n = strlen(s);
      put(n, 1);
      memcpy(p, s, n);
      p += n;
    }
  }
  const size_t used = static_cast<size_t>(p - out);
  const size_t padded = (used + kPadStep - 1) / kPadStep * kPadStep;
  memset(p, 0, padded - used);
  return padded;
}

bool Vault::deserialize(const uint8_t* p, size_t n) {
  init();
  Reader r(p, n);
  const uint16_t format = r.u16();
  const uint16_t total = r.u16();
  nextId = r.u16();
  autoLockMinutes = r.u16();
  r.bytes(seed, kSeedSize);
  bool ok = r.ok() && format == kFormat && total <= kMaxEntries &&
            autoLockMinutes >= kAutoLockMin && autoLockMinutes <= kAutoLockMax;
  for (size_t i = 0; ok && i < total; i++) {
    Entry& e = entries[i];
    const uint16_t id = r.u16();
    ok = id != 0 && !byId(id);
    for (Field f : kFields) {
      if (!ok) break;
      const size_t len = r.u8();
      ok = r.ok() && len <= fieldMax(f);
      if (!ok) break;
      r.bytes(fieldPtr(e, f), len);
      ok = r.ok() && checkField(f, fieldPtr(e, f), len) == FieldError::None;
    }
    e.id = id;
    if (ok) count++;
  }
  // The rest must be padding, and less than one step of it.
  ok = ok && r.left() < kPadStep;
  while (ok && r.left()) ok = r.u8() == 0;
  if (!ok) init();
  return ok;
}

}  // namespace zv
