#include <memory>

#include "fakes.h"
#include "test.h"

using namespace zv;

static const std::string kPass = "correct horse battery";
static const std::string kNew = "another staple entirely";

// A device with a few entries, as a flash image.
static std::vector<uint8_t> image(int entries) {
  FakeFlash f;
  auto d = std::make_unique<Device>(f);
  CHECK(d->store.state() == StoreState::Blank);
  CHECK(d->create(kPass));
  for (int i = 0; i < entries; i++) d->session.vault().add(makeEntry("site" + std::to_string(i), std::string(40, 'u'), "secret", "", std::string(60, 'n')));
  CHECK(d->session.save());
  return f.mem;
}

TEST(create_save_unlock) {
  for (int n : {0, 1, 100}) {
    FakeFlash f;
    f.mem = image(n);
    auto d = std::make_unique<Device>(f);
    CHECK(d->store.state() == StoreState::Ready);
    CHECK(d->unlock("wrong horse battery") == OpenResult::WrongPassphrase);
    CHECK(!d->session.unlocked() && d->session.vault().count == 0);
    CHECK(d->unlock(kPass) == OpenResult::Ok);
    CHECK(d->session.vault().count == n);
    CHECK(d->hw.busyDepth == 0);
  }
}

TEST(seed_and_nonce_change_on_every_unlock) {
  FakeFlash f;
  f.mem = image(1);
  auto d = std::make_unique<Device>(f);
  const Header before = d->store.header();
  CHECK(d->unlock(kPass) == OpenResult::Ok);
  uint8_t seed[kSeedSize];
  std::memcpy(seed, d->session.vault().seed, kSeedSize);
  const Header after = d->store.header();
  CHECK(after.seq == before.seq + 1);
  CHECK(std::memcmp(after.nonce, before.nonce, 8) != 0 && std::memcmp(after.nonce + 8, before.nonce + 8, 16) != 0);
  CHECK(std::memcmp(after.salt, before.salt, kSaltSize) == 0);
  d->session.lock();
  CHECK(d->unlock(kPass) == OpenResult::Ok);
  CHECK(std::memcmp(seed, d->session.vault().seed, kSeedSize) != 0);
}

TEST(lock_wipes_everything) {
  FakeFlash f;
  f.mem = image(5);
  auto d = std::make_unique<Device>(f);
  CHECK(d->unlock(kPass) == OpenResult::Ok);
  d->session.lock();
  // Look for the entries and any key-like leftovers in the whole object.
  const auto* p = reinterpret_cast<const uint8_t*>(&d->session);
  const std::string raw(reinterpret_cast<const char*>(p), sizeof(Session));
  CHECK(raw.find("secret") == std::string::npos && raw.find("site") == std::string::npos);
  size_t nonZero = 0;
  for (size_t i = 0; i < sizeof(Session); i++) nonZero += p[i] != 0;
  CHECK(nonZero < 64);  // only object references and the calibration remain
}

TEST(boot_states) {
  FakeFlash f;
  CHECK(Device(f).store.state() == StoreState::Blank);
  f.mem[kSlotSize + 9000] = 0x12;  // stray data only in slot B
  CHECK(Device(f).store.state() == StoreState::Foreign);
  std::mt19937 r(3);
  for (auto& b : f.mem) b = static_cast<uint8_t>(r());
  CHECK(Device(f).store.state() == StoreState::Foreign);
  f.mem = image(1);
  f.mem[100] ^= 1;
  CHECK(Device(f).store.state() == StoreState::Ready);  // slot B still fine
  f.mem[kSlotSize + 100] ^= 1;
  CHECK(Device(f).store.state() == StoreState::Damaged);
}

TEST(damaged_slot_falls_back_to_the_other) {
  const auto good = image(2);
  size_t total = 0;
  CHECK(inspectBlob(good.data(), kSlotSize, nullptr, &total) == BlobStatus::Ok);
  for (size_t off = 0; off < total; off += 13) {
    FakeFlash f;
    f.mem = good;
    auto d = std::make_unique<Device>(f);
    const bool activeIsA = d->store.blob() == f.data();
    f.mem[off + (activeIsA ? 0 : kSlotSize)] ^= 0x10;
    CHECK(d->store.scan() == StoreState::Ready);
    CHECK((d->store.blob() == f.data()) != activeIsA);
  }
}

TEST(failed_writes_are_noticed) {
  FakeFlash f;
  f.mem = image(1);
  auto d = std::make_unique<Device>(f);
  CHECK(d->unlock(kPass) == OpenResult::Ok);
  f.failWrites = true;
  d->session.vault().add(makeEntry("x", "", "y"));
  CHECK(!d->session.save());
  CHECK(!d->session.changePassphrase(kNew.data(), kNew.size()));
  f.failWrites = false;
  auto again = std::make_unique<Device>(f);
  CHECK(again->unlock(kPass) == OpenResult::Ok);
  CHECK(again->session.vault().count == 1);
}

static bool opens(const std::vector<uint8_t>& mem, const std::string& pass, int* count) {
  FakeFlash f;
  f.mem = mem;
  auto d = std::make_unique<Device>(f);
  if (d->store.state() != StoreState::Ready || d->unlock(pass) != OpenResult::Ok) return false;
  *count = d->session.vault().count;
  return true;
}

// True if any slot, complete or not, still decrypts under this passphrase.
static bool anySlotOpens(const std::vector<uint8_t>& mem, const std::string& pass) {
  std::vector<uint64_t> work(kKdfWorkSize / 8);
  std::vector<uint8_t> plain(kPlainMax);
  for (size_t i = 0; i < kSlotCount; i++) {
    const uint8_t* p = mem.data() + i * kSlotSize;
    Header h = {};
    if (inspectBlob(p, kSlotSize, &h, nullptr) != BlobStatus::Ok) continue;
    uint8_t key[kKeySize];
    deriveKey(key, pass.data(), pass.size(), h.salt, h.kdf, work.data());
    if (openBlob(p, h, key, plain.data())) return true;
  }
  return false;
}

// Runs `op` once for every flash operation it performs, cutting power there,
// and hands the surviving flash image to `check`.
static long cutEverywhere(const std::vector<uint8_t>& start, const std::function<void(Device&)>& op,
                          const std::function<void(const std::vector<uint8_t>&, long)>& check) {
  long steps = 0;
  for (auto cut : {FakeFlash::Cut::Before, FakeFlash::Cut::Partial}) {
    for (long at = 0;; at++) {
      FakeFlash f;
      f.mem = start;
      f.cut = cut;
      f.rnd.seed(static_cast<unsigned>(at));
      auto d = std::make_unique<Device>(f);
      if (d->store.state() == StoreState::Ready && d->unlock(kPass) != OpenResult::Ok) std::abort();
      f.cutAt = f.ops + at;
      bool lost = false;
      try {
        op(*d);
      } catch (const PowerLoss&) {
        lost = true;
      }
      if (!lost) break;
      check(f.mem, at);
      steps++;
    }
  }
  return steps;
}

TEST(power_loss_during_save) {
  long oldSeen = 0, newSeen = 0;
  const long steps = cutEverywhere(
      image(90),
      [](Device& d) {
        d.session.vault().add(makeEntry("added", "", "x"));
        CHECK(d.session.save());
      },
      [&](const std::vector<uint8_t>& mem, long) {
        int n = -1;
        CHECK(opens(mem, kPass, &n));
        CHECK(n == 90 || n == 91);
        (n == 90 ? oldSeen : newSeen)++;
      });
  CHECK(steps > 40 && oldSeen > 40);
}

TEST(power_loss_during_passphrase_change) {
  long oldSeen = 0, newSeen = 0;
  const long steps = cutEverywhere(
      image(8),
      [](Device& d) { CHECK(d.session.changePassphrase(kNew.data(), kNew.size())); },
      [&](const std::vector<uint8_t>& mem, long) {
        int n = -1;
        if (opens(mem, kPass, &n)) {
          oldSeen++;
        } else {
          CHECK(opens(mem, kNew, &n));
          newSeen++;
          // Unlocking finishes the job.
          FakeFlash f;
          f.mem = mem;
          auto d = std::make_unique<Device>(f);
          CHECK(d->unlock(kNew) == OpenResult::Ok);
          CHECK(!anySlotOpens(f.mem, kPass));
        }
        CHECK(n == 8);
      });
  CHECK(steps > 20 && oldSeen > 5 && newSeen > 5);
}

TEST(passphrase_change_leaves_nothing_old) {
  FakeFlash f;
  f.mem = image(100);
  const auto before = f.mem;
  auto d = std::make_unique<Device>(f);
  CHECK(d->unlock(kPass) == OpenResult::Ok);
  // Shrink the vault first, so the old blob is longer than the new one.
  while (d->session.vault().count > 1) d->session.vault().remove(d->session.vault().entries[0].id);
  CHECK(d->session.checkPassphrase(kPass.data(), kPass.size()));
  CHECK(!d->session.checkPassphrase(kNew.data(), kNew.size()));
  CHECK(d->session.changePassphrase(kNew.data(), kNew.size()));
  CHECK(!anySlotOpens(f.mem, kPass) && anySlotOpens(f.mem, kNew));
  // Not one 16-byte run of the old ciphertext survives anywhere.
  size_t survived = 0;
  for (size_t off = 0; off + 16 <= 2 * kSlotSize; off += 16) {
    if (off % kSlotSize < kHeaderSize) continue;  // magic and parameters repeat
    static const std::vector<uint8_t> erased(16, 0xFF);
    if (std::memcmp(&before[off], erased.data(), 16) == 0) continue;
    survived += std::memcmp(&before[off], &f.mem[off], 16) == 0;
  }
  CHECK(survived == 0);
  int n = 0;
  CHECK(!opens(f.mem, kPass, &n) && opens(f.mem, kNew, &n) && n == 1);
}

TEST(power_loss_during_restore_and_wipe) {
  const auto backup = [] {
    FakeFlash f;
    auto d = std::make_unique<Device>(f);
    CHECK(d->create(kNew));
    for (int i = 0; i < 3; i++) d->session.vault().add(makeEntry("b", "", "x"));
    CHECK(d->session.save());
    return std::vector<uint8_t>(d->store.blob(), d->store.blob() + d->store.blobSize());
  }();
  const auto start = image(8);
  long oldSeen = 0, newSeen = 0;
  cutEverywhere(
      start,
      [&](Device& d) {
        std::memcpy(d.session.importBuffer(), backup.data(), backup.size());
        CHECK(d.session.importCheck(backup.size()) == BlobStatus::Ok);
        uint16_t n = 0;
        CHECK(d.session.importOpen(kNew.data(), kNew.size(), &n) == OpenResult::Ok && n == 3);
        CHECK(d.session.importCommit(kNew.data(), kNew.size()));
      },
      [&](const std::vector<uint8_t>& mem, long) {
        int n = -1;
        if (opens(mem, kPass, &n)) {
          CHECK(n == 8);
          oldSeen++;
        } else {
          CHECK(opens(mem, kNew, &n) && n == 3);
          newSeen++;
        }
      });
  CHECK(oldSeen > 5 && newSeen > 5);

  // An interrupted wipe never brings back older contents.
  cutEverywhere(
      start, [](Device& d) { CHECK(d.store.eraseAll() && d.store.state() == StoreState::Blank); },
      [&](const std::vector<uint8_t>& mem, long) {
        FakeFlash f;
        f.mem = mem;
        Device* d = new Device(f);
        if (d->store.state() == StoreState::Ready) {
          CHECK(d->unlock(kPass) == OpenResult::Ok && d->session.vault().count == 8);
        }
        delete d;
      });
}

TEST(import_rejects_bad_blobs_before_touching_flash) {
  FakeFlash f;
  f.mem = image(4);
  auto d = std::make_unique<Device>(f);
  CHECK(d->unlock(kPass) == OpenResult::Ok);
  const std::vector<uint8_t> blob(d->store.blob(), d->store.blob() + d->store.blobSize());
  const long ops = f.ops;
  uint16_t n = 0;
  const auto load = [&](const std::vector<uint8_t>& b) {
    std::memcpy(d->session.importBuffer(), b.data(), b.size());
    return d->session.importCheck(b.size());
  };
  auto extra = blob;
  extra.push_back(0);
  CHECK(load(extra) == BlobStatus::Malformed);
  CHECK(d->session.importOpen(kPass.data(), kPass.size(), &n) == OpenResult::Unreadable);
  auto cut = blob;
  cut.pop_back();
  CHECK(load(cut) == BlobStatus::Malformed);
  auto flipped = blob;
  flipped[500] ^= 1;
  CHECK(load(flipped) == BlobStatus::BadChecksum);
  CHECK(load(blob) == BlobStatus::Ok);
  CHECK(d->session.importOpen("not the passphrase", 18, &n) == OpenResult::WrongPassphrase);
  CHECK(d->session.importOpen(kPass.data(), kPass.size(), &n) == OpenResult::Ok && n == 4);
  d->session.importDiscard();
  CHECK(!d->session.importCommit(kPass.data(), kPass.size()));
  CHECK(f.ops == ops);
  CHECK(d->session.unlocked() && d->session.vault().count == 4);
}
