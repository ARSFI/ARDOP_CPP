#!/usr/bin/env bash
# Signs, notarizes and staples the macOS DMG, after CPack has made it from
# a build configured with ARDOP_MACOS_SIGN_IDENTITY (so the app inside is
# signed already):
#
#   notarize-macos.sh <dmg> <identity> <notarytool keychain profile>
#
# The identity is the Developer ID the app was signed with.  The profile
# holds the notary credentials, made once on the Mac that releases with
#   xcrun notarytool store-credentials "<profile>" --team-id 646DQ8SSBX …
# (ARSFI's team; MacWinlink Helper's profile serves as well).
#
# Then the DMG's .sha256 is written again: stapling changes the DMG.  The
# SBOM beside it lists the files inside, which do not change.  At the end
# Gatekeeper is asked about the DMG and the app in it, as a download would
# be.
#
# Runs under macOS's bash 3.2.
set -euo pipefail

me=notarize-macos.sh
fail() { echo "$me: $1" >&2; exit 1; }

[[ $# -eq 3 ]] || fail "usage: $me <dmg> <identity> <notarytool keychain profile>"
dmg=$1
identity=$2
profile=$3
[[ -f $dmg && $dmg == *.dmg ]] || fail "no DMG $dmg"

# The app inside must already carry the Developer ID: notarization would
# reject an ad hoc signature, after the upload.
mount=$(mktemp -d)
trap 'hdiutil detach -quiet "$mount" 2>/dev/null || true; rmdir "$mount" 2>/dev/null || true' EXIT
hdiutil attach -quiet -nobrowse -readonly -mountpoint "$mount" "$dmg"
app=$(find "$mount" -maxdepth 1 -name '*.app' | head -1)
[[ -n $app ]] || fail "no app in $dmg"
# (codesign's output is read whole: grep -q ending a pipe early would fail
# it under pipefail.)
info=$(codesign -dvv "$app" 2>&1)
grep -q '^Authority=Developer ID Application' <<< "$info" ||
    fail "$(basename "$app") in $dmg is not signed with a Developer ID (configure with ARDOP_MACOS_SIGN_IDENTITY)"
grep -q 'flags=.*runtime' <<< "$info" || fail "$(basename "$app") lacks the hardened runtime"
hdiutil detach -quiet "$mount"

echo "$me: signing $dmg"
codesign --force --timestamp --sign "$identity" "$dmg"

echo "$me: notarizing (this waits for Apple)"
result=$(mktemp)
if ! xcrun notarytool submit "$dmg" --keychain-profile "$profile" --wait --output-format plist > "$result"; then
    cat "$result" >&2
    fail "notarytool submit failed"
fi
id=$(/usr/libexec/PlistBuddy -c 'Print :id' "$result")
status=$(/usr/libexec/PlistBuddy -c 'Print :status' "$result")
rm -f "$result"
echo "$me: submission $id: $status"
if [[ $status != Accepted ]]; then
    xcrun notarytool log "$id" --keychain-profile "$profile" >&2 || true
    fail "notarization was not accepted"
fi

xcrun stapler staple "$dmg"
xcrun stapler validate "$dmg"

name=$(basename "$dmg")
(cd "$(dirname "$dmg")" && shasum -a 256 "$name" > "$name.sha256")
echo "$me: $(cat "$dmg.sha256")"

# What Gatekeeper says, as for a download.
spctl --assess --type open --context context:primary-signature -vv "$dmg"
hdiutil attach -quiet -nobrowse -readonly -mountpoint "$mount" "$dmg"
spctl --assess --type execute -vv "$app"
xcrun stapler validate "$dmg" > /dev/null
echo "$me: done"
