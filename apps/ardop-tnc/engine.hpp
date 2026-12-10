// The headless TNC: the Modem, the host interface on TCP and an audio
// port, run on one thread (ARDOP_Win's Main without its window).
//
// service() is one turn of the loop: the host sockets (waiting at most the
// given time), the captured audio into the Modem, its playback out, and
// MainPoll every 40 ms (Modem::poll).  Time comes from the clock given, so
// tests can run two engines on a virtual clock.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ardop/audio/audio_port.hpp"
#include "ardop/audio/wav.hpp"
#include "ardop/host/command_processor.hpp"
#include "ardop/host/host_link.hpp"
#include "ardop/host/tcp_server.hpp"
#include "ardop/protocol/modem.hpp"
#include "ardop/rig/radio_ptt.hpp"
#include "debug_log.hpp"

namespace ardop::tnc {

struct Setup;  // setup.hpp
struct RadioSetup;  // radio_setup.hpp
class IniFile;

struct EngineOptions {
    host::TcpHostServer::Options tcp;
    protocol::Settings settings;
    host::HostSettings hostSettings;
    /// Upstream exits when the host closes its command connection.  Off:
    /// stay up for the next host (as ardopcf does), with any session ended
    /// and LISTEN off until a host connects again (review 2026-12-07 I4).
    bool exitWhenHostLeaves = true;
    /// tmrStartCODEC: start the sound card this long after launch unless
    /// the host has (2 s with no command line, 10 s when a host launched
    /// the TNC with "TCPIP port address").  Negative: wait for CODEC TRUE.
    std::chrono::milliseconds codecStartDelay{2000};
    /// MainPoll restarts the sound card after this long with no captured
    /// samples (outside OFFLINE).
    std::chrono::milliseconds noSamplesRestart{10000};
    /// Opens the serial ports for RTS/DTR PTT; empty: the system's.
    rig::SerialOpener serialOpener;
    /// Record to this directory (empty: off): what the modem hears, one
    /// rx-<time>.wav per codec start, and each frame it sends,
    /// tx-<time>-<n>-<frame>.wav (12 kHz mono, after the drive level).
    std::string wavDir;
    /// Write each ARQ session's statistics (LogStats, with "Accum Stats"
    /// on) to ARDOP_WinTNC_ARQSession_<yyyyMMdd>.log in this directory, as
    /// upstream does in its Logs folder (empty: off).
    std::string sessionLogDir;
    /// Write upstream's debug log (MCB.DebugLog, and the lines it gates on
    /// MCB.CommandTrace) to ARDOP_WinTNC_Debug_<yyyyMMdd>.log in this
    /// directory (empty: off).  The apps use sessionLogDir.
    std::string debugLogDir;
};

/// Puts the C library's number formatting and parsing back in the "C"
/// locale (LC_NUMERIC).  The modem and the host interface print and read
/// numbers with snprintf and strtod, which follow the process's locale: in
/// a comma-decimal one, "DISPLAY" would answer 7102,000 and the ARQ session
/// log could not be parsed.  A program that lets something set the user's
/// locale calls this afterwards: ardop-gui does, since QApplication calls
/// setlocale(LC_ALL, "") on macOS and Linux.  Qt's own text is not affected
/// (it uses QLocale).
void useClassicNumericLocale();

/// A line for the log: what, and the text.
using LogSink = std::function<void(std::string_view)>;

class Engine final : private host::TcpHostServer::Handler, private host::Environment {
public:
    using Clock = std::function<protocol::TimePoint()>;

    Engine(EngineOptions options, audio::AudioPort& audio, Clock clock = {}, LogSink logSink = {});

    /// EnableHostLink.  False with `error` set if the ports cannot be opened.
    bool start(std::string& error);
    /// One turn of the loop.
    void service(std::chrono::milliseconds wait);
    /// False once the TNC should exit (CLOSE, or the host left).
    [[nodiscard]] bool running() const noexcept { return running_; }
    /// Close the host link and the sound card (Main_FormClosing).
    void shutdown();

    [[nodiscard]] protocol::Modem& modem() noexcept { return modem_; }
    [[nodiscard]] host::TcpHostServer& server() noexcept { return server_; }
    [[nodiscard]] const host::HostSettings& hostSettings() const noexcept { return options_.hostSettings; }
    [[nodiscard]] bool codecRunning() const noexcept { return codecRunning_; }
    [[nodiscard]] const rig::RadioPtt& radio() const noexcept { return radio_; }
    /// SendCommandToHost from the GUI (the waterfall click's TUNE).
    void sendToHost(std::string_view line) { link_.command(line); }
    /// The setup form's values: the live settings, and what only the
    /// window keeps from `ini` (TNCSetup.BasicSetup_Load).
    [[nodiscard]] Setup setup(const IniFile& ini) const;
    /// The setup form's OK (OK_Button_Click, then Main's
    /// BasicSetupToolStripMenuItem_Click): the new settings, a sound card
    /// restart when the devices changed or nothing has been captured for
    /// 5 s, and the radio's ports when radio control has just been turned on.
    void applySetup(const Setup& before, const Setup& after, std::uint16_t tcpPort);
    /// The setup form closed without OK: Main still restarts the sound card
    /// when nothing has been captured for 5 s.
    void setupCancelled();
    /// The GUI's "Keep running when the host disconnects" changed (not
    /// upstream; `EngineOptions::exitWhenHostLeaves`).  Applies at the next
    /// host disconnect.
    void setExitWhenHostLeaves(bool exit) noexcept { options_.exitWhenHostLeaves = exit; }
    /// The radio form's values (Radio.ShowPropertyValues).
    [[nodiscard]] RadioSetup radioSetup() const;
    /// The radio form's "Save to ini File" (btnUpdate_Click, then Main's
    /// RadioMenu click): with radio control on, the new port settings, the
    /// radio closed and, as radio control is on, its ports opened again;
    /// with it off, RCB.RadioControl only (the open ports stay open, as
    /// upstream's objRadio does, but PTT goes back to the host).
    void applyRadioSetup(const RadioSetup& setup);
    /// Called each time the sound card has started (to log what opened).
    void setCodecStartedHook(std::function<void()> hook) { onCodecStarted_ = std::move(hook); }

private:
    // The Modem's transmitter: frames go to the audio port as it takes
    // them, scaled by the drive level.
    class Playback final : public protocol::Transmitter {
    public:
        explicit Playback(Engine& engine) : engine_(engine) {}
        bool play(std::span<const std::int16_t> samples) override;
        void stop() override;
        /// Main.KeyPTT with RCB.RadioControl: objRadio.PTT.
        void keyRadio(bool keyed) override;
        /// Feed the port; true once a frame has finished playing.
        bool pump();
        /// A frame still playing past its length plus kOverrun: the device
        /// has stopped taking samples without saying so.
        [[nodiscard]] bool overdue(protocol::TimePoint now) const noexcept { return active_ && now > deadline_; }
        /// The margin over a frame's length before it counts as stalled.
        static constexpr std::chrono::milliseconds kOverrun{2000};

    private:
        Engine& engine_;
        std::vector<std::int16_t> frame_;
        std::size_t written_ = 0;
        bool active_ = false;
        protocol::TimePoint deadline_{};
    };

    // TcpHostServer::Handler
    void commandLine(std::string_view line) override;
    void dataBlock(std::span<const std::uint8_t> block) override;
    void hostConnected() override;
    void hostLost() override;
    // host::Environment
    [[nodiscard]] std::string captureDevices() const override { return audio_.captureDevices(); }
    [[nodiscard]] std::string playbackDevices() const override { return audio_.playbackDevices(); }
    [[nodiscard]] bool codecStarted() const override { return codecRunning_; }
    bool startCodec(std::string& fault) override;
    bool stopCodec(std::string& fault) override;
    void close() override { running_ = false; }
    bool initRadioPorts(std::string& fault) override;
    void closeRadio() override { radio_.close(); }

    void log(std::string_view text) const {
        if (log_) log_(text);
    }

    EngineOptions options_;
    audio::AudioPort& audio_;
    Clock clock_;
    LogSink log_;
    DebugLog debugLog_;
    /// Logs.WriteDebug for the engine's own lines (Main.vb's), gated on
    /// DebugLog as upstream's are.
    void debug(std::string_view text) {
        if (options_.hostSettings.debugLog) debugLog_.write(text, std::chrono::system_clock::now());
    }
    std::function<void()> onCodecStarted_;
    rig::RadioPtt radio_;  // objRadio's PTT
    host::TcpHostServer server_;
    host::HostLink link_;
    Playback playback_;
    protocol::Modem modem_;
    host::CommandProcessor processor_;
    protocol::TimePoint nextPoll_{};
    std::optional<protocol::TimePoint> codecStartAt_;  // tmrStartCODEC
    protocol::TimePoint lastCapture_{};                // dttLastSoundCardSample
    bool running_ = true;
    /// LISTEN as it was when the host left (exitWhenHostLeaves off): put
    /// back when the next host connects.
    std::optional<bool> listenForNextHost_;
    bool codecRunning_ = false;
    std::vector<std::int16_t> captureBuffer_;
    audio::WavWriter rxWav_;
    int txWavCount_ = 0;
    void restartAfterSetup(bool devicesChanged);
    [[nodiscard]] std::string wavPath(std::string_view kind, std::string_view label = {});
};

}  // namespace ardop::tnc
