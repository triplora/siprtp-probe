#include "siprtp/sip_parser.hpp"
#include <cctype>
#include <charconv>

namespace siprtp {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool ieq(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

int to_int(std::string_view s) {
    int v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}

std::string_view next_line(std::string_view& rest) {
    auto pos = rest.find("\r\n");
    auto line = rest.substr(0, pos);
    rest = (pos == std::string_view::npos) ? std::string_view{} : rest.substr(pos + 2);
    return line;
}

} // namespace

std::optional<SipMessage> parse_sip(std::string_view data) {
    if (data.size() < 7) return std::nullopt;
    auto rest = data;
    auto line = next_line(rest);
    SipMessage m;

    if (line.substr(0, 7) == "SIP/2.0") {
        m.is_response = true;
        m.status = to_int(trim(line.substr(7)).substr(0, 3));
        if (m.status < 100 || m.status > 699) return std::nullopt;
    } else {
        auto sp = line.find(' ');
        if (sp == std::string_view::npos) return std::nullopt;
        m.method = line.substr(0, sp);
    }

    while (!rest.empty()) {
        auto h = next_line(rest);
        if (h.empty()) break; // end of headers
        auto colon = h.find(':');
        if (colon == std::string_view::npos) continue;
        auto name = trim(h.substr(0, colon));
        auto val  = trim(h.substr(colon + 1));
        if (ieq(name, "call-id") || ieq(name, "i")) {
            m.call_id = val;
        } else if (ieq(name, "cseq")) {
            auto sp = val.find(' ');
            m.cseq = to_int(val.substr(0, sp));
            if (sp != std::string_view::npos) m.cseq_method = trim(val.substr(sp + 1));
        }
    }
    if (m.call_id.empty()) return std::nullopt;
    return m;
}

} // namespace siprtp
