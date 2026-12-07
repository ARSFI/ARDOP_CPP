// ARDOP_Win's INIFile and setup form (TNCSetup.vb) without the form: the
// file's reading and writing rules, the form's ranges, checks and records.

#include <doctest/doctest.h>

#include <string>

#include "ardop/core/version.hpp"
#include "ini_file.hpp"
#include "setup.hpp"

using namespace ardop;

TEST_CASE("setup: INIFile reads records as Load does and treats empty values as missing") {
    const tnc::IniFile ini("stray=before any section\r\n"
                           "\r\n"
                           "[ARDOP_Win TNC]\r\n"
                           "  Callsign = W1AW \r\n"
                           "LoginPassword=ab=cd\r\n"
                           "CaptureDevice=\r\n"
                           "LeaderLength=160.5\r\n"
                           "TrailerLength=161.5\r\n"
                           "Squelch=x\r\n"
                           "DebugLog=false\r\n"
                           "SlowCPU=1\r\n"
                           "FECId=maybe\r\n"
                           "Callsign=K1ABC\r\n"
                           "[Radio]\n"
                           "Model=IC-7300\n");
    CHECK(ini.getString("ARDOP_Win TNC", "Callsign", "") == "W1AW");  // trimmed; the first of a repeated key
    CHECK_FALSE(ini.record("ARDOP_Win TNC", "LoginPassword"));        // two '=': not a record
    CHECK_FALSE(ini.record("", "stray"));
    CHECK(ini.getString("ARDOP_Win TNC", "CaptureDevice", "default") == "default");  // empty: the default
    CHECK(ini.getInteger("ARDOP_Win TNC", "LeaderLength", 0) == 160);  // CInt: ties to even
    CHECK(ini.getInteger("ARDOP_Win TNC", "TrailerLength", 0) == 162);
    CHECK(ini.getInteger("ARDOP_Win TNC", "Squelch", 5) == 5);
    CHECK_FALSE(ini.getBoolean("ARDOP_Win TNC", "DebugLog", true));
    CHECK(ini.getBoolean("ARDOP_Win TNC", "SlowCPU", false));  // CBool("1")
    CHECK(ini.getBoolean("ARDOP_Win TNC", "FECId", true));     // not a Boolean: the default
    CHECK(ini.getString("Radio", "Model", "none") == "IC-7300");
    CHECK(ini.getString("Missing", "Model", "none") == "none");
}

TEST_CASE("setup: INIFile writes in place, appends new records and sections, and flushes as Flush does") {
    tnc::IniFile ini("[ARDOP_Win TNC]\nCallsign=W1AW\nDriveLevel=90\n[Radio]\nModel=IC-7300\n");
    ini.writeString("ARDOP_Win TNC", "Callsign", "K1ABC");
    ini.writeInteger("ARDOP_Win TNC", "Squelch", 7);
    ini.writeBoolean("Radio", "Enable Radio Control", true);
    ini.writeBoolean("Extra", "Flag", false);
    CHECK(ini.text() ==
          "\r\n[ARDOP_Win TNC]\r\nCallsign=K1ABC\r\nDriveLevel=90\r\nSquelch=7\r\n"
          "\r\n[Radio]\r\nModel=IC-7300\r\nEnable Radio Control=True\r\n"
          "\r\n[Extra]\r\nFlag=False\r\n");
    CHECK(tnc::IniFile(ini.text()).text() == ini.text());  // reads back the same
}

TEST_CASE("setup: the form shows the live settings, pulled into each control's range") {
    protocol::Settings p;
    p.callsign = "W1AW";
    p.leaderLength = 100;  // below nudLeaderLength's 120
    p.arqTimeout = 900;    // above nudARQTimeout's 600
    p.protocolMode = protocol::ProtocolMode::arq;
    host::HostSettings h;
    h.captureDevice = "USB Audio CODEC";
    h.driveLevel = 75;
    const host::TcpHostServer::Options tcp{"127.0.0.1", 8515};
    const tnc::IniFile ini("[ARDOP_Win TNC]\nDisplay Waterfall=False\nDisplay Spectrum=True\nStartMinimized=True\n");
    const auto s = tnc::loadSetup(p, h, tcp, ini);
    CHECK(s.callsign == "W1AW");
    CHECK(s.leaderLength == 120);
    CHECK(s.arqTimeout == 600);
    CHECK(s.protocolMode == "ARQ");
    CHECK(s.captureDevice == "USB Audio CODEC");
    CHECK(s.driveLevel == 75);
    CHECK_FALSE(s.displayWaterfall);
    CHECK(s.displaySpectrum);
    CHECK(s.startMinimized);
    CHECK(s.accumulateStats);  // InitializeFromIni's default
    CHECK(s.tcpPort == "8515");
}

TEST_CASE("setup: OK's checks: the port, the login password, then the call sign (a warning)") {
    tnc::Setup s;
    s.callsign = "W1AW";
    s.tcpPort = " 8520 ";
    auto c = tnc::checkSetup(s);
    CHECK_FALSE(c.error);
    CHECK_FALSE(c.warning);
    CHECK(c.tcpPort == 8520);

    s.tcpPort = "85x";
    c = tnc::checkSetup(s);
    REQUIRE(c.error);
    CHECK(c.error->title == "Invalid TCP Control Port number!");
    s.tcpPort = "65535";  // its data port would be 65536
    CHECK(tnc::checkSetup(s).error);

    s.tcpPort = "8515";
    s.secureLogin = true;
    s.password = " short7  ";
    c = tnc::checkSetup(s);
    REQUIRE(c.error);
    CHECK(c.error->title == "Improper TCP Login password!");
    s.password = "longenough";
    CHECK_FALSE(tnc::checkSetup(s).error);

    s.callsign = "w1";  // bad syntax: shown, then saved anyway
    c = tnc::checkSetup(s);
    CHECK_FALSE(c.error);
    REQUIRE(c.warning);
    CHECK(c.warning->title == "Invalid Call sign syntax!");
}

TEST_CASE("setup: OK writes upstream's records in its order") {
    tnc::Setup s;
    s.callsign = " k1abc ";
    s.captureDevice = "USB Audio CODEC ";
    s.arqBandwidth = "2000max";
    s.protocolMode = "ARQ";
    s.password = " secret ";
    tnc::IniFile ini("[ARDOP_Win TNC]\nTop=120\n");
    tnc::writeSetup(s, 8520, ini);
    const std::string v(kVersion);
    CHECK(ini.text() ==
          "\r\n[ARDOP_Win TNC]\r\nTop=120\r\nTCPIP Port=8520\r\nTCPIP Address=127.0.0.1\r\n"
          "HostTCPIP=True\r\nHostSerial=False\r\nHostBlueTooth=False\r\nCallsign=K1ABC\r\n"
          "StartMinimized=False\r\nDebugLog=True\r\nCommandTrace=False\r\nCaptureDevice=USB Audio CODEC\r\n"
          "PlaybackDevice=\r\nLeaderLength=160\r\nTrailerLength=0\r\nARQBandwidth=2000max\r\nDriveLevel=90\r\n"
          "EnableCWID=True\r\nSquelch=5\r\nBusyDet=5\r\nAccum Stats=True\r\nDisplay Waterfall=True\r\n"
          "Display Spectrum=False\r\nSecureHostLogin=False\r\nLoginPassword=secret\r\nTuningRange=100\r\n"
          "FECRepeats=2\r\nFECMode=4PSK.500.100\r\nFECId=True\r\nVersion=" +
              v +
              "\r\nARQConReqRepeats=5\r\nProtoco Mode=ARQ\r\nARQTimeout=120\r\nSlowCPU=False\r\n"
              "EnablePingACK=True\r\n"
              "\r\n[Radio]\r\nEnable Radio Control=False\r\n");

    tnc::writeGraphics(false, true, ini);
    CHECK_FALSE(ini.getBoolean("ARDOP_Win TNC", "Display Waterfall", true));
    CHECK(ini.getBoolean("ARDOP_Win TNC", "Display Spectrum", false));
}

TEST_CASE("setup: what OK changes, and when it restarts the sound card") {
    tnc::Setup s;
    s.callsign = " w1aw ";
    s.arqBandwidth = " 1000forced";
    s.protocolMode = "FEC";
    s.squelch = 8;
    s.captureDevice = " Mic (USB) ";
    s.debugLog = false;
    s.radioControl = true;
    s.tcpAddress = " 0.0.0.0 ";
    protocol::Settings p;
    p.protocolMode = protocol::ProtocolMode::arq;
    host::HostSettings h;
    host::TcpHostServer::Options tcp{"127.0.0.1", 8515};
    tnc::applySetup(s, 8530, p, h, tcp);
    CHECK(p.callsign == "W1AW");
    CHECK(p.arqBandwidth == "1000FORCED");
    CHECK(p.protocolMode == protocol::ProtocolMode::fec);
    CHECK(p.squelch == 8);
    CHECK(p.radioControl);
    CHECK(h.captureDevice == "Mic (USB)");
    CHECK_FALSE(h.debugLog);
    CHECK(tcp.port == 8530);
    CHECK(tcp.address == "0.0.0.0");

    tnc::Setup before;
    before.captureDevice = "Mic (USB)";
    auto after = before;
    after.captureDevice = "Mic (USB) ";  // trimmed on OK: the same device
    CHECK_FALSE(tnc::devicesChanged(before, after));
    after.playbackDevice = "Speakers";
    CHECK(tnc::devicesChanged(before, after));
}
