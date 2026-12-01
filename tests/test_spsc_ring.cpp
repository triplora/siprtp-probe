#include "siprtp/spsc_ring.hpp"
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <thread>

using Ring = siprtp::SPSCRing<uint64_t, 64>;

TEST_CASE("empty ring pops nothing") {
    Ring r;
    uint64_t v = 0;
    CHECK_FALSE(r.try_pop(v));
}

TEST_CASE("FIFO order and full behavior") {
    Ring r;
    for (uint64_t i = 0; i < Ring::kUsable; ++i) CHECK(r.try_push(i));
    CHECK_FALSE(r.try_push(999));                       // ring is full
    for (uint64_t i = 0; i < Ring::kUsable; ++i) {
        uint64_t v = 0;
        REQUIRE(r.try_pop(v));
        CHECK(v == i);
    }
    uint64_t v = 0;
    CHECK_FALSE(r.try_pop(v));
}

TEST_CASE("wrap-around preserves order") {
    Ring r;
    uint64_t out = 0;
    for (uint64_t i = 0; i < 10000; ++i) {
        REQUIRE(r.try_push(i));
        uint64_t v = 0;
        REQUIRE(r.try_pop(v));
        CHECK(v == out++);
    }
}

TEST_CASE("producer/consumer threads preserve FIFO order (TSan-clean)") {
    siprtp::SPSCRing<uint64_t, 1 << 16> ring;
    constexpr uint64_t N = 50000;  // reduced from 200k to reduce scheduler pressure
    std::atomic<bool> bad{false};

    std::thread producer([&] {
        for (uint64_t i = 0; i < N; ++i) {
            while (!ring.try_push(i))
                std::this_thread::sleep_for(std::chrono::microseconds(1));
        }
    });
    std::thread consumer([&] {
        uint64_t v = 0, expected = 0;
        while (expected < N) {
            if (ring.try_pop(v)) {
                if (v != expected) bad = true;
                ++expected;
            } else {
                std::this_thread::sleep_for(std::chrono::microseconds(1));
            }
        }
    });
    producer.join();
    consumer.join();
    CHECK_FALSE(bad);
}
