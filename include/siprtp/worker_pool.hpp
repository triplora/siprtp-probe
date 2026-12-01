#pragma once
#include "siprtp/call_tracker.hpp"
#include "siprtp/packet_slot.hpp"
#include "siprtp/rtp_analyzer.hpp"
#include "siprtp/call_registry.hpp"
#include <thread>
#include "siprtp/spsc_ring.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace siprtp {

struct PoolStats {
    uint64_t processed{0};
    uint64_t dropped{0};
};

// Partitioned-state worker pool. The dispatcher routes each packet by
// flow hash, so every call/stream stays on ONE worker: per-worker
// CallTracker/RtpAnalyzer need no locks in the hot path.
class WorkerPool {
public:
    explicit WorkerPool(std::size_t nworkers, uint32_t clock_hz = 8000);
    ~WorkerPool();
    WorkerPool(const WorkerPool&) = delete;
    WorkerPool& operator=(const WorkerPool&) = delete;

    // Dispatcher thread only. Copies into a PacketSlot; false = ring full
    // (explicit backpressure: packet dropped and counted).
    bool submit(const uint8_t* data, uint32_t len, double ts, uint32_t flow);

    void close();                       // stop + drain rings + join workers

    std::size_t size() const { return workers_.size(); }
    PoolStats stats(std::size_t i) const;

    // Call AFTER close(): aggregate partitioned state.
    std::vector<CallRecord> all_calls() const;
    std::unordered_map<uint32_t, RtpStats> all_rtp() const;

private:
    struct Worker {
        explicit Worker(uint32_t) {}
        SPSCRing<PacketSlot, 4096> ring;             // ~8 MiB per worker
        CallTracker calls;                           // partitioned state
        RtpAnalyzer rtp;
        CallRegistry registry;
        std::thread thread;
        alignas(64) std::atomic<uint64_t> processed{0};
        alignas(64) std::atomic<uint64_t> dropped{0};
    };
    void run(std::size_t idx);
    std::vector<std::unique_ptr<Worker>> workers_;
    std::atomic<bool> running_{true};
};

} // namespace siprtp
