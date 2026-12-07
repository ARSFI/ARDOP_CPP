#include "main_window.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QVBoxLayout>
#include <string>

#include "ardop/core/version.hpp"

namespace ardop::gui {

namespace {

using protocol::ProtocolState;

QColor qcolor(display::Colour c) {
    const auto v = display::rgb(c);
    return {v.r, v.g, v.b};
}

/// A label's background as upstream colours it; SystemColors.Control is
/// the platform's own (so dark mode stays readable).
void paintLabel(QLabel* label, const display::Label& l) {
    label->setText(QString::fromStdString(l.text));
    QPalette p = QApplication::palette(label);
    if (l.background != display::Colour::control) {
        p.setColor(QPalette::Window, qcolor(l.background));
        p.setColor(QPalette::WindowText, Qt::black);  // the colours are all light
    }
    label->setPalette(p);
}

QLabel* framedLabel(QWidget* parent, const QString& accessibleName, int minWidth) {
    auto* l = new QLabel(parent);
    l->setAutoFillBackground(true);
    l->setFrameShape(QFrame::Panel);
    l->setFrameShadow(QFrame::Sunken);
    l->setMinimumWidth(minWidth);
    l->setAlignment(Qt::AlignCenter);
    l->setAccessibleName(accessibleName);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

QLabel* caption(QWidget* parent, const QString& text, QWidget* buddy) {
    auto* l = new QLabel(text, parent);
    l->setBuddy(buddy);
    return l;
}

}  // namespace

MainWindow::MainWindow(tnc::EngineThread& engine, tnc::EventQueue& queue, QString hostText, display::GraphMode mode)
    : engine_(engine), queue_(queue), display_(mode) {
    setWindowTitle(QStringLiteral("ARDOP TNC %1").arg(QString::fromUtf8(kVersion.data(), static_cast<qsizetype>(kVersion.size()))));

    auto* central = new QWidget(this);
    auto* grid = new QGridLayout;

    state_ = framedLabel(central, tr("Protocol state"), 110);
    host_ = framedLabel(central, tr("Host interface"), 110);
    host_->setText(hostText);
    offset_ = framedLabel(central, tr("Frequency offset and signal to noise"), 200);
    offset_->setText(tr("Offset:"));
    received_ = framedLabel(central, tr("Received frame"), 300);
    transmitted_ = framedLabel(central, tr("Transmitted frame"), 300);
    quality_ = framedLabel(central, tr("Received quality"), 160);
    quality_->setText(tr("Quality:"));
    level_ = new QProgressBar(central);
    level_->setRange(0, 181);  // sqrt of a 16-bit peak
    level_->setTextVisible(false);
    level_->setAccessibleName(tr("Receive level"));

    grid->addWidget(caption(central, tr("State:"), state_), 0, 0);
    grid->addWidget(state_, 0, 1);
    grid->addWidget(caption(central, tr("Host:"), host_), 0, 2);
    grid->addWidget(host_, 0, 3);
    grid->addWidget(offset_, 0, 4);
    grid->addWidget(caption(central, tr("Rcv Frame:"), received_), 1, 0);
    grid->addWidget(received_, 1, 1, 1, 4);
    grid->addWidget(caption(central, tr("Xmt Frame:"), transmitted_), 2, 0);
    grid->addWidget(transmitted_, 2, 1, 1, 4);
    grid->addWidget(caption(central, tr("Rcv Level:"), level_), 3, 0);
    grid->addWidget(level_, 3, 1, 1, 2);
    grid->addWidget(quality_, 3, 3, 1, 2);

    // The waterfall (one canvas pixel per FFT bin, 11.7 Hz) and its scale,
    // beside the constellation.
    graph_ = new CanvasWidget(display::kGraphWidth, display::kGraphHeight, 2, central);
    graph_->setAccessibleName(tr("Waterfall"));
    graph_->setToolTip(tr("Click to tune the signal to 1500 Hz (sends TUNE to the host)"));
    graph_->onColumnClicked([this](int column) { waterfallClicked(column); });
    constellation_ = new CanvasWidget(display::kConstellationSize, display::kConstellationSize, 2, central);
    constellation_->setAccessibleName(tr("Constellation"));
    auto* scale = new QHBoxLayout;
    scale->addWidget(new QLabel(QStringLiteral("-1200"), central));
    scale->addStretch();
    scale->addWidget(new QLabel(tr("CF: 1.5 KHz"), central));
    scale->addStretch();
    scale->addWidget(new QLabel(QStringLiteral("+1200"), central));
    auto* graphColumn = new QVBoxLayout;
    graphColumn->addWidget(graph_);
    graphColumn->addLayout(scale);
    auto* graphs = new QHBoxLayout;
    graphs->addLayout(graphColumn);
    graphs->addWidget(constellation_, 0, Qt::AlignTop);
    graphs->addStretch();

    log_ = new QPlainTextEdit(central);
    log_->setReadOnly(true);
    log_->setMaximumBlockCount(2000);
    log_->setAccessibleName(tr("Log"));

    auto* column = new QVBoxLayout(central);
    column->addLayout(grid);
    column->addLayout(graphs);
    column->addWidget(log_, 1);
    setCentralWidget(central);

    activity_ = new QLabel(this);
    activity_->setAccessibleName(tr("Channel activity"));
    statusBar()->addWidget(activity_);

    buildMenus();
    setGraphMode(mode);
    refresh();

    // tmrPoll is 40 ms upstream; here the queue also wakes the window.
    poll_.setInterval(100);
    connect(&poll_, &QTimer::timeout, this, [this] { drain(); });
    poll_.start();
}

void MainWindow::buildMenus() {
    auto* file = menuBar()->addMenu(tr("&File"));
    auto* close = file->addAction(tr("&Close"));
    close->setShortcut(QKeySequence::Quit);
    connect(close, &QAction::triggered, this, &QWidget::close);

    auto* graphics = menuBar()->addMenu(tr("&Graphics"));
    auto* group = new QActionGroup(this);
    waterfallAction_ = graphics->addAction(tr("&Waterfall"));
    spectrumAction_ = graphics->addAction(tr("&Spectrum"));
    disableAction_ = graphics->addAction(tr("&Disable"));
    for (auto* a : {waterfallAction_, spectrumAction_, disableAction_}) {
        a->setCheckable(true);
        group->addAction(a);
    }
    connect(waterfallAction_, &QAction::triggered, this, [this] { setGraphMode(display::GraphMode::waterfall); });
    connect(spectrumAction_, &QAction::triggered, this, [this] { setGraphMode(display::GraphMode::spectrum); });
    connect(disableAction_, &QAction::triggered, this, [this] { setGraphMode(display::GraphMode::off); });

    auto* send = menuBar()->addMenu(tr("&Send"));
    sendMenu_ = send->menuAction();
    connect(send->addAction(tr("&ID Frame")), &QAction::triggered, this, [this] { sendId(); });
    connect(send->addAction(tr("50 Baud &Two Tone Test")), &QAction::triggered, this, [this] { sendTwoTone(); });
    send->addSeparator();
    connect(send->addAction(tr("&Abort")), &QAction::triggered, this, [this] { abort(); });

    auto* help = menuBar()->addMenu(tr("&Help"));
    connect(help->addAction(tr("&About ARDOP TNC")), &QAction::triggered, this, [this] {
        QMessageBox::about(this, tr("About ARDOP TNC"),
                           QString::fromUtf8(versionDescription().data(), static_cast<qsizetype>(versionDescription().size())));
    });
}

void MainWindow::setGraphMode(display::GraphMode mode) {
    display_.setGraphMode(mode);
    waterfallAction_->setChecked(mode == display::GraphMode::waterfall);
    spectrumAction_->setChecked(mode == display::GraphMode::spectrum);
    disableAction_->setChecked(mode == display::GraphMode::off);
    graph_->setAccessibleName(mode == display::GraphMode::spectrum ? tr("Spectrum") : tr("Waterfall"));
    graph_->setOverlayText(mode == display::GraphMode::off ? tr("Graphics Disabled") : QString());
    graph_->setCanvas(display_.graph());
}

void MainWindow::requestDrain() {
    // From the worker thread: queued to this window's thread.
    QMetaObject::invokeMethod(this, [this] { drain(); }, Qt::QueuedConnection);
}

void MainWindow::drain() {
    auto batch = queue_.take();
    for (const auto& event : batch.events) display_.apply(event);
    for (const auto& line : batch.log) log_->appendPlainText(QString::fromStdString(line));
    if (!batch.events.empty()) refresh();
    if (engine_.finished()) close();  // CLOSE, or the host left: upstream exits too
}

void MainWindow::refresh() {
    paintLabel(state_, display_.state());
    offset_->setText(display_.offset().empty() ? tr("Offset:") : QString::fromStdString(display_.offset()));
    paintLabel(received_, display_.receivedFrame());
    paintLabel(transmitted_, display_.transmittedFrame());
    if (!display_.quality().empty()) quality_->setText(QString::fromStdString(display_.quality()));
    level_->setValue(display_.receiveLevel());
    level_->setStyleSheet(QStringLiteral("QProgressBar::chunk { background-color: %1; }")
                              .arg(qcolor(display_.receiveLevelBar()).name()));
    graph_->setCanvas(display_.graph());
    constellation_->setCanvas(display_.constellation());
    activity_->setText(QString::fromStdString(display_.activity()));
    activity_->setVisible(display_.activityVisible());
    // Send is only offered in DISC and while nothing is playing (MainPoll).
    sendMenu_->setEnabled(display_.protocolState() == ProtocolState::disc && display_.transmittedFrame().text.empty());
}

void MainWindow::sendId() {
    engine_.post([](tnc::Engine& e) {
        auto& m = e.modem();
        if (m.protocolState() == ProtocolState::disc && !m.soundIsPlaying()) m.sendId(m.settings().cwid);
    });
}

void MainWindow::sendTwoTone() {
    engine_.post([](tnc::Engine& e) {
        auto& m = e.modem();
        if (!m.soundIsPlaying()) m.sendTwoToneTest();
    });
}

void MainWindow::abort() {
    // AbortToolStripMenuItem_Click: confirm, then Abort.
    const auto state = display_.protocolState();
    QString question, title;
    if (state == ProtocolState::fecSend) {
        question = tr("Abort FEC Sending?");
        title = tr("Abort FEC!");
    } else if (state == ProtocolState::idle || state == ProtocolState::irs || state == ProtocolState::iss ||
               state == ProtocolState::irsToIss) {
        question = tr("Abort ARQ Connection?");
        title = tr("Abort ARQ!");
    } else {
        return;
    }
    if (QMessageBox::question(this, title, question, QMessageBox::Ok | QMessageBox::Cancel) != QMessageBox::Ok) return;
    engine_.post([](tnc::Engine& e) { e.modem().abort(); });
}

void MainWindow::waterfallClicked(int column) {
    const auto offset = display_.tuneForClick(column);
    if (!offset) return;
    engine_.post([hz = *offset](tnc::Engine& e) { e.sendToHost("TUNE " + std::to_string(hz)); });
}

void MainWindow::closeEvent(QCloseEvent* event) {
    poll_.stop();
    engine_.stop();  // Main_FormClosing: the engine shuts the host link and sound card on its thread
    event->accept();
}

}  // namespace ardop::gui
