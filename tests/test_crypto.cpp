#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../firmware/zerovault/src/crypto/blob.h"
#include "../firmware/zerovault/src/third_party/monocypher/monocypher.h"
#include "test.h"
#include "vectors/monocypher_vectors.h"

using Bytes = std::vector<uint8_t>;

static Bytes hex(const std::string& s) {
  Bytes out;
  for (size_t i = 0; i + 1 < s.size(); i += 2) {
    out.push_back(static_cast<uint8_t>(std::stoi(s.substr(i, 2), nullptr, 16)));
  }
  return out;
}

static uint32_t le32(const Bytes& b) {
  return static_cast<uint32_t>(b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24);
}

// RFC 9106 section 5.3.
TEST(argon2id_rfc9106) {
  const Bytes pass(32, 1), salt(16, 2), secret(8, 3), ad(12, 4);
  std::vector<uint64_t> work(32 * 128);
  uint8_t out[32];
  crypto_argon2(out, 32, work.data(), {CRYPTO_ARGON2_ID, 32, 3, 4},
                {pass.data(), salt.data(), 32, 16}, {secret.data(), ad.data(), 8, 12});
  CHECK(Bytes(out, out + 32) ==
        hex("0d640df58d78766c08c037a34a8b53c9d01ef0452d75b65eb52520e96b01e659"));
}

// draft-irtf-cfrg-xchacha-03, appendix A.3.1.
TEST(xchacha20poly1305_ietf_draft) {
  const std::string text =
      "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the "
      "future, sunscreen would be it.";
  const Bytes key = hex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
  const Bytes nonce = hex("404142434445464748494a4b4c4d4e4f5051525354555657");
  const Bytes ad = hex("50515253c0c1c2c3c4c5c6c7");
  const Bytes expected = hex(
      "bd6d179d3e83d43b9576579493c0e939572a1700252bfaccbed2902c21396cbb731c7f1b0b4aa6440bf3a82f"
      "4eda7e39ae64c6708c54c216cb96b72e1213b4522f8c9ba40db5d945b11b69b982c1bb9e3f3fac2bc369488f"
      "76b2383565d3fff921f9664c97637da9768812f615c68b13b52e");
  Bytes out(text.size());
  uint8_t mac[16];
  crypto_aead_lock(out.data(), mac, key.data(), nonce.data(), ad.data(), ad.size(),
                   reinterpret_cast<const uint8_t*>(text.data()), text.size());
  CHECK(out == expected);
  CHECK(Bytes(mac, mac + 16) == hex("c0875924c1c7987947deafd8780acf49"));
}

TEST(monocypher_argon2_vectors) {
  int n = 0;
  for (size_t i = 0; i + 9 <= nb_argon2_vectors; i += 9) {
    const char* const* v = argon2_vectors + i;
    const Bytes alg = hex(v[0]), blocks = hex(v[1]), passes = hex(v[2]), lanes = hex(v[3]);
    const Bytes pass = hex(v[4]), salt = hex(v[5]), key = hex(v[6]), ad = hex(v[7]), want = hex(v[8]);
    std::vector<uint64_t> work(size_t{le32(blocks)} * 128);
    Bytes out(want.size());
    crypto_argon2(out.data(), static_cast<uint32_t>(out.size()), work.data(),
                  {le32(alg), le32(blocks), le32(passes), le32(lanes)},
                  {pass.data(), salt.data(), static_cast<uint32_t>(pass.size()),
                   static_cast<uint32_t>(salt.size())},
                  {key.data(), ad.data(), static_cast<uint32_t>(key.size()),
                   static_cast<uint32_t>(ad.size())});
    CHECK(out == want);
    n++;
  }
  CHECK(n == 28);
}

TEST(monocypher_aead_vectors) {
  int n = 0;
  for (size_t i = 0; i + 5 <= nb_aead_ietf_vectors; i += 5) {
    const char* const* v = aead_ietf_vectors + i;
    const Bytes key = hex(v[0]), nonce = hex(v[1]), ad = hex(v[2]), text = hex(v[3]), want = hex(v[4]);
    // Upstream order: MAC first, then ciphertext.
    Bytes out(16 + text.size());
    crypto_aead_lock(out.data() + 16, out.data(), key.data(), nonce.data(), ad.data(), ad.size(),
                     text.data(), text.size());
    CHECK(out == want);
    n++;
  }
  CHECK(n == 320);
}

using namespace zv;

TEST(derive_key_matches_monocypher_and_checks_bounds) {
  std::vector<uint64_t> work(kKdfWorkSize / 8);
  const uint8_t salt[16] = {1, 2, 3};
  uint8_t a[32], b[32];
  CHECK(deriveKey(a, "correct horse", 13, salt, {128, 2}, work.data()));
  crypto_argon2(b, 32, work.data(), {CRYPTO_ARGON2_ID, 128, 2, 1},
                {reinterpret_cast<const uint8_t*>("correct horse"), salt, 13, 16},
                crypto_argon2_no_extras);
  CHECK(std::memcmp(a, b, 32) == 0);
  bool clean = true;
  for (uint64_t w : work) clean = clean && w == 0;
  CHECK(clean);  // the work area is wiped

  for (KdfParams bad : {KdfParams{0, 3}, {7, 3}, {129, 3}, {0xFFFFFFFF, 3}, {128, 0}, {128, 401},
                        {128, 0xFFFFFFFF}}) {
    CHECK(!kdfParamsOk(bad));
    std::memset(a, 0xAA, 32);
    CHECK(!deriveKey(a, "x", 1, salt, bad, work.data()));
    CHECK(a[0] == 0 && a[31] == 0);
  }
}

TEST(choose_passes_is_bounded) {
  CHECK(choosePasses(3, 180000) == 25);        // 60 ms a pass
  CHECK(choosePasses(3, 0) == kKdfMaxPasses);  // broken timer
  CHECK(choosePasses(3, 0xFFFFFFFF) == kKdfNewMinPasses);
}

static std::vector<uint8_t> sealed(size_t plain, uint8_t keyByte) {
  std::vector<uint8_t> buf(kBlobOverhead + plain, 0x5A);
  uint8_t key[32];
  std::memset(key, keyByte, 32);
  Header h = {};
  h.kdf = {128, 8};
  h.seq = 77;
  const uint8_t r[16] = {9};
  CHECK(sealBlob(buf.data(), plain, key, h, r) == buf.size());
  return buf;
}

TEST(blob_round_trip_and_wrong_key) {
  auto buf = sealed(2048, 1);
  Header h = {};
  size_t total = 0;
  CHECK(inspectBlob(buf.data(), buf.size(), &h, &total) == BlobStatus::Ok);
  CHECK(total == buf.size() && h.seq == 77 && h.kdf.passes == 8 && h.cipherLen == 2048);
  uint8_t key[32];
  std::memset(key, 1, 32);
  std::vector<uint8_t> plain(2048);
  CHECK(openBlob(buf.data(), h, key, plain.data()));
  CHECK(plain == std::vector<uint8_t>(2048, 0x5A));
  key[31] ^= 1;
  CHECK(!openBlob(buf.data(), h, key, plain.data()));
  CHECK(plain == std::vector<uint8_t>(2048, 0));
}

// Every single-bit flip must be caught by the checksum, and also by the header
// checks or MAC when an attacker recomputes the checksum.
TEST(blob_detects_every_flipped_bit) {
  const auto good = sealed(1024, 3);
  uint8_t key[32];
  std::memset(key, 3, 32);
  std::vector<uint8_t> plain(kPlainMax);
  for (size_t bit = 0; bit < good.size() * 8; bit++) {
    auto bad = good;
    bad[bit / 8] ^= static_cast<uint8_t>(1u << (bit % 8));
    if (inspectBlob(bad.data(), bad.size(), nullptr, nullptr) == BlobStatus::Ok) CHECK(false);
    if (bit / 8 >= good.size() - kChecksumSize) continue;
    crypto_blake2b(bad.data() + bad.size() - 32, 32, bad.data(), bad.size() - 32);
    Header h = {};
    if (inspectBlob(bad.data(), bad.size(), &h, nullptr) == BlobStatus::Ok &&
        openBlob(bad.data(), h, key, plain.data())) {
      CHECK(false);
    }
  }
  CHECK(true);
}

TEST(blob_rejects_hostile_headers) {
  const auto good = sealed(1024, 3);
  const auto with = [&good](size_t off, uint32_t v, size_t n) {
    auto b = good;
    for (size_t i = 0; i < n; i++) b[off + i] = static_cast<uint8_t>(v >> (8 * i));
    crypto_blake2b(b.data() + b.size() - 32, 32, b.data(), b.size() - 32);
    return inspectBlob(b.data(), b.size(), nullptr, nullptr);
  };
  CHECK(with(4, 1, 1) == BlobStatus::Ok);
  CHECK(with(4, 2, 1) == BlobStatus::Unsupported);
  CHECK(with(5, 9, 1) == BlobStatus::Unsupported);
  CHECK(with(6, 4, 1) == BlobStatus::Unsupported);
  CHECK(with(7, 1, 1) == BlobStatus::Ok);  // the no-PIN flag; the MAC still covers it
  CHECK(with(7, 2, 1) == BlobStatus::Malformed);
  for (uint32_t blocks : {0u, 7u, 129u, 0xFFFFFFFFu}) CHECK(with(8, blocks, 4) == BlobStatus::Malformed);
  for (uint32_t passes : {0u, 401u, 0xFFFFFFFFu}) CHECK(with(12, passes, 4) == BlobStatus::Malformed);
  CHECK(with(32, 78, 4) == BlobStatus::Malformed);  // seq must match the nonce
  for (uint32_t len : {0u, 1u, 1023u, 1025u, 2048u, 26624u, 0xFFFFFC00u}) {
    CHECK(with(64, len, 4) == BlobStatus::Malformed);
  }
  CHECK(with(79, 1, 1) == BlobStatus::Malformed);
  for (size_t n = 0; n < good.size(); n++) {
    const std::vector<uint8_t> cut(good.begin(), good.begin() + static_cast<long>(n));
    if (inspectBlob(cut.data(), n, nullptr, nullptr) == BlobStatus::Ok) CHECK(false);
  }
}
