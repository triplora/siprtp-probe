#include "siprtp/sdp_parser.hpp"
#include <charconv>
#include <cstring>

namespace siprtp {

namespace {
int parse_int(std::string_view s) {
    int v = 0; std::from_chars(s.data(), s.data() + s.size(), v); return v;
}
std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front()==' '||s.front()=='\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back()==' '||s.back()=='\t'||s.back()=='\r')) s.remove_suffix(1);
    return s;
}
} // namespace

SdpSession parse_sdp(std::string_view body) {
    SdpSession sess;
    SdpMedia* current_media = nullptr;

    auto next_line = [&](std::string_view& rest) {
        auto pos = rest.find('\n');
        auto line = rest.substr(0, pos);
        rest = (pos == std::string_view::npos) ? std::string_view{} : rest.substr(pos + 1);
        return line;
    };

    while (!body.empty()) {
        auto line = trim(next_line(body));
        if (line.size() < 2 || line[1] != '=') continue;
        char type = line[0];
        auto val = trim(line.substr(2));

        if (type == 'm' && val.substr(0, 6) == "audio ") {
            sess.medias.emplace_back();
            current_media = &sess.medias.back();
            // m=audio <port> RTP/AVP <pt>
            auto sp1 = val.find(' ', 6);
            if (sp1 != std::string_view::npos) {
                current_media->port = static_cast<uint16_t>(parse_int(val.substr(6, sp1 - 6)));
                auto sp2 = val.find(' ', sp1 + 1);
                if (sp2 != std::string_view::npos)
                    current_media->payload_type = static_cast<uint8_t>(parse_int(val.substr(sp2 + 1)));
            }
        } else if (type == 'a' && current_media) {
            if (val.substr(0, 7) == "rtpmap:") {
                // a=rtpmap:<pt> <codec>/<clock_rate>[/<channels>]
                auto pt_end = val.find(' ', 7);
                if (pt_end != std::string_view::npos && parse_int(val.substr(7, pt_end - 7)) == current_media->payload_type) {
                    auto codec_part = val.substr(pt_end + 1);
                    auto slash = codec_part.find('/');
                    if (slash != std::string_view::npos) {
                        current_media->codec_name = std::string(codec_part.substr(0, slash));
                        current_media->clock_rate = static_cast<uint32_t>(parse_int(codec_part.substr(slash + 1)));
                    }
                }
            } else if (val.substr(0, 5) == "ssrc:") {
                // a=ssrc:<ssrc> ...
                auto sp = val.find(' ', 5);
                if (sp != std::string_view::npos)
                    current_media->ssrc = static_cast<uint32_t>(parse_int(val.substr(5, sp - 5)));
            }
        }
    }
    return sess;
}

} // namespace siprtp
