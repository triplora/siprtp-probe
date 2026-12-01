#include "siprtp/rtp_analyzer.hpp"
#include <cmath>

namespace siprtp {

std::optional<RtpHeader> parse_rtp(const uint8_t* d, size_t n) {
    if (n < 12) return std::nullopt;
    if ((d[0] >> 6) != 2) return std::nullopt;
    const uint8_t pt = static_cast<uint8_t>(d[1] & 0x7F);
    if (pt >= 200 && pt <= 204) return std::nullopt;
    RtpHeader h;
    h.payload_type = pt;
    h.seq = static_cast<uint16_t>((d[2] << 8) | d[3]);
    h.timestamp = (uint32_t{d[4]} << 24) | (uint32_t{d[5]} << 16) |
                  (uint32_t{d[6]} << 8) | uint32_t{d[7]};
    h.ssrc = (uint32_t{d[8]} << 24) | (uint32_t{d[9]} << 16) |
             (uint32_t{d[10]} << 8) | uint32_t{d[11]};
    return h;
}

void RtpAnalyzer::on_packet(const RtpHeader& h, double arrival_s, uint32_t clock_hz) {
    auto& s = streams_[h.ssrc];
    if (!s.init) {
        s.init = true;
        s.clock_hz = clock_hz;
        s.max_seq = h.seq;
        s.base_ext = h.seq;
        s.max_ext = h.seq;
        s.last_arrival = arrival_s;
        s.last_ts = h.timestamp;
    }

    const uint16_t udelta = static_cast<uint16_t>(h.seq - s.max_seq);
    uint32_t ext;
    if (udelta < 0x8000) {
        if (h.seq < s.max_seq) s.cycles += 65536;
        s.max_seq = h.seq;
        ext = s.cycles + h.seq;
        if (ext > s.max_ext) s.max_ext = ext;
    } else {
        ext = s.cycles + h.seq;
        if (s.cycles >= 65536 && h.seq > s.max_seq) ext -= 65536;
    }

    if (s.recent_set.count(ext) != 0) { ++s.dupes; return; }
    s.recent.push_back(ext);
    s.recent_set.insert(ext);
    if (s.recent.size() > 256) {
        s.recent_set.erase(s.recent.front());
        s.recent.pop_front();
    }
    ++s.unique;

    // Adaptive jitter calculation
    const double d = (arrival_s - s.last_arrival) * s.clock_hz -
                     static_cast<int32_t>(h.timestamp - s.last_ts);
    const double current_jitter = std::fabs(d) / s.clock_hz * 1000.0;  // ms
    s.adaptive_jitter.update(current_jitter);
    
    // Use adaptive alpha instead of fixed 1/16
    s.jitter_units += (std::fabs(d) - s.jitter_units) * s.adaptive_jitter.alpha();
    s.last_arrival = arrival_s;
    s.last_ts = h.timestamp;
}

std::unordered_map<uint32_t, RtpStats> RtpAnalyzer::snapshot() const {
    std::unordered_map<uint32_t, RtpStats> out;
    for (const auto& [ssrc, s] : streams_) {
        RtpStats st;
        st.received = s.unique;
        st.duplicates = s.dupes;
        const uint64_t expected = uint64_t{s.max_ext} - s.base_ext + 1;
        st.lost = expected > s.unique ? expected - s.unique : 0;
        st.jitter_ms = s.jitter_units / s.clock_hz * 1000.0;
        st.adaptive_alpha = s.adaptive_jitter.alpha();
        st.jitter_variance = s.adaptive_jitter.variance();
        out.emplace(ssrc, st);
    }
    return out;
}

} // namespace siprtp
