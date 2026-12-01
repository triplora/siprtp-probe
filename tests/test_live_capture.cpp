#include "siprtp/live_capture.hpp"
#include <catch2/catch_test_macros.hpp>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <thread>

TEST_CASE("live capture counts loopback UDP traffic (requires root)") {
    siprtp::LiveCapture cap;
    if (!cap.open("lo")) SKIP("requires CAP_NET_RAW (run ctest as root)");

    std::thread sender([] {
        const int s = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(9999);
        dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        for (int i = 0; i < 50; ++i) {
            ::sendto(s, "x", 1, 0, reinterpret_cast<sockaddr*>(&dst), sizeof(dst));
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        ::close(s);
    });

    uint64_t n = 0;
    n = cap.run([&](const siprtp::CapturedPacket&) { ++n; }, 800);
    sender.join();
    cap.close();
    CHECK(n >= 50);
}
