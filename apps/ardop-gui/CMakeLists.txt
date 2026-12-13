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
    graph_widget.cpp
    graph_widget.hpp
    form_widgets.hpp
    radio_dialog.cpp
    radio_dialog.hpp
    setup_dialog.cpp
    setup_dialog.hpp)
# The icon (packaging/icons, made by scripts/packaging/make-icons.py from
# ARDOP_Win's): the bundle's on macOS, the program's resource on Windows
# (Qt's windows use it too), and on Linux the AppImage's and, from a Qt
# resource, the window's.
set(ARDOP_ICONS "${PROJECT_SOURCE_DIR}/packaging/icons")
if(APPLE)
    target_sources(ardop-gui PRIVATE "${ARDOP_ICONS}/ardop-tnc.icns")
    set_source_files_properties("${ARDOP_ICONS}/ardop-tnc.icns" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
elseif(WIN32)
    set(ARDOP_ICON_ICO "${ARDOP_ICONS}/ardop-tnc.ico")
    configure_file(ardop-gui.rc.in "${CMAKE_CURRENT_BINARY_DIR}/ardop-gui.rc" @ONLY)
    target_sources(ardop-gui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/ardop-gui.rc")
    ardop_windows_utf8(ardop-gui)
else()
    qt_add_resources(ardop-gui "ardop_icon" PREFIX "/" BASE "${ARDOP_ICONS}" FILES "${ARDOP_ICONS}/ardop-tnc.png")
endif()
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
    MACOSX_BUNDLE_ICON_FILE "ardop-tnc.icns"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_INFO_STRING "ARDOP TNC ${ARDOP_PACKAGE_VERSION} (${ARDOP_PROTOCOL})"
    MACOSX_BUNDLE_COPYRIGHT "Copyright 2014-2026 ARSFI and the ARDOP contributors. PolyForm Noncommercial 1.0.0."
    WIN32_EXECUTABLE TRUE)
if(UNIX AND NOT APPLE)
    # The AppImage (scripts/packaging/make-appimage.sh) keeps Qt in usr/lib.
    set_target_properties(ardop-gui PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
endif()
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
# libraries it needs (macdeployqt / windeployqt at install time).  On Linux
# the tar.gz carries only the headless ardop-tnc; the GUI goes in an
# AppImage, from the "appimage" install component, which only
# scripts/packaging/make-appimage.sh installs (CPack leaves it out).
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    install(TARGETS ardop-gui RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT appimage EXCLUDE_FROM_ALL)
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/ardop-tnc.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications" COMPONENT appimage EXCLUDE_FROM_ALL)
    install(FILES "${ARDOP_ICONS}/ardop-tnc.png"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps" COMPONENT appimage EXCLUDE_FROM_ALL)
    # Qt's own deployment (Qt 6.5+ on Linux): the Qt libraries in lib/, the
    # plugins in plugins/, and qt.conf beside the program.  linuxdeploy then
    # adds the other libraries they need and makes the AppImage.
    qt_generate_deploy_app_script(
        TARGET ardop-gui
        OUTPUT_SCRIPT ardop_gui_deploy
        NO_TRANSLATIONS)
    install(SCRIPT "${ardop_gui_deploy}" COMPONENT appimage EXCLUDE_FROM_ALL)
    # Qt's third-party notices beside the LGPL texts, and the check that
    # nothing GPL-only was deployed, as in the macOS and Windows packages.
    # make-appimage.sh keeps only the compose input context (Qt Virtual
    # Keyboard's plugin, GPL-only, goes with the others), so remove that
    # plugin here first, before the check sees it.
    install(CODE [[
        file(GLOB_RECURSE vkb "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/*virtualkeyboard*")
        list(FILTER vkb INCLUDE REGEX "/platforminputcontexts/")
        if(vkb)
            message(STATUS "Removing Qt Virtual Keyboard's plugin (GPL-only): ${vkb}")
            file(REMOVE ${vkb})
        endif()
    ]] COMPONENT appimage EXCLUDE_FROM_ALL)
    include(ArdopQtNotices)
    ardop_install_qt_notices(DESTINATION "${CMAKE_INSTALL_DOCDIR}/licenses" COMPONENT appimage CHECK_DIR .
                             EXCLUDE_FROM_ALL)
elseif(APPLE OR WIN32)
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
    # Qt Virtual Keyboard's (a GPL-only module; and of no use to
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
    if(WIN32)
        # windeployqt also copies DLLs this QPainter-only program does not
        # need and whose notices the package does not carry: Mesa's software
        # OpenGL, Microsoft's D3D and DXC shader compilers, Windows' own ICU
        # forwarder, and the MSVC redistributable installer (the runtime
        # DLLs are already app-local, cmake/ArdopPackaging.cmake).
        install(CODE [[
            foreach(dll IN ITEMS opengl32sw.dll d3dcompiler_47.dll dxcompiler.dll dxil.dll icuuc.dll vc_redist.x64.exe)
                file(REMOVE "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/${dll}")
            endforeach()
        ]] COMPONENT gui)
    endif()
    if(APPLE AND ARDOP_MACOS_SIGN_IDENTITY)
        # Deployment rewrites the binaries' library paths, which voids the
        # linker's signatures.  Sign the bundle with the Developer ID, the
        # hardened runtime and the entitlements, for notarization
        # (scripts/packaging/codesign-macos.sh), before the SBOM is made.
        install(CODE "set(ardop_sign_script [=[${PROJECT_SOURCE_DIR}/scripts/packaging/codesign-macos.sh]=])
            set(ardop_sign_identity [=[${ARDOP_MACOS_SIGN_IDENTITY}]=])
            set(ardop_entitlements [=[${PROJECT_SOURCE_DIR}/packaging/macos/ardop-tnc.entitlements]=])"
            COMPONENT gui)
        install(CODE [[
            set(app "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/ARDOP TNC.app")
            execute_process(COMMAND "${ardop_sign_script}" "${ardop_sign_identity}" "${ardop_entitlements}" "${app}"
                            RESULT_VARIABLE rc)
            if(NOT rc EQUAL 0)
                message(FATAL_ERROR "codesign (Developer ID) failed for ${app}")
            endif()
        ]] COMPONENT gui)
    elseif(APPLE)
        # Without a Developer ID (CI): ad hoc ("-"), since Apple silicon
        # will not run unsigned code and macdeployqt does not always sign
        # again.  A download of it gets Gatekeeper's warning.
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
