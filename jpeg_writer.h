#pragma once

#include "decoded_frame.h"

#include <string>

class JpegWriter {
public:
    bool write(const DecodedFrame& frame, const std::string& path, int quality = 90) const;
};
