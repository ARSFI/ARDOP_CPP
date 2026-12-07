# ardop_channel - test-only HF channel simulator (channel.hpp) and the
# ardop-channel CLI.  Built with the tests; never linked into the TNC or GUI.

add_library(ardop_channel channel.cpp thresholds.cpp)
add_library(ardop::channel ALIAS ardop_channel)
target_include_directories(ardop_channel PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ardop_channel PUBLIC ardop::core PRIVATE ardop::options)
target_compile_features(ardop_channel PUBLIC cxx_std_23)

add_executable(ardop-channel ardop_channel_main.cpp)
target_link_libraries(ardop-channel PRIVATE ardop::channel ardop::options)

# ardop-thresholds: the weak-signal sweep against SwiftARDOP's table.
add_executable(ardop-thresholds ardop_thresholds_main.cpp)
target_link_libraries(ardop-thresholds PRIVATE ardop::channel ardop::options)
