#include "siprtp/cdr_writer.hpp"

#include <libpq-fe.h>
#include <cstring>
#include <iostream>

namespace siprtp {

struct CdrWriter::PgConn {
    PGconn* raw{nullptr};
    ~PgConn() { if (raw) PQfinish(raw); }
};

CdrWriter::CdrWriter(const std::string& db_url, std::size_t batch_size, std::size_t)
    : db_url_(db_url), batch_size_(batch_size) {
    init_db();
    if (conn_) prepare_statements();
    writer_thread_ = std::thread([this] { writer_loop(); });
}

CdrWriter::~CdrWriter() { close(); }

void CdrWriter::init_db() {
    conn_ = std::make_unique<PgConn>();
    conn_->raw = PQconnectdb(db_url_.c_str());
    if (PQstatus(conn_->raw) != CONNECTION_OK) {
        std::cerr << "[cdr] DB connect failed: " << PQerrorMessage(conn_->raw)
                  << " (will retry on first submit)\n";
        PQfinish(conn_->raw);
        conn_->raw = nullptr;
        return;
    }
    std::cerr << "[cdr] connected to PostgreSQL\n";
}

void CdrWriter::prepare_statements() {
    if (!conn_ || !conn_->raw) return;
    PGresult* r = PQprepare(conn_->raw, "ins_call",
        "INSERT INTO calls (call_id, invite_ts, answer_ts, setup_ms, answered) "
        "VALUES ($1, $2, $3, $4, $5) "
        "ON CONFLICT (call_id) DO UPDATE SET "
        "  answer_ts=COALESCE(EXCLUDED.answer_ts, calls.answer_ts), "
        "  setup_ms=COALESCE(EXCLUDED.setup_ms, calls.setup_ms), "
        "  answered=EXCLUDED.answered",
        5, nullptr);
    if (PQresultStatus(r) != PGRES_COMMAND_OK) {
        std::cerr << "[cdr] prepare ins_call failed: " << PQerrorMessage(conn_->raw) << "\n";
    }
    PQclear(r);

    r = PQprepare(conn_->raw, "ins_stream",
        "INSERT INTO rtp_streams (ssrc, call_id, received, lost, duplicates, jitter_ms, clock_hz, codec) "
        "VALUES ($1, $2, $3, $4, $5, $6, $7, $8) "
        "ON CONFLICT (ssrc, call_id) DO UPDATE SET "
        "  received=rtp_streams.received + EXCLUDED.received, "
        "  lost=rtp_streams.lost + EXCLUDED.lost, "
        "  duplicates=rtp_streams.duplicates + EXCLUDED.duplicates, "
        "  jitter_ms=EXCLUDED.jitter_ms, "
        "  clock_hz=EXCLUDED.clock_hz, "
        "  codec=EXCLUDED.codec",
        8, nullptr);
    if (PQresultStatus(r) != PGRES_COMMAND_OK) {
        std::cerr << "[cdr] prepare ins_stream failed: " << PQerrorMessage(conn_->raw) << "\n";
    }
    PQclear(r);
}

bool CdrWriter::submit(CdrRecord record) {
    if (!ring_.try_push(std::move(record))) {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}

bool CdrWriter::insert_call(const CdrRecord& r) {
    if (!conn_ || !conn_->raw) return false;
    char invite_buf[32], answer_buf[32], setup_buf[32];
    std::snprintf(invite_buf, sizeof(invite_buf), "%.6f", r.invite_ts);
    const char* params[5] = {
        r.call_id.c_str(), invite_buf, nullptr, nullptr, nullptr
    };
    if (r.answered) {
        std::snprintf(answer_buf, sizeof(answer_buf), "%.6f", r.answer_ts);
        std::snprintf(setup_buf, sizeof(setup_buf), "%.3f", r.setup_ms);
        params[2] = answer_buf;
        params[3] = setup_buf;
        params[4] = "t";
    } else {
        params[4] = "f";
    }
    PGresult* res = PQexecPrepared(conn_->raw, "ins_call", 5, params, nullptr, nullptr, 0);
    bool ok = PQresultStatus(res) == PGRES_COMMAND_OK;
    if (!ok) std::cerr << "[cdr] insert_call failed: " << PQerrorMessage(conn_->raw) << "\n";
    PQclear(res);
    return ok;
}

bool CdrWriter::insert_stream(const CdrRecord::Stream& s, const std::string& call_id) {
    if (!conn_ || !conn_->raw) return false;
    char ssrc_buf[16], recv_buf[32], lost_buf[32], dup_buf[32], jitter_buf[32], clock_buf[16];
    std::snprintf(ssrc_buf, sizeof(ssrc_buf), "%u", s.ssrc);
    std::snprintf(recv_buf, sizeof(recv_buf), "%lu", (unsigned long)s.received);
    std::snprintf(lost_buf, sizeof(lost_buf), "%lu", (unsigned long)s.lost);
    std::snprintf(dup_buf, sizeof(dup_buf), "%lu", (unsigned long)s.duplicates);
    std::snprintf(jitter_buf, sizeof(jitter_buf), "%.6f", s.jitter_ms);
    std::snprintf(clock_buf, sizeof(clock_buf), "%u", s.clock_hz);
    const char* params[8] = {
        ssrc_buf, call_id.c_str(), recv_buf, lost_buf, dup_buf,
        jitter_buf, clock_buf, s.codec.c_str()
    };
    PGresult* res = PQexecPrepared(conn_->raw, "ins_stream", 8, params, nullptr, nullptr, 0);
    bool ok = PQresultStatus(res) == PGRES_COMMAND_OK;
    if (!ok) std::cerr << "[cdr] insert_stream failed: " << PQerrorMessage(conn_->raw) << "\n";
    PQclear(res);
    return ok;
}

void CdrWriter::writer_loop() {
    CdrRecord rec;
    while (true) {
        if (ring_.try_pop(rec)) {
            bool ok = insert_call(rec);
            if (ok) {
                for (const auto& s : rec.streams) insert_stream(s, rec.call_id);
                written_.fetch_add(1, std::memory_order_relaxed);
            } else {
                db_errors_.fetch_add(1, std::memory_order_relaxed);
            }
        } else if (!running_.load(std::memory_order_acquire)) {
            while (ring_.try_pop(rec)) {
                if (insert_call(rec)) {
                    for (const auto& s : rec.streams) insert_stream(s, rec.call_id);
                    written_.fetch_add(1, std::memory_order_relaxed);
                }
            }
            return;
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

void CdrWriter::close() {
    if (running_.exchange(false) && writer_thread_.joinable())
        writer_thread_.join();
}

} // namespace siprtp
