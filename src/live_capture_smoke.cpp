#include "siprtp/live_capture.hpp"
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: live_capture_smoke <iface> <ms>\n");
        return 2;
    }
    siprtp::LiveCapture cap;
    if (!cap.open(argv[1])) { std::perror("open"); return 1; }
    const uint64_t n = cap.run([](const siprtp::CapturedPacket&) {},
                               std::atoi(argv[2]));
    std::printf("captured %llu packets\n",
                static_cast<unsigned long long>(n));
    return 0;
}
