#include "annexb_parser.h"

#include "bit_reader.h"

#include <algorithm>
#include <cstring>
#include <iostream>
#include <utility>

AnnexBParser::AnnexBParser(StreamConfig& config, Codec codec)
    : config_(config), codec_(codec) {}

void AnnexBParser::consume_pes(const std::vector<uint8_t>& es_payload,
                               bool has_pts,
                               uint64_t pts90k,
                               bool has_dts,
                               uint64_t dts90k,
                               std::vector<AccessUnit>& out_units) {
    if (es_payload.empty()) {
        return;
    }

    auto nal_units = split_annexb(es_payload.data(), es_payload.size());
    if (nal_units.empty()) {
        return;
    }

    std::vector<std::vector<uint8_t>> sample_nals;
    bool keyframe = false;

    for (const auto& nal : nal_units) {
        if (nal.empty()) {
            continue;
        }

        handle_nal(nal);

        if (is_access_unit_delimiter(nal)) {
            continue;
        }

        if (is_keyframe_nal(nal)) {
            keyframe = true;
        }

        uint8_t nal_type = codec_ == Codec::H264 ? (nal[0] & 0x1F) : ((nal[0] >> 1) & 0x3F);
        if (codec_ == Codec::H264 && (nal_type == 7 || nal_type == 8)) {
            continue; // SPS/PPS go into the config record instead of samples.
        }
        if (codec_ == Codec::H265 && (nal_type == 32 || nal_type == 33 || nal_type == 34)) {
            continue;
        }
        if (is_access_unit_delimiter(nal)) {
            continue;
        }
        sample_nals.push_back(nal);
    }

    if (!keyframe || sample_nals.empty()) {
        return;
    }

    AccessUnit au;
    au.keyframe = true;
    au.nal_units = std::move(sample_nals);
    au.pts90k = has_pts ? pts90k : 0;
    au.dts90k = has_dts ? dts90k : au.pts90k;
    out_units.push_back(std::move(au));
}

void AnnexBParser::handle_nal(const std::vector<uint8_t>& nal) {
    if (codec_ == Codec::H264) {
        uint8_t nal_type = nal[0] & 0x1F;
        if (nal_type == 7) {
            config_.sps = nal;
            parse_h264_sps();
        } else if (nal_type == 8) {
            config_.pps = nal;
        }
    } else {
        uint8_t nal_type = (nal[0] >> 1) & 0x3F;
        if (nal_type == 32) {
            config_.vps = nal;
        } else if (nal_type == 33) {
            config_.sps = nal;
        } else if (nal_type == 34) {
            config_.pps = nal;
        }
    }
}

bool AnnexBParser::is_keyframe_nal(const std::vector<uint8_t>& nal) const {
    if (codec_ == Codec::H264) {
        uint8_t nal_type = nal[0] & 0x1F;
        return nal_type == 5;
    }
    uint8_t nal_type = (nal[0] >> 1) & 0x3F;
    return nal_type >= 16 && nal_type <= 21;
}

bool AnnexBParser::is_access_unit_delimiter(const std::vector<uint8_t>& nal) const {
    if (codec_ == Codec::H264) {
        return (nal[0] & 0x1F) == 9;
    }
    return ((nal[0] >> 1) & 0x3F) == 35;
}

void AnnexBParser::parse_h264_sps() {
    if (have_dimensions_ || config_.sps.size() <= 4) {
        return;
    }

    if (config_.sps.size() <= 1) {
        return;
    }

    auto rbsp = ebsp_to_rbsp(config_.sps.data() + 1, config_.sps.size() - 1);
    if (rbsp.empty()) {
        return;
    }

    BitReader br(rbsp.data(), rbsp.size());
    uint32_t profile_idc = br.read_bits(8);
    br.read_bits(8); // constraint flags + reserved
    br.read_bits(8); // level idc
    br.read_ue();    // seq_parameter_set_id

    uint32_t chroma_format_idc = 1;
    if (profile_idc == 100 || profile_idc == 110 || profile_idc == 122 || profile_idc == 244 ||
        profile_idc == 44 || profile_idc == 83 || profile_idc == 86 || profile_idc == 118 ||
        profile_idc == 128 || profile_idc == 138 || profile_idc == 139 || profile_idc == 134 ||
        profile_idc == 135) {
        chroma_format_idc = br.read_ue();
        if (chroma_format_idc == 3) {
            br.read_bit(); // separate_colour_plane_flag
        }
        br.read_ue(); // bit_depth_luma_minus8
        br.read_ue(); // bit_depth_chroma_minus8
        br.read_bit(); // qpprime_y_zero_transform_bypass_flag
        if (br.read_bit()) { // seq_scaling_matrix_present_flag
            const size_t scaling_count = (chroma_format_idc != 3) ? 8 : 12;
            for (size_t i = 0; i < scaling_count; ++i) {
                if (!br.more_data()) {
                    break;
                }
                if (br.read_bit()) { // seq_scaling_list_present_flag
                    size_t size_of_scaling_list = (i < 6) ? 16 : 64;
                    int32_t last_scale = 8;
                    int32_t next_scale = 8;
                    for (size_t j = 0; j < size_of_scaling_list; ++j) {
                        if (next_scale != 0) {
                            next_scale = (last_scale + br.read_se() + 256) % 256;
                        }
                        last_scale = (next_scale == 0) ? last_scale : next_scale;
                    }
                }
            }
        }
    }

    br.read_ue(); // log2_max_frame_num_minus4
    uint32_t pic_order_cnt_type = br.read_ue();
    if (pic_order_cnt_type == 0) {
        br.read_ue(); // log2_max_pic_order_cnt_lsb_minus4
    } else if (pic_order_cnt_type == 1) {
        br.read_bit(); // delta_pic_order_always_zero_flag
        br.read_se();  // offset_for_non_ref_pic
        br.read_se();  // offset_for_top_to_bottom_field
        uint32_t num_ref_frames_in_pic_order_cnt_cycle = br.read_ue();
        for (uint32_t i = 0; i < num_ref_frames_in_pic_order_cnt_cycle; ++i) {
            br.read_se();
        }
    }

    br.read_ue(); // max_num_ref_frames
    br.read_bit(); // gaps_in_frame_num_value_allowed_flag
    uint32_t pic_width_in_mbs_minus1 = br.read_ue();
    uint32_t pic_height_in_map_units_minus1 = br.read_ue();
    uint32_t frame_mbs_only_flag = br.read_bit();
    if (!frame_mbs_only_flag) {
        br.read_bit(); // mb_adaptive_frame_field_flag
    }
    br.read_bit(); // direct_8x8_inference_flag
    uint32_t frame_cropping_flag = br.read_bit();

    uint32_t crop_left = 0;
    uint32_t crop_right = 0;
    uint32_t crop_top = 0;
    uint32_t crop_bottom = 0;
    if (frame_cropping_flag) {
        crop_left = br.read_ue();
        crop_right = br.read_ue();
        crop_top = br.read_ue();
        crop_bottom = br.read_ue();
    }

    uint32_t width = (pic_width_in_mbs_minus1 + 1) * 16;
    uint32_t height = (pic_height_in_map_units_minus1 + 1) * 16;
    if (!frame_mbs_only_flag) {
        height *= 2;
    }

    uint32_t crop_unit_x = 1;
    uint32_t crop_unit_y = 2;
    if (chroma_format_idc == 0) {
        crop_unit_x = 1;
        crop_unit_y = 2 - frame_mbs_only_flag;
    } else if (chroma_format_idc == 1) {
        crop_unit_x = 2;
        crop_unit_y = 2 * (2 - frame_mbs_only_flag);
    } else if (chroma_format_idc == 2) {
        crop_unit_x = 2;
        crop_unit_y = 1 * (2 - frame_mbs_only_flag);
    } else if (chroma_format_idc == 3) {
        crop_unit_x = 1;
        crop_unit_y = 1 * (2 - frame_mbs_only_flag);
    }

    width -= (crop_left + crop_right) * crop_unit_x;
    height -= (crop_top + crop_bottom) * crop_unit_y;

    config_.width = static_cast<uint16_t>(width);
    config_.height = static_cast<uint16_t>(height);
    have_dimensions_ = true;
}

std::vector<uint8_t> AnnexBParser::ebsp_to_rbsp(const uint8_t* data, size_t length) {
    std::vector<uint8_t> rbsp;
    rbsp.reserve(length);

    size_t zeros = 0;
    for (size_t i = 0; i < length; ++i) {
        uint8_t byte = data[i];
        if (zeros >= 2 && byte == 0x03) {
            zeros = 0;
            continue;
        }
        rbsp.push_back(byte);
        if (byte == 0x00) {
            ++zeros;
        } else {
            zeros = 0;
        }
    }
    return rbsp;
}

std::vector<std::vector<uint8_t>> AnnexBParser::split_annexb(const uint8_t* data, size_t size) {
    std::vector<std::vector<uint8_t>> nal_units;
    size_t pos = 0;

    auto find_start = [&](size_t from) -> std::pair<size_t, size_t> {
        size_t i = from;
        while (i + 3 < size) {
            if (data[i] == 0x00 && data[i + 1] == 0x00) {
                if (data[i + 2] == 0x01) {
                    return {i, 3};
                }
                if (i + 3 < size && data[i + 2] == 0x00 && data[i + 3] == 0x01) {
                    return {i, 4};
                }
            }
            ++i;
        }
        return {size, 0};
    };

    while (pos + 3 < size) {
        auto [start, prefix] = find_start(pos);
        if (start == size) {
            break;
        }
        size_t nal_start = start + prefix;
        auto [next_start, next_prefix] = find_start(nal_start);
        size_t nal_end = (next_start == size) ? size : next_start;
        if (nal_end > nal_start) {
            nal_units.emplace_back(data + nal_start, data + nal_end);
        }
        pos = (next_start == size) ? size : next_start;
    }

    return nal_units;
}
