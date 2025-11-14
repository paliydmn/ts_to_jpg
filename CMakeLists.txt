cmake_minimum_required(VERSION 3.16)
project(ts_keyframe_mp4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBMPEG2 REQUIRED libmpeg2)
pkg_check_modules(LIBJPEG REQUIRED libjpeg)

add_executable(ts_keyframe_mp4
    main.cpp
    ts_reader.cpp
    annexb_parser.cpp
    mpeg2_parser.cpp
    mpeg2_decoder.cpp
    jpeg_writer.cpp
)

target_include_directories(ts_keyframe_mp4 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${LIBMPEG2_INCLUDE_DIRS}
    ${LIBJPEG_INCLUDE_DIRS}
)

target_link_libraries(ts_keyframe_mp4 PRIVATE
    ${LIBMPEG2_LIBRARIES}
    ${LIBJPEG_LIBRARIES}
)

target_compile_options(ts_keyframe_mp4 PRIVATE
    -Wall -Wextra -Wpedantic
    ${LIBMPEG2_CFLAGS_OTHER}
    ${LIBJPEG_CFLAGS_OTHER}
)
