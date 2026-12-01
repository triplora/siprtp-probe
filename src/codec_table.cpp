#include "siprtp/codec_table.hpp"

namespace siprtp {

const std::unordered_map<uint8_t, CodecInfo>& codec_table() {
    static const std::unordered_map<uint8_t, CodecInfo> t = {
        {0,   {"PCMU",  8000}},
        {8,   {"PCMA",  8000}},
        {9,   {"G722",  8000}},
        {18,  {"G729",  8000}},
        {96,  {"G726-32", 8000}},
        {111, {"opus",  48000}},
    };
    return t;
}

const CodecInfo& lookup_codec(uint8_t payload_type) {
    static const CodecInfo unknown{"unknown", 8000};
    const auto& t = codec_table();
    auto it = t.find(payload_type);
    return (it != t.end()) ? it->second : unknown;
}

} // namespace siprtp
