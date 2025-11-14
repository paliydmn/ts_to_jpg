#pragma once

#include "decoded_frame.h"
#include "stream_types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

extern "C" {
#include <mpeg2dec/mpeg2.h>
}

class Mpeg2Decoder {
public:
    Mpeg2Decoder();
    ~Mpeg2Decoder();

    bool decode_intra_access_unit(const AccessUnit& au, DecodedFrame& frame_out);

private:
    void convert_to_rgb(const uint8_t* y_plane, const uint8_t* cb_plane, const uint8_t* cr_plane,
                        int y_stride, int c_stride, int width, int height, DecodedFrame& frame_out);
    void ensure_frame_buffers();

    mpeg2dec_t* decoder_ = nullptr;
    const mpeg2_info_t* info_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    int stride_y_ = 0;
    int stride_c_ = 0;

    struct FrameBuffer {
        std::vector<uint8_t> planes[3];
        std::array<uint8_t*, 3> ptrs{};
        void* id = nullptr;
    };
    std::vector<FrameBuffer> buffers_;
    bool buffers_ready_ = false;
};
