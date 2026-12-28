cmake_minimum_required(VERSION 3.19 FATAL_ERROR)
project(all)

# Bundled ZXing-C++ for barcode/QR recognition (readers only, static)
set(BUILD_WRITERS OFF CACHE BOOL "" FORCE)
set(BUILD_READERS ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/zxing-cpp/core)
if (MSVC)
    target_compile_options(ZXing PRIVATE /utf-8)
endif()

add_subdirectory(QtScrcpy)
