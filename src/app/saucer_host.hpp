#pragma once

#include <string>

namespace ydi::app {

struct HostOptions {
    bool smoke_test = false;
    std::string demo_state;
};

int run_host(const HostOptions& options);

}
