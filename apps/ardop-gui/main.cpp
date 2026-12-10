// ardop-gui: the TNC with ARDOP_Win's window.  Same command line, INI file
// format and host interface as ardop-tnc; the engine runs on a worker
// thread and the window shows its monitor feed.
//
// ARDOP_Win keeps "ARDOP_Win TNC.ini" and a Logs folder beside the program;
// here they are in the user's application data folder (an app bundle or
// Program Files is not writable), or in --data-dir's folder (the
// ARDOP_Win.exe launcher passes the Winlink Express install's, so two
// installs on one PC each keep their own): --ini and --log still choose
// others.

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <memory>
#include <print>
#include <string>
#include <string_view>
#include <vector>

#include "ardop/audio/device_port.hpp"
#include "ardop/audio/paced_port.hpp"
#include "accessibility_dump.hpp"
#include "ardop/core/version.hpp"
#include "engine_thread.hpp"
#include "main_window.hpp"
#include "options.hpp"
#include "setup.hpp"

namespace {

/// Where ARDOP_Win's files go for this user: Application Support on macOS,
/// the config folder elsewhere (%LOCALAPPDATA%, ~/.config).
QString dataDir() {
#ifdef __APPLE__
    const auto where = QStandardPaths::AppDataLocation;
#else
    const auto where = QStandardPaths::AppConfigLocation;
#endif
    const QString dir = QStandardPaths::writableLocation(where);
    QDir().mkpath(dir);
    return dir;
}

std::string utcDate() {
    const auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char text[16];
    std::strftime(text, sizeof text, "%Y%m%d", &tm);
    return text;
}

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
    // QApplication has just put the C library in the user's locale; the
    // modem's numbers must stay as the host interface defines them.
    ardop::tnc::useClassicNumericLocale();
    QApplication::setApplicationName(QStringLiteral("ARDOP TNC"));
#if defined(Q_OS_LINUX)
    // The window's icon (macOS takes the bundle's and Windows the program's).
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/ardop-tnc.png")));
    // The name desktops match against ardop-tnc.desktop for the dock's icon
    // (Wayland's app_id; _GTK_APPLICATION_ID and _KDE_NET_WM_DESKTOP_FILE on
    // X11).  Qt's default is the program's name, ardop-gui.
    QApplication::setDesktopFileName(QStringLiteral("ardop-tnc"));
#endif

    std::vector<std::string_view> args(argv + 1, argv + argc);
    std::string error;
    const QString appData = dataDir();
    const std::string defaultIni =
        QDir(appData).filePath(QString::fromUtf8(ardop::tnc::kIniFileName.data(),
                                                 static_cast<qsizetype>(ardop::tnc::kIniFileName.size())))
            .toStdString();
    auto cl = ardop::tnc::parseCommandLine(args, error, defaultIni);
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

    const QString base = cl->dataDir.empty() ? appData : QString::fromStdString(cl->dataDir);

    // The window's settings: the same file the engine's settings came from.
    ardop::gui::GuiConfig config;
    config.iniPath = cl->iniPath;
    config.ini.load(config.iniPath);
    config.logDir = QDir(base).filePath(QStringLiteral("Logs"));
    // Not upstream: a TNC the user started stays up when its host
    // disconnects (Setup's "Keep running ..."), so closing a MacWinlink or
    // Pat session doesn't close it.  A host that launched it with "TCPIP
    // <port> <address>" (Winlink Express) still closes it, as ARDOP_Win.
    config.hostLaunched = cl->hostLaunched;
    config.keepListeningArgument = !cl->engine.exitWhenHostLeaves;
    if (!config.keepListeningArgument)
        cl->engine.exitWhenHostLeaves =
            ardop::tnc::exitWhenHostLeaves(cl->hostLaunched, ardop::tnc::keepRunningWhenHostLeaves(config.ini));

    // The log: --log, or one file a day (UTC) in Logs, as ARDOP_Win's.
    std::ofstream logFile;
    std::string logDate;
    const std::string fixedLog = cl->logPath;
    if (!fixedLog.empty()) config.logDir = QFileInfo(QString::fromStdString(fixedLog)).absolutePath();
    const std::string logDir = config.logDir.toStdString();
    const auto fileLog = [&logFile, &logDate, fixedLog, logDir](std::string_view text) {
        if (fixedLog.empty() && utcDate() != logDate) {
            logDate = utcDate();
            logFile.close();
            QDir().mkpath(QString::fromStdString(logDir));
            logFile.open(logDir + "/ARDOP_TNC_" + logDate + ".log", std::ios::app);
        } else if (!fixedLog.empty() && !logFile.is_open()) {
            logFile.open(fixedLog, std::ios::app);
        }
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
    // LogStats' ARDOP_WinTNC_ARQSession_<date>.log and, with DebugLog on,
    // the debug log ARDOP_WinTNC_Debug_<date>.log beside the daily logs.
    cl->engine.sessionLogDir = logDir;
    cl->engine.debugLogDir = logDir;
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
                                  QStringLiteral("TCPIP %1:%2").arg(QString::fromStdString(tcp.address)).arg(tcp.port),
                                  config, soundCard);
    queue.setNotify([&window] { window.requestDrain(); });
    queue.pushLog(std::string(ardop::versionDescription()));
    queue.pushLog("Settings: " + config.iniPath);
    if (!engine.start(error)) {
        QMessageBox::critical(nullptr, QStringLiteral("ARDOP TNC"),
                              QStringLiteral("Cannot open the host interface: %1").arg(QString::fromStdString(error)));
        return 1;
    }
    window.restorePosition();
    // StartMinimized: ARDOP_Win 1.0.2.9 reads it but never applies it.
    if (config.ini.getBoolean(ardop::tnc::kIniSection, "StartMinimized", false))
        window.showMinimized();
    else
        window.show();
    // For documentation and checks: ARDOP_GUI_SNAPSHOT=<file.png>[:<seconds>]
    // saves the window after that long (default 5 s) and closes it; with
    // ARDOP_GUI_SNAPSHOT_SETUP set, the setup form opens after 1 s and is
    // saved too, as <file>-setup.png, then abandoned (ARDOP_GUI_SNAPSHOT_SETUP=
    // radio: the Optional Radio Setup form, as <file>-radio.png).
    if (qEnvironmentVariableIsSet("ARDOP_GUI_SNAPSHOT")) {
        QString path = qEnvironmentVariable("ARDOP_GUI_SNAPSHOT");
        int seconds = 5;
        if (const auto colon = path.lastIndexOf(':'); colon > 0 && path.mid(colon + 1).toInt() > 0) {
            seconds = path.mid(colon + 1).toInt();
            path.truncate(colon);
        }
        const bool radioForm = qEnvironmentVariable("ARDOP_GUI_SNAPSHOT_SETUP") == QStringLiteral("radio");
        if (qEnvironmentVariableIsSet("ARDOP_GUI_SNAPSHOT_SETUP"))
            QTimer::singleShot(1000, &window, [&window, radioForm] {
                if (radioForm)
                    window.openRadioSetup();
                else
                    window.openSetup();
            });
        // ARDOP_GUI_A11Y_DUMP=<file.txt> writes the accessibility tree too.
        const QString treePath = qEnvironmentVariable("ARDOP_GUI_A11Y_DUMP");
        QTimer::singleShot(seconds * 1000, &window, [&window, path, treePath, radioForm] {
            QString tree;
            if (auto* dialog = QApplication::activeModalWidget()) {
                QString setupPath = path;
                setupPath.insert(setupPath.lastIndexOf('.'), radioForm ? QStringLiteral("-radio") : QStringLiteral("-setup"));
                dialog->grab().save(setupPath);
                tree += ardop::gui::accessibilityTree(dialog) + '\n';
                dialog->close();
            }
            window.drain();
            window.grab().save(path);
            if (!treePath.isEmpty()) {
                QFile file(treePath);
                if (file.open(QIODevice::WriteOnly | QIODevice::Text))
                    file.write((ardop::gui::accessibilityTree(&window) + '\n' + tree).toUtf8());
            }
            window.close();
        });
    }
    const int rc = QApplication::exec();
    queue.setNotify({});
    engine.stop();
    return rc;
}
