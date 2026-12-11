#pragma once

#include "core/tts_protocol.hpp"

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test {

struct Case {
    std::string_view suite;
    std::string_view name;
    void (*run)();
};

std::vector<Case>& cases();

inline ydi::Bytes configuration_reply(int volume, int speed, int pitch, int voice)
{
    ydi::Bytes result("\x5f\xa8\x03\x05\x08\x05\x03\x01\x01\x02\x00\x00\x00\x00\x00\x00\x00\x01", 18);
    result[3] = static_cast<char>(speed);
    result[4] = static_cast<char>(volume);
    result[5] = static_cast<char>(pitch);
    result[6] = static_cast<char>(voice);
    return result;
}

}

#define TEST(suite, name)                                                    \
    static void name();                                                      \
    static const bool name##_registered = [] {                               \
        test::cases().push_back({#suite, #name, &name});                       \
        return true;                                                        \
    }();                                                                     \
    static void name()

#define CHECK(...)                                                           \
    do {                                                                     \
        if (!(__VA_ARGS__))                                                  \
            throw std::runtime_error(__FILE__ ":" + std::to_string(__LINE__)  \
                                     + ": " #__VA_ARGS__);                   \
    } while (false)
