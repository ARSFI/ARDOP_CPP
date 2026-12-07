// The ARDOP_Win.exe launcher's command line, without Windows: the part the
// tests check on every platform (main_win.cpp is the Windows program).
//
// Winlink Express starts "<its install folder>\ARDOP_Win.exe TCPIP <port>
// <address>".  The launcher, copied there under that name, starts the
// ardop-cpp program that "ardop-cpp.target" beside it names (else
// ardop-gui.exe beside it) with the same arguments and --data-dir <its own
// folder>, so each install keeps its own "ARDOP_Win TNC.ini" and Logs, as
// ARDOP_Win does.  Strings are UTF-8.
#pragma once

#include <string>
#include <string_view>

namespace ardop::launcher {

/// The file beside the launcher that names the program to start, and the
/// program started when there is none.
inline constexpr std::string_view kTargetFileName = "ardop-cpp.target";
inline constexpr std::string_view kDefaultTarget = "ardop-gui.exe";

/// The arguments after the program name in a Windows command line, as
/// written (CommandLineToArgvW's rule for the name: up to the closing quote
/// if it starts with one, else up to the first space or tab).
[[nodiscard]] std::string argumentsAfterProgram(std::string_view commandLine);

/// One argument quoted so CommandLineToArgvW (and the C runtime) reads it
/// back unchanged: as is if it needs no quotes, else in quotes with the
/// backslashes before a quote, and at the end, doubled.
[[nodiscard]] std::string quoteArgument(std::string_view argument);

/// The program's command line: its path, --data-dir <dataDir>, then the
/// launcher's own arguments as given (a later --data-dir among them wins).
[[nodiscard]] std::string programCommandLine(std::string_view program, std::string_view dataDir,
                                             std::string_view arguments);

/// The program a target file names: its first line that is not blank,
/// without a UTF-8 byte order mark, surrounding spaces or quotes.  Empty if
/// none.
[[nodiscard]] std::string targetFromFile(std::string_view text);

}  // namespace ardop::launcher
