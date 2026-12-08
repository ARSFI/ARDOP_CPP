# Fails if a directory holds any Qt module that open-source Qt offers only
# under the GPL (plan 02, B2).  ardop-gui uses Qt under the LGPLv3, which
# leaves the port's own licence (MIT) alone; a GPL-only module would not.
#
# Run at install time on the deployed package (apps/ardop-gui), so it sees
# what macdeployqt/windeployqt actually copied, plugins included, and by
# the tests on stand-in folders:
#   cmake -DARDOP_QT_CHECK_DIR=<dir> -P ArdopCheckQtModules.cmake
#
# The list is Qt 6.12's (https://doc.qt.io/qt-6/licensing.html, "Modules
# available under GPL"); Qt changes it between releases, so check it when
# the Qt version moves.  Each name is matched against file and folder names
# (QtGraphs.framework, Qt6Graphs.dll, libqtvirtualkeyboardplugin.dylib).
if(NOT ARDOP_QT_CHECK_DIR)
    message(FATAL_ERROR "ArdopCheckQtModules: set ARDOP_QT_CHECK_DIR")
endif()

set(_ardop_gpl_only_qt
    CanvasPainter      # Qt Canvas Painter
    Coap               # Qt CoAP
    Graphs             # Qt Graphs (QtGraphs, QtGraphsWidgets)
    Grpc               # Qt GRPC
    HttpServer         # Qt HTTP Server
    Lottie             # Qt Lottie Animation
    Bodymovin          #   (its library's older name)
    Mqtt               # Qt MQTT
    NetworkAuth        # Qt Network Authorization
    QmlCompiler        # Qt Qml Compiler
    Quick3D            # Qt Quick 3D and Qt Quick 3D Physics
    QuickTimeline      # Qt Quick Timeline
    VirtualKeyboard    # Qt Virtual Keyboard
    WaylandCompositor) # Qt Wayland Compositor
list(JOIN _ardop_gpl_only_qt "|" _ardop_alternatives)
# Qt6Graphs.dll, QtGraphs.framework, libQt6Graphs.so: the module's library.
# qtvirtualkeyboardplugin: Virtual Keyboard's input-context plugin.
set(_ardop_regex "(^|[^A-Za-z])(lib)?[Qq]t6?(${_ardop_alternatives})|virtualkeyboard")

file(GLOB_RECURSE _ardop_files LIST_DIRECTORIES true RELATIVE "${ARDOP_QT_CHECK_DIR}" "${ARDOP_QT_CHECK_DIR}/*")
set(_ardop_found "")
foreach(_path IN LISTS _ardop_files)
    get_filename_component(_name "${_path}" NAME)
    string(TOLOWER "${_name}" _lower)
    if(_name MATCHES "${_ardop_regex}" OR _lower MATCHES "virtualkeyboard")
        list(APPEND _ardop_found "${_path}")
    endif()
endforeach()

if(_ardop_found)
    list(JOIN _ardop_found "\n  " _ardop_list)
    message(FATAL_ERROR
        "GPL-only Qt modules in ${ARDOP_QT_CHECK_DIR} (ardop-gui must use LGPL Qt modules only; "
        "plan 02 B2):\n  ${_ardop_list}")
endif()
message(STATUS "No GPL-only Qt modules in ${ARDOP_QT_CHECK_DIR}")
