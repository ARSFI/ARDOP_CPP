# Compiler settings shared by every ARDOP target, applied through
# ardop_options (an INTERFACE target that each module links PRIVATE).
#
# Floating point: ARDOP_Win's DSP must be reproduced numerically, so no
# fast-math, no contraction into fused multiply-add, strict IEEE semantics.

add_library(ardop_options INTERFACE)
add_library(ardop::options ALIAS ardop_options)

if(MSVC)
    target_compile_options(ardop_options INTERFACE
        /W4 /permissive- /utf-8 /Zc:__cplusplus
        # C4324 "structure was padded due to alignment specifier": the
        # padding is the point of alignas(64) (audio::SpscRing's indices
        # on their own cache lines).
        /wd4324
        # Since VS 2022 /fp:precise no longer contracts to FMA by default;
        # never add /fp:contract or /fp:fast.
        /fp:precise)
    if(ARDOP_WARNINGS_AS_ERRORS)
        target_compile_options(ardop_options INTERFACE /WX)
    endif()
    target_compile_definitions(ardop_options INTERFACE _USE_MATH_DEFINES NOMINMAX)
else()
    target_compile_options(ardop_options INTERFACE
        -Wall -Wextra -Wpedantic
        # VB (Option Strict Off) narrows Double -> Integer implicitly with
        # ties-to-even rounding; every such site must use ardop::vb helpers,
        # so implicit narrowing must be visible.
        -Wconversion -Wdouble-promotion -Wshadow
        -ffp-contract=off -fno-fast-math)
    if(ARDOP_WARNINGS_AS_ERRORS)
        target_compile_options(ardop_options INTERFACE -Werror)
    endif()
    if(ARDOP_SANITIZERS)
        list(JOIN ARDOP_SANITIZERS "," _ardop_san)
        target_compile_options(ardop_options INTERFACE -fsanitize=${_ardop_san} -fno-omit-frame-pointer)
        target_link_options(ardop_options INTERFACE -fsanitize=${_ardop_san})
    endif()
endif()
