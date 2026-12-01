#include "siprtp/live_capture.hpp"

#include <arpa/inet.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace siprtp {

LiveCapture::~LiveCapture() { close(); }

bool LiveCapture::fail() {
    close();
    return false;
}

bool LiveCapture::open(const std::string& interface, uint32_t block_size,
                       uint32_t block_count, uint32_t frame_size) {
    close();
    fd_ = ::socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK,
                   htons(ETH_P_ALL));
    if (fd_ < 0) return false;

    int version = TPACKET_V3;
    if (::setsockopt(fd_, SOL_PACKET, PACKET_VERSION, &version, sizeof(version)) < 0)
        return fail();

    tpacket_req3 req{};
    req.tp_block_size = block_size;
    req.tp_block_nr = block_count;
    req.tp_frame_size = frame_size;
    req.tp_frame_nr = block_count * (block_size / frame_size);
    req.tp_retire_blk_tov = 100;   // ms: flush partial blocks under low traffic
    if (::setsockopt(fd_, SOL_PACKET, PACKET_RX_RING, &req, sizeof(req)) < 0)
        return fail();

    ring_size_ = static_cast<size_t>(block_size) * block_count;
    ring_ = static_cast<uint8_t*>(::mmap(nullptr, ring_size_, PROT_READ | PROT_WRITE,
                                         MAP_SHARED, fd_, 0));
    if (ring_ == MAP_FAILED) { ring_ = nullptr; ring_size_ = 0; return fail(); }
    block_size_ = block_size;
    block_count_ = block_count;
    frame_size_ = frame_size;

    sockaddr_ll sll{};
    sll.sll_family = AF_PACKET;
    sll.sll_protocol = htons(ETH_P_ALL);
    sll.sll_ifindex = static_cast<int>(::if_nametoindex(interface.c_str()));
    if (sll.sll_ifindex == 0) return fail();
    if (::bind(fd_, reinterpret_cast<sockaddr*>(&sll), sizeof(sll)) < 0) return fail();
    return true;
}

void LiveCapture::close() {
    running_ = false;
    if (ring_) { ::munmap(ring_, ring_size_); ring_ = nullptr; ring_size_ = 0; }
    if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
}

void LiveCapture::stop() { running_ = false; }

uint64_t LiveCapture::run(const PacketHandler& handler, int timeout_ms) {
    if (fd_ < 0 || !ring_) return 0;
    running_ = true;
    const auto deadline = (timeout_ms >= 0)
        ? std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms)
        : std::chrono::steady_clock::time_point::max();
    uint64_t count = 0, blocks = 0, frames = 0;
    uint32_t block_idx = 0;

    while (running_) {
        auto* pbd = reinterpret_cast<tpacket_block_desc*>(
            ring_ + static_cast<size_t>(block_idx) * block_size_);

        if ((pbd->hdr.bh1.block_status & TP_STATUS_USER) == 0) {
            if (timeout_ms >= 0 && std::chrono::steady_clock::now() >= deadline) break;
            int wait_ms = 100;
            if (timeout_ms >= 0) {
                const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                    deadline - std::chrono::steady_clock::now()).count();
                if (left <= 0) break;
                wait_ms = static_cast<int>(std::min<long>(left, 100));
            }
            pollfd pfd{fd_, POLLIN, 0};
            ::poll(&pfd, 1, wait_ms);
            continue;
        }

        const uint32_t num_pkts = pbd->hdr.bh1.num_pkts;   // snapshot once per block
        auto* hdr = reinterpret_cast<tpacket3_hdr*>(
            reinterpret_cast<uint8_t*>(pbd) + pbd->hdr.bh1.offset_to_first_pkt);
        for (uint32_t i = 0; i < num_pkts && running_; ++i) {
            if (hdr->tp_status & TP_STATUS_USER) {
                CapturedPacket pkt;
                pkt.data = reinterpret_cast<const uint8_t*>(hdr) + hdr->tp_mac;
                pkt.len = hdr->tp_snaplen;
                pkt.timestamp_s = static_cast<double>(hdr->tp_sec) +
                                  static_cast<double>(hdr->tp_nsec) / 1e9;
                handler(pkt);
                ++count;
            }
            ++frames;
            const uint32_t next = hdr->tp_next_offset;     // guard: never stall on 0
            hdr = reinterpret_cast<tpacket3_hdr*>(
                reinterpret_cast<uint8_t*>(hdr) + (next != 0 ? next : frame_size_));
        }
        pbd->hdr.bh1.block_status = TP_STATUS_KERNEL;      // devolve o bloco ao kernel
        ++blocks;
        block_idx = (block_idx + 1) % block_count_;
    }
    running_ = false;
    std::fprintf(stderr,
                 "[live] blocks=%llu frames=%llu events=%llu\n",
                 static_cast<unsigned long long>(blocks),
                 static_cast<unsigned long long>(frames),
                 static_cast<unsigned long long>(count));
    return count;
}

} // namespace siprtp
