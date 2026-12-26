// Minimal test harness: no dependencies.
#pragma once
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

struct TestCase {
  const char* name;
  std::function<void()> fn;
};
std::vector<TestCase>& tests();
extern int gFailures;
extern long gChecks;

struct Register {
  Register(const char* n, std::function<void()> f) { tests().push_back({n, std::move(f)}); }
};

#define TEST(id)                                   \
  static void test_##id();                         \
  static const Register reg_##id{#id, test_##id};  \
  static void test_##id()

#define CHECK(c)                                                       \
  do {                                                                 \
    gChecks++;                                                         \
    if (!(c)) {                                                        \
      gFailures++;                                                     \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);       \
    }                                                                  \
  } while (0)
