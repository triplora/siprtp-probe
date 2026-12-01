#pragma once
#include <optional>
#include <string_view>

namespace siprtp {

struct SipMessage {
    bool is_response{false};
    std::string_view method;       // request method (INVITE, ACK, BYE...)
    int status{0};                 // response status (180, 200...)
    std::string_view call_id;
    int cseq{0};
    std::string_view cseq_method;  // method echoed in CSeq header
};

// Zero-copy parse. Returned views alias `data` and are only valid
// while the underlying buffer lives. Caller processes immediately.
std::optional<SipMessage> parse_sip(std::string_view data);

} // namespace siprtp
