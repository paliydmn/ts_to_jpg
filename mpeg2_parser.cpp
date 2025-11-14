#include "mpeg2_parser.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

namespace {
constexpr size_t kInvalidIndex = std::numeric_limits<size_t>::max();

uint32_t map_frame_duration(uint8_t code, uint32_t timescale) {
    struct RateEntry {
        uint32_t numerator;
        uint32_t denominator;
    };
    static const RateEntry table[] = {
        {0, 0},           // 0 (forbidden)
        {24000, 1001},    // 23.976
        {24, 1},          // 24
        {25, 1},          // 25
        {30000, 1001},    // 29.97
        {30, 1},          // 30
        {50, 1},          // 50
        {60000, 1001},    // 59.94
        {60, 1}           // 60
    };

    if (code >= sizeof(table) / sizeof(table[0]) || table[code].numerator == 0) {
        return timescale / 25;
    }
    const auto& entry = table[code];
    uint64_t duration = static_cast<uint64_t>(timescale) * entry.denominator;
    duration = (duration + entry.numerator / 2) / entry.numerator;
    if (duration == 0) {
        duration = timescale / 25;
    }
    return static_cast<uint32_t>(duration);
}
}

Mpeg2Parser::Mpeg2Parser(StreamConfig& config)
    : config_(config) {}

void Mpeg2Parser::consume_pes(const std::vector<uint8_t>& payload,
                              bool has_pts,
                              uint64_t pts90k,
                              bool has_dts,
                              uint64_t dts90k,
                              std::vector<AccessUnit>& out_units) {
    if (payload.empty()) {
        return;
    }

    buffer_.insert(buffer_.end(), payload.begin(), payload.end());
    if (has_pts) {
        pending_pts_ = pts90k;
        pending_pts_valid_ = true;
    }
    if (has_dts) {
        pending_dts_ = dts90k;
        pending_dts_valid_ = true;
    }

    parse_buffer();
    emit_ready(out_units);
}

void Mpeg2Parser::flush(std::vector<AccessUnit>& out_units) {
    size_t erase_limit = 0;
    if (current_picture_start_ != kInvalidIndex && buffer_.size() > current_picture_start_) {
        finalize_current_picture(buffer_.size(), erase_limit);
    }
    if (erase_limit > 0 && erase_limit <= buffer_.size()) {
        buffer_.erase(buffer_.begin(), buffer_.begin() + erase_limit);
    } else {
        buffer_.clear();
    }
    current_picture_start_ = kInvalidIndex;
    scan_pos_ = 0;
    emit_ready(out_units);
}

void Mpeg2Parser::parse_buffer() {
    size_t erase_limit = 0;
    while (true) {
        size_t start = find_start_code(buffer_, scan_pos_);
        if (start == kInvalidIndex) {
            break;
        }
        if (start + 4 > buffer_.size()) {
            break;
        }
        size_t next = find_start_code(buffer_, start + 4);
        if (next == kInvalidIndex) {
            // Needs more data.
            break;
        }
        uint8_t code = buffer_[start + 3];
        switch (code) {
        case 0xB3:
            handle_sequence_header(start, next);
            break;
        case 0xB5:
            handle_extension(start, next);
            break;
        case 0xB8:
            handle_gop_header(start, next);
            break;
        case 0x00:
            if (buffer_.size() < start + 6) {
                return;
            }
            handle_picture_start(start, erase_limit);
            break;
        default:
            break;
        }
        scan_pos_ = next;
    }

    if (erase_limit > 0 && erase_limit <= buffer_.size()) {
        buffer_.erase(buffer_.begin(), buffer_.begin() + erase_limit);
        if (scan_pos_ >= erase_limit) {
            scan_pos_ -= erase_limit;
        } else {
            scan_pos_ = 0;
        }
        if (current_picture_start_ != kInvalidIndex) {
            if (current_picture_start_ >= erase_limit) {
                current_picture_start_ -= erase_limit;
            } else {
                current_picture_start_ = kInvalidIndex;
            }
        }
    }
}

void Mpeg2Parser::handle_sequence_header(size_t start, size_t end) {
    sequence_header_block_.assign(buffer_.begin() + start, buffer_.begin() + end);
    awaiting_sequence_extension_ = true;

    if (end - start >= 8) {
        const uint8_t* data = buffer_.data() + start + 4;
        uint16_t width = static_cast<uint16_t>((data[0] << 4) | (data[1] >> 4));
        uint16_t height = static_cast<uint16_t>(((data[1] & 0x0F) << 8) | data[2]);
        uint8_t frame_rate_code = data[3] & 0x0F;
        config_.width = width;
        config_.height = height;
        frame_duration_ = frame_duration_from_code(frame_rate_code, config_.timescale);
        config_.mpeg_sequence_header = sequence_header_block_;
    }
}

void Mpeg2Parser::handle_extension(size_t start, size_t end) {
    if (!awaiting_sequence_extension_) {
        return;
    }
    awaiting_sequence_extension_ = false;
    if (end <= start + 4) {
        return;
    }
    uint8_t extension_id = buffer_[start + 4] >> 4;
    if (extension_id == 1) { // sequence extension
        sequence_header_block_.insert(sequence_header_block_.end(), buffer_.begin() + start,
                                      buffer_.begin() + end);
        config_.mpeg_sequence_header = sequence_header_block_;
    }
}

void Mpeg2Parser::handle_gop_header(size_t start, size_t end) {
    awaiting_sequence_extension_ = false;
    gop_header_.assign(buffer_.begin() + start, buffer_.begin() + end);
}

void Mpeg2Parser::handle_picture_start(size_t start, size_t& erase_limit) {
    awaiting_sequence_extension_ = false;
    if (current_picture_start_ != kInvalidIndex) {
        finalize_current_picture(start, erase_limit);
    }

    current_picture_start_ = start;
    current_picture_type_ = parse_picture_type(buffer_, start);
    assign_current_picture_timestamps();
}

void Mpeg2Parser::finalize_current_picture(size_t end_offset, size_t& erase_limit) {
    if (current_picture_start_ == kInvalidIndex || end_offset <= current_picture_start_) {
        current_picture_start_ = kInvalidIndex;
        current_picture_has_pts_ = false;
        current_picture_has_dts_ = false;
        return;
    }

    bool is_keyframe = (current_picture_type_ == 1);
    if (is_keyframe && !sequence_header_block_.empty()) {
        AccessUnit au;
        au.keyframe = true;
        au.raw_bytes = sequence_header_block_;
        if (!gop_header_.empty()) {
            au.raw_bytes.insert(au.raw_bytes.end(), gop_header_.begin(), gop_header_.end());
        }
        au.raw_bytes.insert(au.raw_bytes.end(), buffer_.begin() + current_picture_start_,
                            buffer_.begin() + end_offset);
        static const uint8_t seq_end_code[] = {0x00, 0x00, 0x01, 0xB7};
        au.raw_bytes.insert(au.raw_bytes.end(), std::begin(seq_end_code), std::end(seq_end_code));
        if (current_picture_has_pts_) {
            au.pts90k = current_picture_pts_;
            last_assigned_pts_ = current_picture_pts_;
            last_pts_valid_ = true;
        } else if (last_pts_valid_) {
            last_assigned_pts_ += frame_duration_;
            au.pts90k = last_assigned_pts_;
        } else {
            au.pts90k = 0;
            last_assigned_pts_ = au.pts90k;
            last_pts_valid_ = true;
        }
        if (current_picture_has_dts_) {
            au.dts90k = current_picture_dts_;
        } else {
            au.dts90k = au.pts90k;
        }
        ready_units_.push_back(std::move(au));
    }

    erase_limit = std::max(erase_limit, end_offset);
    current_picture_start_ = kInvalidIndex;
    current_picture_has_pts_ = false;
    current_picture_has_dts_ = false;
}

void Mpeg2Parser::assign_current_picture_timestamps() {
    if (pending_pts_valid_) {
        current_picture_pts_ = pending_pts_;
        current_picture_has_pts_ = true;
        pending_pts_valid_ = false;
        last_assigned_pts_ = current_picture_pts_;
        last_pts_valid_ = true;
    } else if (last_pts_valid_) {
        current_picture_pts_ = last_assigned_pts_ + frame_duration_;
        current_picture_has_pts_ = true;
        last_assigned_pts_ = current_picture_pts_;
    } else {
        current_picture_has_pts_ = false;
    }

    if (pending_dts_valid_) {
        current_picture_dts_ = pending_dts_;
        current_picture_has_dts_ = true;
        pending_dts_valid_ = false;
    } else if (current_picture_has_pts_) {
        current_picture_dts_ = current_picture_pts_;
        current_picture_has_dts_ = true;
    } else {
        current_picture_has_dts_ = false;
    }
}

void Mpeg2Parser::emit_ready(std::vector<AccessUnit>& out_units) {
    while (!ready_units_.empty()) {
        out_units.push_back(std::move(ready_units_.front()));
        ready_units_.pop_front();
    }
}

size_t Mpeg2Parser::find_start_code(const std::vector<uint8_t>& buffer, size_t offset) {
    if (offset >= buffer.size()) {
        return kInvalidIndex;
    }
    for (size_t i = offset; i + 3 <= buffer.size(); ++i) {
        if (buffer[i] == 0x00 && buffer[i + 1] == 0x00 && buffer[i + 2] == 0x01) {
            return i;
        }
    }
    return kInvalidIndex;
}

uint8_t Mpeg2Parser::parse_picture_type(const std::vector<uint8_t>& buffer, size_t start) {
    if (start + 5 >= buffer.size()) {
        return 0;
    }
    uint16_t val = static_cast<uint16_t>((buffer[start + 4] << 8) | buffer[start + 5]);
    uint8_t type = static_cast<uint8_t>((val >> 3) & 0x07);
    return type;
}

uint32_t Mpeg2Parser::frame_duration_from_code(uint8_t frame_rate_code, uint32_t timescale) {
    return map_frame_duration(frame_rate_code, timescale);
}
