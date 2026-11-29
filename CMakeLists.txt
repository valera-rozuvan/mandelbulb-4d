# mandelbulb-4d - top level build script.
#
# Requirements: CMake >= 3.16 and the platform's C/C++ compiler
#   Linux   : gcc / g++
#   macOS   : clang (Xcode command line tools)
#   Windows : MSVC (Visual Studio / Build Tools)
#
# Every third-party library lives in src/external and is built from source.
# Nothing is looked up on the host system apart from what ships with the
# compiler / OS SDK itself.
#
# Three programs are built:
#   mb4d_gui      the application (src/mb4d_gui)
#   mb4d_client   the renderer's client, started by the application
#   mb4d_server   a render server; the client needs at least one
# The last two are the renderer of experiment/n1k12.
#
#   cmake -S . -B build
#   cmake --build build --config Release

cmake_minimum_required(VERSION 3.16...3.31)

project(mandelbulb-4d
  DESCRIPTION "Artistic tool for 3D fractal generation, including the Mandelbulb"
  LANGUAGES C CXX
)

if(CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
  message(FATAL_ERROR
    "In-source builds are not supported. Use a separate build directory:\n"
    "  cmake -S . -B build")
endif()

# Single-config generators (Makefiles, Ninja) default to an unoptimised build
# when no type is given; fall back to Release.
get_property(MB4D_IS_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT MB4D_IS_MULTI_CONFIG AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
    Debug Release RelWithDebInfo MinSizeRel)
endif()

if(UNIX AND NOT APPLE)
  option(MB4D_USE_BUNDLED_X11_HEADERS
    "Build SDL against the X11 headers in src/external/x11-headers instead of system ones" ON)
endif()

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# All binaries end up in <build>/bin (or <build>/bin/<Config> for Visual
# Studio and Xcode).
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

add_subdirectory(src/external)
add_subdirectory(src/mb4d_gui)
add_subdirectory(experiment/n1k12)

# Make the application the default start-up project in Visual Studio.
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT mb4d_gui)
