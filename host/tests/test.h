#pragma once
#include <cstdio>
#include <vector>

// Small test harness so the host build needs nothing beyond a compiler.
namespace test {

struct Case {
  const char* name;
  void (*fn)();
};

inline std::vector<Case>& cases() {
  static std::vector<Case> c;
  return c;
}
inline int& failures() {
  static int f = 0;
  return f;
}
struct Register {
  Register(const char* name, void (*fn)()) { cases().push_back({name, fn}); }
};

}  // namespace test

#define TEST(name)                                     \
  static void test_##name();                           \
  static test::Register reg_##name(#name, test_##name); \
  static void test_##name()

#define CHECK(cond)                                                       \
  do {                                                                    \
    if (!(cond)) {                                                        \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
      ++test::failures();                                                 \
    }                                                                     \
  } while (0)

#define CHECK_EQ(a, b)                                                    \
  do {                                                                    \
    const long long a_ = static_cast<long long>(a);                       \
    const long long b_ = static_cast<long long>(b);                       \
    if (a_ != b_) {                                                       \
      std::printf("  FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__,    \
                  __LINE__, #a, #b, a_, b_);                              \
      ++test::failures();                                                 \
    }                                                                     \
  } while (0)
