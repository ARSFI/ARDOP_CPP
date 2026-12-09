# ardop_windows_utf8(<program>): on Windows, UTF-8 as the program's code
# page (packaging/windows/utf8.manifest).
#
# File paths travel through the TNC as narrow std::string.  Qt hands them
# over as UTF-8, but Windows gives argv, and reads the paths given to
# std::ifstream, std::ofstream and std::filesystem, in the process's "ANSI"
# code page: Windows-1252 or whatever the system's language sets.  A path
# outside ASCII (a user named Jürgen has one in %LOCALAPPDATA%) was then
# written in one encoding and read in the other, and the settings and logs
# went to a wrongly named folder or nowhere.  With the manifest the code
# page is UTF-8 and the two agree.
#
# Windows before 10 1903 ignores the setting and behaves as before.  Only
# MSVC's linker takes a manifest as a source file; another Windows toolchain
# builds without it.  The launcher (apps/ardop-win-launcher) uses wide
# strings throughout and does not need it.
function(ardop_windows_utf8 target)
    if(MSVC)
        target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/packaging/windows/utf8.manifest")
    endif()
endfunction()
