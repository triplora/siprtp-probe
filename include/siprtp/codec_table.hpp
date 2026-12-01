#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>

namespace siprtp {

struct CodecInfo {
    std::string name;
    uint32_t clock_rate;
};

const CodecInfo& lookup_codec(uint8_t payload_type);
const std::unordered_map<uint8_t, CodecInfo>& codec_table();

} // namespace siprtp
