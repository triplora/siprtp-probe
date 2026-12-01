#include "siprtp/packet_decode.hpp"
#include "siprtp/sip_parser.hpp"

#include <string_view>

namespace siprtp {

void decode_packet(const uint8_t* p, std::size_t caplen, double ts,
                   CallTracker& calls, RtpAnalyzer& rtp) {
    if (caplen < 14 + 20 + 8) return;
    if (p[12] != 0x08 || p[13] != 0x00) return;          // Ethernet IPv4
    const uint8_t* ip = p + 14;
    const std::size_t ihl = static_cast<std::size_t>(ip[0] & 0x0F) * 4;
    if (ihl < 20 || ip[9] != 17) return;                 // UDP only
    if (caplen < 14 + ihl + 8) return;
    const uint8_t* udp = ip + ihl;
    const uint16_t sport = static_cast<uint16_t>((udp[0] << 8) | udp[1]);
    const uint16_t dport = static_cast<uint16_t>((udp[2] << 8) | udp[3]);
    const uint8_t* payload = udp + 8;
    const std::size_t plen = caplen - (14 + ihl + 8);

    if (dport == 5060 || sport == 5060) {
        if (auto m = parse_sip(
                std::string_view(reinterpret_cast<const char*>(payload), plen)))
            calls.on_message(*m, ts);
    } else if (auto h = parse_rtp(payload, plen)) {
        rtp.on_packet(*h, ts);                           // heuristic: see README
    }
}

} // namespace siprtp
