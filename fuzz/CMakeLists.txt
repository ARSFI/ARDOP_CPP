# Fuzz targets (plan 04, CI): the host link's framers and command set, the
# Reed-Solomon block correction, and the receive path on raw audio.  Each
# target is one LLVMFuzzerTestOneInput:
#
# - ARDOP_FUZZING ON (Clang, the `fuzz` preset): fuzz_<name> is a libFuzzer
#   binary, and every ARDOP library is built with coverage for it
#   (-fsanitize=fuzzer-no-link).  The nightly workflow
#   (.github/workflows/fuzz.yml) runs them; locally:
#     cmake --preset fuzz && cmake --build --preset fuzz
#     build/fuzz/fuzz/fuzz_host_framers -max_total_time=60 fuzz/corpus/host_framers
# - Otherwise (any compiler, with the tests): fuzz_<name>_replay runs the
#   target once on each seed (replay_main.cpp), and ctest replays the seed
#   corpus on every build, ASan and UBSan included in that CI job.  A crash
#   the fuzzer finds goes into fuzz/corpus/<name>/ with its fix, and stays
#   fixed.

set(ARDOP_FUZZ_TARGETS host_framers host_commands reed_solomon receive)
set(_ardop_fuzz_libs_host_framers  ardop::host)
set(_ardop_fuzz_libs_host_commands ardop::host ardop::protocol ardop::core)
set(_ardop_fuzz_libs_reed_solomon  ardop::core)
set(_ardop_fuzz_libs_receive       ardop::host ardop::protocol ardop::core)

# The receive target's seeds: conformance WAVs of each kind of frame the
# receiver handles (control frames, the ConReq this station answers, 4FSK,
# 600 baud, PSK, 16QAM), kept to a few so ctest stays quick.  The nightly
# fuzzing starts from all of tests/vectors/ardop_win.
set(_ardop_fuzz_receive_seeds
    ConReq500M IDFrame Ping DataACK_Q80 4FSK_500_100_E_RS8 4FSK_2000_600_E_RS15
    8PSK_1000_100_E_RS18 16QAM_2000_100_E)
list(TRANSFORM _ardop_fuzz_receive_seeds PREPEND "${PROJECT_SOURCE_DIR}/tests/vectors/ardop_win/")
list(TRANSFORM _ardop_fuzz_receive_seeds APPEND ".wav")

if(ARDOP_FUZZING)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR MSVC)
        message(FATAL_ERROR "ARDOP_FUZZING needs Clang with libFuzzer (-fsanitize=fuzzer)")
    endif()
    # Coverage in the libraries under test, not only in the targets.
    target_compile_options(ardop_options INTERFACE -fsanitize=fuzzer-no-link)
endif()

foreach(name IN LISTS ARDOP_FUZZ_TARGETS)
    if(ARDOP_FUZZING)
        set(target fuzz_${name})
        add_executable(${target} fuzz_${name}.cpp)
        target_compile_options(${target} PRIVATE -fsanitize=fuzzer)
        target_link_options(${target} PRIVATE -fsanitize=fuzzer)
    else()
        set(target fuzz_${name}_replay)
        add_executable(${target} fuzz_${name}.cpp replay_main.cpp)
    endif()
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${target} PRIVATE ${_ardop_fuzz_libs_${name}} ardop::options)

    if(NOT ARDOP_FUZZING AND ARDOP_BUILD_TESTS)
        if(name STREQUAL "receive")
            set(seeds ${_ardop_fuzz_receive_seeds})
        else()
            set(seeds "${CMAKE_CURRENT_SOURCE_DIR}/corpus/${name}")
        endif()
        add_test(NAME fuzz_${name}_seeds COMMAND ${target} ${seeds})
    endif()
endforeach()
