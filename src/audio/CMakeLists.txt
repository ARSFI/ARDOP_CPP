# ardop_audio - the only module that touches sound hardware.  The port
# interface the modem is written against, and the paced ports (null audio,
# and an in-memory loopback pair for tests).  Device backends: M4 slice 4.

add_library(ardop_audio
    paced_port.cpp)
add_library(ardop::audio ALIAS ardop_audio)
target_include_directories(ardop_audio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ardop_audio PRIVATE ardop::options)
target_compile_features(ardop_audio PUBLIC cxx_std_23)
