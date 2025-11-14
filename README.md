# TS Keyframe to JPEG

This utility extracts the first MPEG-2 intra frame from an MPEG-TS file and stores the decoded frame as a JPEG without relying on FFmpeg. It combines a lightweight transport stream demuxer, an MPEG-2 access-unit parser, a libmpeg2-based decoder, and a libjpeg encoder to deliver a single representative frame from broadcast captures.

## Features
- Parses PAT/PMT tables and reassembles PES payloads for the selected video PID.
- Detects MPEG-2 I-picture access units and feeds them directly into libmpeg2.
- Allocates custom frame buffers for libmpeg2 and converts the decoded YUV frame to RGB.
- Encodes the RGB frame with libjpeg and writes a standalone JPEG image.
- Emits clear diagnostics when streams are unsupported or keyframes are missing.

## Dependencies
- CMake (>= 3.16)
- A C++17 compiler (tested with GCC and Clang)
- pkg-config
- libmpeg2 development headers and libraries
- libjpeg development headers and libraries

On Debian/Ubuntu-based systems you can install the native dependencies with:

```bash
sudo apt update
sudo apt install build-essential cmake pkg-config libmpeg2-4-dev libjpeg-dev
```

## Build

```bash
cmake -S . -B build
cmake --build build
```

The resulting executable is placed at `build/ts_keyframe_mp4`.

## Usage

```bash
./build/ts_keyframe_mp4 <input.ts> <output.jpg>
```

- `input.ts` must contain an MPEG-2 video program. The tool automatically discovers the video PID via PAT/PMT parsing.
- `output.jpg` is overwritten with the first decoded I-frame if one is found.

Example:

```bash
./build/ts_keyframe_mp4 ../storage2/ProSieben/1080p/1763040642-2400.ts frame.jpg
```

```
Wrote keyframe JPEG to frame.jpg (720x576)
```

## How It Works
1. `TsReader` scans the transport stream, resolves the program map, and reconstructs video PES payloads.
2. `Mpeg2Parser` aggregates payload bytes into complete access units and filters for intra frames.
3. `Mpeg2Decoder` configures libmpeg2 with custom buffers, decodes the access unit, and converts the output to planar RGB.
4. `JpegWriter` compresses the RGB buffer with libjpeg and writes the final image.

## Limitations
- Only MPEG-2 video is supported; H.264/H.265 transport streams are not yet handled.
- The first intra-coded frame is exported. Multiple-frame extraction is not implemented.
- Audio and other program elements are ignored.

## Troubleshooting
- **"Failed to extract keyframes"**: Ensure the input TS has an MPEG-2 video program and is not encrypted.
- **Missing libraries during the CMake configure step**: Confirm that `pkg-config`, `libmpeg2`, and `libjpeg` development packages are installed and discoverable.

Contributions and issue reports are welcome.
