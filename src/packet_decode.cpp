#include "siprtp/packet_decode.hpp"
#include "siprtp/sip_parser.hpp"

#include <string_view>

namespace siprtp {

uint32_t l3_flow_hash(const uint8_t* p, std::size_t len) {
    if (len < 14 + 20) return 0;
    if (p[12] != 0x08 || p[13] != 0x00) return 0; // IPv4 only
    const uint8_t* ip = p + 14;
    // FNV-1a over src IP (4 bytes) + dst IP (4 bytes)
    uint64_t h = 1469598103934665603ull;
    for (int i = 12; i < 20; ++i) { h ^= ip[i]; h *= 1099511628211ull; }
    return static_cast<uint32_t>(h >> 32);
}

void decode_packet(const uint8_t* p, std::size_t caplen, double ts,
                   CallTracker& calls, RtpAnalyzer& rtp, CallRegistry& registry) {
    if (caplen < 14 + 20 + 8) return;
    if (p[12] != 0x08 || p[13] != 0x00) return;
    const uint8_t* ip = p + 14;
    const std::size_t ihl = static_cast<std::size_t>(ip[0] & 0x0F) * 4;
    if (ihl < 20 || ip[9] != 17) return;
    if (caplen < 14 + ihl + 8) return;
    const uint8_t* udp = ip + ihl;
    const uint16_t sport = static_cast<uint16_t>((udp[0] << 8) | udp[1]);
    const uint16_t dport = static_cast<uint16_t>((udp[2] << 8) | udp[3]);
    const uint8_t* payload = udp + 8;
    const std::size_t plen = caplen - (14 + ihl + 8);

    if (dport == 5060 || sport == 5060) {
        if (auto m = parse_sip(std::string_view(reinterpret_cast<const char*>(payload), plen))) {
            calls.on_message(*m, ts);
            // If it's an INVITE or 200 OK, it might have an SDP body.
            // For this MVP, we assume SDP is present if payload is large enough and contains "v=0".
            auto sv = std::string_view(reinterpret_cast<const char*>(payload), plen);
            if (sv.find("v=0\r\n") != std::string_view::npos || sv.find("v=0\n") != std::string_view::npos) {
                auto sdp = parse_sdp(sv.substr(sv.find("v=0")));
                registry.register_call(std::string(m->call_id), sdp);
            }
        }
    } else if (auto h = parse_rtp(payload, plen)) {
        uint32_t clock_hz = registry.get_clock_rate(h->ssrc);
        rtp.on_packet(*h, ts, clock_hz); // Updated signature
    }
}

} // namespace siprtp
