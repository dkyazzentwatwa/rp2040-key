// The unlocked vault and every operation that touches keys or flash.
// Nothing here talks to the terminal.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "../entropy/entropy.h"
#include "../vault/vault.h"
#include "storage.h"

namespace zv {

enum class OpenResult : uint8_t { Ok, WrongPassphrase, Unreadable };

class Session {
 public:
  Session(VaultStore& store, Rng& rng, Platform& hw) : store_(store), rng_(rng), hw_(hw) {}

  Vault& vault() { return s_.vault; }
  bool unlocked() const { return unlocked_; }
  const Header& header() const { return header_; }
  bool hasPin() const { return !header_.noPin; }  // while unlocked

  // An empty passphrase means no PIN: anyone can open the vault.

  // First run: an empty vault under a new passphrase, written to both slots.
  bool create(const char* pass, size_t n);
  // Opens the current slot and refreshes the stored random seed.
  // `seedSaved` reports whether that refresh reached flash.
  OpenResult unlock(const char* pass, size_t n, bool* seedSaved);
  // Checks a passphrase against the key in use.
  bool checkPassphrase(const char* pass, size_t n);
  // Encrypts and stores the vault as it is in RAM.
  bool save();
  // New salt, new key, both slots rewritten.
  bool changePassphrase(const char* pass, size_t n);

  // Restore, in steps. The blob goes into importBuffer() first.
  uint8_t* importBuffer() { return s_.blob; }
  BlobStatus importCheck(size_t n);
  bool importNeedsPin() const { return importNeedsPin_; }  // after importCheck()
  // Decrypts and fully validates. Nothing is replaced yet.
  OpenResult importOpen(const char* pass, size_t n, uint16_t* entries);
  // Replaces the vault, under a fresh key derived from the same passphrase.
  bool importCommit(const char* pass, size_t n);
  void importDiscard();

  // Wipes every secret held here. Safe to call at any time.
  void lock();

 private:
  void derive(uint8_t key[kKeySize], const char* pass, size_t n, const Header& h);
  void newKey(const char* pass, size_t n);
  size_t seal();
  bool opensInRam();
  bool store(bool bothSlots);
  uint32_t calibrate();

  VaultStore& store_;
  Rng& rng_;
  Platform& hw_;
  bool unlocked_ = false;
  Header header_ = {};
  size_t importLen_ = 0;
  bool importNeedsPin_ = true;
  uint32_t calibratedPasses_ = 0;

  // Everything secret, in one object so one call clears it all.
  struct Secrets {
    alignas(8) uint8_t arena[kKdfWorkSize];  // Argon2 work area, or staging
    alignas(8) uint8_t blob[kBlobMax];
    Vault vault;
    uint8_t key[kKeySize];
  } s_ = {};
  static_assert(sizeof(Vault) <= kKdfWorkSize);
};

}  // namespace zv
