#include "siprtp/call_tracker.hpp"
#include "siprtp/call_registry.hpp"
#include "siprtp/live_capture.hpp"
#include "siprtp/metrics_server.hpp"
#include "siprtp/packet_decode.hpp"
#include "siprtp/rtp_analyzer.hpp"
#include "siprtp/worker_pool.hpp"
#ifdef SIPRTP_WITH_CDR
#include "siprtp/cdr_writer.hpp"
#include "siprtp/codec_table.hpp"
#endif

#include <pcap.h>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>

#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#endif

namespace {

std::atomic<bool> g_stop{false};
std::atomic<siprtp::LiveCapture*> g_capture{nullptr};

void on_signal(int) {
    g_stop = true;
    auto* cap = g_capture.load();
    if (cap) cap->stop();
}

std::string escape(std::string_view s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c != '\n' && c != '\r') out += c;
    }
    return out;
}

#ifdef __linux__
void pin_thread(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (pthread_setaffinity_np(pthread_self(), sizeof(set), &set) != 0)
        std::cerr << "warn: failed to pin to CPU " << cpu << "\n";
}
#else
void pin_thread(int) { /* no-op */ }
#endif

struct ProbeState {
    siprtp::CallTracker calls;
    siprtp::RtpAnalyzer rtp;
    siprtp::CallRegistry registry;
    mutable std::shared_mutex mtx;
};

void process_packet(ProbeState& st, const uint8_t* p, size_t caplen, double ts) {
    std::unique_lock lock(st.mtx);
    siprtp::decode_packet(p, caplen, ts, st.calls, st.rtp, st.registry);
}

std::string render_metrics(const ProbeState& st) {
    std::shared_lock lock(st.mtx);
    std::ostringstream os;
    os << "# TYPE siprtp_call_setup_ms gauge\n";
    for (const auto& c : st.calls.records())
        if (c.answered)
            os << "siprtp_call_setup_ms{call_id=\"" << escape(c.call_id)
               << "\"} " << c.setup_ms() << "\n";
    os << "# TYPE siprtp_rtp_jitter_ms gauge\n"
       << "# TYPE siprtp_rtp_lost_total counter\n";
    for (const auto& [ssrc, s] : st.rtp.snapshot()) {
        os << "siprtp_rtp_jitter_ms{ssrc=\"" << ssrc << "\"} " << s.jitter_ms << "\n"
           << "siprtp_rtp_lost_total{ssrc=\"" << ssrc << "\"} " << s.lost << "\n";
    }
    return os.str();
}

void print_summary(const ProbeState& st) {
    std::shared_lock lock(st.mtx);
    std::cout << std::fixed << std::setprecision(3) << "{\"calls\":[";
    bool first = true;
    for (const auto& c : st.calls.records()) {
        if (!c.answered) continue;
        if (!first) std::cout << ",";
        first = false;
        std::cout << "{\"call_id\":\"" << escape(c.call_id)
                  << "\",\"setup_ms\":" << c.setup_ms() << "}";
    }
    std::cout << "],\"rtp\":[";
    first = true;
    for (const auto& [ssrc, s] : st.rtp.snapshot()) {
        if (!first) std::cout << ",";
        first = false;
        std::cout << "{\"ssrc\":" << ssrc
                  << ",\"received\":" << s.received
                  << ",\"lost\":" << s.lost
                  << ",\"duplicates\":" << s.duplicates
                  << ",\"jitter_ms\":" << s.jitter_ms << "}";
    }
    std::cout << "]}\n";
}

void print_pool_summary(const siprtp::WorkerPool& pool) {
    std::cout << std::fixed << std::setprecision(3) << "{\"calls\":[";
    bool first = true;
    for (const auto& c : pool.all_calls()) {
        if (!c.answered) continue;
        if (!first) std::cout << ",";
        first = false;
        std::cout << "{\"call_id\":\"" << escape(c.call_id)
                  << "\",\"setup_ms\":" << c.setup_ms() << "}";
    }
    std::cout << "],\"rtp\":[";
    first = true;
    for (const auto& [ssrc, s] : pool.all_rtp()) {
        if (!first) std::cout << ",";
        first = false;
        std::cout << "{\"ssrc\":" << ssrc
                  << ",\"received\":" << s.received
                  << ",\"lost\":" << s.lost
                  << ",\"duplicates\":" << s.duplicates
                  << ",\"jitter_ms\":" << s.jitter_ms << "}";
    }
    std::cout << "]}\n";
}

#ifdef SIPRTP_WITH_CDR
void flush_cdr(const std::string& db_url,
               const std::vector<siprtp::CallRecord>& calls,
               const std::unordered_map<uint32_t, siprtp::RtpStats>& rtp) {
    siprtp::CdrWriter writer(db_url);
    for (const auto& c : calls) {
        siprtp::CdrRecord rec;
        rec.call_id = c.call_id;
        rec.invite_ts = c.invite_ts;
        rec.answer_ts = c.answer_ts;
        rec.answered = c.answered;
        rec.setup_ms = c.setup_ms();
        for (const auto& [ssrc, st] : rtp) {
            siprtp::CdrRecord::Stream stream;
            stream.ssrc = ssrc;
            stream.received = st.received;
            stream.lost = st.lost;
            stream.duplicates = st.duplicates;
            stream.jitter_ms = st.jitter_ms;
            stream.clock_hz = 8000;
            stream.codec = siprtp::lookup_codec(0).name;
            rec.streams.push_back(stream);
        }
        writer.submit(std::move(rec));
    }
    writer.close();
    std::cerr << "[main] CDR written=" << writer.written()
              << " dropped=" << writer.dropped()
              << " db_errors=" << writer.db_errors() << "\n";
}
#endif

} // namespace

int main(int argc, char** argv) {
    std::string pcap_path, interface;
    uint16_t port = 9101;
    bool serve = false;
    std::size_t nworkers = 1;
    bool pin = false;
#ifdef SIPRTP_WITH_CDR
    std::string cdr_db_url;
#endif
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--pcap") == 0 && i + 1 < argc) pcap_path = argv[++i];
        else if (std::strcmp(argv[i], "--interface") == 0 && i + 1 < argc) interface = argv[++i];
        else if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc)
            port = static_cast<uint16_t>(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--serve") == 0) serve = true;
        else if (std::strcmp(argv[i], "--workers") == 0 && i + 1 < argc)
            nworkers = static_cast<std::size_t>(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--pin") == 0) pin = true;
#ifdef SIPRTP_WITH_CDR
        else if (std::strcmp(argv[i], "--cdr-db-url") == 0 && i + 1 < argc)
            cdr_db_url = argv[++i];
#endif
    }
    if (pin) {
        int ncpu = std::thread::hardware_concurrency();
        if (ncpu > 0) {
            std::cerr << "[main] pinning to CPU 0 (of " << ncpu << " cores)\n";
            pin_thread(0);
        }
    }

    if (pcap_path.empty() == interface.empty()) {
        std::cerr << "usage: siprtp-probe (--pcap <file> | --interface <dev>)"
                     " [--serve] [--port N] [--workers N] [--pin]"
#ifdef SIPRTP_WITH_CDR
                     " [--cdr-db-url <url>]"
#endif
                     "\n";
        return 2;
    }

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    std::unique_ptr<siprtp::MetricsServer> server;

    if (nworkers == 1) {
        ProbeState state;
        if (serve) {
            server = std::make_unique<siprtp::MetricsServer>(
                port, [&] { return render_metrics(state); });
            if (!server->start()) { std::cerr << "metrics server failed\n"; return 1; }
            std::cerr << "metrics on :" << port << "/metrics (single-worker)\n";
        }
        if (!pcap_path.empty()) {
            char errbuf[PCAP_ERRBUF_SIZE];
            pcap_t* handle = pcap_open_offline(pcap_path.c_str(), errbuf);
            if (!handle) { std::cerr << "pcap: " << errbuf << "\n"; return 1; }
            pcap_pkthdr* hdr = nullptr;
            const u_char* pkt = nullptr;
            while (pcap_next_ex(handle, &hdr, &pkt) == 1) {
                const double ts = static_cast<double>(hdr->ts.tv_sec) +
                                  static_cast<double>(hdr->ts.tv_usec) / 1e6;
                process_packet(state, pkt, hdr->caplen, ts);
            }
            pcap_close(handle);
#ifdef SIPRTP_WITH_CDR
            if (!cdr_db_url.empty())
                flush_cdr(cdr_db_url, state.calls.records(), state.rtp.snapshot());
#endif
        } else {
            siprtp::LiveCapture cap;
            if (!cap.open(interface)) {
                std::cerr << "capture: cannot open " << interface
                          << " (need root/CAP_NET_RAW?)\n";
                return 1;
            }
            g_capture.store(&cap);
            const uint64_t n = cap.run([&](const siprtp::CapturedPacket& pkt) {
                process_packet(state, pkt.data, pkt.len, pkt.timestamp_s);
            }, -1);
            g_capture.store(nullptr);
            std::cerr << "captured " << n << " packets (single-worker)\n";
#ifdef SIPRTP_WITH_CDR
            if (!cdr_db_url.empty())
                flush_cdr(cdr_db_url, state.calls.records(), state.rtp.snapshot());
#endif
        }
        print_summary(state);
        if (serve && !pcap_path.empty()) {
            while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    } else {
        siprtp::WorkerPool pool(nworkers);
        if (serve) {
            server = std::make_unique<siprtp::MetricsServer>(
                port, [&] {
                    std::ostringstream os;
                    os << "# TYPE siprtp_call_setup_ms gauge\n";
                    for (const auto& c : pool.all_calls())
                        if (c.answered)
                            os << "siprtp_call_setup_ms{call_id=\"" << escape(c.call_id)
                               << "\"} " << c.setup_ms() << "\n";
                    os << "# TYPE siprtp_rtp_jitter_ms gauge\n"
                       << "# TYPE siprtp_rtp_lost_total counter\n";
                    for (const auto& [ssrc, s] : pool.all_rtp()) {
                        os << "siprtp_rtp_jitter_ms{ssrc=\"" << ssrc << "\"} " << s.jitter_ms << "\n"
                           << "siprtp_rtp_lost_total{ssrc=\"" << ssrc << "\"} " << s.lost << "\n";
                    }
                    return os.str();
                });
            if (!server->start()) { std::cerr << "metrics server failed\n"; return 1; }
            std::cerr << "metrics on :" << port << "/metrics (" << nworkers << " workers)\n";
        }
        if (!pcap_path.empty()) {
            char errbuf[PCAP_ERRBUF_SIZE];
            pcap_t* handle = pcap_open_offline(pcap_path.c_str(), errbuf);
            if (!handle) { std::cerr << "pcap: " << errbuf << "\n"; return 1; }
            pcap_pkthdr* hdr = nullptr;
            const u_char* pkt = nullptr;
            while (pcap_next_ex(handle, &hdr, &pkt) == 1) {
                const double ts = static_cast<double>(hdr->ts.tv_sec) +
                                  static_cast<double>(hdr->ts.tv_usec) / 1e6;
                const uint32_t flow = siprtp::l3_flow_hash(pkt, hdr->caplen);
                pool.submit(pkt, hdr->caplen, ts, flow);
            }
            pcap_close(handle);
#ifdef SIPRTP_WITH_CDR
            if (!cdr_db_url.empty())
                flush_cdr(cdr_db_url, pool.all_calls(), pool.all_rtp());
#endif
        } else {
            siprtp::LiveCapture cap;
            if (!cap.open(interface)) {
                std::cerr << "capture: cannot open " << interface
                          << " (need root/CAP_NET_RAW?)\n";
                return 1;
            }
            g_capture.store(&cap);
            const uint64_t n = cap.run([&](const siprtp::CapturedPacket& pkt) {
                const uint32_t flow = siprtp::l3_flow_hash(pkt.data, pkt.len);
                pool.submit(pkt.data, pkt.len, pkt.timestamp_s, flow);
            }, -1);
            g_capture.store(nullptr);
            std::cerr << "captured " << n << " packets (" << nworkers << " workers)\n";
#ifdef SIPRTP_WITH_CDR
            if (!cdr_db_url.empty())
                flush_cdr(cdr_db_url, pool.all_calls(), pool.all_rtp());
#endif
        }
        pool.close();
        print_pool_summary(pool);
    }
    return 0;
}
