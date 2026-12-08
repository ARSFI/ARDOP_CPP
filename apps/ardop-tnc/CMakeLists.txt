# ardop-tnc: the headless TNC.  The engine and options are a library so the
# tests can run two TNCs end to end.
add_library(ardop_tnc_engine
    engine.cpp
    engine_thread.cpp
    ini_file.cpp
    options.cpp
    radio_setup.cpp
    session_log.cpp
    setup.cpp)
add_library(ardop::tnc_engine ALIAS ardop_tnc_engine)
target_include_directories(ardop_tnc_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
find_package(Threads REQUIRED)
target_link_libraries(ardop_tnc_engine PUBLIC ardop::host ardop::audio ardop::rig Threads::Threads PRIVATE ardop::options)

add_executable(ardop-tnc main.cpp)
target_link_libraries(ardop-tnc PRIVATE ardop::tnc_engine ardop::core ardop::options)

install(TARGETS ardop-tnc RUNTIME DESTINATION bin COMPONENT tnc)
