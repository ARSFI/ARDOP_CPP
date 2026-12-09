// LogStats (Globals.vb, ARDOP_Win 1.0.2.9): the block of ARQ session
// statistics upstream appends to Logs\ARDOP_WinTNC_ARQSession_<yyyyMMdd>.log
// when a session ends.  The modem makes the lines (Modem::setSessionStatsSink);
// the application writes them, putting the time and version before the
// lines upstream time-tags (Logs.WriteARQSession).
#pragma once

#include <string>
#include <vector>

namespace ardop::protocol {

/// One line of the block: `timeTag` lines are written as
/// "<date> <time> [<version>] <text>", the others as they are.
struct SessionStatsLine {
    bool timeTag = false;
    std::string text;
};
using SessionStats = std::vector<SessionStatsLine>;

/// VB's Format(value, "0.000") (`decimals` places, leading zero) or
/// Format(value, "#.0") (no leading zero), and "#" / "0" for none: rounded
/// half away from zero on the value's 15 significant digits, as .NET
/// Framework does; a result of zero has no minus sign.  "#" with nothing
/// to show gives an empty string.  NaN and infinities as .NET Framework
/// writes them ("NaN", "Infinity", "-Infinity").
[[nodiscard]] std::string vbFormatFixed(double value, int decimals, bool leadingZero = true);

}  // namespace ardop::protocol
