#include "ts_reader.h"

#include "annexb_parser.h"
#include "mpeg2_parser.h"

#include <iomanip>
#include <iostream>
#include <memory>

namespace {
uint64_t parse_pts_dts(const uint8_t* data) {
    uint64_t value = 0;
    value |= static_cast<uint64_t>(data[0] & 0x0E) << 29;
    value |= static_cast<uint64_t>(data[1]) << 22;
    value |= static_cast<uint64_t>(data[2] & 0xFE) << 14;
    value |= static_cast<uint64_t>(data[3]) << 7;
    value |= static_cast<uint64_t>((data[4] & 0xFE) >> 1);
    return value;
}
}

TsReader::TsReader(const std::string& path)
    : input_(path, std::ios::binary) {}

bool TsReader::extract_keyframe_units(std::vector<AccessUnit>& keyframes, StreamConfig& config) {
    if (!input_.is_open()) {
        std::cerr << "Failed to open TS input." << std::endl;
        return false;
    }

    std::vector<uint8_t> packet(188);
    std::unique_ptr<KeyframeParser> parser;

    while (input_.read(reinterpret_cast<char*>(packet.data()), packet.size())) {
        if (packet[0] != 0x47) {
            std::cerr << "Sync byte mismatch, skipping packet." << std::endl;
            continue;
        }

        bool payload_unit_start_indicator = (packet[1] & 0x40) != 0;
        uint16_t pid = ((packet[1] & 0x1F) << 8) | packet[2];
        uint8_t adaptation_field_control = (packet[3] >> 4) & 0x03;
        uint8_t continuity_counter = packet[3] & 0x0F;

        size_t index = 4;
        if (adaptation_field_control == 0 || adaptation_field_control == 2) {
            continue; // No payload present.
        }
        if (adaptation_field_control == 3) {
            if (index >= packet.size()) {
                continue;
            }
            uint8_t adaptation_length = packet[index];
            index += 1 + adaptation_length;
            if (index > packet.size()) {
                continue;
            }
        }
        if (index >= packet.size()) {
            continue;
        }
        const uint8_t* payload = packet.data() + index;
        size_t payload_length = packet.size() - index;
        if (payload_length == 0) {
            continue;
        }

        if (pid == 0x0000) {
            if (payload_unit_start_indicator) {
                parse_pat(payload, payload_length, payload_unit_start_indicator);
            }
            continue;
        }
        if (pid == pmt_pid_) {
            if (payload_unit_start_indicator) {
                parse_pmt(payload, payload_length, payload_unit_start_indicator);
            }
            continue;
        }
        if (pid != video_pid_) {
            continue;
        }
        if (!codec_determined_) {
            continue;
        }
        if (!parser) {
            config.codec = codec_;
            if (codec_ == Codec::H264 || codec_ == Codec::H265) {
                parser = std::make_unique<AnnexBParser>(config, codec_);
            } else if (codec_ == Codec::MPEG2) {
                parser = std::make_unique<Mpeg2Parser>(config);
            }
        }
        if (!parser) {
            continue;
        }
        handle_video_packet(payload, payload_length, payload_unit_start_indicator, continuity_counter,
                            keyframes, parser.get());
    }

    if (parser) {
        finalize_pes(keyframes, parser.get());
        parser->flush(keyframes);
    }

    if (keyframes.empty()) {
        if (unsupported_video_stream_) {
            std::cerr << "Encountered unsupported video stream type 0x" << std::hex
                      << static_cast<int>(unsupported_stream_type_) << std::dec << "." << std::endl;
        } else if (video_pid_ == 0xFFFF) {
            std::cerr << "No supported video elementary stream present in TS." << std::endl;
        }
    }

    return !keyframes.empty();
}

bool TsReader::parse_pat(const uint8_t* payload, size_t length, bool payload_start) {
    if (!payload_start || length < 1) {
        return false;
    }
    size_t offset = 0;
    uint8_t pointer_field = payload[offset++];
    if (pointer_field > length - 1) {
        return false;
    }
    offset += pointer_field;
    while (offset + 8 <= length) {
        const uint8_t* section = payload + offset;
        uint8_t table_id = section[0];
        if (table_id != 0x00) {
            return false;
        }
        uint16_t section_length = ((section[1] & 0x0F) << 8) | section[2];
        if (section_length < 9) {
            return false;
        }
        if (offset + 3 + section_length > length) {
            return false;
        }
        size_t program_info_start = offset + 8;
        size_t program_info_end = offset + 3 + section_length - 4;
        for (size_t i = program_info_start; i + 4 <= program_info_end; i += 4) {
            uint16_t program_number = (payload[i] << 8) | payload[i + 1];
            uint16_t program_map_pid = ((payload[i + 2] & 0x1F) << 8) | payload[i + 3];
            if (program_number != 0) {
                pmt_pid_ = program_map_pid;
                return true;
            }
        }
        offset += 3 + section_length;
    }
    return false;
}

bool TsReader::parse_pmt(const uint8_t* payload, size_t length, bool payload_start) {
    if (!payload_start || length < 1) {
        return false;
    }
    size_t offset = 0;
    uint8_t pointer_field = payload[offset++];
    if (pointer_field > length - 1) {
        return false;
    }
    offset += pointer_field;
    if (offset + 12 > length) {
        return false;
    }
    const uint8_t* section = payload + offset;
    if (section[0] != 0x02) {
        return false;
    }
    uint16_t section_length = ((section[1] & 0x0F) << 8) | section[2];
    if (section_length < 9) {
        return false;
    }
    if (offset + 3 + section_length > length) {
        return false;
    }

    size_t program_info_length = ((section[10] & 0x0F) << 8) | section[11];
    size_t es_offset = offset + 12 + program_info_length;
    size_t section_end = offset + 3 + section_length - 4;

    while (es_offset + 5 <= section_end) {
        uint8_t stream_type = payload[es_offset];
        uint16_t elementary_pid = ((payload[es_offset + 1] & 0x1F) << 8) | payload[es_offset + 2];
        uint16_t es_info_length = ((payload[es_offset + 3] & 0x0F) << 8) | payload[es_offset + 4];

        if (stream_type == 0x1B) {
            codec_ = Codec::H264;
            video_pid_ = elementary_pid;
            codec_determined_ = true;
            unsupported_video_stream_ = false;
        } else if (stream_type == 0x24) {
            codec_ = Codec::H265;
            video_pid_ = elementary_pid;
            codec_determined_ = true;
            std::cerr << "Detected HEVC elementary stream. Current implementation focuses on AVC." << std::endl;
            unsupported_video_stream_ = false;
        } else if (stream_type == 0x02) {
            codec_ = Codec::MPEG2;
            video_pid_ = elementary_pid;
            codec_determined_ = true;
            unsupported_video_stream_ = false;
        } else {
            unsupported_video_stream_ = true;
            unsupported_stream_type_ = stream_type;
        }
        es_offset += 5 + es_info_length;
    }
    return codec_determined_;
}

void TsReader::handle_video_packet(const uint8_t* payload, size_t length,
                                   bool payload_unit_start_indicator,
                                   uint8_t continuity_counter,
                                   std::vector<AccessUnit>& keyframes,
                                   KeyframeParser* parser) {
    uint16_t pid = video_pid_;
    if (!continuity_initialized_[pid]) {
        continuity_initialized_[pid] = true;
        expected_continuity_[pid] = (continuity_counter + 1) & 0x0F;
    } else {
        if (expected_continuity_[pid] != continuity_counter) {
            std::cerr << "Continuity counter mismatch on PID " << pid << ", resetting PES assembler." << std::endl;
            pes_ = PesPacket();
        }
        expected_continuity_[pid] = (continuity_counter + 1) & 0x0F;
    }

    if (payload_unit_start_indicator) {
        if (pes_.started && !pes_.data.empty()) {
            finalize_pes(keyframes, parser);
        }
        pes_ = PesPacket();
        pes_.started = true;
    }

    if (!pes_.started) {
        return;
    }

    pes_.data.insert(pes_.data.end(), payload, payload + length);
}

void TsReader::finalize_pes(std::vector<AccessUnit>& keyframes, KeyframeParser* parser) {
    if (!parser) {
        pes_ = PesPacket();
        return;
    }
    if (!pes_.started || pes_.data.size() < 6) {
        pes_ = PesPacket();
        return;
    }

    size_t header_length = 0;
    bool has_pts = false;
    bool has_dts = false;
    uint64_t pts = 0;
    uint64_t dts = 0;

    if (!parse_pes_header(pes_.data, header_length, has_pts, pts, has_dts, dts)) {
        pes_ = PesPacket();
        return;
    }

    if (header_length > pes_.data.size()) {
        pes_ = PesPacket();
        return;
    }

    std::vector<uint8_t> elementary(pes_.data.begin() + header_length, pes_.data.end());
    parser->consume_pes(elementary, has_pts, pts, has_dts, dts, keyframes);
    pes_ = PesPacket();
}

bool TsReader::parse_pes_header(const std::vector<uint8_t>& buffer, size_t& header_length,
                                bool& has_pts, uint64_t& pts, bool& has_dts, uint64_t& dts) {
    if (buffer.size() < 9) {
        return false;
    }
    if (!(buffer[0] == 0x00 && buffer[1] == 0x00 && buffer[2] == 0x01)) {
        return false;
    }
    uint8_t stream_id = buffer[3];
    (void)stream_id;
    uint8_t flags = buffer[7];
    uint8_t header_data_length = buffer[8];

    if (buffer.size() < static_cast<size_t>(9 + header_data_length)) {
        return false;
    }

    has_pts = (flags & 0x80) != 0;
    has_dts = (flags & 0x40) != 0;

    const uint8_t* optional = buffer.data() + 9;
    size_t offset = 0;

    if (has_pts && header_data_length >= 5) {
        pts = parse_pts_dts(optional);
        offset += 5;
    } else {
        has_pts = false;
    }
    if (has_dts && header_data_length >= offset + 5) {
        dts = parse_pts_dts(optional + offset);
        offset += 5;
    } else {
        has_dts = false;
    }

    header_length = 9 + header_data_length;
    return true;
}
