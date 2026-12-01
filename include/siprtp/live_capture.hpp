#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace siprtp {

struct CapturedPacket {
    const uint8_t* data{nullptr};
    uint32_t len{0};         // captured length (snaplen)
    double timestamp_s{0};   // epoch seconds (tp_sec + tp_nsec)
};

using PacketHandler = std::function<void(const CapturedPacket&)>;

// AF_PACKET + PACKET_RX_RING (TPACKET_V3): zero-copy capture.
// Data pointers alias the mmap'ed ring and are valid only inside the handler.
class LiveCapture {
public:
    LiveCapture() = default;
    ~LiveCapture();
    LiveCapture(const LiveCapture&) = delete;
    LiveCapture& operator=(const LiveCapture&) = delete;

    bool open(const std::string& interface,
              uint32_t block_size = 1u << 20,   // 1 MiB blocks
              uint32_t block_count = 8,
              uint32_t frame_size = 2048);
    void close();

    // Polls the ring until stop() or timeout_ms (-1 = forever).
    uint64_t run(const PacketHandler& handler, int timeout_ms = -1);
    void stop();

    bool is_open() const { return fd_ >= 0; }

private:
    bool fail();
    int fd_{-1};
    uint8_t* ring_{nullptr};
    size_t ring_size_{0};
    uint32_t block_size_{0};
    uint32_t block_count_{0};
    uint32_t frame_size_{0};
    std::atomic<bool> running_{false};
};

} // namespace siprtp
