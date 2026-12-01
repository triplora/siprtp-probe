#pragma once
#include "siprtp/sdp_parser.hpp"
#include <shared_mutex>
#include <string>
#include <unordered_map>

namespace siprtp {

class CallRegistry {
public:
    void register_call(const std::string& call_id, const SdpSession& sdp);
    // Returns clock rate for a given SSRC, or 8000 if unknown.
    uint32_t get_clock_rate(uint32_t ssrc) const;

private:
    mutable std::shared_mutex mtx_;
    std::unordered_map<std::string, SdpSession> calls_;
    std::unordered_map<uint32_t, uint32_t> ssrc_to_clock_; // fast lookup for RTP hot path
};

} // namespace siprtp
