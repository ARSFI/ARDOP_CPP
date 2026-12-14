#!/usr/bin/env bash
# scripts/release/draft-release.sh against a stand-in gh, which records its
# arguments (and the notes it is given) and answers "gh release view" as
# FAKE_GH_VIEW says: none, draft, published, or error.
#
#   draft_release_test.sh <path to draft-release.sh>
set -uo pipefail

script=${1:?usage: draft_release_test.sh <draft-release.sh>}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/bin"
cat > "$work/bin/gh" <<'EOF'
#!/usr/bin/env bash
echo "gh $*" >> "$FAKE_GH_LOG"
view=
[[ ${1:-} == release && ${2:-} == view ]] && view=1
while [[ $# -gt 0 ]]; do
    if [[ $1 == --notes-file ]]; then cp "$2" "$FAKE_GH_LOG.notes"; fi
    if [[ $1 == *.sha256 ]]; then mkdir -p "$FAKE_GH_LOG.sums" && cp "$1" "$FAKE_GH_LOG.sums/"; fi
    shift
done
if [[ -n $view ]]; then
    case $FAKE_GH_VIEW in
        none) echo "release not found" >&2; exit 1 ;;
        draft) echo true ;;
        published) echo false ;;
        error) echo "HTTP 502: Bad Gateway" >&2; exit 1 ;;
    esac
fi
EOF
chmod +x "$work/bin/gh"
# A stand-in xcrun: "stapler validate" passes when FAKE_NOTARIZED is set.
cat > "$work/bin/xcrun" <<'EOF'
#!/usr/bin/env bash
[[ ${1:-} == stapler && ${2:-} == validate && -n ${FAKE_NOTARIZED:-} ]]
EOF
chmod +x "$work/bin/xcrun"
export PATH="$work/bin:$PATH" FAKE_GH_LOG="$work/gh.log"
unset FAKE_NOTARIZED
unset GITHUB_RUN_ID

failures=0
check() {  # check <description> <command...>
    local what=$1
    shift
    if "$@"; then echo "ok   $what"; else echo "FAIL $what"; failures=$((failures + 1)); fi
}

sha256() {
    if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | awk '{ print $1 }'
}

# packages <version>: a fresh folder of the four packages, their sums and SBOMs.
packages() {
    rm -rf "$work/dist" "$FAKE_GH_LOG" "$FAKE_GH_LOG.notes" "$FAKE_GH_LOG.sums"
    mkdir -p "$work/dist"
    local p
    for p in macOS-universal.dmg Windows-x64.zip Linux-x86_64.tar.gz Linux-x86_64.AppImage; do
        echo "$1 $p" > "$work/dist/ardop-cpp-$1-$p"
        echo "$(sha256 "$work/dist/ardop-cpp-$1-$p")  ardop-cpp-$1-$p" > "$work/dist/ardop-cpp-$1-$p.sha256"
        echo '{"bomFormat": "CycloneDX"}' > "$work/dist/ardop-cpp-$1-$p.cdx.json"
    done
    p=ardop-cpp-$1-sources.tar
    echo "$1 sources" > "$work/dist/$p"
    echo "$(sha256 "$work/dist/$p")  $p" > "$work/dist/$p.sha256"
}

run() {  # run <tag>: the script's exit status in $status, its output in $out
    out=$("$script" "$1" "$work/dist" 2>&1)
    status=$?
}

logged() { grep -q -e "$1" "$FAKE_GH_LOG" 2> /dev/null; }
count() { grep -c -e "$1" "$FAKE_GH_LOG" 2> /dev/null || true; }

# A beta: a new draft pre-release with all fourteen files and the notes.
packages 1.0.0-beta.1
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "a beta tag creates the draft" test "$status" -eq 0
check "  as a draft pre-release with its title" logged \
    '^gh release create v1.0.0-beta.1 --draft --verify-tag --prerelease --title ARDOP_CPP 1.0.0-beta.1 --notes-file '
check "  with the four packages, their sums and SBOMs, and the sources" test \
    "$(grep -o 'ardop-cpp-1.0.0-beta.1-[A-Za-z0-9_.-]*' "$FAKE_GH_LOG" | LC_ALL=C sort | tr '\n' ' ')" = \
    "ardop-cpp-1.0.0-beta.1-Linux-x86_64.AppImage ardop-cpp-1.0.0-beta.1-Linux-x86_64.AppImage.cdx.json ardop-cpp-1.0.0-beta.1-Linux-x86_64.AppImage.sha256 ardop-cpp-1.0.0-beta.1-Linux-x86_64.tar.gz ardop-cpp-1.0.0-beta.1-Linux-x86_64.tar.gz.cdx.json ardop-cpp-1.0.0-beta.1-Linux-x86_64.tar.gz.sha256 ardop-cpp-1.0.0-beta.1-Windows-x64.zip ardop-cpp-1.0.0-beta.1-Windows-x64.zip.cdx.json ardop-cpp-1.0.0-beta.1-Windows-x64.zip.sha256 ardop-cpp-1.0.0-beta.1-macOS-universal.dmg ardop-cpp-1.0.0-beta.1-macOS-universal.dmg.cdx.json ardop-cpp-1.0.0-beta.1-macOS-universal.dmg.sha256 ardop-cpp-1.0.0-beta.1-sources.tar ardop-cpp-1.0.0-beta.1-sources.tar.sha256 "
check "  notes mention the SBOMs" grep -q "SBOM (CycloneDX 1.6" "$FAKE_GH_LOG.notes"
check "  notes say what it is" grep -q '^ARDOP_CPP 1.0.0-beta.1: ARDOP 1, parity with ARDOP_Win 1.0.2.9.$' "$FAKE_GH_LOG.notes"
check "  notes list each package's SHA-256" grep -q \
    "^| \`ardop-cpp-1.0.0-beta.1-Windows-x64.zip\` | \`$(sha256 "$work/dist/ardop-cpp-1.0.0-beta.1-Windows-x64.zip")\` |$" \
    "$FAKE_GH_LOG.notes"
check "  notes say the packages are not signed" grep -q '^These packages are not signed yet' "$FAKE_GH_LOG.notes"

# The Arm Linux package, when it is there: checked, listed and uploaded too.
packages 1.0.0-beta.2
arm=ardop-cpp-1.0.0-beta.2-Linux-aarch64.tar.gz
echo arm > "$work/dist/$arm"
echo "$(sha256 "$work/dist/$arm")  $arm" > "$work/dist/$arm.sha256"
echo '{"bomFormat": "CycloneDX"}' > "$work/dist/$arm.cdx.json"
FAKE_GH_VIEW=none run v1.0.0-beta.2
check "the Arm Linux package is uploaded when present" test "$status" -eq 0
check "  with its sum and SBOM" logged "release create .*$arm .*$arm\.sha256 .*$arm\.cdx\.json\$"
check "  and listed in the notes" grep -q "^| \`$arm\` | \`$(sha256 "$work/dist/$arm")\` |\$" "$FAKE_GH_LOG.notes"
echo changed >> "$work/dist/$arm"
FAKE_GH_VIEW=none run v1.0.0-beta.2
check "  and refused when it does not match its .sha256" test "$status" -eq 1
rm "$work/dist/$arm.cdx.json"
echo "$(sha256 "$work/dist/$arm")  $arm" > "$work/dist/$arm.sha256"
FAKE_GH_VIEW=none run v1.0.0-beta.2
check "  or has no SBOM" test "$status" -eq 1

# A notarized DMG: the notes say so.
packages 1.0.0-beta.2
FAKE_GH_VIEW=none FAKE_NOTARIZED=1 run v1.0.0-beta.2
check "a notarized DMG is named in the notes" test "$status" -eq 0
check "  as signed and notarized" grep -q "^The macOS package is signed with ARSFI's Developer ID and notarized by Apple.$" \
    "$FAKE_GH_LOG.notes"
check "  and Windows as not signed" grep -q '^The Windows and Linux packages are not signed yet' "$FAKE_GH_LOG.notes"

# A release: not a pre-release; the CI run is named in the notes.
packages 1.0.0
FAKE_GH_VIEW=none GITHUB_RUN_ID=42 GITHUB_SERVER_URL=https://github.com GITHUB_REPOSITORY=ARSFI/ARDOP_CPP \
    GITHUB_SHA=abc123 run v1.0.0
check "a release tag creates a draft that is not a pre-release" test "$status" -eq 0
check "  without --prerelease" logged '^gh release create v1.0.0 --draft --verify-tag --title ARDOP_CPP 1.0.0 '
check "  notes name the CI run" grep -q \
    '^Built by https://github.com/ARSFI/ARDOP_CPP/actions/runs/42 from abc123.$' "$FAKE_GH_LOG.notes"

# A re-run: the draft's files and notes are replaced, nothing created.
packages 1.0.0-beta.1
FAKE_GH_VIEW=draft run v1.0.0-beta.1
check "a re-run updates the existing draft" test "$status" -eq 0
check "  replacing its fourteen files" logged '^gh release upload v1.0.0-beta.1 --clobber .*-sources\.tar .*-sources\.tar\.sha256 .*\.dmg .*\.dmg\.sha256 .*\.dmg\.cdx\.json .*\.zip .*\.zip\.sha256 .*\.zip\.cdx\.json .*\.tar\.gz .*\.tar\.gz\.sha256 .*\.tar\.gz\.cdx\.json .*\.AppImage .*\.AppImage\.sha256 .*\.AppImage\.cdx\.json$'
check "  and its notes" logged '^gh release edit v1.0.0-beta.1 --notes-file '
check "  without creating another" test "$(count 'release create')" -eq 0

# A published release is left alone.
packages 1.0.0-beta.1
FAKE_GH_VIEW=published run v1.0.0-beta.1
check "a published release is not changed" test "$status" -eq 1
check "  nothing uploaded or created" test "$(count 'release upload\|release create\|release edit')" -eq 0

# gh failing for another reason is not taken as "no release yet".
packages 1.0.0-beta.1
FAKE_GH_VIEW=error run v1.0.0-beta.1
check "a failed lookup stops" test "$status" -eq 1
check "  and says why" grep -q 'Bad Gateway' <<< "$out"
check "  nothing created" test "$(count 'release create')" -eq 0

# Missing or damaged packages stop it before gh is asked anything.
packages 1.0.0-beta.1
rm "$work/dist/ardop-cpp-1.0.0-beta.1-Linux-x86_64.tar.gz"
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "a missing package stops it" test "$status" -eq 1
check "  naming the package" grep -q 'ardop-cpp-1.0.0-beta.1-Linux-x86_64.tar.gz is missing' <<< "$out"
check "  before gh is run" test ! -e "$FAKE_GH_LOG"

packages 1.0.0-beta.1
rm "$work/dist/ardop-cpp-1.0.0-beta.1-Linux-x86_64.AppImage"
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "a missing AppImage stops it" test "$status" -eq 1
check "  naming it" grep -q 'ardop-cpp-1.0.0-beta.1-Linux-x86_64.AppImage is missing' <<< "$out"

packages 1.0.0-beta.1
rm "$work/dist/ardop-cpp-1.0.0-beta.1-macOS-universal.dmg.sha256"
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "a missing .sha256 stops it" test "$status" -eq 1

packages 1.0.0-beta.1
rm "$work/dist/ardop-cpp-1.0.0-beta.1-Windows-x64.zip.cdx.json"
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "a missing SBOM stops it" test "$status" -eq 1
check "  naming it" grep -q 'ardop-cpp-1.0.0-beta.1-Windows-x64.zip.cdx.json (the SBOM) is missing' <<< "$out"
check "  before gh is run" test ! -e "$FAKE_GH_LOG"

packages 1.0.0-beta.1
rm "$work/dist/ardop-cpp-1.0.0-beta.1-sources.tar"
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "missing sources stop it" test "$status" -eq 1
check "  before gh is run" test ! -e "$FAKE_GH_LOG"

packages 1.0.0-beta.1
echo changed >> "$work/dist/ardop-cpp-1.0.0-beta.1-Windows-x64.zip"
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "a package that does not match its sum stops it" test "$status" -eq 1
check "  naming it" grep -q 'ardop-cpp-1.0.0-beta.1-Windows-x64.zip does not match' <<< "$out"
check "  before gh is run" test ! -e "$FAKE_GH_LOG"

packages 1.0.0-beta.1
printf '%s  ardop-cpp-1.0.0-beta.1-Windows-x64.zip\r\n' \
    "$(sha256 "$work/dist/ardop-cpp-1.0.0-beta.1-Windows-x64.zip")" > "$work/dist/ardop-cpp-1.0.0-beta.1-Windows-x64.zip.sha256"
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "a .sha256 with a CRLF line end is read" test "$status" -eq 0
uploaded="$FAKE_GH_LOG.sums/ardop-cpp-1.0.0-beta.1-Windows-x64.zip.sha256"
check "  and uploaded with LF alone" test "$(tr -dc '\r' < "$uploaded" | wc -c | tr -d ' ')" -eq 0
check "  which sha256sum -c reads" bash -c 'cd "$1" && cp "$2" . && if command -v sha256sum > /dev/null; then sha256sum -c "$3"; else shasum -a 256 -c "$3"; fi' _ \
    "$FAKE_GH_LOG.sums" "$work/dist/ardop-cpp-1.0.0-beta.1-Windows-x64.zip" ardop-cpp-1.0.0-beta.1-Windows-x64.zip.sha256

packages 1.0.0-beta.1
cp "$work/dist/ardop-cpp-1.0.0-beta.1-Linux-x86_64.tar.gz.sha256" "$work/dist/ardop-cpp-1.0.0-beta.1-Windows-x64.zip.sha256"
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "a .sha256 naming another file stops it" test "$status" -eq 1

# Packages of another version (an untagged build) are not released.
packages 1.0.0-beta.1-5-gabc1234
FAKE_GH_VIEW=none run v1.0.0-beta.1
check "packages of another version stop it" test "$status" -eq 1

# Only release and beta tags.
packages 1.0.0-beta.1
for tag in main 1.0.0 v1.0 v1.0.0/x "v1.0.0 beta"; do
    FAKE_GH_VIEW=none run "$tag"
    check "'$tag' is refused as a tag" test "$status" -eq 2
done
check "  before gh is run" test ! -e "$FAKE_GH_LOG"

echo "$failures failed"
[[ $failures -eq 0 ]]
