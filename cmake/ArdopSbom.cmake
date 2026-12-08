# A CycloneDX SBOM for each package (M6 slice 2), made by
# scripts/packaging/cyclonedx_sbom.py from what the package holds:
#
# - inside the package, as <doc dir>/ardop-cpp.cdx.json beside LICENSE.md,
#   listing every file in it with its SHA-256 (after the Qt deployment,
#   signing and stripping), the Qt modules and runtime libraries among them,
#   and the third-party code compiled in;
# - beside the package, as <package>.cdx.json, for the release page with
#   the package's .sha256.
#
# CPack makes it (cmake/ArdopSbomPackage.cmake as a pre- and post-build
# script), once every component is in the staging folder; a plain
# `cmake --install` has none.  Needs Python 3; without it there is no SBOM,
# and a warning.

find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
    message(WARNING "Python 3 not found: the packages will have no SBOM (cmake/ArdopSbom.cmake)")
    return()
endif()

# The manifest: what the build knows.  The time is SOURCE_DATE_EPOCH, or
# the commit's, so a rebuild of the same commit gives the same SBOM.
set(ARDOP_SBOM_TIMESTAMP "$ENV{SOURCE_DATE_EPOCH}")
if(NOT ARDOP_SBOM_TIMESTAMP AND GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" log -1 --format=%ct
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE ARDOP_SBOM_TIMESTAMP
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
endif()
if(NOT ARDOP_SBOM_TIMESTAMP MATCHES "^[0-9]+$")
    string(TIMESTAMP ARDOP_SBOM_TIMESTAMP "%s" UTC)
endif()
get_property(ARDOP_SBOM_QT_VERSION GLOBAL PROPERTY ARDOP_QT_VERSION)
set(ARDOP_SBOM_COMPILER_VERSION "${CMAKE_CXX_COMPILER_VERSION}")
set(ARDOP_SBOM_MANIFEST "${PROJECT_BINARY_DIR}/sbom/manifest.json")
configure_file("${CMAKE_CURRENT_LIST_DIR}/ardop-sbom-manifest.json.in" "${ARDOP_SBOM_MANIFEST}" @ONLY)

# For cmake/ArdopSbomPackage.cmake, which CPack runs before and after
# making each package.
set(CPACK_ARDOP_SBOM_NAME "ardop-cpp.cdx.json")
set(CPACK_ARDOP_DOC_DIR "${ARDOP_DOC_DIR}")
set(CPACK_ARDOP_PYTHON "${Python3_EXECUTABLE}")
set(CPACK_ARDOP_SBOM_SCRIPT "${PROJECT_SOURCE_DIR}/scripts/packaging/cyclonedx_sbom.py")
set(CPACK_ARDOP_SBOM_MANIFEST "${ARDOP_SBOM_MANIFEST}")
list(APPEND CPACK_PRE_BUILD_SCRIPTS "${CMAKE_CURRENT_LIST_DIR}/ArdopSbomPackage.cmake")
list(APPEND CPACK_POST_BUILD_SCRIPTS "${CMAKE_CURRENT_LIST_DIR}/ArdopSbomPackage.cmake")
