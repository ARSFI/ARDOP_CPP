#include "radio_setup.hpp"

#include "ardop/rig/serial_port.hpp"

namespace ardop::tnc {

namespace {

std::string orDefault(const std::string& value, std::string_view fallback) {
    return value.empty() ? std::string(fallback) : value;
}

}  // namespace

RadioSetup loadRadioSetup(const protocol::Settings& p, const host::HostSettings& h) {
    const auto& r = h.radio;
    RadioSetup s;
    s.radioControl = p.radioControl;
    s.pttPort = orDefault(r.pttPort, kVoxPtt);  // InitializePTTCtrlcmb: "" -> Items(0)
    s.pttDtr = r.pttDtr;
    s.pttRts = r.pttRts;
    s.ctrlPort = orDefault(r.ctrlPort, kNoControlPort);  // InitializeDisplay: "" -> Items(0)
    s.ctrlPortBaud = r.ctrlPortBaud > 0 ? r.ctrlPortBaud : 9600;
    s.ctrlPortDtr = r.ctrlPortDtr;
    s.ctrlPortRts = r.ctrlPortRts;
    return s;
}

std::optional<SetupMessage> checkRadioSetup(const RadioSetup& s) {
    if (!s.radioControl) return std::nullopt;
    // cmbPTTCtrl.Text.StartsWith("COM") And cmbPTTCtrl.Text = cmbControlPort.Text
    if (rig::isSerialPortName(s.pttPort) && s.pttPort == s.ctrlPort &&
        ((s.ctrlPortDtr && s.pttDtr) || (s.ctrlPortRts && s.pttRts)))
        return SetupMessage{" DTR or RTS cannot be shared for both radio control and PTT on the same COM port",
                            "DTR or RTS Illegal sharing"};
    return std::nullopt;
}

void writeRadioSetup(const RadioSetup& s, const host::HostSettings& h, IniFile& ini) {
    constexpr std::string_view sec = "Radio";
    if (!s.radioControl) {
        ini.writeBoolean(sec, "Enable Radio Control", false);
        return;
    }
    const auto& r = h.radio;
    ini.writeInteger(sec, "Control Baud", s.ctrlPortBaud);
    ini.writeBoolean(sec, "Control DTR", s.ctrlPortDtr);
    ini.writeInteger(sec, "Channel Filter Control", r.filter);
    ini.writeBoolean(sec, "Control RTS", s.ctrlPortRts);
    if (!s.ctrlPort.empty()) ini.writeString(sec, "Control Port", s.ctrlPort);
    ini.writeString(sec, "Mode", orDefault(r.mode, "USB"));
    ini.writeString(sec, "Icom Address", orDefault(r.icomAdd, "00"));
    ini.writeString(sec, "Model", orDefault(r.model, "none"));
    ini.writeBoolean(sec, "Tuner", ini.getBoolean(sec, "Tuner", false));  // RCB.InternalTuner: kept
    ini.writeBoolean(sec, "Use Internal SC", r.internalSoundCard);
    ini.writeBoolean(sec, "KeyPTT DTR", s.pttDtr);
    ini.writeBoolean(sec, "KeyPTT RTS", s.pttRts);
    ini.writeString(sec, "PTT Control Port", s.pttPort);
    ini.writeString(sec, "CMedia Path", ini.getString(sec, "CMedia Path", ""));  // kept
    ini.writeInteger(sec, "Ant", r.ant);  // sic: GetRadioSettings reads "Antenna Select"
    ini.writeBoolean(sec, "Enable Radio Control", true);
}

void applyRadioSetup(const RadioSetup& s, protocol::Settings& p, host::HostSettings& h) {
    p.radioControl = s.radioControl;
    if (!s.radioControl) return;  // the Else branch: RCB.RadioControl only
    auto& r = h.radio;
    r.ctrlPortDtr = s.ctrlPortDtr;
    r.ctrlPortRts = s.ctrlPortRts;
    r.pttDtr = s.pttDtr;
    r.pttRts = s.pttRts;
    r.ctrlPortBaud = s.ctrlPortBaud;
    r.ctrlPort = s.ctrlPort;
    r.pttPort = s.pttPort;
    // RefreshPropertyValues also sets the CAT fields from their controls,
    // which show RCB: unchanged, except that an empty value becomes what the
    // form shows for it.
    r.mode = orDefault(r.mode, "USB");
    r.icomAdd = orDefault(r.icomAdd, "00");
    r.model = orDefault(r.model, "none");
}

}  // namespace ardop::tnc
