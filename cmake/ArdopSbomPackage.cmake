# CPack's pre- and post-build script for the SBOM (cmake/ArdopSbom.cmake).
#
# Before the package is made (CPACK_PRE_BUILD_SCRIPTS), every component is
# installed in the staging folder: the SBOM is made from it and put in it,
# beside LICENSE.md.  After (CPACK_POST_BUILD_SCRIPTS), that SBOM is copied
# beside the package as <package>.cdx.json.  The same script does both: it
# is the post-build run when CPACK_PACKAGE_FILES is set.

# The package's root in the staging folder: where <doc dir>/LICENSE.md is
# (a component install stages under ALL_IN_ONE/, an archive may add a
# top-level folder).
file(GLOB_RECURSE licences LIST_DIRECTORIES false "${CPACK_TEMPORARY_DIRECTORY}/*LICENSE.md")
set(root "")
foreach(licence IN LISTS licences)
    cmake_path(GET licence PARENT_PATH candidate)
    if(NOT CPACK_ARDOP_DOC_DIR STREQUAL ".")
        string(LENGTH "/${CPACK_ARDOP_DOC_DIR}" suffix_length)
        string(LENGTH "${candidate}" n)
        math(EXPR at "${n} - ${suffix_length}")
        if(at LESS 0)
            continue()
        endif()
        string(SUBSTRING "${candidate}" ${at} -1 suffix)
        if(NOT suffix STREQUAL "/${CPACK_ARDOP_DOC_DIR}")
            continue()
        endif()
        string(SUBSTRING "${candidate}" 0 ${at} candidate)
    endif()
    string(LENGTH "${candidate}" n)
    if(NOT root OR n LESS root_length)
        set(root "${candidate}")
        set(root_length ${n})
    endif()
endforeach()
if(NOT root)
    message(FATAL_ERROR "SBOM: no ${CPACK_ARDOP_DOC_DIR}/LICENSE.md in ${CPACK_TEMPORARY_DIRECTORY}")
endif()
set(sbom "${root}/${CPACK_ARDOP_DOC_DIR}/${CPACK_ARDOP_SBOM_NAME}")
cmake_path(NORMAL_PATH sbom)

if(NOT CPACK_PACKAGE_FILES)
    execute_process(
        COMMAND "${CPACK_ARDOP_PYTHON}" "${CPACK_ARDOP_SBOM_SCRIPT}" "${CPACK_ARDOP_SBOM_MANIFEST}" "${root}" "${sbom}"
        RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "SBOM: scripts/packaging/cyclonedx_sbom.py failed for ${root}")
    endif()
    return()
endif()

if(CPACK_PACKAGE_DIRECTORY)
    set(out "${CPACK_PACKAGE_DIRECTORY}")
else()
    set(out "${CMAKE_CURRENT_BINARY_DIR}")
endif()
foreach(package IN LISTS CPACK_PACKAGE_FILES)
    cmake_path(GET package FILENAME name)
    file(COPY_FILE "${sbom}" "${out}/${name}.cdx.json")
    message(STATUS "SBOM: ${out}/${name}.cdx.json")
endforeach()
