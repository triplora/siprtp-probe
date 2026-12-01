#pragma once
#include "siprtp/call_registry.hpp"
#include "siprtp/call_tracker.hpp"
#include "siprtp/rtp_analyzer.hpp"
#include <cstddef>
#include <cstdint>

namespace siprtp {

// L3 flow hash (IP addresses only). Keeps SIP signaling and RTP media
// for the same call on the SAME worker in the pool.
uint32_t l3_flow_hash(const uint8_t* data, std::size_t len);

void decode_packet(const uint8_t* data, std::size_t len, double ts,
                   CallTracker& calls, RtpAnalyzer& rtp, CallRegistry& registry);

} // namespace siprtp
