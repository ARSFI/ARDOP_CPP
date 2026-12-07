# ardop_rig - radio keying hardware: serial ports, and PTT on their RTS/DTR
# lines as ARDOP_Win's Radio does it (upstream: Radio.vb).  Like audio, a
# separate module that touches hardware; nothing below it depends on it.

add_library(ardop_rig
    radio_ptt.cpp
    serial_port.cpp)
add_library(ardop::rig ALIAS ardop_rig)
target_include_directories(ardop_rig PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ardop_rig PRIVATE ardop::options)
target_compile_features(ardop_rig PUBLIC cxx_std_23)
if(WIN32)
    target_link_libraries(ardop_rig PRIVATE advapi32)  # serialPortNames: the registry
endif()
