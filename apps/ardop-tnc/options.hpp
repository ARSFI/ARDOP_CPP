// ardop-tnc's command line and settings file.
//
// The command line ARDOP_Win accepts from a host that launches it,
// "TCPIP <port> <address>" (Main_Load), works as is, so Winlink Express can
// start ardop-tnc the way it starts ARDOP_Win.  Settings come from an INI
// file in ARDOP_Win's format ("[ARDOP_Win TNC]", InitializeFromIni's keys
// and defaults), then the command line.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "engine.hpp"
#include "ini_file.hpp"

namespace ardop::tnc {

/// ARDOP_Win's settings file, beside its program.
inline constexpr std::string_view kIniFileName = "ARDOP_Win TNC.ini";

struct CommandLine {
    EngineOptions engine;
    std::string iniPath;  // empty: none
    std::string logPath;  // empty: stderr
    std::string dataDir;  // --data-dir: "ARDOP_Win TNC.ini" (and the GUI's Logs) there
    bool nullAudio = false;    // --audio null: no sound card
    std::string audioBackend;  // --audio-backend: one miniaudio backend; empty: the first that works
    bool listDevices = false;  // --list-devices
    /// "TCPIP <port> <address>" was given: a host (Winlink Express) started
    /// the TNC, as opposed to the user.
    bool hostLaunched = false;
    bool showVersion = false;
    bool showHelp = false;
};

/// Parse the arguments (without argv[0]).  nullopt with `error` set on a
/// bad argument; the INI file is read when one is named.
/// `defaultIni` (the GUI's own file) is read when --ini is not given, if
/// it exists; a file named with --ini must exist.  --data-dir <dir> makes
/// the default "<dir>/ARDOP_Win TNC.ini" (read if it exists), as ARDOP_Win
/// keeps its INI beside the program: the ARDOP_Win.exe launcher passes the
/// Winlink Express install's folder.
[[nodiscard]] std::optional<CommandLine> parseCommandLine(const std::vector<std::string_view>& args,
                                                         std::string& error, std::string_view defaultIni = {});

/// InitializeFromIni's part of the settings, from INI text, and [Radio]
/// (radio control and the PTT port).  Keys and defaults as ARDOP_Win
/// 1.0.2.9 (including its "Protoco Mode"); parseCommandLine applies it with
/// no text when there is no file, for the [Radio] defaults.
void applyIni(std::string_view text, EngineOptions& options);
void applyIni(const IniFile& ini, EngineOptions& options);

[[nodiscard]] std::string usage();

}  // namespace ardop::tnc
