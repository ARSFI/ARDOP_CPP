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
#include "engine_thread.hpp"

class QAction;

namespace ardop::gui {

class MainWindow final : public QMainWindow {
public:
    MainWindow(tnc::EngineThread& engine, tnc::EventQueue& queue, QString hostText,
               display::GraphMode mode = display::GraphMode::waterfall);

    /// Drain the queue into the display (tmrPoll); thread-safe to request
    /// from the worker with requestDrain().
    void drain();
    void requestDrain();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void buildMenus();
    void setGraphMode(display::GraphMode mode);
    void refresh();
    void sendId();
    void sendTwoTone();
    void abort();
    void waterfallClicked(int column);

    tnc::EngineThread& engine_;
    tnc::EventQueue& queue_;
    display::StatusDisplay display_;
    QTimer poll_;

    QLabel* state_ = nullptr;
    QLabel* host_ = nullptr;
    QLabel* offset_ = nullptr;
    QLabel* received_ = nullptr;
    QLabel* transmitted_ = nullptr;
    QLabel* quality_ = nullptr;
    QProgressBar* level_ = nullptr;
    CanvasWidget* graph_ = nullptr;
    CanvasWidget* constellation_ = nullptr;
    QLabel* activity_ = nullptr;
    QPlainTextEdit* log_ = nullptr;
    QAction* sendMenu_ = nullptr;
    QAction* waterfallAction_ = nullptr;
    QAction* spectrumAction_ = nullptr;
    QAction* disableAction_ = nullptr;
};

}  // namespace ardop::gui
