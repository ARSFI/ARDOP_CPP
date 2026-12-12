#!/usr/bin/env bash
# The source code a release offers beside its packages
# (THIRD_PARTY_NOTICES.md): Qt's, for the version shipped, and the Ubuntu
# source packages of the system libraries linuxdeploy added to the AppImage,
# several of them under the LGPL.
#
#   release-sources.sh <extracted AppImage> <Qt version> <output .tar>
#
# Runs on the Ubuntu release that built the AppImage, so that dpkg names the
# versions that are in it, with deb-src entries it adds to apt's sources
# (needs root or sudo).  ARDOP_SOURCES_LIST_ONLY=1 prints what it would
# fetch and writes nothing.
set -euo pipefail

me=release-sources.sh
fail() { echo "$me: $1" >&2; exit "${2:-1}"; }
[[ $# -eq 3 ]] || fail "usage: $me <extracted AppImage> <Qt version> <output .tar>" 2
app=$1 qt=$2 out=$3
[[ -d $app/usr/lib ]] || fail "$app/usr/lib is missing"
sudo=
[[ $(id -u) -eq 0 ]] || sudo=sudo

# Every library in usr/lib but Qt's and the ICU that comes with Qt is a
# system one: one dpkg cannot name stops the release.
sources=()
for lib in "$app"/usr/lib/*.so*; do
    name=$(basename "$lib")
    case $name in libQt6* | libicu*) continue ;; esac
    owner=$(dpkg-query -S "*/$name" 2> /dev/null | head -n 1 | cut -d: -f1) || true
    [[ -n $owner ]] || fail "no installed package holds $name"
    sources+=("$(dpkg-query -W -f='${source:Package}=${source:Version}' "$owner")")
done
[[ ${#sources[@]} -gt 0 ]] || fail "no system libraries found in $app/usr/lib"
packages=$(printf '%s\n' "${sources[@]}" | LC_ALL=C sort -u)
qt_urls=()
for module in qtbase qtsvg; do
    qt_urls+=("https://download.qt.io/official_releases/qt/${qt%.*}/$qt/submodules/$module-everywhere-src-$qt.tar.xz")
done

if [[ -n ${ARDOP_SOURCES_LIST_ONLY:-} ]]; then
    printf '%s\n' "$packages" "${qt_urls[@]}"
    exit 0
fi

mkdir -p "$(dirname "$out")"
out=$(cd "$(dirname "$out")" && pwd)/$(basename "$out")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
chmod 755 "$work"
mkdir "$work/ubuntu" "$work/qt"
$sudo sed -i 's/^Types: deb$/Types: deb deb-src/' /etc/apt/sources.list.d/ubuntu.sources
$sudo apt-get update -q > /dev/null
# apt keeps only each package's newest versions; a version the build machine
# has that it has dropped comes from Launchpad, which keeps every one, each
# file checked against the SHA-256 in the package's .dsc.
launchpad() {  # launchpad <source package> <version>
    local name=$1 version=$2 base dsc sum size file
    base=https://launchpad.net/ubuntu/+archive/primary/+sourcefiles/$name/$version
    dsc=${name}_${version#*:}.dsc  # file names leave out the epoch
    curl -fsSL --retry 3 -o "$dsc" "$base/$dsc" || fail "no source for $name $version"
    while read -r sum size file; do
        curl -fsSL --retry 3 -o "$file" "$base/$file"
        echo "$sum  $file" | sha256sum -c --quiet - || fail "$file does not match $dsc"
    done < <(tr -d '\r' < "$dsc" | awk '/^Checksums-Sha256:/ { f = 1; next } /^[^ ]/ { f = 0 } f && NF == 3')
}
cd "$work/ubuntu"
for package in $packages; do
    apt-get source -q --download-only "$package" > /dev/null 2>&1 ||
        launchpad "${package%%=*}" "${package#*=}"
done
cd "$work"
for url in "${qt_urls[@]}"; do
    curl -fsSL --retry 3 -o "$work/qt/$(basename "$url")" "$url"
    tar -tJf "$work/qt/$(basename "$url")" > /dev/null
done
printf '%s\n' "$packages" > "$work/ubuntu-packages.txt"
tar -cf "$out" -C "$work" qt ubuntu ubuntu-packages.txt
(cd "$(dirname "$out")" && sha256sum "$(basename "$out")" > "$(basename "$out").sha256")
echo "$me: $out ($(du -h "$out" | cut -f1))"
