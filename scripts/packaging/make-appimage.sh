#!/usr/bin/env bash
# The Linux GUI as an AppImage (M6 slice 4), unsigned:
#
#   make-appimage.sh <build dir> <output folder>
#
# The build dir is a Linux build with -DARDOP_BUILD_GUI=ON.  LINUXDEPLOY
# names linuxdeploy (its x86_64 AppImage; CI pins it by SHA-256).  It writes
# ardop-cpp-<version>-Linux-<arch>.AppImage, with its .sha256 as CPack
# writes them ("<hash>  <file name>"), the version being the one the
# build's packages carry (CPACK_PACKAGE_FILE_NAME in CPackConfig.cmake),
# and its CycloneDX SBOM beside it, <name>.AppImage.cdx.json.
#
# 1. `cmake --install` of the "appimage" and "docs" components into
#    AppDir/usr: ardop-gui, its desktop entry and icon, the notices and the
#    LGPLv3/GPLv3 texts, and Qt's own deployment of the Qt libraries
#    (usr/lib), plugins and qt.conf.
# 2. Only the platform plugins for X11 (xcb, which Wayland desktops run
#    through XWayland) and offscreen are kept, and no platform theme or
#    input method that would pull in another toolkit.
# 3. linuxdeploy adds the libraries those need that are not on every
#    desktop (its exclude list keeps glibc, libGL, X11 and the like out)
#    and makes the AppImage.
# 4. The SBOM (scripts/packaging/cyclonedx_sbom.py, with the build's
#    manifest) is made from the AppImage as built, extracted again, so its
#    hashes are those of the files it holds.  Unlike the CPack packages it
#    is only beside the AppImage, not inside: putting it in would mean
#    running linuxdeploy again over files already hashed.
set -euo pipefail

me=make-appimage.sh
fail() { echo "$me: $1" >&2; exit "${2:-1}"; }
[[ $# -eq 2 ]] || fail "usage: $me <build dir> <output folder>" 2
build=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
linuxdeploy=${LINUXDEPLOY:?set LINUXDEPLOY to linuxdeploy-x86_64.AppImage}

[[ $(uname -s) == Linux ]] || fail "AppImages are made on Linux"
config=$build/CPackConfig.cmake
[[ -f $config ]] || fail "$config is missing: configure $1 first"
name=$(sed -n 's/^set(CPACK_PACKAGE_FILE_NAME "\(.*\)")$/\1/p' "$config")
manifest=$build/sbom/manifest.json
[[ -f $manifest ]] || fail "$manifest is missing: configure with Python 3 found (cmake/ArdopSbom.cmake)"
python=${PYTHON:-python3}
sbom_script=$(cd "$(dirname "$0")" && pwd)/cyclonedx_sbom.py
[[ $name == ardop-cpp-*-Linux-* ]] || fail "unexpected package name '$name' in $config"
arch=${name##*-Linux-}
appimage=$out/$name.AppImage

appdir=$build/AppDir
rm -rf "$appdir"
cmake --install "$build" --component appimage --prefix "$appdir/usr"
cmake --install "$build" --component docs --prefix "$appdir/usr"
[[ -x $appdir/usr/bin/ardop-gui ]] || fail "ardop-gui was not installed: was the build made with -DARDOP_BUILD_GUI=ON?"
platforms=$(find "$appdir/usr" -type d -name platforms -path '*plugins*' | head -n 1)
[[ -n $platforms ]] || fail "Qt's deployment put no platform plugins in $appdir/usr"
plugins=$(dirname "$platforms")

# Platform plugins: xcb and offscreen only.  Platform themes and input
# contexts other than compose would pull in GTK, ibus and the like.
find "$plugins/platforms" -name '*.so' ! -name libqxcb.so ! -name libqoffscreen.so -delete
rm -rf "$plugins"/wayland-* "$plugins/egldeviceintegrations" "$plugins/platformthemes"
if [[ -d $plugins/platforminputcontexts ]]; then
    find "$plugins/platforminputcontexts" -name '*.so' ! -name libcomposeplatforminputcontextplugin.so -delete
fi
[[ -f $plugins/platforms/libqxcb.so ]] || fail "no xcb platform plugin in $plugins/platforms"

deps_only=()
for dir in "$plugins"/*/; do
    if compgen -G "$dir*.so" > /dev/null; then
        deps_only+=(--deploy-deps-only "${dir%/}")
    fi
done

# linuxdeploy is itself an AppImage: extract-and-run needs no FUSE.
rm -f "$appimage" "$appimage.sha256" "$appimage.cdx.json"
(
    cd "$build"
    APPIMAGE_EXTRACT_AND_RUN=1 ARCH=$arch LDAI_OUTPUT=$appimage \
        "$linuxdeploy" --appdir "$appdir" \
            --executable "$appdir/usr/bin/ardop-gui" \
            --desktop-file "$appdir/usr/share/applications/ardop-tnc.desktop" \
            --icon-file "$appdir/usr/share/icons/hicolor/scalable/apps/ardop-tnc.svg" \
            "${deps_only[@]}" \
            --output appimage
)
[[ -f $appimage ]] || fail "linuxdeploy made no $appimage"
chmod +x "$appimage"
(cd "$out" && sha256sum "$(basename "$appimage")" > "$(basename "$appimage").sha256")

# The SBOM, from the AppImage's own contents (--appimage-extract writes
# squashfs-root/ in the current folder).  The manifest's package name is
# the CPack packages' (no extension), so the AppImage's gets its own, which
# also gives it its own serial number.
extract=$build/AppImage-extract
rm -rf "$extract"
mkdir -p "$extract"
(cd "$extract" && "$appimage" --appimage-extract > /dev/null)  # needs no FUSE
"$python" - "$manifest" "$extract/manifest.json" "$name.AppImage" <<'EOF'
import json, sys
manifest = json.load(open(sys.argv[1], encoding="utf-8"))
manifest["package"] = sys.argv[3]
json.dump(manifest, open(sys.argv[2], "w", encoding="utf-8"), indent=2)
EOF
"$python" "$sbom_script" "$extract/manifest.json" "$extract/squashfs-root" "$appimage.cdx.json"
rm -rf "$extract"
echo "$me: $appimage"
