#pragma once

namespace ydi::app {

struct HostOptions {
    bool smoke_test = false;
};

int run_host(const HostOptions& options);

}
