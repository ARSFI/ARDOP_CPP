# ardop-decode: run a recording through the receiver and print each frame
# (a diagnostic for interop runs; like ardopcf's --decodewav).
add_executable(ardop-decode ardop_decode_main.cpp)
target_link_libraries(ardop-decode PRIVATE ardop::core ardop::audio ardop::options)
