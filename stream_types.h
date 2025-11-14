#pragma once

#include <cstdint>
#include <vector>

enum class Codec {
    H264,
    H265,
    MPEG2
};

struct AccessUnit {
    std::vector<std::vector<uint8_t>> nal_units; // Used by AVC/HEVC
    std::vector<uint8_t> raw_bytes;              // Used by MPEG-2
    uint64_t pts90k = 0;
    uint64_t dts90k = 0;
    bool keyframe = false;
};

struct StreamConfig {
    Codec codec = Codec::H264;
    uint32_t timescale = 90000;
    std::vector<uint8_t> vps;
    std::vector<uint8_t> sps;
    std::vector<uint8_t> pps;
    std::vector<uint8_t> mpeg_sequence_header;
    uint16_t width = 0;
    uint16_t height = 0;
};
