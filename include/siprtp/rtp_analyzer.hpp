#pragma once
#include <cstdint>
#include <deque>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace siprtp {

struct RtpHeader {
    uint8_t payload_type;
    uint16_t seq;
    uint32_t timestamp;
    uint32_t ssrc;
};

std::optional<RtpHeader> parse_rtp(const uint8_t* data, size_t len);

struct RtpStats {
    uint64_t received{0};    // unique packets
    uint64_t duplicates{0};
    uint64_t lost{0};
    double jitter_ms{0.0};   // RFC 3550 A.8, converted to ms
};

// Per-SSRC stream analysis. Simplified wrap/dupe handling (see README).
class RtpAnalyzer {
public:
    explicit RtpAnalyzer(uint32_t clock_hz = 8000) : clock_hz_(clock_hz) {}
    void on_packet(const RtpHeader& h, double arrival_s);
    std::unordered_map<uint32_t, RtpStats> snapshot() const;

private:
    struct Stream {
        bool init{false};
        uint16_t max_seq{0};
        uint32_t cycles{0};      // wrap cycles, in seq units (65536 each)
        uint32_t base_ext{0};
        uint32_t max_ext{0};
        uint64_t unique{0};
        uint64_t dupes{0};
        double last_arrival{0};
        uint32_t last_ts{0};
        double jitter_units{0};
        std::deque<uint32_t> recent;
        std::unordered_set<uint32_t> recent_set;
    };
    uint32_t clock_hz_;
    std::unordered_map<uint32_t, Stream> streams_;
};

} // namespace siprtp
