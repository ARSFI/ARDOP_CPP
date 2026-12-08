# The Qt notices that go into the GUI packages beside the LGPLv3 texts
# (plan 02, B2):
#   licenses/Qt-third-party.md   the third-party components inside the Qt
#                                libraries and plugins, with licence,
#                                copyright and source, generated from Qt's
#                                SBOM (scripts/packaging/qt_attributions.py)
#   licenses/qt-sbom/*.spdx      those SBOM documents as Qt installed them
# and, at install time, the check that no GPL-only Qt module was deployed
# (ArdopCheckQtModules.cmake).
#
# Call after find_package(Qt6), from the directory that found it (its
# QT6_INSTALL_* variables are directory-scoped).  EXCLUDE_FROM_ALL keeps
# the component out of a plain install (Linux's "appimage" component).

function(ardop_install_qt_notices)
    cmake_parse_arguments(ARG "EXCLUDE_FROM_ALL" "DESTINATION;COMPONENT;CHECK_DIR" "" ${ARGN})
    set(_exclude "")
    if(ARG_EXCLUDE_FROM_ALL)
        set(_exclude EXCLUDE_FROM_ALL)
    endif()

    # Qt installs its SBOM under <prefix>/sbom; distributions that move the
    # architecture-independent data (Homebrew: share/qt) put it there.
    set(_dirs "${QT6_INSTALL_PREFIX}/sbom")
    foreach(_sub IN ITEMS "${QT6_INSTALL_ARCHDATA}" "${QT6_INSTALL_DATA}")
        if(_sub)
            list(APPEND _dirs "${QT6_INSTALL_PREFIX}/${_sub}/sbom")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES _dirs)
    # The repositories whose libraries and plugins a Widgets app deploys:
    # qtbase (Core, Gui, Widgets, platform, style and image plugins), qtsvg
    # and qtimageformats (icon engine and image plugins, when installed).
    set(_sboms "")
    foreach(_dir IN LISTS _dirs)
        foreach(_repo IN ITEMS qtbase qtsvg qtimageformats)
            file(GLOB _found "${_dir}/${_repo}-*.spdx")
            list(APPEND _sboms ${_found})
        endforeach()
        if(_sboms)
            break()
        endif()
    endforeach()

    # A distribution's Qt (Homebrew's, for one) is built against the
    # distribution's own libraries (FreeType, HarfBuzz, ICU, glib, OpenSSL,
    # ...), which the deploy tools then copy into the package; Qt's SBOM
    # names them but not their notices.  Packages to hand out come from CI,
    # which deploys Qt's own binaries with those libraries built in.
    if(QT6_INSTALL_PREFIX MATCHES "homebrew|Cellar|linuxbrew|^/usr$")
        message(WARNING
            "Qt from ${QT6_INSTALL_PREFIX} is a distribution's build: its packages carry that "
            "distribution's libraries, whose notices are not included. Use them for testing only; "
            "distribute the packages CI builds from Qt's own binaries.")
    endif()

    set(_out "${CMAKE_CURRENT_BINARY_DIR}/licenses/Qt-third-party.md")
    find_package(Python3 COMPONENTS Interpreter QUIET)
    set(_ok FALSE)
    if(_sboms AND Python3_Interpreter_FOUND)
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/scripts/packaging/qt_attributions.py"
                    "${_out}" "${Qt6_VERSION}" ${_sboms}
            RESULT_VARIABLE _rc
            OUTPUT_VARIABLE _msg ERROR_VARIABLE _msg)
        if(_rc EQUAL 0)
            set(_ok TRUE)
            string(STRIP "${_msg}" _msg)
            message(STATUS "${_msg}")
        endif()
    endif()
    if(NOT _ok)
        # The packages still build (a developer's Qt may have no SBOM), but
        # say plainly that this one is not fit to distribute; CI fails on the
        # marker (.github/workflows/ci.yml, "Start the packaged TNC").
        message(WARNING
            "No Qt third-party notices: no Qt SBOM (looked in ${_dirs}) or no Python 3. "
            "Packages built from this tree are not fit to distribute.")
        file(WRITE "${_out}"
            "# Qt third-party notices\n\n"
            "ARDOP_QT_ATTRIBUTIONS_MISSING: this package was built from a Qt with no SBOM,\n"
            "so the third-party notices of the Qt libraries in it are not listed here.\n"
            "See <https://doc.qt.io/qt-6/licenses-used-in-qt.html>.\n")
        set(_sboms "")
    endif()

    install(FILES "${_out}" DESTINATION "${ARG_DESTINATION}" COMPONENT ${ARG_COMPONENT} ${_exclude})
    if(_sboms)
        install(FILES ${_sboms} DESTINATION "${ARG_DESTINATION}/qt-sbom" COMPONENT ${ARG_COMPONENT} ${_exclude})
    endif()

    # After deployment: nothing GPL-only among what was copied.
    install(CODE "
        execute_process(
            COMMAND \"${CMAKE_COMMAND}\" \"-DARDOP_QT_CHECK_DIR=\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${ARG_CHECK_DIR}\"
                    -P \"${PROJECT_SOURCE_DIR}/cmake/ArdopCheckQtModules.cmake\"
            RESULT_VARIABLE rc)
        if(NOT rc EQUAL 0)
            message(FATAL_ERROR \"GPL-only Qt modules were deployed (see above)\")
        endif()
    " COMPONENT ${ARG_COMPONENT} ${_exclude})
endfunction()
