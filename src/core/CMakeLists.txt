# ardop_core - DSP and framing (upstream: DemodulateDecode12K.vb,
# EncodeModulate.vb, FrameInfo.vb, ReedSoloman8.vb, FFTOoura.vb, Globals.vb).
# Pure and deterministic: no I/O, no threads, no allocation in per-sample paths.

add_library(ardop_core
    callsign.cpp
    crc.cpp
    demodulator.cpp
    demodulator_fsk.cpp
    demodulator_psk.cpp
    frame_receiver.cpp
    busy_detector.cpp
    fft_ooura.cpp
    frame_decoder.cpp
    frame_encoder.cpp
    frame_info.cpp
    modulator.cpp
    reed_solomon.cpp
    version.cpp)
add_library(ardop::core ALIAS ardop_core)

target_include_directories(ardop_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${ARDOP_GENERATED_INCLUDE_DIR}")
target_link_libraries(ardop_core PRIVATE ardop::options)
target_compile_features(ardop_core PUBLIC cxx_std_23)
