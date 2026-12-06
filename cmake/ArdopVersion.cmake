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

set(ARDOP_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/include")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/version.hpp.in"
    "${ARDOP_GENERATED_INCLUDE_DIR}/ardop/core/version.hpp"
    @ONLY)
