#pragma once

#include <filesystem>
#include <string>

namespace ydi::app {

struct HostOptions {
    bool smoke_test = false;
    bool mock_mode = false;
    std::string demo_state;
    std::filesystem::path screenshot;
};

int run_host(const HostOptions& options);

}
