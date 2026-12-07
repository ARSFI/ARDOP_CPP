# Generates <ardop/core/version.hpp> with the project and upstream versions
# and the git revision of this checkout (if any).

find_package(Git QUIET)
set(ARDOP_GIT_REVISION "unknown")
if(GIT_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" describe --always --dirty --tags
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE ARDOP_GIT_REVISION
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(NOT ARDOP_GIT_REVISION)
        set(ARDOP_GIT_REVISION "unknown")
    endif()
endif()

# Releases are tagged vX.Y.Z.  A build of a release tag must carry that
# version (project(VERSION) is bumped first), so the tag and the version the
# TNC reports cannot disagree.  Packages of anything else are named with the
# revision as well: ardop-cpp-0.1.0-<describe>-<platform>.
set(ARDOP_PACKAGE_VERSION "${PROJECT_VERSION}")
if(GIT_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" describe --tags --exact-match --match "v[0-9]*"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE ARDOP_RELEASE_TAG
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE ARDOP_TAG_RESULT)
    if(ARDOP_TAG_RESULT EQUAL 0 AND ARDOP_RELEASE_TAG)
        string(REGEX REPLACE "^v" "" ARDOP_TAG_VERSION "${ARDOP_RELEASE_TAG}")
        if(NOT ARDOP_TAG_VERSION STREQUAL PROJECT_VERSION)
            message(FATAL_ERROR "Release tag ${ARDOP_RELEASE_TAG} does not match project(VERSION ${PROJECT_VERSION}) "
                                "in CMakeLists.txt: bump the version, then tag.")
        endif()
    elseif(NOT ARDOP_GIT_REVISION STREQUAL "unknown")
        set(ARDOP_PACKAGE_VERSION "${PROJECT_VERSION}-${ARDOP_GIT_REVISION}")
    endif()
endif()

set(ARDOP_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/include")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/version.hpp.in"
    "${ARDOP_GENERATED_INCLUDE_DIR}/ardop/core/version.hpp"
    @ONLY)
