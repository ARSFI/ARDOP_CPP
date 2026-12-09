#!/usr/bin/env bash
# The macOS package (ardop-cpp-<version>-macOS-universal.dmg, with its
# .sha256 and SBOM) from this checkout, and the checks CI's "GUI macOS" job
# makes of it:
#
#   ARDOP_QT=<universal Qt 6 prefix> scripts/ci/package-macos.sh <output folder>
#
# ARDOP_QT is a Qt built for both architectures, as Qt's own binaries are
# (aqtinstall: "aqt install-qt mac desktop 6.10.2 clang_64" gives
# <folder>/6.10.2/macos); Homebrew's Qt is for one architecture only.
#
# Without more, the app is signed ad hoc, as CI's.  For a release:
#   ARDOP_SIGN_IDENTITY="Developer ID Application: ..."  signs the app and
#       ardop-tnc at install (cmake's ARDOP_MACOS_SIGN_IDENTITY);
#   ARDOP_NOTARY_PROFILE=<notarytool keychain profile>  then notarizes and
#       staples the DMG (scripts/release/notarize-macos.sh).
# ARDOP_PYTHON names a python3 with cyclonedx-python-lib for the strict SBOM
# schema check; with the default python3 that check may be skipped.
# ARDOP_CI_DEPS is as in job.sh.
#
# For a release, check out the tag first: the package is named after
# "git describe".  Logs and the window snapshots are in build/ci-package/macos.
# Runs under macOS's bash 3.2.
set -euo pipefail

out=${1:?usage: package-macos.sh <output folder>}
qt=${ARDOP_QT:?set ARDOP_QT to a universal Qt 6 prefix}
mkdir -p "$out"
out=$(cd "$out" && pwd)
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
cd "$root"
python=${ARDOP_PYTHON:-python3}
preset=macos-universal
logs=$root/build/ci-package/macos
rm -rf "$logs"
mkdir -p "$logs"
mount=$logs/mounted
step() { echo "== $*"; }
fail() { echo "package-macos.sh: $1" >&2; exit 1; }

# run_for <seconds> <command...>: macOS has no timeout(1).
run_for() {
    local seconds=$1
    shift
    "$@" &
    local pid=$!
    (sleep "$seconds"; kill "$pid" 2> /dev/null) > /dev/null 2>&1 &
    local watchdog=$!
    local rc=0
    wait "$pid" || rc=$?
    kill "$watchdog" 2> /dev/null || true
    wait "$watchdog" 2> /dev/null || true  # so the shell does not report it
    return $rc
}

args=(-DARDOP_BUILD_GUI=ON -DARDOP_BUILD_TESTS=OFF "-DCMAKE_PREFIX_PATH=$qt")
if [[ -n ${ARDOP_CI_DEPS:-} ]]; then args+=("-DFETCHCONTENT_SOURCE_DIR_MINIAUDIO=$ARDOP_CI_DEPS/miniaudio-src"); fi
if [[ -n ${ARDOP_SIGN_IDENTITY:-} ]]; then args+=("-DARDOP_MACOS_SIGN_IDENTITY=$ARDOP_SIGN_IDENTITY"); fi

step "macOS package: $(git describe --tags --always --dirty), Qt $qt"
[[ $(lipo -archs "$qt/lib/QtCore.framework/QtCore") == *x86_64*arm64* ]] || fail "$qt is not a universal Qt"
rm -rf "build/$preset"
cmake --preset "$preset" "${args[@]}" > "$logs/configure.log" 2>&1 || { tail -30 "$logs/configure.log"; exit 1; }
cmake --build --preset "$preset" --parallel > "$logs/build.log" 2>&1 ||
    { grep -E "error|warning:" "$logs/build.log" | head -30; exit 1; }
echo "   build ok; warnings other than ld's duplicate-library notes: $(grep 'warning:' "$logs/build.log" | grep -vc 'ignoring duplicate libraries' || true)"

step "the window offscreen, from the build"
exe="build/$preset/apps/ardop-gui/ARDOP TNC.app/Contents/MacOS/ARDOP TNC"
: > "$logs/gui.ini"
QT_QPA_PLATFORM=offscreen ARDOP_GUI_SNAPSHOT="$logs/gui-macOS.png:4" ARDOP_GUI_SNAPSHOT_SETUP=1 \
    ARDOP_GUI_A11Y_DUMP="$logs/a11y-macOS.txt" \
    run_for 180 "$exe" --audio null --port 8600 --ini "$logs/gui.ini" --log "$logs/gui-macOS.log" 2> "$logs/gui-macOS.stderr"
QT_QPA_PLATFORM=offscreen ARDOP_GUI_SNAPSHOT="$logs/radio-macOS.png:4" ARDOP_GUI_SNAPSHOT_SETUP=radio \
    ARDOP_GUI_A11Y_DUMP="$logs/a11y-radio-macOS.txt" \
    run_for 180 "$exe" --audio null --port 8600 --ini "$logs/gui.ini" --log "$logs/gui-radio-macOS.log" 2> "$logs/gui-radio-macOS.stderr"
ls "$logs"/gui-macOS*.png "$logs"/radio-macOS*.png "$logs/a11y-macOS.txt" > /dev/null
echo "   snapshots and accessibility dumps written"

step "package"
cpack --config "build/$preset/CPackConfig.cmake" -C Release -B "$logs/packages" > "$logs/cpack.log" 2>&1 ||
    { tail -30 "$logs/cpack.log"; exit 1; }
if grep -q ARDOP_QT_ATTRIBUTIONS_MISSING "build/$preset/apps/ardop-gui/licenses/Qt-third-party.md"; then
    fail "the Qt notices are the stand-in (cmake/ArdopQtNotices.cmake)"
fi
dmg=$(ls "$logs"/packages/ardop-cpp-*.dmg)
name=$(basename "$dmg")
echo "   $name"

if [[ -n ${ARDOP_NOTARY_PROFILE:-} ]]; then
    step "notarize"
    [[ -n ${ARDOP_SIGN_IDENTITY:-} ]] || fail "ARDOP_NOTARY_PROFILE needs ARDOP_SIGN_IDENTITY"
    scripts/release/notarize-macos.sh "$dmg" "$ARDOP_SIGN_IDENTITY" "$ARDOP_NOTARY_PROFILE" > "$logs/notarize.log" 2>&1 ||
        { tail -30 "$logs/notarize.log"; exit 1; }
    xcrun stapler validate "$dmg" | tail -1
    spctl -a -t open --context context:primary-signature -v "$dmg" 2>&1 | sed 's/^/   /'
fi
(cd "$logs/packages" && shasum -a 256 -c "$name.sha256")

step "what the DMG holds"
mkdir -p "$mount"
hdiutil attach -nobrowse -readonly -mountpoint "$mount" "$dmg" > /dev/null 2>&1
trap 'hdiutil detach "$mount" > /dev/null 2>&1 || true' EXIT
app="$mount/ARDOP TNC.app"
"$mount/bin/ardop-tnc" --version | head -1
ls "$mount/licenses/Qt-third-party.md" "$mount/licenses/LGPL-3.0.txt" "$mount"/licenses/qt-sbom/qtbase-*.spdx > /dev/null
echo "   microphone string: $(plutil -extract NSMicrophoneUsageDescription raw "$app/Contents/Info.plist")"
echo "   icon: $(plutil -extract CFBundleIconFile raw "$app/Contents/Info.plist")"
codesign --verify --deep --strict "$app"
echo "   the app's signature verifies; team: $(codesign -dv "$app" 2>&1 | sed -n 's/^TeamIdentifier=//p')"
if [[ -n ${ARDOP_SIGN_IDENTITY:-} ]]; then  # without one, ardop-tnc is not signed
    codesign --verify --strict "$mount/bin/ardop-tnc"
    echo "   ardop-tnc's signature verifies"
fi
if [[ -n ${ARDOP_NOTARY_PROFILE:-} ]]; then spctl -a -t exec -vv "$app" 2>&1 | head -2 | sed 's/^/   /'; fi
single=$(find "$mount" -type f \( -perm -u+x -o -name '*.dylib' \) -exec sh -c \
    'file "$1" | grep -q "Mach-O" && ! lipo -archs "$1" | grep -q "x86_64 arm64" && echo "$1"' _ {} \; | head -5)
[[ -z $single ]] || fail "not universal: $single"
echo "   every Mach-O file is universal"
cmp "$mount/ardop-cpp.cdx.json" "$dmg.cdx.json"
echo "   SBOM inside the package = the one beside it"
"$python" "$here/check-sbom.py" "$dmg.cdx.json" "$mount"

step "the packaged app starts"
: > "$logs/package.ini"
ARDOP_GUI_SNAPSHOT="$logs/package-macOS.png:4" \
    run_for 120 "$app/Contents/MacOS/ARDOP TNC" --audio null --port 8610 --ini "$logs/package.ini" --log "$logs/package-macOS.log" 2> "$logs/package-macOS.stderr"
ls "$logs"/package-macOS*.png > /dev/null
echo "   started, and drew its window"

cp "$dmg" "$dmg.sha256" "$dmg.cdx.json" "$out/"
step "wrote $out/$name (.sha256, .cdx.json)"
