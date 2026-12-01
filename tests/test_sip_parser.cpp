#include "siprtp/sip_parser.hpp"
#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace siprtp;

TEST_CASE("parses INVITE request") {
    const std::string msg =
        "INVITE sip:bob@biloxi.com SIP/2.0\r\n"
        "Call-ID: abc123@host\r\n"
        "CSeq: 1 INVITE\r\n\r\n";
    auto m = parse_sip(msg);
    REQUIRE(m.has_value());
    CHECK_FALSE(m->is_response);
    CHECK(m->method == "INVITE");
    CHECK(m->call_id == "abc123@host");
    CHECK(m->cseq == 1);
}

TEST_CASE("parses 200 OK response") {
    const std::string msg =
        "SIP/2.0 200 OK\r\n"
        "call-id: abc123@host\r\n"
        "CSeq: 1 INVITE\r\n\r\n";
    auto m = parse_sip(msg);
    REQUIRE(m.has_value());
    CHECK(m->is_response);
    CHECK(m->status == 200);
    CHECK(m->cseq_method == "INVITE");
}

TEST_CASE("rejects garbage") {
    CHECK_FALSE(parse_sip("hello").has_value());
    CHECK_FALSE(parse_sip("").has_value());
}
