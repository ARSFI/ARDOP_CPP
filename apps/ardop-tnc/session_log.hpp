// Logs.WriteARQSession (ARDOP_Win 1.0.2.9): the LogStats block appended to
// <log dir>/ARDOP_WinTNC_ARQSession_<yyyyMMdd UTC>.log, the file hfbench
// reads to pair a session's statistics with its run.
#pragma once

#include <chrono>
#include <string>
#include <string_view>

#include "ardop/protocol/session_stats.hpp"

namespace ardop::tnc {

/// The version in the brackets of a time-tagged line: upstream's
/// Application.ProductVersion is four numbers ("1.0.2.9"), so this is
/// `version` up to any pre-release or build suffix ("1.0.0-beta.1" gives
/// "1.0.0").
[[nodiscard]] std::string sessionLogVersion(std::string_view version);

/// The file the block goes to: ARDOP_WinTNC_ARQSession_<yyyyMMdd>.log, the
/// UTC date of `now`.
[[nodiscard]] std::string sessionLogPath(const std::string& dir, std::chrono::system_clock::time_point now);

/// The block as upstream writes it: CRLF after each line, and before each
/// time-tagged line "yyyy-MM-dd HH:mm:ss [<version>] " in UTC.  Upstream's
/// "yyyy/MM/dd" takes the culture's date separator; hfbench expects the
/// dash, which is what this writes everywhere.
[[nodiscard]] std::string formatSessionStats(const protocol::SessionStats& block,
                                             std::chrono::system_clock::time_point now, std::string_view version);

/// Appends the block to sessionLogPath(dir, now), creating `dir` and the
/// file as needed; a new file starts with a UTF-8 byte order mark, as
/// FileSystem.WriteAllText writes one.  False if it could not be written
/// (upstream ignores the failure too).  Upstream opens the file and takes
/// the time once per line; this does both once per block, so a block is
/// never split across two days' files.
bool appendSessionStats(const std::string& dir, const protocol::SessionStats& block,
                        std::chrono::system_clock::time_point now, std::string_view version);

}  // namespace ardop::tnc
