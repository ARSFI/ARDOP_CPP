// ARDOP_Win 1.0.2.9's "Optional Radio Setup" form (Radio.vb) without the
// form, for the part the port carries: radio control on or off, the PTT
// port and its RTS/DTR keying, and the control port's baud rate and lines
// (opened as upstream opens it, so a port shared with PTT behaves as
// upstream's).  CAT is not ported (the hosts do CAT), so the radio model,
// mode, Icom address, filter, antenna, tuner and internal sound card are
// not on the form: their [Radio] records are kept as read and written back.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "engine.hpp"
#include "ini_file.hpp"
#include "setup.hpp"

namespace ardop::tnc {

/// cmbPTTCtrl's first item (no CAT PTT, no C-Media: neither is ported) and
/// cmbControlPort's.
inline constexpr std::string_view kVoxPtt = "VOX/SignaLink";
inline constexpr std::string_view kNoControlPort = "None";
/// cmbControlBaud's items.
inline constexpr std::array<std::string_view, 8> kControlBauds{"1200",  "2400",  "4800",  "9600",
                                                               "19200", "38400", "57600", "115200"};

struct RadioSetup {
    bool radioControl = false;                    // chkRadioCtrl
    std::string pttPort = std::string(kVoxPtt);   // cmbPTTCtrl
    bool pttDtr = false;                          // chkKeyDTR
    bool pttRts = false;                          // chkKeyRTS
    std::string ctrlPort = std::string(kNoControlPort);  // cmbControlPort
    int ctrlPortBaud = 9600;                      // cmbControlBaud
    bool ctrlPortDtr = true;                      // chkControlDTR
    bool ctrlPortRts = true;                      // chkControlRTS
};

/// ShowPropertyValues: the form from RCB, the live settings (a host's
/// RADIOPTT or RADIOCTRLPORT shows).  An empty port shows as upstream's
/// first item; a baud rate of 0 as 9600.
[[nodiscard]] RadioSetup loadRadioSetup(const protocol::Settings& settings, const host::HostSettings& hostSettings);

/// btnUpdate_Click's check (with radio control on): RTS or DTR used both to
/// key PTT and as a control line on one serial port.
[[nodiscard]] std::optional<SetupMessage> checkRadioSetup(const RadioSetup& setup);

/// btnUpdate_Click's records.  With radio control on, WriteRadioSettings'
/// records in its order (the CAT records as `hostSettings` and `ini` hold
/// them); with it off, only "Enable Radio Control".
void writeRadioSetup(const RadioSetup& setup, const host::HostSettings& hostSettings, IniFile& ini);

/// RefreshPropertyValues (radio control on) or RCB.RadioControl alone (off).
void applyRadioSetup(const RadioSetup& setup, protocol::Settings& settings, host::HostSettings& hostSettings);

}  // namespace ardop::tnc
