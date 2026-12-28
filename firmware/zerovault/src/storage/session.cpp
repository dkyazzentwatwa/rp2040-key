#include "session.h"

#include <string.h>

#include <new>
#include <type_traits>

namespace zv {
namespace {

constexpr uint8_t kTagSeed = 3;

// Keeps the LED running while the main loop is blocked.
class BusyScope {
 public:
  BusyScope(Platform& hw, Busy why) : hw_(hw) { hw_.busyBegin(why); }
  ~BusyScope() { hw_.busyEnd(); }
  BusyScope(const BusyScope&) = delete;
  BusyScope& operator=(const BusyScope&) = delete;

 private:
  Platform& hw_;
};

}  // namespace

static_assert(std::is_trivially_copyable_v<Vault>);

void Session::derive(uint8_t key[kKeySize], const char* pass, size_t n, const Header& h) {
  BusyScope busy(hw_, Busy::Deriving);
  deriveKey(key, pass, n, h.salt, h.kdf, s_.arena);
}

uint32_t Session::calibrate() {
  if (calibratedPasses_ == 0) {
    constexpr uint32_t kTrial = 3;
    const uint8_t salt[kSaltSize] = {};
    uint8_t key[kKeySize];
    BusyScope busy(hw_, Busy::Deriving);
    const uint32_t start = hw_.micros();
    deriveKey(key, "calibration", 11, salt, KdfParams{kKdfNewBlocks, kTrial}, s_.arena);
    calibratedPasses_ = choosePasses(kTrial, hw_.micros() - start);
  }
  return calibratedPasses_;
}

void Session::newKey(const char* pass, size_t n) {
  rng_.gather();
  header_.noPin = n == 0;
  header_.kdf = n == 0 ? kKdfNoPin : KdfParams{kKdfNewBlocks, calibrate()};
  rng_.bytes(header_.salt, kSaltSize);
  derive(s_.key, pass, n, header_);
}

size_t Session::seal() {
  const size_t plain = s_.vault.serialize(s_.blob + kHeaderSize);
  uint8_t random16[16];
  rng_.bytes(random16, sizeof random16);
  header_.seq++;
  return sealBlob(s_.blob, plain, s_.key, header_, random16);
}

bool Session::opensInRam() {
  const bool ok = openBlob(s_.blob, header_, s_.key, s_.arena);
  wipe(s_.arena, kPlainMax);
  return ok;
}

bool Session::store(bool bothSlots) {
  BusyScope busy(hw_, Busy::Saving);
  const size_t n = seal();
  // Prove the blob decrypts before it can replace anything. commit() then
  // proves flash holds exactly these bytes.
  bool ok = opensInRam() && store_.commit(s_.blob, n);
  if (ok && bothSlots) ok = store_.scrubOther(s_.blob, n);
  wipe(s_.blob, sizeof s_.blob);
  return ok;
}

bool Session::create(const char* pass, size_t n) {
  header_ = {};
  newKey(pass, n);
  s_.vault.init();
  rng_.bytes(s_.vault.seed, kSeedSize);
  unlocked_ = store(true);
  if (!unlocked_) lock();
  return unlocked_;
}

OpenResult Session::unlock(const char* pass, size_t n, bool* seedSaved) {
  if (store_.state() != StoreState::Ready) return OpenResult::Unreadable;
  header_ = store_.header();
  derive(s_.key, pass, n, header_);
  if (!openBlob(store_.blob(), header_, s_.key, s_.arena)) {
    lock();
    return OpenResult::WrongPassphrase;
  }
  const bool ok = s_.vault.deserialize(s_.arena, header_.cipherLen);
  wipe(s_.arena, kPlainMax);
  if (!ok) {
    lock();
    return OpenResult::Unreadable;
  }
  unlocked_ = true;
  rng_.mix(kTagSeed, s_.vault.seed, kSeedSize);
  rng_.bytes(s_.vault.seed, kSeedSize);
  // This save lands on the other slot, so it also finishes a passphrase change
  // that lost power before its second slot was rewritten.
  *seedSaved = store(false);
  return OpenResult::Ok;
}

bool Session::checkPassphrase(const char* pass, size_t n) {
  uint8_t key[kKeySize];
  derive(key, pass, n, header_);
  uint8_t diff = 0;
  for (size_t i = 0; i < kKeySize; i++) diff |= static_cast<uint8_t>(key[i] ^ s_.key[i]);
  wipe(key, sizeof key);
  return diff == 0;
}

bool Session::save() { return unlocked_ && store(false); }

bool Session::changePassphrase(const char* pass, size_t n) {
  if (!unlocked_) return false;
  newKey(pass, n);
  return store(true);
}

BlobStatus Session::importCheck(size_t n) {
  importLen_ = 0;
  size_t total = 0;
  Header h = {};
  const BlobStatus s = inspectBlob(s_.blob, n, &h, &total);
  if (s != BlobStatus::Ok) return s;
  if (total != n) return BlobStatus::Malformed;
  importLen_ = h.cipherLen;
  importNeedsPin_ = !h.noPin;
  return s;
}

OpenResult Session::importOpen(const char* pass, size_t n, uint16_t* entries) {
  Header h = {};
  if (importLen_ == 0 || inspectBlob(s_.blob, sizeof s_.blob, &h, nullptr) != BlobStatus::Ok) {
    return OpenResult::Unreadable;
  }
  uint8_t key[kKeySize];
  derive(key, pass, n, h);
  // Decrypt to the arena first: a wrong passphrase must leave the blob intact
  // so the user can try again.
  const bool opened = openBlob(s_.blob, h, key, s_.arena);
  wipe(key, sizeof key);
  if (!opened) return OpenResult::WrongPassphrase;
  memcpy(s_.blob, s_.arena, importLen_);
  // Parse into a spare vault, purely to validate.
  Vault* spare = new (s_.arena) Vault;
  const bool valid = spare->deserialize(s_.blob, importLen_);
  *entries = spare->count;
  wipe(s_.arena, sizeof(Vault));
  if (!valid) {
    importDiscard();
    return OpenResult::Unreadable;
  }
  return OpenResult::Ok;
}

bool Session::importCommit(const char* pass, size_t n) {
  if (importLen_ == 0) return false;
  const uint64_t current = store_.state() == StoreState::Ready ? store_.header().seq : 0;
  if (!s_.vault.deserialize(s_.blob, importLen_)) return false;
  importLen_ = 0;
  rng_.mix(kTagSeed, s_.vault.seed, kSeedSize);
  rng_.bytes(s_.vault.seed, kSeedSize);
  newKey(pass, n);
  header_.seq = current;
  unlocked_ = store(true);
  if (!unlocked_) lock();
  return unlocked_;
}

void Session::importDiscard() {
  importLen_ = 0;
  wipe(s_.blob, sizeof s_.blob);
}

void Session::lock() {
  wipeObj(s_);
  unlocked_ = false;
  importLen_ = 0;
  header_ = {};
}

}  // namespace zv
