# miniaudio 0.11.26 (public domain or MIT-0) - sound devices for ardop_audio.
# Plan 05 item 4, decided 2026-12-07.  Pinned by SHA-256; only miniaudio.c
# and miniaudio.h are compiled (as C, warnings off: third-party code), with
# the decoding, encoding, node graph, resource manager and engine left out.

include(FetchContent)

# The pin, also for the packages' SBOM (cmake/ArdopSbom.cmake).
set(ARDOP_MINIAUDIO_VERSION "0.11.26" CACHE INTERNAL "")
set(ARDOP_MINIAUDIO_URL "https://github.com/mackron/miniaudio/archive/refs/tags/${ARDOP_MINIAUDIO_VERSION}.tar.gz" CACHE INTERNAL "")
set(ARDOP_MINIAUDIO_SHA256 "838ba55a21c9142adf7b76bdc4351e5cd8b7ae128f46b25ec25f94ae9969c600" CACHE INTERNAL "")

FetchContent_Declare(miniaudio
    URL      ${ARDOP_MINIAUDIO_URL}
    URL_HASH SHA256=${ARDOP_MINIAUDIO_SHA256}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    # Not its own CMakeLists (it builds examples and extras): no subdirectory.
    SOURCE_SUBDIR do-not-add)
FetchContent_MakeAvailable(miniaudio)

enable_language(C)
add_library(ardop_miniaudio STATIC "${miniaudio_SOURCE_DIR}/miniaudio.c")
add_library(ardop::miniaudio ALIAS ardop_miniaudio)
target_include_directories(ardop_miniaudio SYSTEM PUBLIC "${miniaudio_SOURCE_DIR}")
target_compile_definitions(ardop_miniaudio PUBLIC
    MA_NO_DECODING MA_NO_ENCODING MA_NO_RESOURCE_MANAGER MA_NO_NODE_GRAPH MA_NO_ENGINE MA_NO_GENERATION)
set_target_properties(ardop_miniaudio PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(ardop_miniaudio PRIVATE /W0)
else()
    target_compile_options(ardop_miniaudio PRIVATE -w)
endif()
if(UNIX AND NOT APPLE)
    find_package(Threads REQUIRED)
    target_link_libraries(ardop_miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
