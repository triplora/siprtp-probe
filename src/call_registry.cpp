#include <mutex>
#include <mutex>
#include "siprtp/call_registry.hpp"

namespace siprtp {

void CallRegistry::register_call(const std::string& call_id, const SdpSession& sdp) {
    std::unique_lock lock(mtx_);
    calls_[call_id] = sdp;
    for (const auto& m : sdp.medias) {
        if (m.ssrc != 0) ssrc_to_clock_[m.ssrc] = m.clock_rate;
    }
}

uint32_t CallRegistry::get_clock_rate(uint32_t ssrc) const {
    std::shared_lock lock(mtx_);
    auto it = ssrc_to_clock_.find(ssrc);
    return (it != ssrc_to_clock_.end()) ? it->second : 8000;
}

} // namespace siprtp
