#!/usr/bin/env bash
# The GUI packages' Qt notices (cmake/ArdopQtNotices.cmake):
#   1. scripts/packaging/qt_attributions.py lists the third-party components
#      of a Qt SBOM, with licence and copyright, and leaves out Qt's own
#      modules and its test library's components;
#   2. cmake/ArdopCheckQtModules.cmake passes a deployed folder of LGPL Qt
#      modules and fails one holding a GPL-only module or plugin.
# Usage: notices_test.sh <python3> <cmake> <source dir>
set -euo pipefail
python=$1 cmake=$2 src=$3
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

# 1. Attributions.
out="$work/Qt-third-party.md"
"$python" "$src/scripts/packaging/qt_attributions.py" "$out" 6.99.0 "$src/tests/packaging/fixture-qtbase.spdx"
grep -q '^### TinyCBOR 7.1$' "$out" || fail "TinyCBOR heading"
grep -q '^- Licence: MIT$' "$out" || fail "TinyCBOR licence"
grep -q 'Copyright (C) 2015-2026 Intel Corporation' "$out" || fail "TinyCBOR copyright"
grep -q '^### FreeType$' "$out" || fail "FreeType heading (no 'unknown' version)"
grep -q '^- Licence: FreeType License (FTL) or GNU General Public License v2.0$' "$out" || fail "FreeType licence from the comment"
grep -q 'and Werner Lemberg.' "$out" || fail "multi-line copyright"
grep -q 'catch2\|Two Blue Cubes' "$out" && fail "Qt's test library's components are not shipped"
grep -q '^### qtbase\|^### Widgets' "$out" && fail "Qt's own modules are not third-party"
# An SBOM with no third-party components is an error, not an empty notice.
printf 'SPDXVersion: SPDX-2.3\n\nPackageName: Widgets\n' > "$work/empty.spdx"
if "$python" "$src/scripts/packaging/qt_attributions.py" "$work/none.md" 6.99.0 "$work/empty.spdx" 2>/dev/null; then
    fail "no components should fail"
fi

# 2. The GPL-only module check.
check() { "$cmake" "-DARDOP_QT_CHECK_DIR=$1" -P "$src/cmake/ArdopCheckQtModules.cmake" > /dev/null 2>&1; }
mkdir -p "$work/ok/ARDOP TNC.app/Contents/Frameworks/QtWidgets.framework" "$work/ok/bin/imageformats"
touch "$work/ok/bin/Qt6Widgets.dll" "$work/ok/bin/Qt6Svg.dll" "$work/ok/bin/imageformats/qgif.dll"
check "$work/ok" || fail "LGPL modules only should pass"
for bad in "QtGraphs.framework" "Qt6Quick3DRuntimeRender.dll" "libQt6Mqtt.so.6" \
           "platforminputcontexts/libqtvirtualkeyboardplugin.dylib" "Qt6NetworkAuth.dll"; do
    rm -rf "$work/bad" && mkdir -p "$work/bad/$(dirname "$bad")" && touch "$work/bad/$bad"
    check "$work/bad" && fail "$bad should fail the check"
done
echo "notices_test: OK"
