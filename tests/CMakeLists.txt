add_executable(ardop_tests
    audio_tests.cpp
    channel_tests.cpp
    crc_guard_tests.cpp
    display_tests.cpp
    frame_encoder_tests.cpp
    main.cpp
    modulator_tests.cpp
    protocol_tests.cpp
    fec_tests.cpp
    host_tests.cpp
    host_link_tests.cpp
    arq_tests.cpp
    arq_conformance_tests.cpp
    arq_channel_tests.cpp
    monitor_tests.cpp
    threshold_tests.cpp
    receive_trace_tests.cpp
    frame_receiver_tests.cpp
    busy_detector_tests.cpp
    rig_tests.cpp
    rs_decoder_tests.cpp
    session_stats_tests.cpp
    debug_trace_tests.cpp
    vb_tests.cpp
    version_tests.cpp
    vector_corpus_tests.cpp)
target_link_libraries(ardop_tests PRIVATE ardop::core ardop::protocol ardop::host ardop::channel ardop::audio ardop::rig ardop::display ardop::options doctest::doctest)
if(WIN32)
    target_link_libraries(ardop_tests PRIVATE ws2_32)  # support/tcp_client.hpp
endif()
ardop_windows_utf8(ardop_tests)  # as the programs: setup_tests.cpp's path test
target_compile_definitions(ardop_tests PRIVATE
    ARDOP_VECTOR_DIR="${CMAKE_CURRENT_SOURCE_DIR}/vectors"
    # Include the real standard headers instead of doctest's forward
    # declarations of std types, which MSVC 19.5x rejects (C5285).
    DOCTEST_CONFIG_USE_STD_HEADERS)

include("${doctest_SOURCE_DIR}/scripts/cmake/doctest.cmake" OPTIONAL RESULT_VARIABLE _ardop_doctest_cmake)
if(_ardop_doctest_cmake)
    # Each test case is one ctest entry that runs it with --test-case=<name>.
    # An entry whose filter matches nothing would pass while running nothing:
    # doctest prints "test cases: 0 | ..." and exits 0.  That happens when a
    # name has a ';', which CMake splits into two entries, so fail such an
    # entry instead.  (The [ ] is a plain space, kept off the end of the
    # pattern; the pattern has nothing a shell would interpret.)
    doctest_discover_tests(ardop_tests
        PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: *0[ ]")
else()
    add_test(NAME ardop_tests COMMAND ardop_tests)
endif()

# ardop-tnc end to end (needs the app's engine library).
if(TARGET ardop::tnc_engine)
    target_sources(ardop_tests PRIVATE tnc_tests.cpp engine_thread_tests.cpp session_log_tests.cpp setup_tests.cpp)
    target_link_libraries(ardop_tests PRIVATE ardop::tnc_engine)
endif()
if(TARGET ardop::launcher)
    target_sources(ardop_tests PRIVATE launcher_tests.cpp)
    target_link_libraries(ardop_tests PRIVATE ardop::launcher)
endif()

# CI's draft release (scripts/release/draft-release.sh) with a stand-in gh;
# it runs on Linux in CI, and is kept working with macOS's bash 3.2.
find_program(ARDOP_BASH bash)
if(UNIX AND ARDOP_BASH)
    add_test(NAME draft_release_script
             COMMAND "${ARDOP_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/release/draft_release_test.sh"
                     "${PROJECT_SOURCE_DIR}/scripts/release/draft-release.sh")
endif()

# ardop-tnc closing down on SIGTERM and SIGHUP (apps/ardop-tnc/main.cpp).
# The port is this test's own; nothing else in the suite uses a fixed one.
if(UNIX AND ARDOP_BASH AND TARGET ardop-tnc)
    add_test(NAME tnc_signals
             COMMAND "${ARDOP_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/tnc/signals_test.sh"
                     "$<TARGET_FILE:ardop-tnc>" 48715)
endif()

# The GUI packages' Qt notices and GPL-only module check
# (cmake/ArdopQtNotices.cmake), on a fixture SBOM and stand-in folders.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(UNIX AND ARDOP_BASH AND Python3_Interpreter_FOUND)
    add_test(NAME qt_notices
             COMMAND "${ARDOP_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging/notices_test.sh"
                     "${Python3_EXECUTABLE}" "${CMAKE_COMMAND}" "${PROJECT_SOURCE_DIR}")
endif()

# The packages' SBOM generator (scripts/packaging/cyclonedx_sbom.py) on
# stand-in package trees.
if(Python3_Interpreter_FOUND)
    add_test(NAME sbom_script
             COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging/sbom_test.py"
                     "${PROJECT_SOURCE_DIR}/scripts/packaging/cyclonedx_sbom.py")
endif()
