#include <map>
#include <set>

#include "../firmware/zerovault/src/wordlist/wordlist.h"
#include "fakes.h"
#include "test.h"

using namespace zv;

TEST(rng_uniform_has_no_modulo_bias) {
  FakePlatform hw;
  Rng rng(hw);
  // With 40000 of 65536 values, `v % n` would make the low 25536 results twice
  // as likely: their share would be 78% rather than 64%.
  const uint32_t n = 40000;
  int low = 0;
  const int draws = 40000;
  for (int i = 0; i < draws; i++) {
    const uint32_t v = rng.uniform(n);
    if (v >= n) CHECK(false);
    low += v < 25536;
  }
  const double share = double(low) / draws;
  CHECK(share > 0.625 && share < 0.652);
  // Chi-squared over a password-sized range.
  std::vector<int> count(90);
  for (int i = 0; i < 90000; i++) count[rng.uniform(90)]++;
  double chi = 0;
  for (int c : count) chi += (c - 1000.0) * (c - 1000.0) / 1000.0;
  CHECK(chi < 140);  // 89 degrees of freedom, p < 0.001 above 136
  CHECK(rng.uniform(1) == 0);
  CHECK(rng.uniform(65536) < 65536);
}

TEST(rng_output_depends_on_every_input) {
  std::set<std::string> seen;
  for (int kind = 0; kind < 5; kind++) {
    FakePlatform hw;
    Rng rng(hw);
    if (kind == 1) rng.mix(9, "a", 1);
    if (kind == 2) rng.mix(8, "a", 1);
    if (kind == 3) rng.typed('a', 5);
    if (kind == 4) rng.typed('a', 6);
    char out[32];
    rng.bytes(out, sizeof out);
    seen.insert(std::string(out, sizeof out));
  }
  CHECK(seen.size() == 5);
  // Even with identical noise, output never repeats.
  FakePlatform hw;
  Rng rng(hw);
  std::set<std::string> blocks;
  for (int i = 0; i < 1000; i++) {
    hw.rnd.seed(1);
    char out[16];
    rng.bytes(out, sizeof out);
    blocks.insert(std::string(out, sizeof out));
  }
  CHECK(blocks.size() == 1000);
}

TEST(typing_credit_is_conservative) {
  const auto bits = [](const std::string& s) { return estimateLineBits(s.data(), s.size()); };
  CHECK(bits("") == 0);
  CHECK(bits("aaaaaaaaaaaaaaaaaaaa") <= 1);
  CHECK(bits("abababababababab") <= 2);
  CHECK(bits("abcdefghijklmnopqrstuvwxyz") <= 3);
  CHECK(bits("9876543210") <= 3);
  CHECK(bits("kd83hflq0x7gnw2") >= 12);

  FakePlatform hw;
  Rng rng(hw);
  const std::string line = "fj39dkw0qpzmx7ty4hgbv2ncl5rae8s1u";
  CHECK(rng.creditLine(line.data(), line.size()) == kEntropyMaxBitsPerLine);
  CHECK(rng.creditLine(line.data(), line.size()) == 0);  // repeats earn nothing
  CHECK(!rng.userReady());
  int lines = 1;
  std::mt19937 r(5);
  while (!rng.userReady()) {
    std::string s;
    for (int i = 0; i < 40; i++) s += static_cast<char>('a' + r() % 26);
    rng.creditLine(s.data(), s.size());
    lines++;
  }
  CHECK(lines >= 6);
}

TEST(generated_passwords) {
  FakePlatform hw;
  Rng rng(hw);
  char alphabet[96], out[kGenMax + 1];
  for (bool symbols : {true, false}) {
    for (bool ambiguous : {true, false}) {
      PasswordOptions o;
      o.symbols = symbols;
      o.ambiguous = ambiguous;
      const std::string set(alphabet, passwordAlphabet(o, alphabet));
      CHECK(std::set<char>(set.begin(), set.end()).size() == set.size());
      CHECK(set.size() == 62u + (symbols ? 28u : 0u) - (ambiguous ? 0u : symbols ? 6u : 5u));
      std::set<char> used;
      for (size_t len : {kGenMin, size_t{20}, kGenMax}) {
        o.length = len;
        for (int i = 0; i < 40; i++) {
          generatePassword(rng, o, out);
          const std::string p = out;
          CHECK(p.size() == len);
          CHECK(p.find_first_not_of(set) == std::string::npos);
          CHECK(p.find_first_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos);
          CHECK(p.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string::npos);
          CHECK(p.find_first_of("0123456789") != std::string::npos);
          used.insert(p.begin(), p.end());
        }
      }
      CHECK(used.size() == set.size());
    }
  }
}

TEST(wordlist_and_phrases) {
  CHECK(kWordOffset[0] == 0 && kWordOffset[kWordCount] == std::strlen(kWordText));
  std::set<std::string> words;
  for (size_t i = 0; i < kWordCount; i++) {
    const std::string w(kWordText + kWordOffset[i], kWordText + kWordOffset[i + 1]);
    CHECK(w.size() >= 3 && w.size() <= kWordMaxLen);
    words.insert(w);
  }
  CHECK(words.size() == 7776);
  CHECK(words.count("abacus") && words.count("zoom") && words.count("yo-yo"));

  FakePlatform hw;
  Rng rng(hw);
  char out[kPhraseBufSize];
  for (size_t n = kPhraseMin; n <= kPhraseMax; n++) {
    CHECK(generatePhrase(rng, n, out) == std::strlen(out));
    size_t found = 0;
    std::string s = std::string(out) + " ", w;
    for (char c : s) {
      if (c != ' ') {
        w += c;
        continue;
      }
      found += words.count(w);
      w.clear();
    }
    CHECK(found == n);
  }
}

// Typed bytes are mixed in batches. Every one must count, and none may linger.
TEST(typed_samples_are_mixed_and_cleared) {
  const auto output = [](const std::string& keys, uint32_t t) {
    FakePlatform hw;
    zv::Rng r(hw);
    for (char c : keys) r.typed(static_cast<uint8_t>(c), t);
    uint8_t out[16];
    r.bytes(out, sizeof out);
    return std::string(reinterpret_cast<char*>(out), sizeof out);
  };
  for (size_t n : {1u, 23u, 24u, 25u, 60u}) {
    const std::string keys(n, 'a');
    CHECK(output(keys, 5) == output(keys, 5));  // the fake hardware repeats itself
    for (size_t i = 0; i < n; i++) {
      std::string other = keys;
      other[i] = 'b';
      CHECK(output(other, 5) != output(keys, 5));
    }
    CHECK(output(keys, 6) != output(keys, 5));
    CHECK(output(keys + "a", 5) != output(keys, 5));
  }
  FakePlatform hw;
  zv::Rng r(hw);
  const std::string sample = "Q\x01\x02\x03\x04";
  const auto holds = [&] {
    return std::string(reinterpret_cast<const char*>(&r), sizeof r).find(sample) != std::string::npos;
  };
  for (int i = 0; i < 10; i++) r.typed('Q', 0x04030201);
  CHECK(holds());
  r.flushTyped();
  CHECK(!holds());
}
