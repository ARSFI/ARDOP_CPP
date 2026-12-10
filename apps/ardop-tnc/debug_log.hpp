// Logs.WriteDebug (ARDOP_Win 1.0.2.9): the debug log, one file a day,
// <log dir>/ARDOP_WinTNC_Debug_<yyyyMMdd UTC>.log, each line
// " HH:mm:ss.fff <text>" in UTC with CRLF, as Globals.AppendStringToDebug
// writes it.  The modem supplies upstream's lines (Modem::setDebugLog).
#pragma once

#include <chrono>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

namespace ardop::tnc {

/// ARDOP_WinTNC_Debug_<yyyyMMdd>.log in `dir`, the UTC date of `now`.
[[nodiscard]] std::string debugLogPath(const std::string& dir, std::chrono::system_clock::time_point now);

/// One line as upstream writes it: " HH:mm:ss.fff " (UTC), the text, CRLF.
/// Empty text is upstream's start-of-run marker: a blank line, then
/// "[<product> <version>]" with no timestamp.
[[nodiscard]] std::string formatDebugLine(std::string_view text, std::chrono::system_clock::time_point now,
                                          std::string_view product);

/// Appends lines to the day's file, opening it on the first line and again
/// when the UTC date changes; a new file starts with a UTF-8 byte order
/// mark, as FileSystem.WriteAllText writes one.  Each line is flushed, so
/// the file can be read while the TNC runs (upstream buffers up to 10 s).
/// Not thread-safe: the engine writes from its worker thread only.
class DebugLog {
public:
    DebugLog(std::string dir, std::string product) : dir_(std::move(dir)), product_(std::move(product)) {}
    /// False if the file could not be written (the line is dropped, as
    /// upstream drops it on an exception).
    bool write(std::string_view text, std::chrono::system_clock::time_point now);
    /// Closes the file (the next write opens it again), so it can be moved
    /// or deleted: on Windows an open file cannot be.
    void close() { file_.close(); }

private:
    std::string dir_, product_;
    std::string path_;
    std::ofstream file_;
};

}  // namespace ardop::tnc
