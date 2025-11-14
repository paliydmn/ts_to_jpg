#include "jpeg_writer.h"

#include <cstdio>

extern "C" {
#include <jpeglib.h>
}

bool JpegWriter::write(const DecodedFrame& frame, const std::string& path, int quality) const {
    if (frame.rgb.empty() || frame.width <= 0 || frame.height <= 0) {
        return false;
    }

    FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) {
        return false;
    }

    jpeg_compress_struct cinfo;
    jpeg_error_mgr jerr;

    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);
    jpeg_stdio_dest(&cinfo, file);

    cinfo.image_width = static_cast<JDIMENSION>(frame.width);
    cinfo.image_height = static_cast<JDIMENSION>(frame.height);
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;

    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, quality, TRUE);

    jpeg_start_compress(&cinfo, TRUE);

    const int stride = frame.width * 3;
    while (cinfo.next_scanline < cinfo.image_height) {
        JSAMPROW row = const_cast<JSAMPROW>(&frame.rgb[cinfo.next_scanline * stride]);
        jpeg_write_scanlines(&cinfo, &row, 1);
    }

    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);

    std::fclose(file);
    return true;
}
