#!/usr/bin/env bash
# The Linux x86_64 packages (the headless ardop-cpp-<version>-Linux-x86_64.tar.gz
# and the GUI's .AppImage, each with its .sha256 and SBOM) from this
# checkout, and the checks CI's "GUI Linux" job makes of them:
#
#   scripts/ci/package-linux-gui.sh <output folder>
#
# Run through "linux-docker.sh package-gui", whose image (Dockerfile.gui)
# sets ARDOP_QT (Qt 6 prefix), ARDOP_PYTHON (with cyclonedx-python-lib) and
# LINUXDEPLOY (the pinned linuxdeploy AppImage).  CC and CXX choose the
# compiler.  Logs and window snapshots go to $ARDOP_CI_LOGS (default
# build/ci-package/linux).
#
# Under emulation on an Arm host an AppImage cannot be started as it is:
# the emulator rejects the three AppImage marker bytes in the ELF header.
# When linuxdeploy does not start, this script works on copies with those
# bytes zeroed and puts them back in the released AppImage, which is then
# byte for byte what linuxdeploy writes on an x86_64 host.
set -euo pipefail

out=${1:?usage: package-linux-gui.sh <output folder>}
qt=${ARDOP_QT:?set ARDOP_QT to a Qt 6 prefix}
python=${ARDOP_PYTHON:-python3}
linuxdeploy=${LINUXDEPLOY:?set LINUXDEPLOY to linuxdeploy-x86_64.AppImage}
mkdir -p "$out"
out=$(cd "$out" && pwd)
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
cd "$root"
logs=${ARDOP_CI_LOGS:-$root/build/ci-package/linux}
mkdir -p "$logs"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
step() { echo "== $*"; }
fail() { echo "package-linux-gui.sh: $1" >&2; exit 1; }
zero_marker() { printf '\0\0\0' | dd of="$1" bs=1 seek=8 count=3 conv=notrunc 2> /dev/null; }

args=(-DARDOP_BUILD_GUI=ON -DARDOP_BUILD_TESTS=OFF "-DCMAKE_PREFIX_PATH=$qt")
if [[ -n ${ARDOP_CI_DEPS:-} ]]; then args+=("-DFETCHCONTENT_SOURCE_DIR_MINIAUDIO=$ARDOP_CI_DEPS/miniaudio-src"); fi

step "Linux packages on $(uname -m): $(git describe --tags --always --dirty 2> /dev/null || echo 'no git'), Qt $qt"
cmake --preset ci "${args[@]}" > "$logs/configure.log" 2>&1 || { tail -30 "$logs/configure.log"; exit 1; }
cmake --build --preset ci --parallel > "$logs/build.log" 2>&1 ||
    { grep -E "error|warning:" "$logs/build.log" | head -30; exit 1; }
echo "   build ok; lines with 'warning:': $(grep -c 'warning:' "$logs/build.log" || true)"

step "the window offscreen, from the build"
: > "$work/gui.ini"
QT_QPA_PLATFORM=offscreen ARDOP_GUI_SNAPSHOT="$logs/gui-Linux.png:4" ARDOP_GUI_SNAPSHOT_SETUP=1 \
    ARDOP_GUI_A11Y_DUMP="$logs/a11y-Linux.txt" \
    timeout 180 build/ci/apps/ardop-gui/ardop-gui --audio null --port 8600 --ini "$work/gui.ini" --log "$logs/gui-Linux.log" 2> "$logs/gui-Linux.stderr"
QT_QPA_PLATFORM=offscreen ARDOP_GUI_SNAPSHOT="$logs/radio-Linux.png:4" ARDOP_GUI_SNAPSHOT_SETUP=radio \
    ARDOP_GUI_A11Y_DUMP="$logs/a11y-radio-Linux.txt" \
    timeout 180 build/ci/apps/ardop-gui/ardop-gui --audio null --port 8600 --ini "$work/gui.ini" --log "$logs/gui-radio-Linux.log" 2> "$logs/gui-radio-Linux.stderr"
ls "$logs"/gui-Linux*.png "$logs"/radio-Linux*.png "$logs/a11y-Linux.txt" > /dev/null
echo "   snapshots and accessibility dumps written"

step "tar.gz"
packages=$work/packages
cpack --config build/ci/CPackConfig.cmake -C Release -B "$packages" > "$logs/cpack.log" 2>&1 ||
    { tail -30 "$logs/cpack.log"; exit 1; }
if grep -q ARDOP_QT_ATTRIBUTIONS_MISSING build/ci/apps/ardop-gui/licenses/Qt-third-party.md; then
    fail "the Qt notices are the stand-in (cmake/ArdopQtNotices.cmake)"
fi
tarball=$(ls "$packages"/ardop-cpp-*.tar.gz)
(cd "$packages" && sha256sum -c "$(basename "$tarball").sha256")
mkdir "$work/unpacked"
tar -xzf "$tarball" -C "$work/unpacked"
top=$(echo "$work"/unpacked/ardop-cpp-*)
"$top/bin/ardop-tnc" --version | head -1
ls "$top/share/ardop-cpp/systemd/ardop-tnc.service" "$top"/share/doc/*/LICENSE.md > /dev/null
cmp "$top"/share/doc/*/ardop-cpp.cdx.json "$tarball.cdx.json"
echo "   SBOM inside the package = the one beside it"
echo "   ardop-tnc needs glibc up to $(objdump -T "$top/bin/ardop-tnc" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)"
"$python" "$here/check-sbom.py" --strict "$tarball.cdx.json" "$top"

step AppImage
emulated=
if ! APPIMAGE_EXTRACT_AND_RUN=1 "$linuxdeploy" --version > /dev/null 2>&1; then
    emulated=1
    echo "   linuxdeploy does not start as it is (emulation): working on copies without the marker bytes"
    cp "$linuxdeploy" "$work/linuxdeploy-nomarker"
    zero_marker "$work/linuxdeploy-nomarker"
    # linuxdeploy's output plugin names the AppImage in LDAI_OUTPUT; it must
    # be startable for make-appimage.sh to extract it for the SBOM.
    cat > "$work/linuxdeploy" <<WRAP
#!/bin/bash
"$work/linuxdeploy-nomarker" "\$@" || exit \$?
if [[ -n \${LDAI_OUTPUT:-} && -f \$LDAI_OUTPUT ]]; then
    od -A n -t x1 -j 8 -N 3 "\$LDAI_OUTPUT" > "$work/marker.txt"
    printf '\0\0\0' | dd of="\$LDAI_OUTPUT" bs=1 seek=8 count=3 conv=notrunc 2> /dev/null
fi
WRAP
    chmod +x "$work/linuxdeploy"
    linuxdeploy=$work/linuxdeploy
fi
APPIMAGE_EXTRACT_AND_RUN=1 LINUXDEPLOY=$linuxdeploy scripts/packaging/make-appimage.sh build/ci "$packages" > "$logs/appimage.log" 2>&1 ||
    { tail -40 "$logs/appimage.log"; exit 1; }
image=$(ls "$packages"/ardop-cpp-*.AppImage)
name=$(basename "$image")
runnable=$image
if [[ -n $emulated ]]; then
    [[ $(tr -d ' \n' < "$work/marker.txt") == 414902 ]] || fail "linuxdeploy's marker bytes were $(cat "$work/marker.txt"), not 41 49 02"
    runnable=$work/runnable.AppImage
    cp "$image" "$runnable"
    printf 'AI\002' | dd of="$image" bs=1 seek=8 count=3 conv=notrunc 2> /dev/null
    [[ $(cmp -l "$runnable" "$image" | wc -l) -eq 3 ]] || fail "restoring the marker changed more than 3 bytes"
    (cd "$packages" && sha256sum "$name" > "$name.sha256")
    echo "   marker bytes restored in $name; its .sha256 written again"
fi
(cd "$packages" && sha256sum -c "$name.sha256")
(cd "$work" && APPIMAGE_EXTRACT_AND_RUN=1 "$runnable" --appimage-extract > /dev/null)
app=$work/squashfs-root
ls "$app"/usr/share/doc/*/licenses/Qt-third-party.md "$app"/usr/share/doc/*/licenses/LGPL-3.0.txt > /dev/null
echo "   platform plugins: $(find "$app" -path '*platforms/*.so' -printf '%f ')"
echo "   icon: $(file -bL "$app/.DirIcon" | cut -d, -f1-2); $(grep -h '^Icon=' "$app"/*.desktop)"
echo "   ardop-gui needs glibc up to $(objdump -T "$app/usr/bin/ardop-gui" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)"
"$python" "$here/check-sbom.py" --strict "$image.cdx.json" "$app"

step "sources of the LGPL libraries (a release offers them beside the packages)"
sources=${name%-Linux-*}-sources.tar
"$here/release-sources.sh" "$app" "$("$qt/bin/qmake" -query QT_VERSION)" "$packages/$sources"

step "the AppImage starts under xvfb"
: > "$work/appimage.ini"
APPIMAGE_EXTRACT_AND_RUN=1 ARDOP_GUI_SNAPSHOT="$logs/package-Linux-AppImage.png:4" \
    timeout 180 xvfb-run -a -s '-screen 0 1280x1024x24' \
    "$runnable" --audio null --port 8610 --ini "$work/appimage.ini" --log "$logs/package-Linux-AppImage.log" 2> "$logs/package-Linux-AppImage.stderr"
ls "$logs"/package-Linux-AppImage*.png > /dev/null
echo "   started, and drew its window"

step "its numbers in a comma-decimal locale (LANG=de_DE.UTF-8)"
: > "$work/locale.ini"
APPIMAGE_EXTRACT_AND_RUN=1 LANG=de_DE.UTF-8 LC_ALL=de_DE.UTF-8 ARDOP_GUI_SNAPSHOT="$work/locale.png:8" \
    timeout 180 xvfb-run -a -s '-screen 0 1280x1024x24' \
    "$runnable" --audio null --port 8630 --ini "$work/locale.ini" --log "$logs/package-Linux-locale.log" 2> "$logs/package-Linux-locale.stderr" &
gui=$!
"$python" - <<'PY'
import socket, sys, time
for _ in range(100):
    try:
        s = socket.create_connection(("127.0.0.1", 8630), timeout=1)
        break
    except OSError:
        time.sleep(0.2)
else:
    sys.exit("   the TNC's host port did not open")
s.sendall(b"DISPLAY 7102.5\rDISPLAY\r")
s.settimeout(2)
data = b""
try:
    while b"DISPLAY 7102" not in data:
        chunk = s.recv(4096)
        if not chunk:
            break
        data += chunk
except OSError:
    pass
replies = [line for line in data.decode(errors="replace").split("\r") if line.startswith("DISPLAY")]
print("   host replies:", replies)
sys.exit(0 if "DISPLAY 7102.500" in replies else "   expected DISPLAY 7102.500")
PY
wait "$gui" || true

cp "$tarball" "$tarball.sha256" "$tarball.cdx.json" "$image" "$image.sha256" "$image.cdx.json" \
    "$packages/$sources" "$packages/$sources.sha256" "$out/"
step "wrote $out/$(basename "$tarball") and $name (each with .sha256, .cdx.json)"
