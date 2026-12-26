#include <chrono>
#include <cstring>

#include "test.h"

int gFailures = 0;
long gChecks = 0;
std::vector<TestCase>& tests() {
  static std::vector<TestCase> t;
  return t;
}

// Optional argument: run only tests whose name contains it.
int main(int argc, char** argv) {
  int ran = 0, failed = 0;
  for (const auto& t : tests()) {
    if (argc > 1 && !std::strstr(t.name, argv[1])) continue;
    const int before = gFailures;
    const auto start = std::chrono::steady_clock::now();
    t.fn();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start).count();
    const bool ok = gFailures == before;
    std::printf("%s %s (%lld ms)\n", ok ? "ok  " : "FAIL", t.name, static_cast<long long>(ms));
    ran++;
    failed += !ok;
  }
  std::printf("\n%d tests, %d failed, %ld checks\n", ran, failed, gChecks);
  return failed || !ran ? 1 : 0;
}
