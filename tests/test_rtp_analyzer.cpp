#include "siprtp/rtp_analyzer.hpp"
#include <catch2/catch_test_macros.hpp>

using namespace siprtp;

TEST_CASE("clean stream: no loss, near-zero jitter") {
    RtpAnalyzer a;  // default constructor
    for (uint16_t i = 0; i < 100; ++i) {
        RtpHeader h{0, static_cast<uint16_t>(1000 + i),
                    static_cast<uint32_t>(i * 160), 0xDEADBEEF};
        a.on_packet(h, 1000.0 + i * 0.020, 8000);  // 3 args: header, arrival, clock_hz
    }
    const auto s = a.snapshot().at(0xDEADBEEF);
    CHECK(s.received == 100);
    CHECK(s.lost == 0);
    CHECK(s.duplicates == 0);
    CHECK(s.jitter_ms < 0.5);
}

TEST_CASE("gap counts as loss, repeat counts as duplicate") {
    RtpAnalyzer a;  // default constructor
    for (uint16_t i = 0; i < 10; ++i) {
        if (i == 5) continue; // drop one
        RtpHeader h{0, static_cast<uint16_t>(1000 + i),
                    static_cast<uint32_t>(i * 160), 42};
        a.on_packet(h, 1000.0 + i * 0.020, 8000);  // 3 args
        if (i == 7) a.on_packet(h, 1000.0 + i * 0.020 + 0.001, 8000); // dupe
    }
    const auto s = a.snapshot().at(42);
    CHECK(s.received == 9);
    CHECK(s.lost == 1);
    CHECK(s.duplicates == 1);
}
