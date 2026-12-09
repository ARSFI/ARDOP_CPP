#!/usr/bin/env bash
# One CI build job, as .github/workflows/ci.yml's "build" job runs it:
# configure, build and test one CMake preset of this checkout.
#
#   scripts/ci/job.sh <preset> [ctest arguments]
#
# CC and CXX choose the compiler, as in CI.  The logs go to
# build/<preset>/ci-logs (or $ARDOP_CI_LOGS).  ARDOP_CI_DEPS=<folder> uses the
# doctest-src and miniaudio-src folders there (a build's _deps folder)
# instead of downloading them: the pinned SHA-256 is then not checked.
#
# Used on macOS by macos.sh and in a container by linux-docker.sh; runs
# under macOS's bash 3.2.
set -uo pipefail

preset=${1:?usage: job.sh <preset> [ctest arguments]}
shift
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
logs=${ARDOP_CI_LOGS:-$root/build/$preset/ci-logs}
mkdir -p "$logs"

deps=()
if [[ -n ${ARDOP_CI_DEPS:-} ]]; then
    deps=("-DFETCHCONTENT_SOURCE_DIR_DOCTEST=$ARDOP_CI_DEPS/doctest-src"
          "-DFETCHCONTENT_SOURCE_DIR_MINIAUDIO=$ARDOP_CI_DEPS/miniaudio-src")
fi

echo "== $preset on $(uname -s) $(uname -m), $(cmake --version | head -1)"
if ! cmake --preset "$preset" ${deps[@]+"${deps[@]}"} > "$logs/configure.log" 2>&1; then
    echo "$preset: CONFIGURE FAILED ($logs/configure.log)"
    tail -20 "$logs/configure.log"
    exit 1
fi
# The compiler: from the cache, since only a first configure prints it.
compiler=$(sed -n 's/^CMAKE_CXX_COMPILER:[A-Z]*=//p' "build/$preset/CMakeCache.txt" 2> /dev/null)
if [[ -n $compiler ]]; then echo "   $("$compiler" --version 2> /dev/null | head -1)"; fi
if ! cmake --build --preset "$preset" --parallel > "$logs/build.log" 2>&1; then
    echo "$preset: BUILD FAILED ($logs/build.log)"
    grep -E "error|warning:" "$logs/build.log" | head -30
    exit 1
fi
echo "   build ok; lines with 'warning:': $(grep -c 'warning:' "$logs/build.log")"
ctest --preset "$preset" "$@" > "$logs/test.log" 2>&1
rc=$?
grep -E "tests passed|tests failed|\((Failed|SEGFAULT|Timeout|Not Run)\)|Subprocess aborted" "$logs/test.log" | sed 's/^/   /'
echo "== $preset: $([[ $rc -eq 0 ]] && echo PASS || echo "FAIL (ctest exit $rc, $logs/test.log)")"
exit $rc
