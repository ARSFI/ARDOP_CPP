cmake_minimum_required(VERSION 3.25)

project(ardop
    VERSION 1.0.0
    DESCRIPTION "ARDOP_CPP, the ARDOP Cross-Platform Project: a C++ port of ARSFI ARDOP_Win"
    LANGUAGES CXX)

# Versions: 1.x is ARDOP 1, the classic protocol at parity with ARDOP_Win
# 1.0.2.9 (1.0.0 the parity release, 1.0.x its fixes); 2.0.0 is kept for
# ARDOP 2, once Phil's new work (OFDM, LDPC, ...) is in.  Betas carry a
# pre-release label: 1.0.0-beta.1, beta.2, ...; empty for a release.
# The full version, ARDOP_VERSION, is what the TNC reports and the release
# tag (v1.0.0-beta.1) must match.
set(ARDOP_VERSION_PRERELEASE "beta.4")
set(ARDOP_PROTOCOL "ARDOP 1")

# Upstream spec this port follows: ARSFI/ARDOP ARDOP_Win, classic baseline.
set(ARDOP_UPSTREAM_VERSION "1.0.2.9")
set(ARDOP_UPSTREAM_COMMIT  "bc11cb3")

option(ARDOP_BUILD_TESTS          "Build unit and vector tests"                    ${PROJECT_IS_TOP_LEVEL})
option(ARDOP_BUILD_APPS           "Build the headless TNC"                         ${PROJECT_IS_TOP_LEVEL})
option(ARDOP_BUILD_GUI            "Build the Qt 6 GUI (needs Qt 6; milestone M5)"  OFF)
option(ARDOP_WARNINGS_AS_ERRORS   "Treat compiler warnings as errors"              OFF)
option(ARDOP_FUZZING              "Build the fuzz targets as libFuzzer binaries (Clang; fuzz/)" OFF)
set(ARDOP_SANITIZERS "" CACHE STRING "Sanitizers for GCC/Clang, e.g. address;undefined or thread")
# macOS: the Developer ID that signs ARDOP TNC.app and ardop-tnc when they
# are installed or packaged ("Developer ID Application: …" or its SHA-1;
# scripts/packaging/codesign-macos.sh).  Empty: signed ad hoc, as in CI.
set(ARDOP_MACOS_SIGN_IDENTITY "" CACHE STRING "macOS: Developer ID to sign the app and ardop-tnc with (empty: ad hoc)")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(ArdopCompilerOptions)
include(ArdopVersion)
include(ArdopWindowsUtf8)

# Layering: core <- protocol <- host, and protocol <- display (the GUI's
# graphics, without Qt); audio (sound cards) and rig (serial PTT) are
# separate and are the only modules that touch hardware.  Each module has
# its own include root so a lower module cannot include a higher one's
# headers.
add_subdirectory(src/core)
add_subdirectory(src/protocol)
add_subdirectory(src/host)
add_subdirectory(src/audio)
add_subdirectory(src/rig)
add_subdirectory(src/display)

if(ARDOP_BUILD_APPS)
    add_subdirectory(apps/ardop-tnc)
    add_subdirectory(apps/ardop-win-launcher)
    add_subdirectory(tools/decode)
endif()
if(ARDOP_BUILD_GUI)
    if(NOT ARDOP_BUILD_APPS)
        message(FATAL_ERROR "ARDOP_BUILD_GUI needs ARDOP_BUILD_APPS (the GUI runs the ardop-tnc engine).")
    endif()
    add_subdirectory(apps/ardop-gui)
endif()

if(ARDOP_BUILD_APPS)
    include(ArdopPackaging)
endif()

if(ARDOP_BUILD_TESTS)
    enable_testing()
    include(ArdopDependencies)
    add_subdirectory(tools/channel)
    add_subdirectory(tests)
endif()

# Fuzz targets (fuzz/CMakeLists.txt): libFuzzer binaries with ARDOP_FUZZING,
# otherwise seed replays that ctest runs with the tests.
if(ARDOP_FUZZING OR ARDOP_BUILD_TESTS)
    add_subdirectory(fuzz)
endif()
