#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace siprtp {

// Minimal epoll (level-triggered) HTTP endpoint serving Prometheus text.
// Short-lived connections; small responses written in one shot (see README).
class MetricsServer {
public:
    MetricsServer(uint16_t port, std::function<std::string()> render);
    ~MetricsServer();
    MetricsServer(const MetricsServer&) = delete;
    MetricsServer& operator=(const MetricsServer&) = delete;
    bool start();
    void stop();
private:
    void run();
    uint16_t port_;
    std::function<std::string()> render_;
    int listen_fd_{-1};
    int epoll_fd_{-1};
    std::atomic<bool> running_{false};
    std::thread thread_;
};

} // namespace siprtp
