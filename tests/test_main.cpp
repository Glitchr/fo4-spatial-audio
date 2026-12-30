#include "test_framework.h"

#include <exception>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    std::string filter;
    if (argc > 1 && argv[1] != nullptr) {
        filter = argv[1];
    }

    int passed = 0;
    int failed = 0;
    int skipped = 0;

    for (const auto& tc : fo4_test::Registry()) {
        if (!filter.empty() && std::string(tc.name).find(filter) == std::string::npos) {
            ++skipped;
            continue;
        }
        try {
            tc.fn();
            ++passed;
            std::cout << "[PASS] " << tc.name << "\n";
        } catch (const fo4_test::TestFailure& ex) {
            ++failed;
            std::cerr << "[FAIL] " << tc.name << "\n  " << ex.what() << "\n";
        } catch (const std::exception& ex) {
            ++failed;
            std::cerr << "[ERROR] " << tc.name << "\n  unhandled std::exception: " << ex.what() << "\n";
        } catch (...) {
            ++failed;
            std::cerr << "[ERROR] " << tc.name << "\n  unhandled unknown exception\n";
        }
    }

    std::cout << "Summary: " << passed << " passed, " << failed << " failed";
    if (skipped > 0) {
        std::cout << ", " << skipped << " skipped";
    }
    std::cout << "\n";

    return (failed == 0 && passed > 0) ? 0 : 1;
}
