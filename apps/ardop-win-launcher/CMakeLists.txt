# ARDOP_Win.exe: a launcher that stands in for ARDOP_Win in a Winlink
# Express install and starts ardop-cpp there (launcher.hpp).  Its command
# line is a library so the tests check it on every platform.
add_library(ardop_launcher STATIC launcher.cpp)
add_library(ardop::launcher ALIAS ardop_launcher)
target_include_directories(ardop_launcher PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ardop_launcher PRIVATE ardop::options)

if(WIN32)
    set(ARDOP_ICON_ICO "${PROJECT_SOURCE_DIR}/packaging/icons/ardop-tnc.ico")  # ardop-gui's icon
    configure_file(launcher.rc.in "${CMAKE_CURRENT_BINARY_DIR}/launcher.rc" @ONLY)
    # launcher.cpp is compiled in, not linked from ardop_launcher, so the
    # program can take the static C++ runtime: it is copied into Winlink
    # Express's folder, away from the MSVC runtime DLLs in ardop-cpp's bin.
    add_executable(ardop-win-launcher WIN32 main_win.cpp launcher.cpp "${CMAKE_CURRENT_BINARY_DIR}/launcher.rc")
    set_target_properties(ardop-win-launcher PROPERTIES
        OUTPUT_NAME "ARDOP_Win"
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_link_libraries(ardop-win-launcher PRIVATE ardop::options)
    target_compile_definitions(ardop-win-launcher PRIVATE UNICODE _UNICODE)
    install(TARGETS ardop-win-launcher RUNTIME DESTINATION bin COMPONENT tnc)
    install(FILES "${PROJECT_SOURCE_DIR}/scripts/windows/use-ardop-cpp.ps1"
            DESTINATION bin COMPONENT tnc)
endif()
