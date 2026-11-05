#include <cstdio>

#include "test.h"

int main() {
  int failedCases = 0;
  for (const auto& c : test::cases()) {
    const int before = test::failures();
    c.fn();
    const bool ok = test::failures() == before;
    if (!ok) ++failedCases;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", c.name);
  }
  std::printf("\n%zu tests, %d failed, %d failed checks\n", test::cases().size(),
              failedCases, test::failures());
  return failedCases ? 1 : 0;
}
