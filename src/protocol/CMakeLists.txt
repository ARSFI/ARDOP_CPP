# ardop_protocol - ARQ engine, FEC, busy detector, monitor feed
# (upstream: ARDOPprotocol.vb, BusyDetector.vb, parts of Main.vb).
# Single-threaded and driven by an injected clock.  No sources yet (M3).

add_library(ardop_protocol INTERFACE)
add_library(ardop::protocol ALIAS ardop_protocol)
target_link_libraries(ardop_protocol INTERFACE ardop::core)
