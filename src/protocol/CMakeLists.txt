# ardop_protocol - modem driver, FEC, ARQ engine, monitor feed
# (upstream: ARDOPprotocol.vb and the protocol half of Main.vb).
# Single-threaded and driven by an injected clock.

add_library(ardop_protocol
    modem.cpp
    modem_arq.cpp
    modem_fec.cpp
    monitor.cpp
    outbound_queue.cpp
    protocol_state.cpp
    session_stats.cpp)
add_library(ardop::protocol ALIAS ardop_protocol)

target_include_directories(ardop_protocol PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ardop_protocol PUBLIC ardop::core PRIVATE ardop::options)
target_compile_features(ardop_protocol PUBLIC cxx_std_23)
