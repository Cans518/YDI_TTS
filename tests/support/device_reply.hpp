#pragma once

#include "core/tts_protocol.hpp"

namespace test {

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
