// The main window (ARDOP_Win 1.0.2.9 Main.vb's form): state, host, offset,
// frame and quality labels, the receive level, the waterfall/spectrum and
// constellation, and the File / Graphics / Send / Help menus.  Everything
// shown comes from display::StatusDisplay, fed by the engine's monitor
// queue; every action goes to the engine thread with post().
#pragma once

#include <QLabel>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QTimer>

#include "ardop/display/status.hpp"
#include "canvas_widget.hpp"
#include "graph_widget.hpp"
#include "engine_thread.hpp"
#include "ini_file.hpp"

class QAction;

namespace ardop::audio {
class DevicePort;
}

namespace ardop::gui {

/// The window's settings: the INI file it shares with the engine's start
/// (Main.objIniFile) and the log folder the Logs menu opens.
struct GuiConfig {
    tnc::IniFile ini;
    std::string iniPath;
    QString logDir;
    /// A host started the TNC ("TCPIP <port> <address>"): it closes when the
    /// host leaves, whatever "Keep running" says.
    bool hostLaunched = false;
    /// --keep-listening: stays up whatever "Keep running" says.
    bool keepListeningArgument = false;
    /// INIFile.Flush; false (and a message) if the file cannot be written.
    bool save(QWidget* parent);
    /// Display Waterfall / Display Spectrum as a mode (waterfall first).
    [[nodiscard]] display::GraphMode graphMode() const;
};

class MainWindow final : public QMainWindow {
public:
    /// `soundCard` lists the devices for the setup form (null: no sound card).
    MainWindow(tnc::EngineThread& engine, tnc::EventQueue& queue, QString hostText, GuiConfig& config,
               audio::DevicePort* soundCard);

    /// Main_Load: the last position (Top, Left) if it is on a screen.
    void restorePosition();
    /// File > Virtual TNC Setup (BasicSetupToolStripMenuItem_Click).
    void openSetup();
    /// File > Optional Radio Setup (RadioMenu.Click).
    void openRadioSetup();

    /// Drain the queue into the display (tmrPoll); thread-safe to request
    /// from the worker with requestDrain().
    void drain();
    void requestDrain();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void buildMenus();
    void setGraphMode(display::GraphMode mode, bool save);
    /// The waterfall, spectrum or "Graphics Disabled", as the mode selects.
    void paintGraph();
    void openLogs();
    void sendCwId();
    void refresh();
    void sendId();
    void sendTwoTone();
    void abort();
    void waterfallClicked(int column);
    void nameGraph();
    /// Tell a screen reader (an announcement: it is spoken without moving
    /// the focus), as a status the user should hear.
    void announce(const QString& text);

    tnc::EngineThread& engine_;
    tnc::EventQueue& queue_;
    GuiConfig& config_;
    audio::DevicePort* soundCard_;
    display::StatusDisplay display_;
    QTimer poll_;

    QLabel* state_ = nullptr;
    QLabel* host_ = nullptr;
    QLabel* offset_ = nullptr;
    QLabel* received_ = nullptr;
    QLabel* transmitted_ = nullptr;
    QLabel* quality_ = nullptr;
    QProgressBar* level_ = nullptr;
    GraphWidget* graph_ = nullptr;
    CanvasWidget* constellation_ = nullptr;
    QLabel* activity_ = nullptr;
    QPlainTextEdit* log_ = nullptr;
    QAction* sendMenu_ = nullptr;
    QAction* radioAction_ = nullptr;  // RadioMenu
    QString announcedState_;
    QString announcedActivity_;
    QAction* waterfallAction_ = nullptr;
    QAction* spectrumAction_ = nullptr;
    QAction* disableAction_ = nullptr;
};

}  // namespace ardop::gui
