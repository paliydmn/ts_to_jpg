#include "mpeg2_decoder.h"

extern "C" {
#include <mpeg2dec/mpeg2.h>
}

#include <stdexcept>
#include <utility>

namespace {
inline uint8_t clamp8(int value) {
    if (value < 0) {
        return 0;
    }
    if (value > 255) {
        return 255;
    }
    return static_cast<uint8_t>(value);
}
}

Mpeg2Decoder::Mpeg2Decoder() {
    decoder_ = mpeg2_init();
    if (!decoder_) {
        throw std::runtime_error("Failed to initialise libmpeg2 decoder");
    }
    info_ = mpeg2_info(decoder_);
    buffers_.reserve(3);
    mpeg2_custom_fbuf(decoder_, 1);
}

Mpeg2Decoder::~Mpeg2Decoder() {
    if (decoder_) {
        mpeg2_close(decoder_);
        decoder_ = nullptr;
    }
}

bool Mpeg2Decoder::decode_intra_access_unit(const AccessUnit& au, DecodedFrame& frame_out) {
    if (au.raw_bytes.empty()) {
        return false;
    }

    mpeg2_reset(decoder_, 1);

    uint8_t* start = const_cast<uint8_t*>(au.raw_bytes.data());
    uint8_t* end = start + au.raw_bytes.size();
    mpeg2_buffer(decoder_, start, end);

    bool end_signalled = false;
    bool want_frame = false;

    while (true) {
        mpeg2_state_t state = mpeg2_parse(decoder_);
        switch (state) {
        case STATE_SEQUENCE:
            if (info_->sequence) {
                width_ = info_->sequence->width;
                height_ = info_->sequence->height;
                stride_y_ = ((width_ + 15) & ~15);
                stride_c_ = stride_y_ / 2;
                buffers_ready_ = false;
                ensure_frame_buffers();
                mpeg2_skip(decoder_, 0);
            }
            break;
        case STATE_PICTURE:
            want_frame = info_->current_picture &&
                         ((info_->current_picture->flags & PIC_MASK_CODING_TYPE) ==
                          PIC_FLAG_CODING_TYPE_I);
            break;
        case STATE_SLICE:
        case STATE_END:
            if (want_frame && info_->display_fbuf) {
                const uint8_t* y_plane = info_->display_fbuf->buf[0];
                const uint8_t* cr_plane = info_->display_fbuf->buf[1];
                const uint8_t* cb_plane = info_->display_fbuf->buf[2];

                int y_stride = stride_y_ ? stride_y_ : width_;
                int c_stride = stride_c_ ? stride_c_ : (y_stride / 2);

                int width = width_;
                int height = height_;
                if (info_->sequence) {
                    width = width ? width : info_->sequence->width;
                    height = height ? height : info_->sequence->height;
                }
                if (width <= 0 || height <= 0) {
                    return false;
                }

                convert_to_rgb(y_plane, cb_plane, cr_plane, y_stride, c_stride, width, height,
                               frame_out);
                return true;
            }
            break;
        case STATE_BUFFER:
            if (!end_signalled) {
                mpeg2_buffer(decoder_, end, end);
                end_signalled = true;
                break;
            }
            return false;
        default:
            break;
        }
    }
}

void Mpeg2Decoder::convert_to_rgb(const uint8_t* y_plane, const uint8_t* cb_plane,
                                  const uint8_t* cr_plane, int y_stride, int c_stride, int width,
                                  int height, DecodedFrame& frame_out) {
    frame_out.width = width;
    frame_out.height = height;
    frame_out.rgb.resize(static_cast<size_t>(width) * height * 3);

    uint8_t* dst = frame_out.rgb.data();
    for (int y = 0; y < height; ++y) {
        const uint8_t* y_row = y_plane + y * y_stride;
        const uint8_t* cb_row = cb_plane + (y / 2) * c_stride;
        const uint8_t* cr_row = cr_plane + (y / 2) * c_stride;
        for (int x = 0; x < width; ++x) {
            int Y = static_cast<int>(y_row[x]);
            int Cb = static_cast<int>(cb_row[x / 2]);
            int Cr = static_cast<int>(cr_row[x / 2]);

            int c = Y - 16;
            int d = Cb - 128;
            int e = Cr - 128;

            int r = (298 * c + 409 * e + 128) >> 8;
            int g = (298 * c - 100 * d - 208 * e + 128) >> 8;
            int b = (298 * c + 516 * d + 128) >> 8;

            dst[0] = clamp8(r);
            dst[1] = clamp8(g);
            dst[2] = clamp8(b);
            dst += 3;
        }
    }
}

void Mpeg2Decoder::ensure_frame_buffers() {
    if (width_ <= 0 || height_ <= 0 || stride_y_ <= 0 || stride_c_ <= 0) {
        return;
    }
    if (buffers_ready_) {
        return;
    }

    buffers_.clear();
    int chroma_height = (height_ + 1) / 2;
    for (int i = 0; i < 3; ++i) {
        buffers_.emplace_back();
        FrameBuffer& fb = buffers_.back();
        fb.planes[0].resize(static_cast<size_t>(stride_y_) * height_);
        fb.planes[1].resize(static_cast<size_t>(stride_c_) * chroma_height);
        fb.planes[2].resize(static_cast<size_t>(stride_c_) * chroma_height);
        fb.ptrs[0] = fb.planes[0].data();
        fb.ptrs[1] = fb.planes[1].data();
        fb.ptrs[2] = fb.planes[2].data();
        fb.id = &fb;
        mpeg2_set_buf(decoder_, fb.ptrs.data(), fb.id);
    }
    buffers_ready_ = buffers_.size() == 3;
}
