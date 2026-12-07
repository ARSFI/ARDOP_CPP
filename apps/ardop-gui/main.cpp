// ardop-gui: the TNC with ARDOP_Win's window.  Same command line, INI file
// and host interface as ardop-tnc; the engine runs on a worker thread and
// the window shows its monitor feed.

#include <QApplication>
#include <QMessageBox>
#include <QTimer>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <memory>
#include <print>
#include <string>
#include <string_view>
#include <vector>

#include "ardop/audio/device_port.hpp"
#include "ardop/audio/paced_port.hpp"
#include "ardop/core/version.hpp"
#include "engine_thread.hpp"
#include "main_window.hpp"
#include "options.hpp"

namespace {

std::string timestamp() {
    const auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%H:%M:%S", &tm);
    return text;
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);  // takes Qt's own arguments out of argv
    QApplication::setApplicationName(QStringLiteral("ARDOP TNC"));

    std::vector<std::string_view> args(argv + 1, argv + argc);
    std::string error;
    auto cl = ardop::tnc::parseCommandLine(args, error);
    if (!cl) {
        std::println(stderr, "ardop-gui: {}\n\n{}", error, ardop::tnc::usage());
        QMessageBox::critical(nullptr, QStringLiteral("ARDOP TNC"), QString::fromStdString(error));
        return 2;
    }
    if (cl->showHelp) {
        std::print("{}", ardop::tnc::usage());
        return 0;
    }
    if (cl->showVersion) {
        std::println("{}", ardop::versionDescription());
        return 0;
    }

    std::ofstream logFile;
    if (!cl->logPath.empty()) logFile.open(cl->logPath, std::ios::app);
    const auto fileLog = [&logFile](std::string_view text) {
        if (!logFile.is_open()) return;
        logFile << timestamp() << ' ' << text << '\n';
        logFile.flush();
    };

    ardop::tnc::EventQueue queue;
    std::unique_ptr<ardop::audio::AudioPort> port;
    ardop::audio::DevicePort* soundCard = nullptr;
    if (cl->nullAudio) {
        port = std::make_unique<ardop::audio::PacedAudioPort>();
    } else {
        auto card = std::make_unique<ardop::audio::DevicePort>(ardop::audio::DevicePort::Options{.backend = cl->audioBackend});
        soundCard = card.get();
        port = std::move(card);
    }
    const auto tcp = cl->engine.tcp;
    ardop::tnc::EngineThread engine(cl->engine, std::move(port), queue, fileLog);
    engine.post([soundCard, &queue, fileLog](ardop::tnc::Engine& e) {
        e.setCodecStartedHook([soundCard, &queue, fileLog] {
            std::string line = "Codec started: null audio";
            if (soundCard)
                line = "Codec started (" + soundCard->backendName() + "): capture \"" + soundCard->openCaptureName() +
                       "\" at " + std::to_string(soundCard->captureRate()) + " Hz, playback \"" +
                       soundCard->openPlaybackName() + "\" at " + std::to_string(soundCard->playbackRate()) + " Hz";
            fileLog(line);
            queue.pushLog(timestamp() + " " + line);
        });
    });

    ardop::gui::MainWindow window(engine, queue,
                                  QStringLiteral("TCPIP %1:%2").arg(QString::fromStdString(tcp.address)).arg(tcp.port));
    queue.setNotify([&window] { window.requestDrain(); });
    queue.pushLog(std::string(ardop::versionDescription()));
    if (!engine.start(error)) {
        QMessageBox::critical(nullptr, QStringLiteral("ARDOP TNC"),
                              QStringLiteral("Cannot open the host interface: %1").arg(QString::fromStdString(error)));
        return 1;
    }
    window.show();
    // For documentation and checks: ARDOP_GUI_SNAPSHOT=<file.png>[:<seconds>]
    // saves the window after that long (default 5 s) and closes it.
    if (const char* snapshot = std::getenv("ARDOP_GUI_SNAPSHOT")) {
        QString path = QString::fromLocal8Bit(snapshot);
        int seconds = 5;
        if (const auto colon = path.lastIndexOf(':'); colon > 0 && path.mid(colon + 1).toInt() > 0) {
            seconds = path.mid(colon + 1).toInt();
            path.truncate(colon);
        }
        QTimer::singleShot(seconds * 1000, &window, [&window, path] {
            window.drain();
            window.grab().save(path);
            window.close();
        });
    }
    const int rc = QApplication::exec();
    queue.setNotify({});
    engine.stop();
    return rc;
}
