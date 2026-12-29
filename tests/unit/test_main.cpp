#include "test_util.h"

#include <cstring>

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int passed = 0, failed = 0;
    for (const auto& tc : lwtest::registry()) {
        if (filter && std::strstr(tc.name.c_str(), filter) == nullptr) continue;
        try {
            tc.fn();
            ++passed;
            std::printf("ok   %s\n", tc.name.c_str());
        } catch (const std::exception& e) {
            ++failed;
            std::printf("FAIL %s\n     %s\n", tc.name.c_str(), e.what());
        } catch (...) {
            ++failed;
            std::printf("FAIL %s (unknown exception)\n", tc.name.c_str());
        }
    }
    std::printf("\n%d passed, %d failed", passed, failed);
    if (passed + failed == 0) {
        std::printf(" (no tests matched)");
        return 1;
    }
    std::printf(" (%d checks)\n", lwtest::check_count());
    return failed == 0 ? 0 : 1;
}
