# ardop-gui: the TNC with a Qt 6 Widgets window (milestone M5).  The window
# only paints what src/display renders and posts actions to the engine
# thread; Qt is linked dynamically (LGPLv3, see THIRD_PARTY_NOTICES.md).
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)

add_executable(ardop-gui
    main.cpp
    accessibility_dump.cpp
    accessibility_dump.hpp
    main_window.cpp
    main_window.hpp
    canvas_widget.cpp
    canvas_widget.hpp
    form_widgets.hpp
    radio_dialog.cpp
    radio_dialog.hpp
    setup_dialog.cpp
    setup_dialog.hpp)
set_target_properties(ardop-gui PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "ARDOP TNC"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.arsfi.ardop-tnc"
    WIN32_EXECUTABLE TRUE)
target_link_libraries(ardop-gui PRIVATE ardop::tnc_engine ardop::display ardop::core ardop::options Qt6::Widgets)
