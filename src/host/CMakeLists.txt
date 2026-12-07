# ardop_host - host command interpreter and TCP host interface
# (upstream: HostInterfaceNoIPWorks.vb, "ARDOP TNC Interface Specification").
# This is the common interface for Winlink Express, Pat and MacWinlink.

add_library(ardop_host
    command_processor.cpp
    host_link.cpp
    tcp_server.cpp)
add_library(ardop::host ALIAS ardop_host)

target_include_directories(ardop_host PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ardop_host PUBLIC ardop::protocol PRIVATE ardop::options)
if(WIN32)
    target_link_libraries(ardop_host PRIVATE ws2_32)
endif()
target_compile_features(ardop_host PUBLIC cxx_std_23)
