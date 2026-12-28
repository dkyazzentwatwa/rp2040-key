#include "vault.h"

#include <string.h>

#include "../common/bytes.h"
#include "text.h"

namespace zv {
namespace {

constexpr uint16_t kFormat = 2;
// Version 1.0 had a free-text tag per entry instead of vaults.
constexpr uint16_t kFormatTags = 1;
constexpr size_t kTagMax = 16;
constexpr Field kFields[kFieldCount] = {Field::Label, Field::User, Field::Password, Field::Note};

bool isRequired(Field f) { return f == Field::Label || f == Field::Password; }

}  // namespace

size_t fieldMax(Field f) {
  switch (f) {
    case Field::Label: return kLabelMax;
    case Field::User: return kUserMax;
    case Field::Password: return kPasswordMax;
    case Field::Note: return kNoteMax;
  }
  return 0;
}

char* fieldPtr(Entry& e, Field f) {
  switch (f) {
    case Field::Label: return e.label;
    case Field::User: return e.user;
    case Field::Password: return e.password;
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
  memcpy(groups[0], kDefaultGroup, sizeof kDefaultGroup);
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

size_t Vault::groupSize(size_t g) const {
  size_t n = 0;
  for (size_t i = 0; i < count; i++) n += entries[i].group == g;
  return n;
}

int Vault::findGroup(const char* name) const {
  for (size_t g = 0; g < kMaxGroups; g++) {
    if (groupUsed(g) && equalsFold(groups[g], name)) return static_cast<int>(g);
  }
  return -1;
}

int Vault::addGroup(const char* name) {
  for (size_t g = 0; g < kMaxGroups; g++) {
    if (groupUsed(g)) continue;
    return renameGroup(g, name) == FieldError::None ? static_cast<int>(g) : -1;
  }
  return -1;
}

FieldError Vault::renameGroup(size_t g, const char* name) {
  const size_t n = strlen(name);
  if (n == 0) return FieldError::Required;
  if (n > kGroupMax) return FieldError::TooLong;
  if (!isCleanText(name, n)) return FieldError::BadText;
  wipe(groups[g], sizeof groups[g]);
  memcpy(groups[g], name, n);
  return FieldError::None;
}

void Vault::removeGroup(size_t g) {
  for (size_t i = count; i-- > 0;) {
    if (entries[i].group == g) remove(entries[i].id);
  }
  wipe(groups[g], sizeof groups[g]);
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
  const auto putText = [&](const char* s) {
    const size_t n = strlen(s);
    put(n, 1);
    memcpy(p, s, n);
    p += n;
  };
  for (const auto& name : groups) putText(name);
  for (size_t i = 0; i < count; i++) {
    const Entry& e = entries[i];
    put(e.id, 2);
    put(e.group, 1);
    for (Field f : kFields) putText(fieldPtr(e, f));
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
  const bool tags = format == kFormatTags;
  bool ok = r.ok() && (format == kFormat || tags) && total <= kMaxEntries &&
            autoLockMinutes >= kAutoLockMin && autoLockMinutes <= kAutoLockMax;
  const auto text = [&](char* out, size_t max) {  // out is zeroed and holds max + 1
    const size_t len = r.u8();
    if (!r.ok() || len > max) return false;
    r.bytes(out, len);
    return r.ok() && isCleanText(out, len);
  };
  if (ok && !tags) {
    wipe(groups, sizeof groups);
    for (auto& name : groups) ok = ok && text(name, kGroupMax);
  }
  for (size_t i = 0; ok && i < total; i++) {
    Entry& e = entries[i];
    const uint16_t id = r.u16();
    ok = id != 0 && !byId(id);
    if (!tags) {
      e.group = r.u8();
      ok = ok && groupUsed(e.group);
    }
    for (Field f : kFields) {
      if (tags && f == Field::Note) {
        char tag[kTagMax + 1] = {};
        ok = ok && text(tag, kTagMax);
        int g = ok && tag[0] ? findGroup(tag) : 0;
        if (g < 0) g = addGroup(tag);
        e.group = static_cast<uint8_t>(g < 0 ? 0 : g);  // no room: the default one
        wipe(tag, sizeof tag);
      }
      ok = ok && text(fieldPtr(e, f), fieldMax(f)) && (fieldPtr(e, f)[0] || !isRequired(f));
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
