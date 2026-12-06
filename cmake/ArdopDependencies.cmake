# Third-party dependencies, pinned by version and SHA-256.  Only permissive
# licences (see THIRD_PARTY_NOTICES.md).  Test-only dependencies are fetched
# only when ARDOP_BUILD_TESTS is on.

include(FetchContent)

# doctest 2.4.12 (MIT) - unit test framework.
find_package(doctest 2.4.12 QUIET CONFIG)
if(NOT doctest_FOUND)
    FetchContent_Declare(doctest
        URL      https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
        URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(doctest)
endif()
