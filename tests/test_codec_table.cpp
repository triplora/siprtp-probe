#include "siprtp/codec_table.hpp"
#include <catch2/catch_test_macros.hpp>

using namespace siprtp;

TEST_CASE("static payload types resolve correctly") {
    CHECK(lookup_codec(0).name == "PCMU");
    CHECK(lookup_codec(0).clock_rate == 8000);
    CHECK(lookup_codec(8).name == "PCMA");
    CHECK(lookup_codec(111).name == "opus");
    CHECK(lookup_codec(111).clock_rate == 48000);
}

TEST_CASE("unknown payload type returns fallback") {
    const auto& c = lookup_codec(255);
    CHECK(c.name == "unknown");
    CHECK(c.clock_rate == 8000);
}
