# ardop-tnc: the headless TNC.  The engine and options are a library so the
# tests can run two TNCs end to end.
add_library(ardop_tnc_engine
    debug_log.cpp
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
ardop_windows_utf8(ardop-tnc)

install(TARGETS ardop-tnc RUNTIME DESTINATION bin COMPONENT tnc)
if(APPLE AND ARDOP_MACOS_SIGN_IDENTITY)
    # Signed as the app is (apps/ardop-gui), for notarization.
    install(CODE "set(ardop_sign_script [=[${PROJECT_SOURCE_DIR}/scripts/packaging/codesign-macos.sh]=])
        set(ardop_sign_identity [=[${ARDOP_MACOS_SIGN_IDENTITY}]=])
        set(ardop_entitlements [=[${PROJECT_SOURCE_DIR}/packaging/macos/ardop-tnc.entitlements]=])"
        COMPONENT tnc)
    install(CODE [[
        set(program "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/ardop-tnc")
        execute_process(COMMAND "${ardop_sign_script}" "${ardop_sign_identity}" "${ardop_entitlements}" "${program}"
                        RESULT_VARIABLE rc)
        if(NOT rc EQUAL 0)
            message(FATAL_ERROR "codesign (Developer ID) failed for ${program}")
        endif()
    ]] COMPONENT tnc)
endif()
