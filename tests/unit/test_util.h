// Minimal self-contained C++ test harness (no external test framework).
#pragma once

#include <cstdio>
#include <exception>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace lwtest {

struct TestCase {
    std::string name;
    void (*fn)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

struct Failure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

inline int& check_count() {
    static int n = 0;
    return n;
}

template <typename T>
inline std::string to_str(const T& v) {
    std::ostringstream os;
    os << v;
    return os.str();
}
inline std::string to_str(const std::string& v) { return "\"" + v + "\""; }
inline std::string to_str(bool v) { return v ? "true" : "false"; }

} // namespace lwtest

#define LW_TEST(name)                                                          \
    static void lw_test_##name();                                              \
    static ::lwtest::Registrar lw_reg_##name(#name, lw_test_##name);           \
    static void lw_test_##name()

#define LW_CHECK(cond)                                                         \
    do {                                                                       \
        ::lwtest::check_count()++;                                             \
        if (!(cond)) {                                                         \
            std::ostringstream _os;                                            \
            _os << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond;   \
            throw ::lwtest::Failure(_os.str());                                \
        }                                                                      \
    } while (0)

#define LW_CHECK_EQ(a, b)                                                      \
    do {                                                                       \
        ::lwtest::check_count()++;                                             \
        auto _a = (a);                                                         \
        auto _b = (b);                                                         \
        if (!(_a == _b)) {                                                     \
            std::ostringstream _os;                                            \
            _os << __FILE__ << ":" << __LINE__ << ": expected " << #a << " == " << #b \
                << " but got [" << ::lwtest::to_str(_a) << "] vs [" << ::lwtest::to_str(_b) << "]"; \
            throw ::lwtest::Failure(_os.str());                                \
        }                                                                      \
    } while (0)

#define LW_CHECK_THROWS(expr)                                                  \
    do {                                                                       \
        ::lwtest::check_count()++;                                             \
        bool _threw = false;                                                   \
        try {                                                                  \
            (void)(expr);                                                      \
        } catch (const std::exception&) {                                      \
            _threw = true;                                                     \
        }                                                                      \
        if (!_threw) {                                                         \
            std::ostringstream _os;                                            \
            _os << __FILE__ << ":" << __LINE__ << ": expected exception from " #expr; \
            throw ::lwtest::Failure(_os.str());                                \
        }                                                                      \
    } while (0)
