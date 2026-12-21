// A tiny test helper: TEST(name) { CHECK(...); } registers itself, atom::test::run() runs them all.
#pragma once
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace atom::test {

struct Case { const char* name; void (*body)(); };
inline std::vector<Case>& cases() { static std::vector<Case> all; return all; }
inline int failures = 0;
inline int skipped = 0;
struct Skip {};                                                 // thrown by a test that lacks something on this PC
struct Register { Register(const char* name, void (*body)()) { cases().push_back({name, body}); } };

template <class T>
std::string show(const T& value) {
    if constexpr (std::is_same_v<T, bool>) return value ? "true" : "false";
    else if constexpr (std::is_enum_v<T>) return std::to_string(static_cast<long long>(value));
    else if constexpr (std::is_arithmetic_v<T>) return std::to_string(value);
    else if constexpr (std::is_convertible_v<T, std::string_view>) return '"' + std::string(std::string_view(value)) + '"';
    else if constexpr (std::is_convertible_v<T, std::wstring_view>) {
        std::string out = "\"";
        for (const wchar_t c : std::wstring_view(value)) out += c < 0x80 ? std::string(1, static_cast<char>(c)) : "<" + std::to_string(c) + ">";
        return out + '"';
    } else return "(value)";
}

inline void fail(const char* file, int line, const std::string& what) {
    ++failures;
    std::printf("  %s(%d): %s\n", file, line, what.c_str());
}

// Runs the tests whose name contains argv[1] (all without it). Returns the exit code.
inline int run(int argc, char** argv) {
    const std::string_view filter = argc > 1 ? argv[1] : "";
    int ran = 0, broken = 0;
    for (const Case& test : cases()) {
        if (std::string_view(test.name).find(filter) == std::string_view::npos) continue;
        const int before = failures;
        const char* result = "ok  ";
        try {
            test.body();
        } catch (const Skip&) {
            ++skipped;
            result = "skip";
        }
        ++ran;
        broken += failures != before;
        std::printf("%s %s\n", failures == before ? result : "FAIL", test.name);
        std::fflush(stdout);
    }
    if (skipped) std::printf("%d tests, %d failed, %d skipped\n", ran, broken, skipped);
    else std::printf("%d tests, %d failed\n", ran, broken);
    return broken || !ran;
}

}  // namespace atom::test

#define TEST(name) \
    static void test_##name(); \
    static const atom::test::Register register_##name(#name, test_##name); \
    static void test_##name()
#define CHECK(condition) \
    do { if (!(condition)) atom::test::fail(__FILE__, __LINE__, "failed: " #condition); } while (false)
#define CHECK_EQ(actual, expected) \
    do { const auto& a_ = (actual); const auto& e_ = (expected); \
         if (!(a_ == e_)) atom::test::fail(__FILE__, __LINE__, #actual " is " + atom::test::show(a_) + ", expected " + atom::test::show(e_)); } while (false)
#define CHECK_NEAR(actual, expected, tolerance) \
    do { const double a_ = (actual), e_ = (expected); \
         if (!(std::abs(a_ - e_) <= (tolerance))) atom::test::fail(__FILE__, __LINE__, #actual " is " + atom::test::show(a_) + ", expected " + atom::test::show(e_)); } while (false)
// Stops the current test: use it before dereferencing something.
#define REQUIRE(condition) \
    do { if (!(condition)) { atom::test::fail(__FILE__, __LINE__, "failed: " #condition); return; } } while (false)
