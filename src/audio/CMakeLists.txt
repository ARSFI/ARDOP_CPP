# ardop_audio - the only module that touches sound hardware.  Backends
# (miniaudio, WAV file, loopback, null) arrive in M4; for now only the port
# interface the modem is written against.

add_library(ardop_audio INTERFACE)
add_library(ardop::audio ALIAS ardop_audio)
target_include_directories(ardop_audio INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(ardop_audio INTERFACE cxx_std_23)
