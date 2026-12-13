#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace ydi::app {

struct HostOptions {
    bool smoke_test = false;
};

struct PortScanRequest {
    std::uint64_t generation = 0;
    bool bluetooth = false;
    std::string connected;

    bool update(bool include_bluetooth, std::string_view port, bool force = false)
    {
        if (!force && bluetooth == include_bluetooth && connected == port)
            return false;
        connected = port;
        bluetooth = include_bluetooth;
        ++generation;
        return true;
    }
};

int run_host(const HostOptions& options);

}
