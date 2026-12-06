#!/bin/sh
# Extracts ARDOP_Win at the pinned base commit into ./upstream (git-ignored).
# The ARSFI source is never copied into this repository.
#   ARDOP_REPO   path to an ARSFI/ARDOP clone (default ~/Developer/Winlink/ARDOP)
#   ARDOP_COMMIT commit to extract           (default bc11cb3 = ARDOP_Win 1.0.2.9)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=${ARDOP_REPO:-$HOME/Developer/Winlink/ARDOP}
commit=${ARDOP_COMMIT:-bc11cb3}
rm -rf "$here/upstream"
mkdir -p "$here/upstream"
git -C "$repo" archive "$commit" ARDOP_Win | tar -x -C "$here/upstream"
git -C "$repo" rev-parse "$commit" > "$here/upstream/COMMIT"

# The 4FSK and PSK/QAM quality figures are computed inside Main.vb's
# constellation-drawing routines.  Main.vb is a WinForms form and cannot be
# compiled here, so lift those two Subs verbatim into a partial class.
main="$here/upstream/ARDOP_Win/Main.vb"
out="$here/upstream/MainConstellation.vb"
{
  echo "' Extracted verbatim from ARDOP_Win/Main.vb at $commit by extract-upstream.sh."
  echo "Imports System.Math"
  echo "Partial Public Class Main"
  awk '/Friend Sub UpdatePhaseConstellation\(/,/End Sub  . UpdatePhaseConstellation/' "$main"
  awk '/Friend Sub Update4FSKConstellation\(/,/End Sub  . Update4FSKConstellation/' "$main"
  echo "End Class"
} > "$out"
grep -q "End Sub  ' UpdatePhaseConstellation" "$out" && grep -q "End Sub  ' Update4FSKConstellation" "$out" || { echo "constellation routines not found in Main.vb" >&2; exit 1; }
echo "extracted ARDOP_Win $(cat "$here/upstream/COMMIT") into $here/upstream"
