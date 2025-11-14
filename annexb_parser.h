#pragma once

#include "keyframe_parser.h"

#include <cstdint>
#include <string>
#include <vector>

class AnnexBParser : public KeyframeParser {
public:
    AnnexBParser(StreamConfig& config, Codec codec);

    void consume_pes(const std::vector<uint8_t>& pes_payload,
                     bool has_pts,
                     uint64_t pts90k,
                     bool has_dts,
                     uint64_t dts90k,
                     std::vector<AccessUnit>& out_units) override;

private:
    void handle_nal(const std::vector<uint8_t>& nal);
    bool is_keyframe_nal(const std::vector<uint8_t>& nal) const;
    bool is_access_unit_delimiter(const std::vector<uint8_t>& nal) const;
    void parse_h264_sps();

    static std::vector<std::vector<uint8_t>> split_annexb(const uint8_t* data, size_t size);
    static std::vector<uint8_t> ebsp_to_rbsp(const uint8_t* data, size_t length);

    StreamConfig& config_;
    Codec codec_;
    bool have_dimensions_ = false;
};
