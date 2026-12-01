#include "siprtp/call_tracker.hpp"
#include "siprtp/metrics_server.hpp"
#include "siprtp/rtp_analyzer.hpp"
#include "siprtp/sip_parser.hpp"

#include <pcap.h>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <string_view>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <thread>

namespace {
std::atomic<bool> g_stop{false};

std::string escape(std::string_view s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c != '\n' && c != '\r') out += c;
    }
    return out;
}
} // namespace

int main(int argc, char** argv) {
    std::string pcap_path;
    uint16_t port = 9101;
    bool serve = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--pcap") == 0 && i + 1 < argc) pcap_path = argv[++i];
        else if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc)
            port = static_cast<uint16_t>(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--serve") == 0) serve = true;
    }
    if (pcap_path.empty()) {
        std::cerr << "usage: siprtp-probe --pcap <file> [--serve] [--port N]\n";
        return 2;
    }

    char errbuf[PCAP_ERRBUF_SIZE];
    pcap_t* handle = pcap_open_offline(pcap_path.c_str(), errbuf);
    if (!handle) { std::cerr << "pcap: " << errbuf << "\n"; return 1; }

    siprtp::CallTracker calls;
    siprtp::RtpAnalyzer rtp;
    std::shared_mutex mtx;

    std::unique_ptr<siprtp::MetricsServer> server;
    if (serve) {
        server = std::make_unique<siprtp::MetricsServer>(port, [&] {
            std::shared_lock lock(mtx);
            std::ostringstream os;
            os << "# TYPE siprtp_call_setup_ms gauge\n";
            for (const auto& c : calls.records())
                if (c.answered)
                    os << "siprtp_call_setup_ms{call_id=\"" << escape(c.call_id)
                       << "\"} " << c.setup_ms() << "\n";
            os << "# TYPE siprtp_rtp_jitter_ms gauge\n"
               << "# TYPE siprtp_rtp_lost_total counter\n";
            for (const auto& [ssrc, s] : rtp.snapshot()) {
                os << "siprtp_rtp_jitter_ms{ssrc=\"" << ssrc << "\"} " << s.jitter_ms << "\n"
                   << "siprtp_rtp_lost_total{ssrc=\"" << ssrc << "\"} " << s.lost << "\n";
            }
            return os.str();
        });
        if (!server->start()) { std::cerr << "metrics server failed\n"; return 1; }
        std::cerr << "metrics on :" << port << "/metrics\n";
    }

    pcap_pkthdr* hdr = nullptr;
    const u_char* pkt = nullptr;
    while (pcap_next_ex(handle, &hdr, &pkt) == 1) {
        if (hdr->caplen < 14 + 20 + 8) continue;
        const uint8_t* p = pkt;
        if (p[12] != 0x08 || p[13] != 0x00) continue;          // Ethernet IPv4
        const uint8_t* ip = p + 14;
        const size_t ihl = static_cast<size_t>(ip[0] & 0x0F) * 4;
        if (ihl < 20 || ip[9] != 17) continue;                 // UDP only
        if (hdr->caplen < 14 + ihl + 8) continue;
        const uint8_t* udp = ip + ihl;
        const uint16_t dport = static_cast<uint16_t>((udp[2] << 8) | udp[3]);
        const uint16_t sport = static_cast<uint16_t>((udp[0] << 8) | udp[1]);
        const uint8_t* payload = udp + 8;
        const size_t plen = hdr->caplen - (14 + ihl + 8);
        const double ts = static_cast<double>(hdr->ts.tv_sec) +
                          static_cast<double>(hdr->ts.tv_usec) / 1e6;

        std::unique_lock lock(mtx);
        if (dport == 5060 || sport == 5060) {
            if (auto m = siprtp::parse_sip(
                    std::string_view(reinterpret_cast<const char*>(payload), plen)))
                calls.on_message(*m, ts);
        } else if (auto h = siprtp::parse_rtp(payload, plen)) {
            rtp.on_packet(*h, ts);                             // heuristic: see README
        }
    }
    pcap_close(handle);

    {   // JSON summary to stdout (consumed by golden tests)
        std::shared_lock lock(mtx);
        std::cout << std::fixed << std::setprecision(3) << "{\"calls\":[";
        bool first = true;
        for (const auto& c : calls.records()) {
            if (!c.answered) continue;
            if (!first) std::cout << ",";
            first = false;
            std::cout << "{\"call_id\":\"" << escape(c.call_id)
                      << "\",\"setup_ms\":" << c.setup_ms() << "}";
        }
        std::cout << "],\"rtp\":[";
        first = true;
        for (const auto& [ssrc, s] : rtp.snapshot()) {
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

    if (serve) {
        std::signal(SIGINT, [](int) { g_stop = true; });
        while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    return 0;
}
