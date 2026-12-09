#!/usr/bin/env bash
# CI's Linux build jobs in Docker (GitHub Actions is not available to this
# repository at present, so this is how they are run):
#
#   scripts/ci/linux-docker.sh [--platform linux/arm64|linux/amd64] [job...]
#
# Jobs (default: the first four, CI's Linux matrix):
#   gcc14     preset ci    GCC 14
#   clang19   preset ci    Clang 19
#   asan      preset asan  Clang 19, ASan + UBSan
#   tsan      preset tsan  Clang 19, ThreadSanitizer
#   package   the headless tar.gz for the container's architecture
#             (package-linux-headless.sh), into build/ci-docker/dist
#   package-gui  the x86_64 release packages, the headless tar.gz and the
#             GUI's AppImage (package-linux-gui.sh), into
#             build/ci-docker/package-gui/dist.  Always linux/amd64, in its
#             own image (Dockerfile.gui), which downloads Qt when first built.
#
# Each job runs in a fresh container on a clone of the commit that is
# checked out here: HEAD, not uncommitted changes.  Logs are in
# build/ci-docker/<job>.  The image (Dockerfile, here) is built on first
# use.  Without --platform the containers are the host's architecture: arm64
# on an Apple silicon Mac, where linux/amd64 runs under emulation and is
# slow.  ARDOP_CI_DEPS is passed on as in job.sh.
# Exit status: how many jobs failed.
set -uo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
platform=()
tag=native
if [[ ${1:-} == --platform ]]; then
    platform=(--platform "${2:?--platform needs a value}")
    tag=${2//\//-}
    shift 2
fi
[[ $# -gt 0 ]] || set -- gcc14 clang19 asan tsan
image=ardop-ci-local:24.04-$tag

command -v docker > /dev/null || { echo "linux-docker.sh: docker not found" >&2; exit 127; }
if [[ -n $(git -C "$root" status --porcelain) ]]; then
    echo "linux-docker.sh: note: uncommitted changes are not tested (the containers build HEAD)" >&2
fi
commit=$(git -C "$root" rev-parse HEAD)
out=$root/build/ci-docker
mkdir -p "$out/in"
rm -f "$out/in/source.bundle"
# HEAD and the tags (a build of a release tag checks the version against it).
git -C "$root" bundle create -q "$out/in/source.bundle" HEAD --tags || exit 1

docker build -q ${platform[@]+"${platform[@]}"} -t "$image" "$here" > /dev/null ||
    { echo "linux-docker.sh: cannot build the image" >&2; exit 1; }

run() {  # run <job> <CC> <CXX> <command to run in the clone...>
    local job=$1 cc=$2 cxx=$3
    shift 3
    mkdir -p "$out/$job"
    local mounts=(-v "$out/in:/in:ro" -v "$out/$job:/out")
    local env=(-e "CC=$cc" -e "CXX=$cxx" -e ARDOP_CI_LOGS=/out -e "COMMIT=$commit")
    if [[ -n ${ARDOP_CI_DEPS:-} ]]; then
        mounts+=(-v "$ARDOP_CI_DEPS:/deps:ro")
        env+=(-e ARDOP_CI_DEPS=/deps)
    fi
    docker run --rm ${platform[@]+"${platform[@]}"} "${mounts[@]}" "${env[@]}" "$image" bash -c '
        set -e
        git init -q /src
        git -C /src fetch -q /in/source.bundle "refs/tags/*:refs/tags/*" HEAD
        git -C /src checkout -q --detach "$COMMIT"
        cd /src
        exec "$@"' job "$@"
}

failed=0
for job in "$@"; do
    case $job in
        gcc14) run gcc14 gcc-14 g++-14 scripts/ci/job.sh ci --parallel 4 ;;
        clang19) run clang19 clang-19 clang++-19 scripts/ci/job.sh ci --parallel 4 ;;
        asan) run asan clang-19 clang++-19 scripts/ci/job.sh asan --parallel 4 ;;
        tsan) run tsan clang-19 clang++-19 scripts/ci/job.sh tsan --parallel 4 ;;
        package)
            mkdir -p "$out/dist"
            run dist gcc-14 g++-14 scripts/ci/package-linux-headless.sh /out
            ;;
        package-gui)
            (  # in a subshell: its own image and platform
                platform=(--platform linux/amd64)
                image=ardop-ci-local-gui:24.04
                echo "linux-docker.sh: building the GUI image (the first time, this downloads Qt)" >&2
                docker build -q "${platform[@]}" -t "$image" -f "$here/Dockerfile.gui" "$here" > /dev/null ||
                    { echo "linux-docker.sh: cannot build the GUI image" >&2; exit 1; }
                run package-gui gcc-14 g++-14 scripts/ci/package-linux-gui.sh /out/dist
            )
            ;;
        *) echo "linux-docker.sh: unknown job $job" >&2; false ;;
    esac || failed=$((failed + 1))
done
exit $failed
