#include "options.hpp"

#include <cctype>
#include <charconv>
#include <fstream>
#include <map>
#include <sstream>

namespace ardop::tnc {

namespace {

std::string_view trim(std::string_view s) {
    const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::optional<int> integer(std::string_view s) {
    s = trim(s);
    int v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || end != s.data() + s.size()) return std::nullopt;
    return v;
}

// INIFile.GetString/GetInteger for one section: key -> value.
std::map<std::string, std::string> section(std::string_view text, std::string_view name) {
    std::map<std::string, std::string> out;
    bool inSection = false;
    std::istringstream lines{std::string(text)};
    for (std::string raw; std::getline(lines, raw);) {
        const auto line = trim(raw);
        if (line.empty() || line.front() == ';') continue;
        if (line.front() == '[') {
            inSection = line == "[" + std::string(name) + "]";
            continue;
        }
        if (!inSection) continue;
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        out[std::string(trim(line.substr(0, eq)))] = std::string(trim(line.substr(eq + 1)));
    }
    return out;
}

}  // namespace

void applyIni(std::string_view text, EngineOptions& o) {
    const auto keys = section(text, "ARDOP_Win TNC");
    const auto str = [&](const char* key, std::string& value) {
        if (const auto it = keys.find(key); it != keys.end()) value = it->second;
    };
    const auto num = [&](const char* key, int& value) {
        if (const auto it = keys.find(key); it != keys.end())
            if (const auto v = integer(it->second)) value = *v;
    };
    const auto flag = [&](const char* key, bool& value) {  // CBool("True"/"False")
        if (const auto it = keys.find(key); it != keys.end()) {
            const auto v = upper(it->second);
            if (v == "TRUE") value = true;
            else if (v == "FALSE") value = false;
        }
    };
    auto& p = o.settings;
    auto& h = o.hostSettings;
    str("Callsign", p.callsign);
    p.callsign = upper(p.callsign);
    flag("DebugLog", h.debugLog);
    flag("CommandTrace", h.commandTrace);
    str("CaptureDevice", h.captureDevice);
    str("PlaybackDevice", h.playbackDevice);
    num("LeaderLength", p.leaderLength);
    num("TrailerLength", p.trailerLength);
    str("ARQBandwidth", p.arqBandwidth);
    std::string mode = p.protocolMode == protocol::ProtocolMode::arq ? "ARQ" : "FEC";
    str("Protoco Mode", mode);  // sic
    p.protocolMode = upper(mode) == "ARQ" ? protocol::ProtocolMode::arq : protocol::ProtocolMode::fec;
    num("DriveLevel", h.driveLevel);
    num("Squelch", p.squelch);
    num("BusyDet", p.busyDet);
    num("TuningRange", p.tuningRange);
    num("FECRepeats", p.fecRepeats);
    str("FECMode", p.fecMode);
    flag("FECId", p.fecId);
    flag("EnableCWID", p.cwid);
    num("ARQConReqRepeats", p.arqConReqRepeats);
    num("ARQTimeout", p.arqTimeout);
    flag("SlowCPU", p.slowCpu);
    flag("EnablePingACK", p.enablePingAck);
    str("TCPIP Address", o.tcp.address);
    int port = o.tcp.port;
    num("TCPIP Port", port);
    if (port >= 0 && port < 65535) o.tcp.port = static_cast<std::uint16_t>(port);

    // [Radio]: Main_Load's "Enable Radio Control", and Radio.GetRadioSettings
    // with its defaults (read here whether or not radio control is on, so a
    // later RADIOCTRL TRUE finds them; upstream reads them only then).
    const auto radio = section(text, "Radio");
    const auto rstr = [&](const char* key, std::string& value, const char* fallback) {
        const auto it = radio.find(key);
        value = it != radio.end() ? it->second : fallback;
    };
    const auto rnum = [&](const char* key, int& value, int fallback) {
        const auto it = radio.find(key);
        const auto v = it != radio.end() ? integer(it->second) : std::nullopt;
        value = v ? *v : fallback;
    };
    const auto rflag = [&](const char* key, bool& value, bool fallback) {
        const auto it = radio.find(key);
        const auto v = it != radio.end() ? upper(it->second) : std::string();
        value = v == "TRUE" ? true : v == "FALSE" ? false : fallback;
    };
    auto& r = h.radio;
    rflag("Enable Radio Control", p.radioControl, false);
    rflag("Control DTR", r.ctrlPortDtr, true);
    rflag("Control RTS", r.ctrlPortRts, true);
    rstr("Mode", r.mode, "USB");
    rstr("Model", r.model, "none");
    rnum("Control Baud", r.ctrlPortBaud, 9600);
    rstr("Icom Address", r.icomAdd, "00");
    r.icomAdd = upper(trim(r.icomAdd));
    rstr("Control Port", r.ctrlPort, "None");
    rnum("Channel Filter Control", r.filter, 0);
    rflag("Use Internal SC", r.internalSoundCard, false);
    rflag("KeyPTT DTR", r.pttDtr, false);
    rflag("KeyPTT RTS", r.pttRts, false);
    rstr("PTT Control Port", r.pttPort, "VOX/SignaLink");
    rnum("Antenna Select", r.ant, 0);  // sic: WriteRadioSettings writes "Ant"
}

std::string usage() {
    return "usage: ardop-tnc [TCPIP <port> <address>] [options]\n"
           "\n"
           "  TCPIP <port> <address>  host interface, as a host launches ARDOP_Win\n"
           "                          (command port; data port is port + 1)\n"
           "  --ini <file>            settings in ARDOP_Win's INI format ([ARDOP_Win TNC])\n"
           "  --port <n>              command port (default 8515)\n"
           "  --address <ip>          address to listen on (default 127.0.0.1)\n"
           "  --keep-listening        stay up when the host disconnects (ARDOP_Win exits)\n"
           "  --capture <name>        capture device (default: the system's; the host's\n"
           "                          CAPTURE command and the INI file also set it)\n"
           "  --playback <name>       playback device (likewise PLAYBACK)\n"
           "  --list-devices          list the sound devices and exit\n"
           "  --audio null            no sound card (silence in, nothing out)\n"
           "  --audio-backend <name>  use only this audio system: alsa, pulseaudio, jack\n"
           "                          (Linux), coreaudio (macOS), wasapi, dsound (Windows);\n"
           "                          default: the first that works\n"
           "  --ptt <port>            key the radio on this serial port's RTS line\n"
           "                          (COM3, /dev/ttyUSB0); turns radio control on\n"
           "  --ptt-line rts|dtr|both the line(s) --ptt keys (default rts)\n"
           "  --log <file>            write the log there instead of stderr\n"
           "  --write-wav <dir>       record what the TNC hears (rx-*.wav) and each frame\n"
           "                          it sends (tx-*.wav), 12 kHz; ardop-decode reads them\n"
           "  --version, --help\n"
           "\n"
           "A device name matches on the part in parentheses, ignoring case, as\n"
           "ARDOP_Win does: \"USB AUDIO CODEC\" selects \"Microphone (USB Audio CODEC)\".\n"
           "\n"
           "Without --ptt the TNC asks the host to key the radio (\"PTT TRUE\"), or\n"
           "follows the INI file's [Radio] section (\"Enable Radio Control\",\n"
           "\"PTT Control Port\", \"KeyPTT RTS\", \"KeyPTT DTR\") as ARDOP_Win does.\n";
}

std::optional<CommandLine> parseCommandLine(const std::vector<std::string_view>& args, std::string& error) {
    CommandLine c;
    c.engine.settings.protocolMode = protocol::ProtocolMode::fec;  // INI default "FEC"
    std::optional<std::pair<int, std::string>> hostLaunch;
    std::optional<int> port;
    std::optional<std::string> address, captureDevice, playbackDevice, pttPort, pttLine;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto arg = args[i];
        const auto value = [&](std::string_view name) -> std::optional<std::string_view> {
            if (i + 1 >= args.size()) {
                error = std::string(name) + " needs a value";
                return std::nullopt;
            }
            return args[++i];
        };
        if (arg == "--version" || arg == "-v") {
            c.showVersion = true;
        } else if (arg == "--help" || arg == "-h") {
            c.showHelp = true;
        } else if (upper(arg) == "TCPIP") {
            // Main_Load: "TCPIP <port> <address>", port 0-65535.
            if (i + 2 >= args.size()) {
                error = "TCPIP needs <port> <address>";
                return std::nullopt;
            }
            const auto p = integer(args[i + 1]);
            if (!p || *p < 0 || *p > 65534) {
                error = "bad TCPIP port: " + std::string(args[i + 1]);
                return std::nullopt;
            }
            hostLaunch = std::pair{*p, std::string(trim(args[i + 2]))};
            i += 2;
        } else if (arg == "--ini") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            c.iniPath = *v;
        } else if (arg == "--port") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            port = integer(*v);
            if (!port || *port < 0 || *port > 65534) {
                error = "bad port: " + std::string(*v);
                return std::nullopt;
            }
        } else if (arg == "--address") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            address = std::string(*v);
        } else if (arg == "--capture" || arg == "--playback") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            (arg == "--capture" ? captureDevice : playbackDevice) = std::string(*v);
        } else if (arg == "--ptt") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            pttPort = std::string(*v);
        } else if (arg == "--ptt-line") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            if (*v != "rts" && *v != "dtr" && *v != "both") {
                error = "--ptt-line takes rts, dtr or both";
                return std::nullopt;
            }
            pttLine = std::string(*v);
        } else if (arg == "--list-devices") {
            c.listDevices = true;
        } else if (arg == "--audio") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            if (*v == "null") {
                c.nullAudio = true;
            } else if (*v != "device") {
                error = "--audio takes null or device";
                return std::nullopt;
            }
        } else if (arg == "--audio-backend") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            c.audioBackend = std::string(*v);
        } else if (arg == "--write-wav") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            c.engine.wavDir = std::string(*v);
        } else if (arg == "--keep-listening") {
            c.engine.exitWhenHostLeaves = false;
        } else if (arg == "--log") {
            const auto v = value(arg);
            if (!v) return std::nullopt;
            c.logPath = *v;
        } else {
            error = "unknown argument '" + std::string(arg) + "'";
            return std::nullopt;
        }
    }
    std::ostringstream text;  // no file: every INI default
    if (!c.iniPath.empty()) {
        std::ifstream file(c.iniPath, std::ios::binary);
        if (!file) {
            error = "cannot read " + c.iniPath;
            return std::nullopt;
        }
        text << file.rdbuf();
    }
    applyIni(text.str(), c.engine);
    if (pttLine && !pttPort) {
        error = "--ptt-line needs --ptt";
        return std::nullopt;
    }
    // tmrStartCODEC: 10 s when a host launched the TNC, 2 s otherwise.
    c.engine.codecStartDelay = hostLaunch ? std::chrono::milliseconds(10000) : std::chrono::milliseconds(2000);
    if (hostLaunch) {
        c.engine.tcp.port = static_cast<std::uint16_t>(hostLaunch->first);
        c.engine.tcp.address = hostLaunch->second;
    }
    if (port) c.engine.tcp.port = static_cast<std::uint16_t>(*port);
    if (address) c.engine.tcp.address = *address;
    if (captureDevice) c.engine.hostSettings.captureDevice = *captureDevice;
    if (playbackDevice) c.engine.hostSettings.playbackDevice = *playbackDevice;
    if (pttPort) {
        auto& r = c.engine.hostSettings.radio;
        c.engine.settings.radioControl = true;
        r.pttPort = *pttPort;
        const auto line = pttLine.value_or("rts");
        r.pttRts = line != "dtr";
        r.pttDtr = line != "rts";
    }
    return c;
}

}  // namespace ardop::tnc
