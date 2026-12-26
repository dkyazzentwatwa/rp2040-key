#include <memory>

#include "../firmware/zerovault/src/vault/text.h"
#include "fakes.h"
#include "test.h"

using namespace zv;

static bool clean(const std::string& s) { return isCleanText(s.data(), s.size()); }

TEST(text_rules) {
  CHECK(clean("plain ASCII ~!"));
  CHECK(clean("caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x94\x91"));
  for (const char* bad : {"\x1b[31m", "a\tb", "a\nb", "\x7f", "\xC2\x9B", "\xE2\x80\xAE", "\xE2\x80\x8B",
                          "\xE2\x81\xA6", "\xEF\xBB\xBF", "\xC3", "\xC3(", "\xC0\xAF", "\xED\xA0\x80",
                          "\xF4\x90\x80\x80", "\xF8\x88\x80\x80\x80", "\x80"}) {
    CHECK(!clean(bad));
  }
  CHECK(!isCleanText("a\0b", 3));
  CHECK(countChars("\xC3\xA9x", 3) == 2);
  CHECK(containsFold("GitHub", 6, "HUB", 3));
  CHECK(!containsFold("Git", 3, "GitHub", 6));
  CHECK(containsFold("abc", 3, "", 0));
}

TEST(field_limits) {
  Entry e = {};
  for (Field f : {Field::Label, Field::User, Field::Password, Field::Tag, Field::Note}) {
    const std::string max(fieldMax(f), 'x');
    CHECK(setField(e, f, max.data(), max.size()) == FieldError::None);
    const std::string over = max + "y";
    CHECK(setField(e, f, over.data(), over.size()) == FieldError::TooLong);
    CHECK(fieldPtr(e, f) == max);  // unchanged, not truncated
    CHECK(setField(e, f, "a\x1b", 2) == FieldError::BadText);
    CHECK(fieldPtr(e, f) == max);
  }
  CHECK(setField(e, Field::Label, "", 0) == FieldError::Required);
  CHECK(setField(e, Field::Password, "", 0) == FieldError::Required);
  CHECK(setField(e, Field::Note, "", 0) == FieldError::None && e.note[0] == 0);
  CHECK(fieldMax(Field::Label) == 32 && fieldMax(Field::User) == 64 &&
        fieldMax(Field::Password) == 64 && fieldMax(Field::Tag) == 16 && fieldMax(Field::Note) == 64);
}

static void fill(Vault& v, size_t n) {
  v.init();
  for (size_t i = 0; i < n; i++) {
    std::string label = std::to_string(i) + "-\xE6\x97\xA5\xE6\x9C\xAC";
    label.resize(kLabelMax, 'L');
    const Entry e = makeEntry(label, std::string(kUserMax, 'u'), std::string(kPasswordMax, 'p'),
                              std::string(kTagMax, 't'), std::string(kNoteMax, 'n'));
    CHECK(v.add(e) != 0);
  }
}

static bool same(const Vault& a, const Vault& b) {
  if (a.count != b.count || a.nextId != b.nextId || a.autoLockMinutes != b.autoLockMinutes ||
      std::memcmp(a.seed, b.seed, kSeedSize) != 0) {
    return false;
  }
  for (size_t i = 0; i < a.count; i++) {
    if (std::memcmp(&a.entries[i], &b.entries[i], sizeof(Entry)) != 0) return false;
  }
  return true;
}

TEST(serialize_round_trip) {
  auto a = std::make_unique<Vault>(), b = std::make_unique<Vault>();
  std::vector<uint8_t> buf(kPlainMax);
  for (size_t n : {size_t{0}, size_t{1}, size_t{57}, kMaxEntries}) {
    fill(*a, n);
    a->autoLockMinutes = 7;
    std::memset(a->seed, 0x33, kSeedSize);
    const size_t len = a->serialize(buf.data());
    CHECK(len % kPadStep == 0 && len <= kPlainMax);
    CHECK(b->deserialize(buf.data(), len));
    CHECK(same(*a, *b));
  }
  CHECK(a->add(a->entries[0]) == 0);  // full
}

TEST(deserialize_rejects_malformed) {
  auto a = std::make_unique<Vault>(), b = std::make_unique<Vault>();
  fill(*a, 3);
  std::vector<uint8_t> good(kPlainMax);
  good.resize(a->serialize(good.data()));
  CHECK(b->deserialize(good.data(), good.size()));
  const auto bad = [&](size_t off, uint8_t v) {
    auto m = good;
    m[off] = v;
    const bool ok = b->deserialize(m.data(), m.size());
    return !ok && b->count == 0;
  };
  CHECK(bad(0, 2));                    // format
  CHECK(bad(2, 101));                  // too many entries
  CHECK(bad(2, 4));                    // more entries than data
  CHECK(bad(2, 2));                    // fewer: leftovers are not zero padding
  CHECK(bad(6, 0));                    // auto-lock out of range
  CHECK(bad(6, 61));
  CHECK(bad(kPlainHeader + 0, 0));     // id 0
  CHECK(bad(kPlainHeader + 0, 2));     // duplicate id
  CHECK(bad(kPlainHeader + 2, 33));    // label too long
  CHECK(bad(kPlainHeader + 2, 0));     // label missing
  CHECK(bad(kPlainHeader + 3, 0x1B));  // escape character inside a label
  CHECK(bad(good.size() - 1, 1));      // dirty padding
  for (size_t n = 0; n < good.size(); n += 7) {
    if (n < kPlainHeader + 3 * 247) CHECK(!b->deserialize(good.data(), n));
  }
  // Random corruption must never crash or produce unclean text.
  std::mt19937 rnd(7);
  for (int i = 0; i < 20000; i++) {
    auto m = good;
    for (int k = 0; k < 3; k++) m[rnd() % m.size()] = static_cast<uint8_t>(rnd());
    if (b->deserialize(m.data(), m.size())) {
      for (size_t e = 0; e < b->count; e++) CHECK(clean(b->entries[e].label) && b->entries[e].label[0]);
    }
  }
}

TEST(ids_are_stable) {
  auto v = std::make_unique<Vault>();
  v->init();
  const uint16_t a = v->add(makeEntry("a", "", "p")), b = v->add(makeEntry("b", "", "p"));
  CHECK(v->remove(a) && !v->remove(a));
  CHECK(v->count == 1 && v->byId(b) && !v->byId(a));
  CHECK(v->add(makeEntry("c", "", "p")) != a);  // not reused straight away
  CHECK(v->replace(b, makeEntry("b2", "", "p")) && std::string(v->byId(b)->label) == "b2");
  v->nextId = 0xFFFF;
  const uint16_t hi = v->add(makeEntry("d", "", "p"));
  const uint16_t wrapped = v->add(makeEntry("e", "", "p"));
  CHECK(hi == 0xFFFF && wrapped != 0 && wrapped != hi && wrapped != b);
}
