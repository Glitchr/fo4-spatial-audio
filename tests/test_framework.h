#pragma once

#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fo4_test {

struct TestFailure : public std::runtime_error {
    explicit TestFailure(const std::string& msg) : std::runtime_error(msg) {}
};

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& Registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct TestRegistrar {
    TestRegistrar(const char* name, void (*fn)()) {
        Registry().push_back(TestCase{name, fn});
    }
};

inline void Fail(const char* file, int line, const std::string& msg) {
    std::ostringstream oss;
    oss << file << ":" << line << ": " << msg;
    throw TestFailure(oss.str());
}

template <typename A, typename B>
inline void RequireEq(const A& actual, const B& expected, const char* exprA, const char* exprB, const char* file, int line) {
    if (!(actual == expected)) {
        std::ostringstream oss;
        oss << "REQUIRE_EQ failed: " << exprA << " == " << exprB
            << " (actual=" << actual << ", expected=" << expected << ")";
        Fail(file, line, oss.str());
    }
}

inline void RequireNear(double actual, double expected, double tol, const char* exprA, const char* exprB, const char* file, int line) {
    if (!std::isfinite(actual) || !std::isfinite(expected) || std::fabs(actual - expected) > tol) {
        std::ostringstream oss;
        oss << std::setprecision(9)
            << "REQUIRE_NEAR failed: |" << exprA << " - " << exprB << "| <= " << tol
            << " (actual=" << actual << ", expected=" << expected << ", diff=" << std::fabs(actual - expected) << ")";
        Fail(file, line, oss.str());
    }
}

} // namespace fo4_test

#define TEST_CASE(name)                                                              \
    static void test_fn_##name();                                                    \
    static ::fo4_test::TestRegistrar test_reg_##name(#name, &test_fn_##name);        \
    static void test_fn_##name()

#define REQUIRE(cond)                                                                \
    do {                                                                             \
        if (!(cond)) {                                                               \
            ::fo4_test::Fail(__FILE__, __LINE__, "REQUIRE failed: " #cond);          \
        }                                                                            \
    } while (false)

#define REQUIRE_EQ(actual, expected)                                                 \
    ::fo4_test::RequireEq((actual), (expected), #actual, #expected, __FILE__, __LINE__)

#define REQUIRE_NEAR(actual, expected, tol)                                          \
    ::fo4_test::RequireNear(static_cast<double>(actual), static_cast<double>(expected), static_cast<double>(tol), #actual, #expected, __FILE__, __LINE__)
