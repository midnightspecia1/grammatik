#pragma once
// Minimal self-contained test harness (no external dependencies).
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace gktest {
struct Case { const char* name; std::function<void()> fn; };
inline std::vector<Case>& registry() { static std::vector<Case> r; return r; }
inline int& failures() { static int f = 0; return f; }
struct Registrar { Registrar(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); } };
std::string show(const std::u16string& s);
inline std::string show(const std::string& s) { return s; }
template <typename T> std::string show(const T& v) { return std::to_string(v); }
} // namespace gktest

#define GK_CAT2(a, b) a##b
#define GK_CAT(a, b) GK_CAT2(a, b)
#define TEST_CASE(name)                                                                  \
    static void GK_CAT(gk_test_, __LINE__)();                                            \
    static gktest::Registrar GK_CAT(gk_reg_, __LINE__)(name, GK_CAT(gk_test_, __LINE__)); \
    static void GK_CAT(gk_test_, __LINE__)()

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            ++gktest::failures();                                                      \
            std::printf("  %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond);     \
        }                                                                              \
    } while (0)

#define CHECK_EQ(a, b)                                                                                 \
    do {                                                                                               \
        auto&& _va = (a);                                                                              \
        auto&& _vb = (b);                                                                              \
        if (!(_va == _vb)) {                                                                           \
            ++gktest::failures();                                                                      \
            std::printf("  %s:%d: CHECK_EQ(%s, %s) failed: [%s] vs [%s]\n", __FILE__, __LINE__, #a, #b, \
                        gktest::show(_va).c_str(), gktest::show(_vb).c_str());                         \
        }                                                                                              \
    } while (0)
