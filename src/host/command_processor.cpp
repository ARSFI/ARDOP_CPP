// Port of HostInterfaceNoIPWorks.ProcessCommandFromHost (ARDOP_Win 1.0.2.9).

#include "ardop/host/command_processor.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <vector>

#include "ardop/core/callsign.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/vb.hpp"
#include "ardop/core/version.hpp"
#include "ardop/protocol/protocol_state.hpp"

namespace ardop::host {

namespace {

using protocol::ProtocolState;

std::string upper(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// String.Trim: white space at both ends.
std::string_view trim(std::string_view s) {
    const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

// VB IsNumeric on a string, and the value CDbl gives it: an optional sign,
// digits with an optional decimal point, an optional exponent, or "&H"/"&O"
// hexadecimal/octal.  (Not accepted here: thousands separators and currency
// symbols, which IsNumeric takes in the current culture.)
// What IsNumeric/CDbl give (a plain struct: GCC 14 -O2 reports
// std::optional<double> as maybe-uninitialized here).
struct Number {
    bool ok = false;
    double value = 0.0;
    explicit operator bool() const noexcept { return ok; }
    double operator*() const noexcept { return value; }
};

Number numeric(std::string_view s) {
    s = trim(s);
    if (s.empty()) return {};
    if (s.size() > 2 && s[0] == '&' && (s[1] == 'H' || s[1] == 'O')) {
        const int base = s[1] == 'H' ? 16 : 8;
        long long v = 0;
        for (const char c : s.substr(2)) {
            const int d = std::isdigit(static_cast<unsigned char>(c)) ? c - '0'
                          : (c >= 'A' && c <= 'F')                    ? c - 'A' + 10
                                                                      : 99;
            if (d >= base) return {};
            v = v * base + d;
            if (v > 0xFFFFFFFFLL) return {};
        }
        return {true, static_cast<double>(v)};
    }
    std::size_t i = 0;
    if (s[i] == '+' || s[i] == '-') ++i;
    bool digits = false;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i, digits = true;
    if (i < s.size() && s[i] == '.') {
        ++i;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i, digits = true;
    }
    if (!digits) return {};
    if (i < s.size() && (s[i] == 'E' || s[i] == 'e')) {
        ++i;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
        bool exp = false;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i, exp = true;
        if (!exp) return {};
    }
    if (i != s.size()) return {};
    return {true, std::strtod(std::string(s).c_str(), nullptr)};
}

// CInt(String): CDbl, then round half to even.
int cint(double v) { return vb::cint(v); }

// Format(x, "#.000") / Format(x, "##0.000"): three decimals, rounded half
// away from zero; "#." drops a lone leading zero.
std::string fixed3(double x, bool leadingZero) {
    const double r = std::round(x * 1000.0) / 1000.0;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.3f", r);
    std::string s = buf;
    if (!leadingZero) {
        if (s.starts_with("0.")) s.erase(0, 1);
        else if (s.starts_with("-0.")) s.erase(1, 1);
    }
    return s;
}

const char* boolText(bool b) { return b ? "True" : "False"; }

// CheckGSSyntax: 4, 6 or 8 characters: AA00, AA00aa, AA00aa00.
bool gridSquareSyntax(std::string_view gs) {
    if (gs.size() != 4 && gs.size() != 6 && gs.size() != 8) return false;
    for (std::size_t i = 0; i < gs.size(); ++i) {
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(gs[i])));
        if (i < 2) {
            if (c < 'A' || c > 'R') return false;
        } else if (i < 4 || i >= 6) {
            if (c < '0' || c > '9') return false;
        } else if (c < 'A' || c > 'X') {
            return false;
        }
    }
    return true;
}

std::vector<std::string> split(std::string_view s, char by) {
    std::vector<std::string> out;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == by) {
            out.emplace_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    return out;
}

constexpr std::string_view kArqBw[] = {"200MAX",    "500MAX",    "1000MAX",    "2000MAX",
                                       "200FORCED", "500FORCED", "1000FORCED", "2000FORCED"};

}  // namespace

std::string_view supportedRadios() noexcept {
    // Radio.strSupportedRadios (1.0.2.9), including its ", Yaesu FT-1000".
    return "none,Elecraft Radios,Elecraft K2,Elecraft K3,Flex radios,"
           "Icom Amateur Radios,Icom 7000,Icom 7100,Icom 7200,Icom 7300,Icom 7410,Icom 7600,Icom 9100,Icom 746,"
           "Icom 746Pro,Icom Amateur Radios (Early),Icom HF Marine Radios,"
           "Kenwood Amateur,Kenwood TS-2000,Kenwood TS-480HX,Kenwood TS-480SAT,Kenwood TS-870,Kenwood TS-570,"
           "Kenwood TS-590S,Kenwood TS-590SG,Kenwood Commercial,"
           "Micom 3F,Ten-Tec Orion,Ten-Tec Omni-7,Ten-Tec Eagle,Ten-Tec Jupiter,"
           "Yaesu FT-100,Yaesu FT-450,Yaesu FT-600,Yaesu FT-817,Yaesu FT-840,Yaesu FT-847,Yaesu FT-857,Yaesu FT-897,"
           "Yaesu FT-920,Yaesu FT-950,Yaesu FT-991,Yaesu FT-991A, Yaesu FT-1000,Yaesu FT-2000";
}

CommandProcessor::CommandProcessor(protocol::Modem& modem, protocol::HostSink& host, Environment& environment,
                                   HostSettings& settings)
    : modem_(modem), host_(host), env_(environment), settings_(settings) {}

void CommandProcessor::reply(std::string_view text) { host_.command(text); }

std::string CommandProcessor::versionText() const {
    if (!settings_.versionText.empty()) return settings_.versionText;
    return "ARDOP_CPP_" + std::string(kVersion);
}

void CommandProcessor::process(std::string_view line) {
    // objTCPIPCmd_OnDataIn: GetString(bytCmd).ToUpper.Trim; then
    // ProcessCommandFromHost's own ToUpper.Trim.
    const std::string cmd(trim(upper(line)));  // strCMD
    std::string command = cmd;                  // strCommand
    std::string params;                         // strParameters
    std::string fault;                          // strFault
    const auto space = cmd.find(' ');
    const bool hasParams = space != std::string::npos;  // ptrSpace <> -1
    if (hasParams) {
        params = std::string(trim(std::string_view(cmd).substr(space)));
        command = cmd.substr(0, space);
    }
    auto& p = modem_.settings();
    auto& r = settings_.radio;
    const auto syntax = [&] { fault = "Syntax Err:" + cmd; };
    const auto isBool = [&] { return params == "TRUE" || params == "FALSE"; };
    const auto now = [&](const std::string& value) { reply(command + " NOW " + value); };
    const auto get = [&](const std::string& value) { reply(command + " " + value); };
    // The TRUE/FALSE settings that reply with the Boolean's ToString.
    const auto boolSetting = [&](bool& value) {
        if (!hasParams) {
            get(boolText(value));
        } else if (isBool()) {
            value = params == "TRUE";
            now(boolText(value));
        } else {
            syntax();
        }
    };
    const auto state = modem_.protocolState();
    const std::string stateText(protocol::displayName(state));

    if (command == "ABORT") {
        modem_.abort();
        reply(command);
    } else if (command == "ARQBW") {
        if (!hasParams) {
            get(p.arqBandwidth);
        } else if (std::ranges::find(kArqBw, params) != std::end(kArqBw)) {
            p.arqBandwidth = params;
            now(p.arqBandwidth);
        } else {
            syntax();
        }
    } else if (command == "ARQCALL") {
        const auto args = split(params, ' ');
        const auto n = args.size() == 2 ? numeric(args[1]) : Number{};
        const auto target = args.empty() ? std::string() : upper(trim(args[0]));
        if (args.size() == 2 && (target == "CQ" || core::isValidCallsignSyntax(target)) && n) {
            // CInt(p) > 1 And CInt(p < 16): the upper bound is tested before rounding.
            if (cint(*n) > 1 && *n < 16) {
                if (p.protocolMode != protocol::ProtocolMode::arq) {
                    fault = "Not from mode FEC";
                } else {
                    reply(cmd);
                    p.arqConReqRepeats = cint(*n);
                    modem_.sendArqConnectRequest(p.callsign, target);
                }
            } else {
                syntax();
            }
        } else {
            syntax();
        }
    } else if (command == "ARQTIMEOUT") {
        const auto n = numeric(params);
        if (!hasParams) {
            get(std::to_string(p.arqTimeout));
        } else if (n && cint(*n) > 29 && cint(*n) < 601) {
            p.arqTimeout = cint(*n);
            now(std::to_string(p.arqTimeout));
        } else {
            syntax();
        }
    } else if (command == "AUTOBREAK") {
        boolSetting(p.autoBreak);
    } else if (command == "BREAK") {
        modem_.breakCommand();
        reply(cmd);
    } else if (command == "BUFFER") {
        if (!hasParams) get(std::to_string(modem_.outbound().queued()));
        else syntax();
    } else if (command == "BUSYBLOCK") {
        boolSetting(p.busyBlock);
    } else if (command == "BUSYDET") {
        const auto n = numeric(params);
        if (params.empty()) {
            get(std::to_string(p.busyDet));
        } else if (n && cint(*n) >= 0 && cint(*n) <= 10) {
            p.busyDet = cint(*n);
            now(std::to_string(p.busyDet));
        } else {
            syntax();
        }
    } else if (command == "CAPTURE" || command == "PLAYBACK") {
        auto& device = command == "CAPTURE" ? settings_.captureDevice : settings_.playbackDevice;
        if (!params.empty()) {
            device = params;
            now(device);
        } else {
            get(device);
        }
    } else if (command == "CAPTUREDEVICES" || command == "PLAYBACKDEVICES") {
        if (!params.empty()) syntax();
        else get(command == "CAPTUREDEVICES" ? env_.captureDevices() : env_.playbackDevices());
    } else if (command == "CLOSE") {
        env_.close();
        reply(cmd);
    } else if (command == "CMDTRACE") {
        boolSetting(settings_.commandTrace);
    } else if (command == "CODEC") {
        if (!hasParams) {
            get(upper(boolText(env_.codecStarted())));
        } else if (params == "TRUE") {
            env_.startCodec(fault);
            if (fault.empty()) now("TRUE");
        } else if (params == "FALSE") {
            env_.stopCodec(fault);
            if (fault.empty()) now("FALSE");
        } else {
            syntax();
        }
    } else if (command == "CWID") {
        boolSetting(p.cwid);
    } else if (command == "DATATOSEND") {
        // Upstream: strParameters = 0, a numeric comparison; a non-numeric
        // parameter throws (InvalidCastException).  Port: a syntax fault.
        const auto n = numeric(params);
        if (!hasParams) {
            get(std::to_string(modem_.outbound().queued()));
        } else if (n && *n == 0) {
            modem_.outbound().clear();
            now("0");
        } else {
            syntax();
        }
    } else if (command == "DEBUGLOG") {
        boolSetting(settings_.debugLog);
    } else if (command == "DISCONNECT") {
        if (modem_.disconnect()) now("TRUE");
        else get("IGNORED");
    } else if (command == "DISPLAY") {
        const auto n = numeric(params);
        if (!hasParams) {
            get(fixed3(settings_.displayFreq, false));
        } else if (n) {
            settings_.displayFreq = *n;  // Val
            get(*n > 100000 ? "Dial: " + fixed3(*n / 1000, true) + "MHz" : "Dial: " + params + "KHz");
        } else {
            syntax();
        }
    } else if (command == "DRIVELEVEL") {
        // A non-numeric parameter gets no reply at all.
        const auto n = numeric(params);
        if (!hasParams) {
            get(std::to_string(settings_.driveLevel));
        } else if (n) {
            if (cint(*n) >= 0 && cint(*n) <= 100) {
                settings_.driveLevel = cint(*n);
                now(std::to_string(settings_.driveLevel));
            } else {
                syntax();
            }
        }
    } else if (command == "ENABLEPINGACK") {
        boolSetting(p.enablePingAck);
    } else if (command == "FAULT") {
        // The host reports a fault in something the TNC sent: logged only.
    } else if (command == "FECID") {
        boolSetting(p.fecId);
    } else if (command == "FECMODE") {
        const auto modes = core::allDataModes();
        if (!hasParams) {
            get(p.fecMode);
        } else if (std::ranges::find(modes, std::string_view(params)) != modes.end()) {
            p.fecMode = params;
            now(p.fecMode);
        } else {
            syntax();
        }
    } else if (command == "FECREPEATS") {
        // A non-numeric parameter gets no reply at all.
        const auto n = numeric(params);
        if (!hasParams) {
            get(std::to_string(p.fecRepeats));
        } else if (n) {
            if (cint(*n) >= 0 && cint(*n) <= 5) {
                p.fecRepeats = cint(*n);
                now(std::to_string(p.fecRepeats));
            } else {
                syntax();
            }
        }
    } else if (command == "FECSEND") {
        if (!hasParams) {
            syntax();
        } else if (params == "TRUE") {
            modem_.startFec({}, p.fecMode, p.fecRepeats, p.fecId);  // the data already queued
            now("TRUE");
        } else if (params == "FALSE") {
            modem_.abort();
            now("FALSE");
        } else {
            syntax();
        }
    } else if (command == "GRIDSQUARE") {
        if (!hasParams) {
            get(p.gridSquare);
        } else if (gridSquareSyntax(params)) {
            p.gridSquare = params;
            now(p.gridSquare);
        } else {
            syntax();
        }
    } else if (command == "INITIALIZE") {
        // Upstream also pauses its outbound poll for 200 ms.
        reply(command);
    } else if (command == "LEADER" || command == "TRAILER") {
        const bool leader = command == "LEADER";
        int& value = leader ? p.leaderLength : p.trailerLength;
        const int lo = leader ? 120 : 0, hi = leader ? 2500 : 200;
        const auto n = numeric(params);
        if (!hasParams) {
            get(std::to_string(value));
        } else if (n && cint(*n) >= lo && cint(*n) <= hi) {
            value = 20 * vb::cint(cint(*n) / 20.0);  // 20 * Math.Round(CInt(p) / 20)
            now(std::to_string(value));
        } else {
            syntax();
        }
    } else if (command == "LISTEN" || command == "MONITOR") {
        const bool listen = command == "LISTEN";
        if (!hasParams) {
            get(boolText(listen ? modem_.listen() : modem_.monitor()));
        } else if (isBool()) {
            const bool on = params == "TRUE";
            if (listen) modem_.setListen(on);
            else modem_.setMonitor(on);
            now(on ? " TRUE" : "FALSE");  // upstream's "NOW  TRUE"
        } else {
            syntax();
        }
    } else if (command == "MYAUX") {
        if (!params.empty()) {
            // ReDim MCB.AuxCalls(9), then fill in order until a bad one.
            p.auxCalls.clear();
            const auto calls = split(params, ',');
            for (std::size_t i = 0; i < std::min<std::size_t>(10, calls.size()); ++i) {
                const auto call = upper(trim(calls[i]));
                if (!core::isValidCallsignSyntax(call)) {
                    fault = "Syntax Err:" + cmd + " " + call;
                    break;
                }
                p.auxCalls.push_back(call);
            }
            if (fault.empty()) now(params);
        } else {
            // Upstream throws (NullReferenceException) until MYAUX has set
            // the list; the port answers with the empty list.
            std::string list;
            for (const auto& call : p.auxCalls)
                if (!call.empty()) list += (list.empty() ? "" : ",") + call;
            get(list);
        }
    } else if (command == "MYCALL") {
        if (!hasParams) {
            get(p.callsign);
        } else if (core::isValidCallsignSyntax(params)) {
            p.callsign = params;
            now(p.callsign);
        } else {
            fault = "Syntax Err:" + cmd + " " + params;
        }
    } else if (command == "PING") {
        const auto args = split(params, ' ');
        const auto n = args.size() == 2 ? numeric(args[1]) : Number{};
        const auto target = args.empty() ? std::string() : upper(trim(args[0]));
        if (args.size() == 2 && core::isValidCallsignSyntax(target) && n) {
            if (cint(*n) >= 1 && *n <= 15) {  // CInt(p) >= 1 And CInt(p <= 15)
                if (state != ProtocolState::disc) {
                    fault = "No PING from state " + stateText;
                } else {
                    reply(cmd);
                    modem_.sendPing(p.callsign, target, cint(*n));
                }
            } else {
                syntax();
            }
        } else {
            syntax();
        }
    } else if (command == "PROTOCOLMODE") {
        if (!hasParams) {
            get(p.protocolMode == protocol::ProtocolMode::arq ? "ARQ" : "FEC");
        } else if (params == "ARQ" || params == "FEC") {
            p.protocolMode = params == "ARQ" ? protocol::ProtocolMode::arq : protocol::ProtocolMode::fec;
            modem_.setProtocolState(ProtocolState::disc);
            now(params);
        } else {
            syntax();
        }
    } else if (command == "PURGEBUFFER") {
        modem_.outbound().clear();
        reply(command);
    } else if (command == "RADIOANT") {
        if (!hasParams) {
            get(std::to_string(r.ant));
        } else if (params == "0" || params == "1" || params == "2") {
            r.ant = std::stoi(params);
            now(std::to_string(r.ant));
        } else {
            syntax();
        }
    } else if (command == "RADIOCTRL") {
        if (!hasParams) {
            get(boolText(p.radioControl));
        } else if (isBool()) {
            const bool on = params == "TRUE";
            if (on && !r.present) {  // SetNewRadio, InitRadioPorts (its result unused)
                r.present = true;
                std::string ignored;
                env_.initRadioPorts(ignored);
            } else if (!on && r.present) {  // objRadio = Nothing
                r.present = false;
                env_.closeRadio();
            }
            p.radioControl = on;
            now(boolText(p.radioControl));
        } else {
            syntax();
        }
    } else if (command == "RADIOCTRLBAUD") {
        const auto n = numeric(params);
        if (!hasParams) {
            get(std::to_string(r.ctrlPortBaud));
        } else if (n && cint(*n) >= 1200 && cint(*n) <= 115200) {
            r.ctrlPortBaud = cint(*n);
            now(std::to_string(r.ctrlPortBaud));
        } else {
            syntax();
        }
    } else if (command == "RADIOCTRLDTR" || command == "RADIOCTRLRTS" || command == "RADIOPTTDTR" ||
               command == "RADIOPTTRTS") {
        // Upstream re-initialises the radio's ports (its result unused),
        // which throws when there is no radio (RADIOCTRL FALSE); the port
        // then only keeps the value.
        bool& value = command == "RADIOCTRLDTR"   ? r.ctrlPortDtr
                      : command == "RADIOCTRLRTS" ? r.ctrlPortRts
                      : command == "RADIOPTTDTR"  ? r.pttDtr
                                                  : r.pttRts;
        if (!hasParams) {
            get(boolText(value));
        } else if (isBool()) {
            value = params == "TRUE";
            if (r.present) {
                std::string ignored;
                env_.initRadioPorts(ignored);
            }
            now(boolText(value));
        } else {
            syntax();
        }
    } else if (command == "RADIOCTRLPORT") {
        if (!hasParams) {
            get(r.ctrlPort);
        } else {
            r.ctrlPort = params;
            std::string portFault;
            // With no radio upstream throws; the port keeps the value.
            if (!r.present || env_.initRadioPorts(portFault))
                now(r.ctrlPort);
            else
                fault = "Syntax or Port Error:" + cmd;
        }
    } else if (command == "RADIOFILTERBW") {
        if (!hasParams) {
            get(std::to_string(r.filter));
        } else if (numeric(params)) {
            if (params == "0" || params == "200" || params == "500" || params == "1000" || params == "2000") {
                r.filter = std::stoi(params);
                now(std::to_string(r.filter));
            } else {
                fault = "Value Err:" + cmd;
            }
        } else {
            syntax();
        }
    } else if (command == "RADIOFREQ") {
        const auto n = numeric(params);
        if (!hasParams) {
            get(std::to_string(r.frequency));
        } else if (n) {
            r.frequency = cint(*n);
            now(params);
        } else {
            syntax();
        }
    } else if (command == "RADIOICOMADD") {
        const auto hex = [](char c) { return std::string_view("0123456789ABCDEF").find(c) != std::string_view::npos; };
        if (!hasParams) {
            get(r.icomAdd);
        } else if (params.size() == 2 && hex(params[0]) && hex(params[1])) {
            r.icomAdd = params;
            now(r.icomAdd);
        } else {
            syntax();
        }
    } else if (command == "RADIOISC") {
        boolSetting(r.internalSoundCard);
    } else if (command == "RADIOMENU") {
        boolSetting(r.menu);
    } else if (command == "RADIOMODE") {
        if (!hasParams) {
            get(r.mode);
        } else if (params == "USB" || params == "USBD" || params == "FM") {
            r.mode = params;
            now(r.mode);
        } else {
            syntax();
        }
    } else if (command == "RADIOMODEL") {
        if (!hasParams) {
            get(r.model);
        } else {
            // Upstream reads the list from objRadio, which throws when there
            // is no radio; the port checks the list regardless.
            const auto models = split(supportedRadios(), ',');
            if (std::ranges::any_of(models, [&](const std::string& m) { return upper(m) == params; })) {
                r.model = params;
                now(r.model);
            } else {
                fault = "Model not supported :" + cmd;
            }
        }
    } else if (command == "RADIOMODELS") {
        if (!hasParams && r.present) get(std::string(supportedRadios()));
        else syntax();
    } else if (command == "RADIOPTT") {
        // Each form re-initialises the radio's ports (result unused; with no
        // radio upstream throws and the port only keeps the value).  A
        // device path ("/DEV/TTYUSB0") is the port's addition for macOS and
        // Linux, where there are no COM ports.
        const auto setPttPort = [&](std::string port) {
            r.pttPort = std::move(port);
            if (r.present) {
                std::string ignored;
                env_.initRadioPorts(ignored);
            }
            now(r.pttPort);
        };
        if (!hasParams) {
            get(r.pttPort);
        } else if (params == "CATPTT") {
            setPttPort("CAT PTT");
        } else if (params == "VOX/SIGNALINK") {
            setPttPort(params);
        } else if (params.starts_with("COM") || params.starts_with("/")) {
            setPttPort(params);
        } else {
            syntax();
        }
    } else if (command == "RESTOREBUFFER") {
        modem_.outbound().restorePurged();
        reply(command);
    } else if (command == "SENDID") {
        if (state == ProtocolState::disc) {
            reply(command);
            modem_.sendId(p.cwid);
        } else {
            fault = "Not From State " + stateText;
        }
    } else if (command == "SETUPMENU") {
        boolSetting(settings_.setupMenu);
    } else if (command == "SLOWCPU") {
        boolSetting(p.slowCpu);
    } else if (command == "SQUELCH") {
        const auto n = numeric(params);
        if (params.empty()) {
            get(std::to_string(p.squelch));
        } else if (n && cint(*n) >= 1 && cint(*n) <= 10) {
            p.squelch = cint(*n);
            now(std::to_string(p.squelch));
        } else {
            syntax();
        }
    } else if (command == "STATE") {
        if (!hasParams) get(stateText);
        else syntax();
    } else if (command == "TUNERANGE") {
        if (!hasParams) {
            get(std::to_string(p.tuningRange));
        } else if (params == "0" || params == "50" || params == "100" || params == "150" || params == "200") {
            p.tuningRange = std::stoi(params);
            now(std::to_string(p.tuningRange));
        } else {
            syntax();
        }
    } else if (command == "TWOTONETEST") {
        if (state == ProtocolState::disc) {
            reply(command);
            modem_.sendTwoToneTest();
        } else {
            fault = "Not from state " + stateText;
        }
    } else if (command == "VERSION") {
        reply("VERSION " + versionText());
    } else {
        fault = command + " not recoginized";  // sic
    }
    if (!fault.empty()) reply("FAULT " + fault);
}

}  // namespace ardop::host
