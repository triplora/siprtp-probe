#include "siprtp/worker_pool.hpp"
#include "siprtp/packet_decode.hpp"

#include <cstring>
#include <thread>

namespace siprtp {

WorkerPool::WorkerPool(std::size_t nworkers, uint32_t clock_hz) {
    if (nworkers == 0) nworkers = 1;
    workers_.reserve(nworkers);
    for (std::size_t i = 0; i < nworkers; ++i)
        workers_.push_back(std::make_unique<Worker>(clock_hz));
    for (std::size_t i = 0; i < nworkers; ++i)
        workers_[i]->thread = std::thread([this, i] { run(i); });
}

WorkerPool::~WorkerPool() { close(); }

bool WorkerPool::submit(const uint8_t* data, uint32_t len, double ts, uint32_t flow) {
    Worker& w = *workers_[flow % workers_.size()];
    PacketSlot slot;
    const uint32_t n = len < kSlotCapacity ? len : kSlotCapacity;
    std::memcpy(slot.data, data, n);
    slot.len = n;
    slot.timestamp_s = ts;
    slot.flow = flow;
    if (!w.ring.try_push(slot)) {
        w.dropped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}

void WorkerPool::run(std::size_t idx) {
    Worker& w = *workers_[idx];
    PacketSlot slot;
    while (true) {
        if (w.ring.try_pop(slot)) {
            decode_packet(slot.data, slot.len, slot.timestamp_s, w.calls, w.rtp, w.registry);
            w.processed.fetch_add(1, std::memory_order_relaxed);
        } else if (!running_.load(std::memory_order_acquire)) {
            while (w.ring.try_pop(slot)) {             // drain before exit
                decode_packet(slot.data, slot.len, slot.timestamp_s, w.calls, w.rtp, w.registry);
                w.processed.fetch_add(1, std::memory_order_relaxed);
            }
            return;
        } else {
            std::this_thread::yield();   // roadmap: eventfd/condvar idle wait
        }
    }
}

void WorkerPool::close() {
    if (running_.exchange(false)) {
        for (auto& w : workers_)
            if (w->thread.joinable()) w->thread.join();
    }
}

PoolStats WorkerPool::stats(std::size_t i) const {
    PoolStats s;
    s.processed = workers_[i]->processed.load(std::memory_order_relaxed);
    s.dropped = workers_[i]->dropped.load(std::memory_order_relaxed);
    return s;
}

std::vector<CallRecord> WorkerPool::all_calls() const {
    std::vector<CallRecord> out;
    for (const auto& w : workers_)
        for (const auto& c : w->calls.records()) out.push_back(c);
    return out;
}

std::unordered_map<uint32_t, RtpStats> WorkerPool::all_rtp() const {
    std::unordered_map<uint32_t, RtpStats> out;
    for (const auto& w : workers_)
        for (const auto& [ssrc, st] : w->rtp.snapshot()) {
            auto it = out.find(ssrc);
            if (it == out.end()) {
                out.emplace(ssrc, st);
            } else {   // defensive: sticky routing makes this unreachable in practice
                it->second.received += st.received;
                it->second.duplicates += st.duplicates;
                it->second.lost += st.lost;
                if (st.jitter_ms > it->second.jitter_ms) it->second.jitter_ms = st.jitter_ms;
            }
        }
    return out;
}

} // namespace siprtp
