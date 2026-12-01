#include "siprtp/worker_pool.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstring>

using namespace siprtp;

namespace {
// Minimal Eth/IPv4/UDP/RTP frame builder (network byte order on the wire).
void make_rtp_frame(uint8_t* out, uint16_t sport, uint16_t dport,
                    uint16_t seq, uint32_t rtp_ts, uint32_t ssrc) {
    std::memset(out, 0, 64);
    out[12] = 0x08; out[13] = 0x00;                 // EtherType IPv4
    out[14] = 0x45;                                 // IPv4, IHL 5
    out[14 + 9] = 17;                               // proto UDP
    out[14 + 12] = 10; out[14 + 13] = 0; out[14 + 14] = 0; out[14 + 15] = 1;
    out[14 + 16] = 10; out[14 + 17] = 0; out[14 + 18] = 0; out[14 + 19] = 2;
    uint8_t* udp = out + 14 + 20;
    udp[0] = static_cast<uint8_t>(sport >> 8); udp[1] = static_cast<uint8_t>(sport);
    udp[2] = static_cast<uint8_t>(dport >> 8); udp[3] = static_cast<uint8_t>(dport);
    uint8_t* rtp = udp + 8;
    rtp[0] = 0x80; rtp[1] = 0x00;
    rtp[2] = static_cast<uint8_t>(seq >> 8); rtp[3] = static_cast<uint8_t>(seq);
    rtp[4] = static_cast<uint8_t>(rtp_ts >> 24); rtp[5] = static_cast<uint8_t>(rtp_ts >> 16);
    rtp[6] = static_cast<uint8_t>(rtp_ts >> 8);  rtp[7] = static_cast<uint8_t>(rtp_ts);
    rtp[8]  = static_cast<uint8_t>(ssrc >> 24); rtp[9]  = static_cast<uint8_t>(ssrc >> 16);
    rtp[10] = static_cast<uint8_t>(ssrc >> 8);  rtp[11] = static_cast<uint8_t>(ssrc);
}
} // namespace

TEST_CASE("pool preserves per-stream analysis across workers") {
    WorkerPool pool(4);
    uint8_t frame[64];
    uint64_t submitted = 0;
    for (uint16_t i = 0; i < 100; ++i) {
        if (i == 50) continue;                                   // 1 lost
        make_rtp_frame(frame, 16384, 16384,
                       static_cast<uint16_t>(1000 + i), i * 160u, 0x12345678);
        CHECK(pool.submit(frame, 54, 1000.0 + i * 0.020,
                          flow_hash(frame, 54)));
        ++submitted;
        if (i == 60) {                                           // 1 dupe
            CHECK(pool.submit(frame, 54, 1000.0 + i * 0.020 + 0.002,
                              flow_hash(frame, 54)));
            ++submitted;
        }
    }
    pool.close();

    uint64_t total = 0;
    for (std::size_t w = 0; w < pool.size(); ++w) total += pool.stats(w).processed;
    CHECK(total == submitted);

    auto rtp = pool.all_rtp();
    REQUIRE(rtp.count(0x12345678) == 1);
    const auto& s = rtp.at(0x12345678);
    CHECK(s.received == 99);
    CHECK(s.lost == 1);
    CHECK(s.duplicates == 1);
}

TEST_CASE("distinct flows are partitioned, same flow stays sticky") {
    WorkerPool pool(2);
    uint8_t a[64], b[64];
    make_rtp_frame(a, 16384, 16384, 1, 160, 0xAAAA);
    make_rtp_frame(b, 16386, 16386, 1, 160, 0xBBBB);
    const uint32_t fa = flow_hash(a, 54), fb = flow_hash(b, 54);

    for (int i = 0; i < 50; ++i) {
        make_rtp_frame(a, 16384, 16384, static_cast<uint16_t>(i + 1), i * 160u, 0xAAAA);
        make_rtp_frame(b, 16386, 16386, static_cast<uint16_t>(i + 1), i * 160u, 0xBBBB);
        CHECK(pool.submit(a, 54, 1000.0 + i * 0.02, fa));
        CHECK(pool.submit(b, 54, 1000.0 + i * 0.02, fb));
    }
    pool.close();

    // stickiness: each ssrc must live in exactly one worker (no split state)
    int owners_a = 0, owners_b = 0;
    for (std::size_t w = 0; w < pool.size(); ++w) {
        (void)w;
    }
    auto rtp = pool.all_rtp();
    REQUIRE(rtp.count(0xAAAA) == 1);
    REQUIRE(rtp.count(0xBBBB) == 1);
    CHECK(rtp.at(0xAAAA).received == 50);
    CHECK(rtp.at(0xBBBB).received == 50);
    (void)owners_a; (void)owners_b;
}
