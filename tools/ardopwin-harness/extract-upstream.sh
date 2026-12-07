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
# ProcessCommandFromHost (host-script) lives in HostInterfaceNoIPWorks.vb
# with the TCP code; lift it and CheckGSSyntax into a partial class of the
# harness's HostInterfaceNoIPWorks stand-in.  Main is a WinForms form whose
# default instance upstream reaches as "Main.objX"; the harness's Main has
# no default instance, so those become "objMain.objX".
hi="$here/upstream/ARDOP_Win/HostInterfaceNoIPWorks.vb"
out="$here/upstream/HostCommands.vb"
{
  echo "' Extracted from ARDOP_Win/HostInterfaceNoIPWorks.vb at $commit by extract-upstream.sh"
  echo "' (Main.objX -> objMain.objX; otherwise verbatim)."
  echo "Imports System.Threading"
  echo "Partial Public Class HostInterfaceNoIPWorks"
  echo "    Private objFrameInfo As New FrameInfo"
  grep -E '^ *(Dim|Private) (strAllDataModes|strARQBW)\(\)' "$hi"
  awk '/Private Sub ProcessCommandFromHost\(/,/End Sub  .ProcessCommandFromHost/' "$hi" | sed -E 's/([^A-Za-z.])Main\.obj/\1objMain.obj/g'
  awk '/Private Function CheckGSSyntax\(/,/End Function  .  CheckGSSyntax/' "$hi"
  echo "End Class"
} > "$out"
grep -q "End Sub  'ProcessCommandFromHost" "$out" && grep -q "CheckGSSyntax" "$out" && grep -q "strARQBW() As" "$out" && grep -q "strAllDataModes() As" "$out" || { echo "ProcessCommandFromHost not found" >&2; exit 1; }

# The radio-model list RADIOMODEL/RADIOMODELS read (Radio.vb is a serial-port
# rig driver; the harness keeps only the list).
radio="$here/upstream/ARDOP_Win/Radio.vb"
out="$here/upstream/RadioModels.vb"
{
  echo "' Extracted from ARDOP_Win/Radio.vb at $commit by extract-upstream.sh."
  echo "Partial Public Class Radio"
  awk '/Public strSupportedRadios As String =/,/FT-2000"$/' "$radio"
  echo "End Class"
} > "$out"
grep -q "FT-2000" "$out" || { echo "strSupportedRadios not found in Radio.vb" >&2; exit 1; }

echo "extracted ARDOP_Win $(cat "$here/upstream/COMMIT") into $here/upstream"
