#include "jpeg_writer.h"
#include "mpeg2_decoder.h"
#include "ts_reader.h"

#include <exception>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <input.ts> <output.jpg>" << std::endl;
        return 1;
    }

    const std::string input_path = argv[1];
    const std::string output_path = argv[2];

    TsReader reader(input_path);
    StreamConfig config;
    std::vector<AccessUnit> keyframes;
    if (!reader.extract_keyframe_units(keyframes, config)) {
        std::cerr << "Failed to extract keyframes from input." << std::endl;
        return 1;
    }
    if (keyframes.empty()) {
        std::cerr << "No keyframe access units found." << std::endl;
        return 1;
    }
    if (config.codec != Codec::MPEG2) {
        std::cerr << "Only MPEG-2 video streams are supported for JPEG export." << std::endl;
        return 1;
    }

    DecodedFrame frame;
    bool decoded = false;

    try {
        Mpeg2Decoder decoder;
        for (const auto& au : keyframes) {
            if (decoder.decode_intra_access_unit(au, frame)) {
                decoded = true;
                break;
            }
        }
    } catch (const std::exception& ex) {
        std::cerr << "Decoder error: " << ex.what() << std::endl;
        return 1;
    }

    if (!decoded) {
        std::cerr << "Unable to decode a keyframe from the input stream." << std::endl;
        return 1;
    }

    JpegWriter writer;
    if (!writer.write(frame, output_path)) {
        std::cerr << "Failed to write JPEG image." << std::endl;
        return 1;
    }

    std::cout << "Wrote keyframe JPEG to " << output_path << " (" << frame.width << "x"
              << frame.height << ")." << std::endl;
    return 0;
}
