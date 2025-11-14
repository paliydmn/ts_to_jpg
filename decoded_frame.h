#pragma once

#include <cstdint>
#include <vector>

struct DecodedFrame {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgb;
};
