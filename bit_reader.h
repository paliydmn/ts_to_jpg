#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Lightweight bitstream reader for SPS parsing.
class BitReader {
public:
    BitReader(const uint8_t* data, size_t size)
        : data_(data), size_bits_(size * 8), bit_offset_(0) {}

    uint32_t read_bits(size_t count) {
        if (count == 0 || bit_offset_ + count > size_bits_) {
            return 0;
        }
        uint32_t value = 0;
        for (size_t i = 0; i < count; ++i) {
            value <<= 1;
            value |= read_bit_internal();
        }
        return value;
    }

    uint32_t read_bit() { return read_bits(1); }

    uint32_t read_ue() {
        size_t leading_zero_bits = 0;
        while (bit_offset_ < size_bits_ && read_bit_internal() == 0) {
            ++leading_zero_bits;
        }
        if (bit_offset_ > size_bits_) {
            return 0;
        }
        uint32_t suffix = leading_zero_bits ? read_bits(leading_zero_bits) : 0;
        uint32_t code_num = (1u << leading_zero_bits) - 1u + suffix;
        return code_num;
    }

    int32_t read_se() {
        uint32_t ue_val = read_ue();
        int32_t signed_val = static_cast<int32_t>((ue_val + 1) / 2);
        return (ue_val & 1) ? signed_val : -signed_val;
    }

    bool more_data() const { return bit_offset_ < size_bits_; }

private:
    uint8_t read_bit_internal() {
        if (bit_offset_ >= size_bits_) {
            return 0;
        }
        size_t byte_index = bit_offset_ / 8;
        size_t bit_index = 7 - (bit_offset_ % 8);
        uint8_t bit = (data_[byte_index] >> bit_index) & 0x01;
        ++bit_offset_;
        return bit;
    }

    const uint8_t* data_;
    size_t size_bits_;
    size_t bit_offset_;
};
