#pragma once

#include "keyframe_parser.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <vector>

class Mpeg2Parser : public KeyframeParser {
public:
    explicit Mpeg2Parser(StreamConfig& config);

    void consume_pes(const std::vector<uint8_t>& payload,
                     bool has_pts,
                     uint64_t pts90k,
                     bool has_dts,
                     uint64_t dts90k,
                     std::vector<AccessUnit>& out_units) override;

    void flush(std::vector<AccessUnit>& out_units) override;

private:
    void parse_buffer();
    void handle_sequence_header(size_t start, size_t end);
    void handle_extension(size_t start, size_t end);
    void handle_gop_header(size_t start, size_t end);
    void handle_picture_start(size_t start, size_t& erase_limit);
    void finalize_current_picture(size_t end_offset, size_t& erase_limit);
    void assign_current_picture_timestamps();
    void emit_ready(std::vector<AccessUnit>& out_units);

    static size_t find_start_code(const std::vector<uint8_t>& buffer, size_t offset);
    static uint8_t parse_picture_type(const std::vector<uint8_t>& buffer, size_t start);
    static uint32_t frame_duration_from_code(uint8_t frame_rate_code, uint32_t timescale);

    StreamConfig& config_;
    std::vector<uint8_t> buffer_;
    size_t scan_pos_ = 0;
    size_t current_picture_start_ = std::numeric_limits<size_t>::max();
    uint8_t current_picture_type_ = 0;
    bool current_picture_has_pts_ = false;
    bool current_picture_has_dts_ = false;
    uint64_t current_picture_pts_ = 0;
    uint64_t current_picture_dts_ = 0;

    uint64_t pending_pts_ = 0;
    bool pending_pts_valid_ = false;
    uint64_t pending_dts_ = 0;
    bool pending_dts_valid_ = false;

    uint64_t last_assigned_pts_ = 0;
    bool last_pts_valid_ = false;

    uint32_t frame_duration_ = 3600; // default for 25fps at 90kHz

    std::vector<uint8_t> sequence_header_block_;
    std::vector<uint8_t> gop_header_;
    std::deque<AccessUnit> ready_units_;
    bool awaiting_sequence_extension_ = false;
};
