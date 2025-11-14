#pragma once

#include "stream_types.h"

#include <cstdint>
#include <vector>

class KeyframeParser {
public:
    virtual ~KeyframeParser() = default;

    virtual void consume_pes(const std::vector<uint8_t>& payload,
                              bool has_pts,
                              uint64_t pts90k,
                              bool has_dts,
                              uint64_t dts90k,
                              std::vector<AccessUnit>& out_units) = 0;

    virtual void flush(std::vector<AccessUnit>&) {}
};
