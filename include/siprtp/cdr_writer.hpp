#pragma once
#include "siprtp/packet_slot.hpp"
#include "siprtp/spsc_ring.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace siprtp {

struct CdrRecord {
    std::string call_id;
    double invite_ts{0};
    double answer_ts{0};
    bool answered{false};
    double setup_ms{0};
    struct Stream {
        uint32_t ssrc{0};
        uint64_t received{0};
        uint64_t lost{0};
        uint64_t duplicates{0};
        double jitter_ms{0};
        uint32_t clock_hz{8000};
        std::string codec;
    };
    std::vector<Stream> streams;
};

class CdrWriter {
public:
    explicit CdrWriter(const std::string& db_url,
                       std::size_t batch_size = 64,
                       std::size_t ring_capacity = 4096);
    ~CdrWriter();
    CdrWriter(const CdrWriter&) = delete;
    CdrWriter& operator=(const CdrWriter&) = delete;

    bool submit(CdrRecord record);
    void close();

    uint64_t written() const { return written_.load(std::memory_order_relaxed); }
    uint64_t dropped() const { return dropped_.load(std::memory_order_relaxed); }
    uint64_t db_errors() const { return db_errors_.load(std::memory_order_relaxed); }

private:
    void writer_loop();
    void init_db();
    void prepare_statements();
    bool insert_call(const CdrRecord& r);
    bool insert_stream(const CdrRecord::Stream& s, const std::string& call_id);

    std::string db_url_;
    std::size_t batch_size_;
    SPSCRing<CdrRecord, 4096> ring_;
    std::thread writer_thread_;
    std::atomic<bool> running_{true};

    struct PgConn;
    std::unique_ptr<PgConn> conn_;

    std::atomic<uint64_t> written_{0};
    std::atomic<uint64_t> dropped_{0};
    std::atomic<uint64_t> db_errors_{0};
};

} // namespace siprtp
