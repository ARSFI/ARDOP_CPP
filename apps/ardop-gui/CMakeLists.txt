# ardop-gui: the TNC with a Qt 6 Widgets window (milestone M5).  The window
# only paints what src/display renders and posts actions to the engine
# thread; Qt is linked dynamically (LGPLv3, see THIRD_PARTY_NOTICES.md).
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
set_property(GLOBAL PROPERTY ARDOP_QT_VERSION "${Qt6_VERSION}")  # for the SBOM (cmake/ArdopSbom.cmake)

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
# On macOS the bundle is "ARDOP TNC.app"; its Info.plist carries the
# microphone usage string (packaging/macos/Info.plist.in).
if(CMAKE_OSX_DEPLOYMENT_TARGET)
    set(ARDOP_MACOS_MINIMUM "${CMAKE_OSX_DEPLOYMENT_TARGET}")
else()
    set(ARDOP_MACOS_MINIMUM "13.3")
endif()
set_target_properties(ardop-gui PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/packaging/macos/Info.plist.in"
    MACOSX_BUNDLE_BUNDLE_NAME "ARDOP TNC"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.arsfi.ardop-tnc"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_INFO_STRING "ARDOP TNC ${ARDOP_PACKAGE_VERSION} (${ARDOP_PROTOCOL})"
    MACOSX_BUNDLE_COPYRIGHT "Copyright 2014-2026 ARSFI and the ARDOP contributors. MIT licence."
    WIN32_EXECUTABLE TRUE)
if(APPLE)
    # The installed bundle finds Qt in its own Frameworks folder (where
    # macdeployqt copies it); not every macdeployqt rewrites the @rpath
    # references itself (Qt 6.10.2's from Qt's installer does not).
    set_target_properties(ardop-gui PROPERTIES
        OUTPUT_NAME "ARDOP TNC"
        INSTALL_RPATH "@executable_path/../Frameworks")
endif()
target_link_libraries(ardop-gui PRIVATE ardop::tnc_engine ardop::display ardop::core ardop::options Qt6::Widgets)

# Packages (cmake/ArdopPackaging.cmake): the app and, beside it, the Qt
# libraries it needs (macdeployqt / windeployqt at install time).  Linux
# packages carry only the headless ardop-tnc until the AppImage is decided.
if(APPLE OR WIN32)
    install(TARGETS ardop-gui
        BUNDLE DESTINATION .
        RUNTIME DESTINATION bin
        COMPONENT gui)
    qt_generate_deploy_app_script(
        TARGET ardop-gui
        OUTPUT_SCRIPT ardop_gui_deploy
        NO_TRANSLATIONS
        NO_UNSUPPORTED_PLATFORM_ERROR)
    install(SCRIPT "${ardop_gui_deploy}" COMPONENT gui)
    # The deploy tools copy every input-context plugin the Qt install has.
    # Qt Virtual Keyboard's (a GPL-only module, plan 02 B2; and of no use to
    # a desktop TNC) comes along when that module is installed, as in
    # Homebrew's Qt: remove it before signing and before the GPL check.
    install(CODE [[
        file(GLOB_RECURSE vkb "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/*virtualkeyboard*")
        list(FILTER vkb INCLUDE REGEX "/platforminputcontexts/")
        if(vkb)
            message(STATUS "Removing Qt Virtual Keyboard's plugin (GPL-only): ${vkb}")
            file(REMOVE ${vkb})
        endif()
    ]] COMPONENT gui)
    if(APPLE)
        # Deployment rewrites the binaries' library paths, which voids the
        # linker's signatures, and Qt's macdeployqt does not always sign
        # again: Apple silicon will not run unsigned code.  Sign the bundle
        # ad hoc ("-") until it is signed with a Developer ID (M6 slice 3).
        install(CODE [[
            set(app "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/ARDOP TNC.app")
            execute_process(COMMAND codesign --force --deep --sign - "${app}" RESULT_VARIABLE rc)
            if(NOT rc EQUAL 0)
                message(FATAL_ERROR "codesign (ad hoc) failed for ${app}")
            endif()
        ]] COMPONENT gui)
    endif()
    # Qt's third-party notices beside the LGPL texts (licenses/, the
    # package's top level on macOS and Windows), and the check that
    # nothing GPL-only was deployed (cmake/ArdopQtNotices.cmake).
    include(ArdopQtNotices)
    ardop_install_qt_notices(DESTINATION licenses COMPONENT gui CHECK_DIR .)
endif()
