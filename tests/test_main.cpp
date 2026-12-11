#include "support/test.hpp"

#include <iostream>

static_assert(__cplusplus >= 202302L);

std::vector<test::Case>& test::cases()
{
    static std::vector<Case> all;
    return all;
}

int main(int argc, char** argv)
{
    const std::string_view suite = argc > 1 ? argv[1] : "";
    int passed = 0;
    int failed = 0;
    for (const auto& test : test::cases()) {
        if (!suite.empty() && test.suite != suite)
            continue;
        try {
            test.run();
            ++passed;
            std::cout << "[PASS] " << test.suite << '.' << test.name << '\n';
        } catch (const std::exception& error) {
            ++failed;
            std::cerr << "[FAIL] " << test.suite << '.' << test.name << " - " << error.what() << '\n';
        }
    }
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed == 0 && passed != 0 ? 0 : 1;
}
