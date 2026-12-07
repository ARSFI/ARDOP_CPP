# ardop_display - the main window's graphics and status display, without Qt
# (upstream: the graphics and status poll of Main.vb).  Renders the monitor
# feed into colour canvases and label state; apps/ardop-gui only paints them.

add_library(ardop_display
    canvas.cpp
    graphs.cpp
    status.cpp)
add_library(ardop::display ALIAS ardop_display)

target_include_directories(ardop_display PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ardop_display PUBLIC ardop::protocol PRIVATE ardop::options)
target_compile_features(ardop_display PUBLIC cxx_std_23)
