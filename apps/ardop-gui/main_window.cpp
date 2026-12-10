#include "main_window.hpp"

#include <QAccessible>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QScreen>
#include <QStatusBar>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <chrono>
#include <string>

#include "ardop/audio/device_port.hpp"
#include "ardop/core/version.hpp"
#include "ardop/rig/serial_port.hpp"
#include "radio_dialog.hpp"
#include "radio_setup.hpp"
#include "setup.hpp"
#include "setup_dialog.hpp"

namespace ardop::gui {

namespace {

using protocol::ProtocolState;

QColor qcolor(display::Colour c) {
    const auto v = display::rgb(c);
    return {v.r, v.g, v.b};
}

QString q(std::string_view s) { return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size())); }

/// A label's background as upstream colours it; SystemColors.Control is
/// the platform's own (so dark mode stays readable).  `spoken` is the name
/// a screen reader gives it: its caption and its text, since a label's
/// name would otherwise hide what it shows.
void paintLabel(QLabel* label, const display::Label& l, const QString& spoken) {
    label->setText(QString::fromStdString(l.text));
    if (label->accessibleName() != spoken) label->setAccessibleName(spoken);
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

QStringList toQt(const std::vector<std::string>& names) {
    QStringList out;
    for (const auto& n : names) out << QString::fromStdString(n);
    return out;
}

QLabel* caption(QWidget* parent, const QString& text, QWidget* buddy) {
    auto* l = new QLabel(text, parent);
    l->setBuddy(buddy);
    return l;
}

}  // namespace

bool GuiConfig::save(QWidget* parent) {
    if (iniPath.empty() || ini.save(iniPath)) return true;
    QMessageBox::warning(parent, QStringLiteral("ARDOP TNC"),
                         QStringLiteral("Cannot write the settings file %1").arg(QString::fromStdString(iniPath)));
    return false;
}

display::GraphMode GuiConfig::graphMode() const {
    if (ini.getBoolean(tnc::kIniSection, "Display Waterfall", true)) return display::GraphMode::waterfall;
    if (ini.getBoolean(tnc::kIniSection, "Display Spectrum", false)) return display::GraphMode::spectrum;
    return display::GraphMode::off;
}

MainWindow::MainWindow(tnc::EngineThread& engine, tnc::EventQueue& queue, QString hostText, GuiConfig& config,
                       audio::DevicePort* soundCard)
    : engine_(engine), queue_(queue), config_(config), soundCard_(soundCard), display_(config.graphMode()) {
    setWindowTitle(QStringLiteral("ARDOP TNC %1").arg(QString::fromUtf8(kVersion.data(), static_cast<qsizetype>(kVersion.size()))));

    auto* central = new QWidget(this);
    auto* grid = new QGridLayout;

    state_ = framedLabel(central, tr("Protocol state"), 110);
    host_ = framedLabel(central, tr("Host interface"), 110);
    host_->setText(hostText);
    // Its text never changes: room for all of it, as the window shrinks.
    host_->setMinimumWidth(std::max(110, host_->fontMetrics().horizontalAdvance(hostText) + 2 * host_->frameWidth() + 8));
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

    // The waterfall (one column per display FFT bin, 5.9 Hz, scaled to the
    // panel) and its scale, beside the constellation.  Both shrink with the
    // window; the waterfall also takes any extra width.
    graph_ = new GraphWidget(central);
    graph_->setAccessibleName(tr("Waterfall"));
    graph_->setToolTip(tr("Click a signal to tune it to 1500 Hz (sends TUNE to the host). From the keyboard: "
                          "Left and Right choose a frequency (Shift: ten steps), Home returns to the centre, "
                          "Enter tunes."));
    graph_->onColumnClicked([this](int column) { waterfallClicked(column); });
    graph_->onMarkerMoved([this](int) { nameGraph(); });
    constellation_ = new CanvasWidget(display::kConstellationSize, display::kConstellationSize, 2, central);
    constellation_->setAccessibleName(tr("Constellation"));
    constellation_->setAccessibleDescription(tr("The last received frame's symbols; its quality is in the Quality label"));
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
    graphs->addLayout(graphColumn, 1);
    graphs->addWidget(constellation_);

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
    setGraphMode(config_.graphMode(), false);
    refresh();

    // tmrPoll is 40 ms upstream; here the queue also wakes the window.
    poll_.setInterval(100);
    connect(&poll_, &QTimer::timeout, this, [this] { drain(); });
    poll_.start();
}

void MainWindow::buildMenus() {
    auto* file = menuBar()->addMenu(tr("&File"));
    auto* setup = file->addAction(tr("Virtual TNC &Setup..."));
    setup->setMenuRole(QAction::PreferencesRole);
    setup->setShortcut(QKeySequence::Preferences);
    connect(setup, &QAction::triggered, this, [this] { openSetup(); });
    radioAction_ = file->addAction(tr("Optional &Radio Setup..."));
    connect(radioAction_, &QAction::triggered, this, [this] { openRadioSetup(); });
    // RadioMenu.Enabled: the TNC setup form's OK and RADIOMENU set it.
    connect(file, &QMenu::aboutToShow, this, [this] {
        const auto enabled =
            engine_.call([](tnc::Engine& e) { return e.hostSettings().radio.menu; }, std::chrono::milliseconds(500));
        radioAction_->setEnabled(enabled.value_or(false));
    });
    auto* about = file->addAction(tr("&About"));
    about->setMenuRole(QAction::AboutRole);
    connect(about, &QAction::triggered, this, [this] {
        // The Qt version too: the LGPL notice points here for it.
        QMessageBox::about(this, tr("About ARDOP TNC"),
                           QString::fromUtf8(versionDescription().data(), static_cast<qsizetype>(versionDescription().size())) +
                               tr("\n\nQt %1 (LGPLv3): see THIRD_PARTY_NOTICES.md").arg(QString::fromLatin1(qVersion())));
    });
    file->addSeparator();
    auto* close = file->addAction(tr("&Close"));
    close->setShortcut(QKeySequence::Quit);
    close->setMenuRole(QAction::QuitRole);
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
    connect(waterfallAction_, &QAction::triggered, this, [this] { setGraphMode(display::GraphMode::waterfall, true); });
    connect(spectrumAction_, &QAction::triggered, this, [this] { setGraphMode(display::GraphMode::spectrum, true); });
    connect(disableAction_, &QAction::triggered, this, [this] { setGraphMode(display::GraphMode::off, true); });

    auto* send = menuBar()->addMenu(tr("&Send"));
    sendMenu_ = send->menuAction();
    connect(send->addAction(tr("&ID Frame")), &QAction::triggered, this, [this] { sendId(); });
    connect(send->addAction(tr("50 Baud &Two tone Test")), &QAction::triggered, this, [this] { sendTwoTone(); });
    connect(send->addAction(tr("&CWID (FSK)")), &QAction::triggered, this, [this] { sendCwId(); });
    send->addSeparator();
    connect(send->addAction(tr("&Abort")), &QAction::triggered, this, [this] { abort(); });

    auto* logs = menuBar()->addMenu(tr("&Logs"));
    connect(logs->addAction(tr("&View Log File...")), &QAction::triggered, this, [this] { openLogs(); });
}

void MainWindow::restorePosition() {
    // The size (the port's; ARDOP_Win's window has one size) and then the
    // position, kept only where it is on a screen.
    const int savedWidth = config_.ini.getInteger(tnc::kIniSection, "Width", 0);
    const int savedHeight = config_.ini.getInteger(tnc::kIniSection, "Height", 0);
    if (savedWidth > 0 && savedHeight > 0) resize(savedWidth, savedHeight);  // no smaller than the layout allows
    const int top = config_.ini.getInteger(tnc::kIniSection, "Top", 100);
    const int left = config_.ini.getInteger(tnc::kIniSection, "Left", 100);
    const QRect wanted(left, top, width(), height());
    for (const auto* screen : QGuiApplication::screens()) {
        if (screen->geometry().contains(wanted)) {
            move(left, top);
            return;
        }
    }
}

void MainWindow::setGraphMode(display::GraphMode mode, bool save) {
    display_.setGraphMode(mode);
    if (save) {  // WaterfallToolStripMenuItem_Click and the others
        tnc::writeGraphics(mode == display::GraphMode::waterfall, mode == display::GraphMode::spectrum, config_.ini);
        config_.save(this);
    }
    waterfallAction_->setChecked(mode == display::GraphMode::waterfall);
    spectrumAction_->setChecked(mode == display::GraphMode::spectrum);
    disableAction_->setChecked(mode == display::GraphMode::off);
    nameGraph();
    paintGraph();
}

void MainWindow::paintGraph() {
    switch (display_.graphMode()) {
        case display::GraphMode::waterfall:
            graph_->showWaterfall(display_.waterfall().image(), display_.waterfall().lines());
            break;
        case display::GraphMode::spectrum:
            graph_->showSpectrum(display_.spectrum().trace(), display_.spectrum().lines());
            break;
        case display::GraphMode::off: graph_->showText(tr("Graphics Disabled")); break;
    }
}

void MainWindow::nameGraph() {
    QString name = display_.graphMode() == display::GraphMode::spectrum ? tr("Spectrum")
                   : display_.graphMode() == display::GraphMode::waterfall ? tr("Waterfall")
                                                                            : tr("Graphics disabled");
    if (graph_->hasFocus()) {
        const int hz = display::columnOffsetHz(graph_->marker());
        name += hz == 0 ? tr(", marker at the centre, 1500 Hz") : tr(", marker %1%2 Hz").arg(hz > 0 ? "+" : "").arg(hz);
    }
    if (graph_->accessibleName() != name) graph_->setAccessibleName(name);
}

void MainWindow::announce(const QString& text) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QAccessibleAnnouncementEvent event(this, text);
    event.setPoliteness(QAccessible::AnnouncementPoliteness::Polite);
    QAccessible::updateAccessibility(&event);
#else
    (void)text;
#endif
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
    const auto& state = display_.state();
    paintLabel(state_, state, tr("State: %1").arg(QString::fromStdString(state.text)));
    paintLabel(host_, {host_->text().toStdString(), display::Colour::control}, tr("Host: %1").arg(host_->text()));
    const QString offset = display_.offset().empty() ? tr("Offset:") : QString::fromStdString(display_.offset());
    offset_->setText(offset);
    offset_->setAccessibleName(offset);
    const auto& received = display_.receivedFrame();
    paintLabel(received_, received,
               received.text.empty() ? tr("Received frame: none")
                                     : tr("Received frame: %1, %2")
                                           .arg(QString::fromStdString(received.text), q(display_.receivedFrameStatus())));
    const auto& sent = display_.transmittedFrame();
    paintLabel(transmitted_, sent,
               sent.text.empty() ? tr("Transmitted frame: none")
                                 : tr("Transmitting: %1").arg(QString::fromStdString(sent.text)));
    if (!display_.quality().empty()) {
        quality_->setText(QString::fromStdString(display_.quality()));
        quality_->setAccessibleName(quality_->text());
    }
    level_->setValue(display_.receiveLevel());
    level_->setStyleSheet(QStringLiteral("QProgressBar::chunk { background-color: %1; }")
                              .arg(qcolor(display_.receiveLevelBar()).name()));
    const QString band = tr("Receive level %1").arg(q(display_.receiveLevelStatus()));
    if (level_->accessibleDescription() != band) {
        level_->setAccessibleDescription(band);
        level_->setToolTip(band);
    }
    paintGraph();
    constellation_->setCanvas(display_.constellation());
    const QString activity = QString::fromStdString(display_.activity());
    activity_->setText(activity);
    activity_->setAccessibleName(activity);
    activity_->setVisible(display_.activityVisible());

    // Spoken without moving the focus: the protocol state as it changes,
    // and the status-bar item (Channel Busy, Calling, Pinging) as it shows.
    if (const QString now = QString::fromStdString(state.text); now != announcedState_) {
        if (!announcedState_.isEmpty()) announce(tr("State %1").arg(now));
        announcedState_ = now;
    }
    const QString shown = display_.activityVisible() ? activity : QString();
    if (shown != announcedActivity_) {
        if (!shown.isEmpty()) announce(shown);
        announcedActivity_ = shown;
    }
    // Send is only offered in DISC and while nothing is playing (MainPoll).
    sendMenu_->setEnabled(display_.protocolState() == ProtocolState::disc && display_.transmittedFrame().text.empty());
}

// Each Send action tests the menu's gate again on the engine thread: the
// menu was enabled from display state, which trails the engine (a call may
// have come in since).
void MainWindow::sendId() {
    engine_.post([](tnc::Engine& e) {
        auto& m = e.modem();
        if (m.sendMenuEnabled()) m.sendId(m.settings().cwid);
    });
}

void MainWindow::sendTwoTone() {
    engine_.post([](tnc::Engine& e) {
        if (e.modem().sendMenuEnabled()) e.modem().sendTwoToneTest();
    });
}

void MainWindow::sendCwId() {
    engine_.post([](tnc::Engine& e) {
        if (e.modem().sendMenuEnabled()) e.modem().sendFskCwId();
    });
}

void MainWindow::openSetup() {
    // BasicSetup_Load reads MCB on the TNC's thread; the device lists come
    // from the sound card there too.
    struct Loaded {
        tnc::Setup setup;
        std::vector<std::string> capture, playback;
    };
    auto loaded = engine_.call([ini = config_.ini, card = soundCard_](tnc::Engine& e) {
        Loaded l{e.setup(ini), {}, {}};
        if (card != nullptr) {
            l.capture = card->captureNames();
            l.playback = card->playbackNames();
        }
        return l;
    });
    if (!loaded) {
        QMessageBox::warning(this, tr("ARDOP TNC"), tr("The TNC is not running."));
        return;
    }
    SetupDialog dialog(loaded->setup, toQt(loaded->capture), toQt(loaded->playback), this);
    if (dialog.exec() != QDialog::Accepted) {
        engine_.post([](tnc::Engine& e) { e.setupCancelled(); });
        return;
    }
    const auto after = dialog.setup();
    const auto port = dialog.tcpPort();
    tnc::writeSetup(after, port, config_.ini);
    config_.save(this);
    engine_.post([before = loaded->setup, after, port](tnc::Engine& e) { e.applySetup(before, after, port); });
    if (!config_.keepListeningArgument) {
        const bool exit = tnc::exitWhenHostLeaves(config_.hostLaunched, after.keepRunning);
        engine_.post([exit](tnc::Engine& e) { e.setExitWhenHostLeaves(exit); });
    }
    setGraphMode(after.displayWaterfall  ? display::GraphMode::waterfall
                 : after.displaySpectrum ? display::GraphMode::spectrum
                                         : display::GraphMode::off,
                 false);
}

void MainWindow::openRadioSetup() {
    // ShowPropertyValues reads RCB on the TNC's thread.
    struct Loaded {
        tnc::RadioSetup setup;
        std::string model;
    };
    const auto loaded = engine_.call([](tnc::Engine& e) {
        const auto& model = e.hostSettings().radio.model;
        return Loaded{e.radioSetup(), model.empty() ? std::string("none") : model};
    });
    if (!loaded) {
        QMessageBox::warning(this, tr("ARDOP TNC"), tr("The TNC is not running."));
        return;
    }
    QStringList ports;
    for (const auto& port : rig::serialPortNames()) ports << QString::fromStdString(port);
    RadioDialog dialog(loaded->setup, QString::fromStdString(loaded->model), ports, this);
    if (dialog.exec() != QDialog::Accepted) return;
    // btnUpdate_Click writes the INI file from RCB as the form leaves it:
    // the CAT records come from the live settings.
    const auto after = dialog.setup();
    const auto host = engine_.call([after](tnc::Engine& e) {
        e.applyRadioSetup(after);
        return e.hostSettings();
    });
    if (!host) return;
    tnc::writeRadioSetup(after, *host, config_.ini);
    config_.save(this);
}

void MainWindow::openLogs() {
    // HelpToolStripMenuItem1_Click: pick log files, open the first.
    QDir().mkpath(config_.logDir);
    const auto files = QFileDialog::getOpenFileNames(this, tr("Select a Log File to View..."), config_.logDir,
                                                     tr("Log File(.log;.txt) (*.log *.txt)"));
    if (files.isEmpty()) return;
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(files.front())))
        QMessageBox::information(this, tr("ARDOP TNC"), tr("Cannot open %1").arg(files.front()));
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
    if (!isMinimized() && !isMaximized() && !isFullScreen()) {
        config_.ini.writeInteger(tnc::kIniSection, "Top", y());
        config_.ini.writeInteger(tnc::kIniSection, "Left", x());
        config_.ini.writeInteger(tnc::kIniSection, "Width", width());
        config_.ini.writeInteger(tnc::kIniSection, "Height", height());
    }
    config_.save(this);
    event->accept();
}

}  // namespace ardop::gui
