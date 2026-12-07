# ardop-tnc: the headless TNC.  The engine and options are a library so the
# tests can run two TNCs end to end.
add_library(ardop_tnc_engine
    engine.cpp
    options.cpp)
add_library(ardop::tnc_engine ALIAS ardop_tnc_engine)
target_include_directories(ardop_tnc_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ardop_tnc_engine PUBLIC ardop::host ardop::audio ardop::rig PRIVATE ardop::options)

add_executable(ardop-tnc main.cpp)
target_link_libraries(ardop-tnc PRIVATE ardop::tnc_engine ardop::core ardop::options)
