#include "siprtp/sdp_parser.hpp"
#include <catch2/catch_test_macros.hpp>

using namespace siprtp;

TEST_CASE("parses basic audio SDP with rtpmap") {
    const std::string sdp =
        "v=0\r\n"
        "o=- 12345 67890 IN IP4 10.0.0.1\r\n"
        "m=audio 16384 RTP/AVP 111\r\n"
        "a=rtpmap:111 opus/48000/2\r\n"
        "a=ssrc:123456789 cname:user@host\r\n";
    auto sess = parse_sdp(sdp);
    REQUIRE(sess.medias.size() == 1);
    CHECK(sess.medias[0].port == 16384);
    CHECK(sess.medias[0].payload_type == 111);
    CHECK(sess.medias[0].codec_name == "opus");
    CHECK(sess.medias[0].clock_rate == 48000);
    CHECK(sess.medias[0].ssrc == 123456789);
}
