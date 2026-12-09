#!/usr/bin/env bash
# Signs ARDOP TNC.app, or bin/ardop-tnc, with a Developer ID:
#
#   codesign-macos.sh <identity> <entitlements> <ARDOP TNC.app | program>
#
# The install step runs it (apps/ardop-gui and apps/ardop-tnc) when
# ARDOP_MACOS_SIGN_IDENTITY is set, so the packages and their SBOMs hold
# the signed files.  The identity is a "Developer ID Application: …" name
# or its SHA-1 from `security find-identity -v -p codesigning`.
#
# Everything is signed with the hardened runtime and a secure timestamp,
# as notarization requires.  In a bundle, the code inside is signed first
# (each Qt framework, then every other library and plugin), then the app
# with the entitlements (packaging/macos/ardop-tnc.entitlements: sound card
# input).  The DMG itself is signed, notarized and stapled after CPack
# (scripts/release/notarize-macos.sh).
#
# Runs under macOS's bash 3.2.
set -euo pipefail

me=codesign-macos.sh
fail() { echo "$me: $1" >&2; exit 1; }

[[ $# -eq 3 ]] || fail "usage: $me <identity> <entitlements> <ARDOP TNC.app | program>"
identity=$1
entitlements=$2
target=$3
[[ -f $entitlements ]] || fail "no entitlements file $entitlements"
[[ -e $target ]] || fail "no $target"

sign() { codesign --force --timestamp --options runtime --sign "$identity" "$@"; }

if [[ -d $target && $target == *.app ]]; then
    # Frameworks as bundles (codesign signs the current version).
    while IFS= read -r -d '' framework; do
        sign "$framework"
    done < <(find "$target/Contents" -type d -name '*.framework' -prune -print0)
    # Every other Mach-O file outside the frameworks: libraries, plugins
    # and helper programs, but not the app's own executable (the app's
    # signature covers it).
    main=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$target/Contents/Info.plist")
    while IFS= read -r -d '' file; do
        [[ $file == "$target/Contents/MacOS/$main" ]] && continue
        if [[ $(file -b "$file") == *Mach-O* ]]; then
            sign "$file"
        fi
    done < <(find "$target/Contents" -path '*.framework' -prune -o -type f -print0)
    sign --entitlements "$entitlements" "$target"
else
    sign --entitlements "$entitlements" "$target"
fi

codesign --verify --deep --strict "$target" || fail "$target does not verify after signing"
info=$(codesign -dvv "$target" 2>&1)
echo "$me: signed $target ($(awk -F= '/^Authority=/ { print $2; exit }' <<< "$info"))"
