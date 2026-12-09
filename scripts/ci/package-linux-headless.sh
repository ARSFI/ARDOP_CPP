#!/usr/bin/env bash
# The headless Linux package (ardop-cpp-<version>-Linux-<arch>.tar.gz, with
# its .sha256 and SBOM) from this checkout, and the checks CI's package job
# makes of it:
#
#   scripts/ci/package-linux-headless.sh <folder for the three files>
#
# Run on Linux, or through "linux-docker.sh package".  On arm64 this is the
# Linux-aarch64 package of a release (the Raspberry Pi's); the x86_64 one is
# CI's.  CC and CXX choose the compiler (releases use GCC 14).
set -euo pipefail

out=${1:?usage: package-linux-headless.sh <output folder>}
mkdir -p "$out"
out=$(cd "$out" && pwd)
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
build=build/ci
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

deps=()
if [[ -n ${ARDOP_CI_DEPS:-} ]]; then deps=("-DFETCHCONTENT_SOURCE_DIR_MINIAUDIO=$ARDOP_CI_DEPS/miniaudio-src"); fi

echo "== headless package on $(uname -m): $(git describe --tags --always --dirty 2> /dev/null || echo 'no git')"
cmake --preset ci -DARDOP_BUILD_TESTS=OFF ${deps[@]+"${deps[@]}"} > "$work/configure.log" 2>&1 ||
    { tail -20 "$work/configure.log"; exit 1; }
cmake --build --preset ci --parallel > "$work/build.log" 2>&1 ||
    { grep -E "error|warning:" "$work/build.log" | head -30; exit 1; }
cpack --config "$build/CPackConfig.cmake" -C Release -B "$work/packages" > "$work/cpack.log" 2>&1 ||
    { tail -20 "$work/cpack.log"; exit 1; }

cd "$work/packages"
package=$(ls ardop-cpp-*.tar.gz)
sha256sum -c "$package.sha256"
mkdir "$work/unpacked"
tar -xzf "$package" -C "$work/unpacked"
top=$(echo "$work"/unpacked/ardop-cpp-*)
"$top/bin/ardop-tnc" --version | head -1
ls "$top/share/ardop-cpp/systemd/ardop-tnc.service" "$top"/share/doc/*/LICENSE.md > /dev/null
cmp "$top"/share/doc/*/ardop-cpp.cdx.json "$package.cdx.json"
echo "   SBOM inside the package = the one beside it"
echo "   ardop-tnc needs glibc up to $(objdump -T "$top/bin/ardop-tnc" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)"
cp "$package" "$package.sha256" "$package.cdx.json" "$out/"
echo "== wrote $out/$package (.sha256, .cdx.json)"
