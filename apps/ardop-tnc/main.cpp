// ardop-tnc - headless ARDOP TNC.  At M0 it only reports its version; the
// host interface and audio arrive in M4.

#include <cstdio>
#include <print>
#include <string_view>

#include "ardop/core/version.hpp"

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--version" || arg == "-v") {
            std::println("{}", ardop::versionDescription());
            return 0;
        }
        if (arg == "--help" || arg == "-h") {
            std::println("usage: ardop-tnc [--version]");
            return 0;
        }
        std::println(stderr, "ardop-tnc: unknown option '{}'", arg);
        return 2;
    }
    std::println("{}", ardop::versionDescription());
    std::println("The TNC is not functional yet (milestone M0 scaffolding).");
    return 0;
}
