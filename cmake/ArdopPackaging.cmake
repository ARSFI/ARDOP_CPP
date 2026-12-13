# Packages for the winlink.org download, unsigned for now (M6 slice 1):
#   macOS    DMG: ARDOP TNC.app (Qt frameworks inside), bin/ardop-tnc, notices
#   Windows  ZIP: bin/ardop-gui.exe, bin/ardop-tnc.exe, the Qt and MSVC
#            runtime DLLs beside them, notices
#   Linux    tar.gz: bin/ardop-tnc, a systemd user unit, notices; and,
#            not through CPack, an AppImage of the GUI with its Qt
#            (scripts/packaging/make-appimage.sh)
# Each CPack package holds a CycloneDX SBOM, which is also put beside it
# (cmake/ArdopSbom.cmake); the AppImage's is beside it only.
# Build with `cmake --build <dir> --target package` (or cpack).  Signing,
# notarisation and installers proper are later slices.

include(GNUInstallDirs)
if(POLICY CMP0177)
    cmake_policy(SET CMP0177 NEW)  # install(DESTINATION .) normalised
endif()

# Notices: the licence, third-party notices and, for the Qt libraries in the
# GUI packages, the LGPLv3 with the GPLv3 it builds on.
if(APPLE OR WIN32)
    set(ARDOP_DOC_DIR ".")
else()
    set(ARDOP_DOC_DIR "${CMAKE_INSTALL_DOCDIR}")
endif()
install(FILES
        "${PROJECT_SOURCE_DIR}/README.md"
        "${PROJECT_SOURCE_DIR}/LICENSE.md"
        "${PROJECT_SOURCE_DIR}/LICENSE-EXCEPTION.md"
        "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
    DESTINATION "${ARDOP_DOC_DIR}"
    COMPONENT docs)
# Beta packages carry the testers' notes (installing unsigned builds, using
# the TNC with each host, what to send with a report).
if(ARDOP_VERSION_PRERELEASE)
    install(FILES "${PROJECT_SOURCE_DIR}/docs/BETA.md"
        DESTINATION "${ARDOP_DOC_DIR}"
        COMPONENT docs)
endif()
if(ARDOP_BUILD_GUI AND (APPLE OR WIN32))
    install(FILES
            "${PROJECT_SOURCE_DIR}/docs/licenses/LGPL-3.0.txt"
            "${PROJECT_SOURCE_DIR}/docs/licenses/GPL-3.0.txt"
        DESTINATION "${ARDOP_DOC_DIR}/licenses"
        COMPONENT docs)
elseif(ARDOP_BUILD_GUI)
    # Linux: the Qt libraries are in the AppImage, not the tar.gz; with them
    # go Qt's ICU and Ubuntu's libraries, several under the LGPLv2.1.
    install(FILES
            "${PROJECT_SOURCE_DIR}/docs/licenses/ICU.txt"
            "${PROJECT_SOURCE_DIR}/docs/licenses/LGPL-2.1.txt"
            "${PROJECT_SOURCE_DIR}/docs/licenses/LGPL-3.0.txt"
            "${PROJECT_SOURCE_DIR}/docs/licenses/GPL-3.0.txt"
        DESTINATION "${ARDOP_DOC_DIR}/licenses"
        COMPONENT appimage EXCLUDE_FROM_ALL)
endif()

if(UNIX AND NOT APPLE)
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/ardop-tnc.service"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/ardop-cpp/systemd"
        COMPONENT tnc)
endif()

# MSVC: the C++ runtime DLLs beside the programs (app-local), so the ZIP
# runs without the Visual C++ Redistributable installed.
if(MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION bin)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT tnc)
    include(InstallRequiredSystemLibraries)
endif()

if(APPLE)
    set(ARDOP_PACKAGE_PLATFORM "macOS")
    if(CMAKE_OSX_ARCHITECTURES MATCHES "arm64" AND CMAKE_OSX_ARCHITECTURES MATCHES "x86_64")
        string(APPEND ARDOP_PACKAGE_PLATFORM "-universal")
    elseif(CMAKE_OSX_ARCHITECTURES)
        string(APPEND ARDOP_PACKAGE_PLATFORM "-${CMAKE_OSX_ARCHITECTURES}")
    else()
        string(APPEND ARDOP_PACKAGE_PLATFORM "-${CMAKE_SYSTEM_PROCESSOR}")
    endif()
    set(CPACK_GENERATOR "DragNDrop")
    set(CPACK_DMG_VOLUME_NAME "ARDOP TNC")
elseif(WIN32)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(ARDOP_PACKAGE_PLATFORM "Windows-x64")
    else()
        set(ARDOP_PACKAGE_PLATFORM "Windows-x86")
    endif()
    set(CPACK_GENERATOR "ZIP")
else()
    string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" ARDOP_PACKAGE_ARCH)
    set(ARDOP_PACKAGE_PLATFORM "Linux-${ARDOP_PACKAGE_ARCH}")
    set(CPACK_GENERATOR "TGZ")
endif()

set(CPACK_PACKAGE_NAME "ardop-cpp")
set(CPACK_PACKAGE_VENDOR "Amateur Radio Safety Foundation, Inc. (ARSFI)")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/ARSFI/ARDOP_CPP")
set(CPACK_PACKAGE_VERSION "${ARDOP_PACKAGE_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "ardop-cpp-${ARDOP_PACKAGE_VERSION}-${ARDOP_PACKAGE_PLATFORM}")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE.md")
set(CPACK_PACKAGE_CHECKSUM SHA256)
# Strip on Linux and Windows (MSVC builds keep symbols in PDBs anyway); not
# on macOS, where stripping after macdeployqt would break the bundle's
# signatures (ad-hoc, until it is signed for real).
if(NOT APPLE)
    set(CPACK_STRIP_FILES ON)
endif()
# One package with everything installed (no per-component archives), but
# not the AppImage's component: CPack installs each component by name, and
# would otherwise put the GUI without its Qt in the Linux tar.gz.
set(CPACK_ARCHIVE_COMPONENT_INSTALL OFF)
get_cmake_property(ARDOP_INSTALL_COMPONENTS COMPONENTS)
list(REMOVE_ITEM ARDOP_INSTALL_COMPONENTS appimage)
set(CPACK_COMPONENTS_ALL ${ARDOP_INSTALL_COMPONENTS})

# The SBOM, which CPack makes in and beside each package.
include(ArdopSbom)
include(CPack)
