#include "unix/serial.hpp"
#include <doctest/doctest.h>
#include <cstdlib>

TEST_CASE("POSIX serial preserves binary bytes and write IDs" * doctest::test_suite("platform"))
{
    const int master = posix_openpt(O_RDWR | O_NOCTTY);
    REQUIRE(master >= 0);
    REQUIRE(grantpt(master) == 0);
    REQUIRE(unlockpt(master) == 0);
    auto name = ptsname(master);
    REQUIRE(name != nullptr);
    ydi::Serial port;
    REQUIRE(port.open(name, {}));
    ydi::Serial competing;
    CHECK_FALSE(competing.open(name, {}));
    const auto frame = ydi::status_query_frame();
    REQUIRE(port.write(frame, 17) == 4);
    pollfd fd{master, POLLIN, 0};
    REQUIRE(poll(&fd, 1, 1000) == 1);
    char data[4];
    REQUIRE(read(master, data, sizeof data) == 4);
    CHECK(std::string(data, 4) == frame);
    REQUIRE(write(master, "\x41", 1) == 1);
    bool notified = false;
    port.set_event_handler([&](auto e) { notified = e == ydi::ISerialTransport::Event::Readable; });
    for (int i = 0; !notified && i < 100; ++i) {
        usleep(1000);
        port.tick();
    }
    port.set_event_handler({});
    REQUIRE(notified);
    auto batches = port.read_available();
    REQUIRE(batches.size() == 1);
    CHECK(batches.front().after_write == 17);
    CHECK(batches.front().bytes == "A");
    port.close();
    CHECK(port.write(frame, 18) < 0);
    CHECK(port.read_available().empty());
    REQUIRE(competing.open(name, {}));
    competing.close();
    close(master);
}
