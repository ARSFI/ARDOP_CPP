# ardop_audio - the only module that touches sound hardware: the port
# interface the modem is written against, the 12 kHz resampler, the paced
# ports (null audio, in-memory loopback) and the sound card on miniaudio.

include(ArdopMiniaudio)

add_library(ardop_audio
    device_port.cpp
    paced_port.cpp
    resampler.cpp
    wav.cpp)
add_library(ardop::audio ALIAS ardop_audio)
target_include_directories(ardop_audio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ardop_audio PRIVATE ardop::miniaudio ardop::options)
target_compile_features(ardop_audio PUBLIC cxx_std_23)
