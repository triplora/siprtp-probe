#pragma once
#include "siprtp/call_tracker.hpp"
#include "siprtp/rtp_analyzer.hpp"
#include <cstddef>
#include <cstdint>

namespace siprtp {

// Shared Eth/IP/UDP decode used by pcap path, live path and pool workers.
// NOT thread-safe by itself: callers own synchronization or partitioning.
void decode_packet(const uint8_t* data, std::size_t len, double ts,
                   CallTracker& calls, RtpAnalyzer& rtp);

} // namespace siprtp
