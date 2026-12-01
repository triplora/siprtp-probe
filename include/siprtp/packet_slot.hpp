#pragma once
#include <cstddef>
#include <cstdint>

namespace siprtp {

inline constexpr std::size_t kSlotCapacity = 2048;

// Fixed-size packet copy for cross-thread handoff.
// (Descriptors into the mmap capture ring are unsafe: blocks recycle.)
struct PacketSlot {
    uint8_t data[kSlotCapacity];
    uint32_t len{0};
    double timestamp_s{0};
    uint32_t flow{0};        // 4-tuple hash, set by dispatcher
};

// FNV-1a over IPv4 src/dst addr + src/dst port; 0 if not IPv4/UDP.
inline uint32_t flow_hash(const uint8_t* p, uint32_t len) {
    if (len < 14 + 20 + 4) return 0;
    if (p[12] != 0x08 || p[13] != 0x00) return 0;
    const uint8_t* ip = p + 14;
    const uint32_t ihl = static_cast<uint32_t>(ip[0] & 0x0F) * 4;
    if (ihl < 20 || ip[9] != 17) return 0;
    if (len < 14 + ihl + 4) return 0;
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](uint8_t b) { h ^= b; h *= 1099511628211ull; };
    for (uint32_t i = 0; i < 8; ++i) mix(ip[12 + i]);   // src+dst addr
    const uint8_t* udp = ip + ihl;
    for (uint32_t i = 0; i < 4; ++i) mix(udp[i]);       // src+dst port
    return static_cast<uint32_t>(h >> 32);
}

} // namespace siprtp
