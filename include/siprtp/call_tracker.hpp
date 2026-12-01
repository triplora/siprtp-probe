#pragma once
#include "siprtp/sip_parser.hpp"
#include <string>
#include <unordered_map>
#include <vector>

namespace siprtp {

struct CallRecord {
    std::string call_id;
    double invite_ts{0};
    double answer_ts{0};
    bool answered{false};
    double setup_ms() const { return (answer_ts - invite_ts) * 1000.0; }
};

class CallTracker {
public:
    void on_message(const SipMessage& m, double ts);
    std::vector<CallRecord> records() const;
private:
    std::unordered_map<std::string, CallRecord> calls_;
};

} // namespace siprtp
