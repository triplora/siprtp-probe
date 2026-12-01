#include "siprtp/metrics_server.hpp"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>

namespace siprtp {
namespace {

struct FdGuard {                     // RAII for file descriptors
    int fd;
    explicit FdGuard(int f) : fd(f) {}
    ~FdGuard() { if (fd >= 0) ::close(fd); }
    FdGuard(const FdGuard&) = delete;
    FdGuard& operator=(const FdGuard&) = delete;
};

} // namespace

MetricsServer::MetricsServer(uint16_t port, std::function<std::string()> render)
    : port_(port), render_(std::move(render)) {}

MetricsServer::~MetricsServer() { stop(); }

bool MetricsServer::start() {
    listen_fd_ = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listen_fd_ < 0) return false;
    int one = 1;
    ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port_);
    if (::bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 ||
        ::listen(listen_fd_, 128) < 0) return false;

    epoll_fd_ = ::epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd_ < 0) return false;
    epoll_event ev{};
    ev.events = EPOLLIN;             // level-triggered: simpler, safe
    ev.data.fd = listen_fd_;
    if (::epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, listen_fd_, &ev) < 0) return false;

    running_ = true;
    thread_ = std::thread([this] { run(); });
    return true;
}

void MetricsServer::stop() {
    if (running_.exchange(false) && thread_.joinable()) thread_.join();
    if (epoll_fd_ >= 0) { ::close(epoll_fd_); epoll_fd_ = -1; }
    if (listen_fd_ >= 0) { ::close(listen_fd_); listen_fd_ = -1; }
}

void MetricsServer::run() {
    epoll_event events[16];
    while (running_) {
        const int n = ::epoll_wait(epoll_fd_, events, 16, 200);
        for (int i = 0; i < n; ++i) {
            if (events[i].data.fd != listen_fd_) continue;
            for (;;) {
                const int c = ::accept4(listen_fd_, nullptr, nullptr,
                                        SOCK_NONBLOCK | SOCK_CLOEXEC);
                if (c < 0) break;    // EAGAIN: all pending accepts drained
                FdGuard client(c);
                char buf[1024];
                (void)::recv(client.fd, buf, sizeof(buf), 0); // drain request
                const std::string body = render_();
                const std::string resp =
                    "HTTP/1.1 200 OK\r\nContent-Type: text/plain; version=0.0.4\r\n"
                    "Content-Length: " + std::to_string(body.size()) +
                    "\r\nConnection: close\r\n\r\n" + body;
                // Small payload: single write fits the socket buffer.
                // Roadmap: EPOLLOUT state machine for large responses.
                (void)::send(client.fd, resp.data(), resp.size(), MSG_NOSIGNAL);
            }
        }
    }
}

} // namespace siprtp
