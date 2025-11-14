#pragma once

#include "keyframe_parser.h"

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

struct PesPacket {
    std::vector<uint8_t> data;
    bool has_pts = false;
    bool has_dts = false;
    uint64_t pts90k = 0;
    uint64_t dts90k = 0;
    bool started = false;
};

class TsReader {
public:
    explicit TsReader(const std::string& path);
    bool extract_keyframe_units(std::vector<AccessUnit>& keyframes, StreamConfig& config);

private:
    bool parse_pat(const uint8_t* payload, size_t length, bool payload_start);
    bool parse_pmt(const uint8_t* payload, size_t length, bool payload_start);
    void handle_video_packet(const uint8_t* payload, size_t length, bool payload_unit_start_indicator,
                             uint8_t continuity_counter,
                             std::vector<AccessUnit>& keyframes,
                             KeyframeParser* parser);
    void finalize_pes(std::vector<AccessUnit>& keyframes, KeyframeParser* parser);

    static bool parse_pes_header(const std::vector<uint8_t>& buffer, size_t& header_length,
                                 bool& has_pts, uint64_t& pts, bool& has_dts, uint64_t& dts);

    std::ifstream input_;
    uint16_t pmt_pid_ = 0xFFFF;
    uint16_t video_pid_ = 0xFFFF;
    uint8_t expected_continuity_[8192] = {0};
    bool continuity_initialized_[8192] = {false};
    PesPacket pes_;
    Codec codec_ = Codec::H264;
    bool codec_determined_ = false;
    bool unsupported_video_stream_ = false;
    uint8_t unsupported_stream_type_ = 0;
};
