#include "ardop/core/version.hpp"

#include <string>

namespace ardop {

std::string_view versionDescription() {
    static const std::string description = std::string("ARDOP_CPP ") + std::string(kVersion) + " (" +
                                           std::string(kGitRevision) + ") - " + std::string(kProtocol) +
                                           ", parity with ARDOP_Win " + std::string(kUpstreamVersion) + " " +
                                           std::string(kUpstreamCommit);
    return description;
}

}  // namespace ardop
