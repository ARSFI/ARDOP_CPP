#!/usr/bin/env bash
# The draft GitHub release for a release or beta tag, with the packages CI
# built for it:
#
#   draft-release.sh <tag> <folder holding the packages>
#
# CI runs it (.github/workflows/ci.yml, job "release") once every build and
# package job of the tag has passed.  It needs gh, signed in with leave to
# write the repository's contents (GH_TOKEN, and GH_REPO outside a clone).
#
# It checks that the folder holds the three platforms' packages and the
# Linux AppImage for the tag's version (cmake/ArdopPackaging.cmake and
# scripts/packaging/make-appimage.sh name them), each with its .sha256
# and matching it (a CR is ignored, and the .sha256 uploaded ends its
# line with LF alone, so sha256sum -c and shasum -a 256 -c read it), and
# its SBOM (.cdx.json: cmake/ArdopSbom.cmake, and
# make-appimage.sh for the AppImage).  The headless package for 64-bit Arm
# Linux (Linux-aarch64.tar.gz) is checked and uploaded the same way when it
# is in the folder: CI does not build it, a release made by hand does
# (scripts/ci/README.md).  Then it creates the draft, marked
# as a pre-release for a beta (v1.0.0-beta.1), or, when a draft for the
# tag is already there (a re-run), replaces its files and notes.  A published
# release is never changed.  Only those who can write to the repository
# see a draft, until one of them publishes it on GitHub.
#
# Runs under macOS's bash 3.2 as well (tests/release/draft_release_test.sh).
set -euo pipefail

me=draft-release.sh
fail() { echo "$me: $1" >&2; exit "${2:-1}"; }

[[ $# -eq 2 ]] || fail "usage: $me <tag> <package folder>" 2
tag=$1
dir=$2
[[ $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?$ ]] ||
    fail "$tag is not a release or beta tag (v1.0.0, v1.0.0-beta.1)" 2
version=${tag#v}

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
prerelease=
[[ $version == *-* ]] && prerelease=--prerelease

sha256() {
    if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | awk '{ print $1 }'
}

# The packages, and for each its .sha256 ("<hash>  <file name>", as CPack
# writes it; a CR is ignored).  CPack on Windows writes it with CRLF, so
# what is uploaded is a copy written here with LF.
sum_file() {  # sum_file <file name> <hash>: the .sha256 to upload
    printf '%s  %s\n' "$2" "$1" > "$work/$1.sha256"
    echo "$work/$1.sha256"
}
platforms="macOS-universal.dmg Windows-x64.zip Linux-x86_64.tar.gz Linux-x86_64.AppImage"
optional="Linux-aarch64.tar.gz"
files=()
rows=""
# The sources of the LGPL libraries (scripts/ci/release-sources.sh): a
# release without them is not drafted.
sources=ardop-cpp-$version-sources.tar
[[ -f $dir/$sources ]] || fail "$dir/$sources is missing"
[[ -f $dir/$sources.sha256 ]] || fail "$dir/$sources.sha256 is missing"
read -r expected named < <(tr -d '\r' < "$dir/$sources.sha256") || true
[[ ${named:-} == "$sources" ]] || fail "$sources.sha256 names ${named:-nothing}, not $sources"
[[ $(sha256 "$dir/$sources") == "${expected:-}" ]] || fail "$sources does not match $sources.sha256"
files+=("$dir/$sources" "$(sum_file "$sources" "$expected")")
rows+="| \`$sources\` | \`$expected\` |"$'\n'

for platform in $platforms $optional; do
    package=ardop-cpp-$version-$platform
    if [[ " $optional " == *" $platform "* && ! -f $dir/$package ]]; then continue; fi
    [[ -f $dir/$package ]] || fail "$dir/$package is missing"
    [[ -f $dir/$package.sha256 ]] || fail "$dir/$package.sha256 is missing"
    read -r expected named < <(tr -d '\r' < "$dir/$package.sha256") || true
    [[ ${named:-} == "$package" ]] || fail "$package.sha256 names ${named:-nothing}, not $package"
    [[ $(sha256 "$dir/$package") == "${expected:-}" ]] || fail "$package does not match $package.sha256"
    [[ -f $dir/$package.cdx.json ]] || fail "$dir/$package.cdx.json (the SBOM) is missing"
    files+=("$dir/$package" "$(sum_file "$package" "$expected")" "$dir/$package.cdx.json")
    rows+="| \`$package\` | \`$expected\` |"$'\n'
done

# Is the DMG notarized (signed with ARSFI's Developer ID and its ticket
# stapled: scripts/release/notarize-macos.sh)?  Only a Mac can tell; CI's
# release job runs on Linux, with CI's ad hoc DMG.
dmg_notarized=
if command -v xcrun > /dev/null &&
    xcrun stapler validate "$dir/ardop-cpp-$version-macOS-universal.dmg" > /dev/null 2>&1; then
    dmg_notarized=1
fi

notes=$work/notes.md
{
    if [[ $version == 1.* ]]; then
        echo "ARDOP_CPP $version: ARDOP 1, parity with ARDOP_Win 1.0.2.9."
    else
        echo "ARDOP_CPP $version."
    fi
    echo
    if [[ -n $dmg_notarized ]]; then
        echo "The macOS package is signed with ARSFI's Developer ID and notarized by Apple."
        echo "The Windows and Linux packages are not signed yet, so Windows warns before opening them."
    else
        echo "These packages are not signed yet, so macOS and Windows warn before opening them."
    fi
    echo 'Each has its SBOM (CycloneDX 1.6, `.cdx.json`) beside it, listing every file it holds.'
    echo
    echo "\`$sources\` is the source of Qt and of the LGPL libraries in the packages."
    echo
    echo "| Package | SHA-256 |"
    echo "|---|---|"
    printf '%s' "$rows"
    if [[ -n ${GITHUB_RUN_ID:-} ]]; then
        echo
        echo "Built by ${GITHUB_SERVER_URL:-https://github.com}/${GITHUB_REPOSITORY:-?}/actions/runs/$GITHUB_RUN_ID from ${GITHUB_SHA:-?}."
    fi
} > "$notes"

# Is there a release for the tag already, and is it a draft?  gh finds
# drafts by their tag as well.
if state=$(gh release view "$tag" --json isDraft --jq .isDraft 2>&1); then
    case $state in
        true)
            echo "$me: updating the draft release $tag"
            gh release upload "$tag" --clobber "${files[@]}"
            gh release edit "$tag" --notes-file "$notes"
            ;;
        *) fail "$tag is already published: it is not changed" ;;
    esac
elif [[ $state == *"release not found"* ]]; then
    echo "$me: creating the draft release $tag"
    gh release create "$tag" --draft --verify-tag $prerelease --title "ARDOP_CPP $version" \
        --notes-file "$notes" "${files[@]}"
else
    fail "could not look up the release $tag: $state"
fi
