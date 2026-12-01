#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace siprtp {

struct SdpMedia {
    uint16_t port{0};
    uint8_t payload_type{0};
    std::string codec_name;
    uint32_t clock_rate{8000};       // default G.711
    uint32_t ssrc{0};                // from a=ssrc: line (if present)
};

struct SdpSession {
    std::vector<SdpMedia> medias;
};

// Minimal SDP parser. Extracts m= and a=rtpmap/a=ssrc attributes.
SdpSession parse_sdp(std::string_view body);

} // namespace siprtp
