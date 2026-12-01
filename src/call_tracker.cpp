#include "siprtp/call_tracker.hpp"

namespace siprtp {

void CallTracker::on_message(const SipMessage& m, double ts) {
    const std::string key(m.call_id);
    if (!m.is_response && m.method == "INVITE") {
        auto& c = calls_[key];
        if (c.call_id.empty()) { c.call_id = key; c.invite_ts = ts; }
    } else if (m.is_response && m.status == 200 && m.cseq_method == "INVITE") {
        auto it = calls_.find(key);
        if (it != calls_.end() && !it->second.answered) {
            it->second.answered = true;
            it->second.answer_ts = ts;
        }
    }
}

std::vector<CallRecord> CallTracker::records() const {
    std::vector<CallRecord> out;
    out.reserve(calls_.size());
    for (const auto& [_, c] : calls_) out.push_back(c);
    return out;
}

} // namespace siprtp
