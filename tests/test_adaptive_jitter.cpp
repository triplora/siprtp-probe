#include "siprtp/adaptive_jitter.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

using namespace siprtp;

TEST_CASE("adaptive jitter starts with default alpha") {
    AdaptiveJitter j;
    CHECK(j.alpha() == Catch::Approx(1.0 / 16.0));
}

TEST_CASE("adaptive jitter reduces alpha on high variance") {
    AdaptiveJitter j(1.0 / 16.0, 1.0 / 64.0, 1.0 / 8.0);
    for (int i = 0; i < 100; ++i) {
        j.update(10.0 + (i % 2 == 0 ? 5.0 : -5.0));
    }
    CHECK(j.alpha() < 1.0 / 16.0);
    CHECK(j.alpha() >= 1.0 / 64.0);
}

TEST_CASE("adaptive jitter increases alpha on low variance") {
    AdaptiveJitter j(1.0 / 16.0, 1.0 / 64.0, 1.0 / 8.0);
    for (int i = 0; i < 100; ++i) {
        j.update(1.0);
    }
    CHECK(j.alpha() > 1.0 / 16.0);
    CHECK(j.alpha() <= 1.0 / 8.0);
}
