#!/usr/bin/env bash
# CI's macOS build job, and the two sanitizer jobs, on this Mac:
#
#   scripts/ci/macos.sh [preset...]     default: macos-universal asan tsan
#
# CI runs the sanitizers on Linux only (scripts/ci/linux-docker.sh); they
# are here as well because Apple clang has them and they are quick to run.
# Exit status: how many presets failed.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
[[ $# -gt 0 ]] || set -- macos-universal asan tsan
failed=0
for preset in "$@"; do
    "$here/job.sh" "$preset" --parallel 4 || failed=$((failed + 1))
done
exit $failed
