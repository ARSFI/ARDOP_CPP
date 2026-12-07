#include "setup_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "ardop/core/frame_info.hpp"

namespace ardop::gui {

namespace {

QString qs(std::string_view s) { return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size())); }
std::string ss(const QString& s) { return s.toStdString(); }

QSpinBox* spin(QWidget* parent, const tnc::Range& r, int value, const QString& tip) {
    auto* b = new QSpinBox(parent);
    b->setRange(r.minimum, r.maximum);
    b->setSingleStep(r.increment);
    b->setValue(r.clamp(value));
    b->setToolTip(tip);
    return b;
}

QCheckBox* check(QWidget* parent, const QString& text, bool value, const QString& tip) {
    auto* c = new QCheckBox(text, parent);
    c->setChecked(value);
    c->setToolTip(tip);
    return c;
}

/// An editable combo with `items`, showing `text` (added if missing).  An
/// editable combo's accessible name would be its text, so it is named.
QComboBox* combo(QWidget* parent, const QString& name, const QStringList& items, const QString& text,
                 const QString& tip) {
    auto* c = new QComboBox(parent);
    c->setEditable(true);
    c->addItems(items);
    c->setCurrentText(text);
    c->setToolTip(tip);
    c->setAccessibleName(name);
    c->setAccessibleDescription(tip);
    c->lineEdit()->setAccessibleName(name);
    return c;
}

/// BasicSetup_Load: a device combo is LightGreen when the setting is one
/// of the system's devices, LightSalmon when not (and says so in words).
QComboBox* deviceCombo(QWidget* parent, const QString& name, const QStringList& devices, const QString& current,
                       const QString& kind) {
    const QString tip = QStringLiteral("Installed %1 devices.  Green background indicates device in ini file is "
                                       "present; red indicates it is not.")
                            .arg(kind);
    auto* c = combo(parent, name, devices, current, tip);
    const bool found = devices.contains(current);
    c->setStyleSheet(QStringLiteral("QComboBox { background-color: %1; color: black; }")
                         .arg(found ? QStringLiteral("#90EE90") : QStringLiteral("#FFA07A")));
    c->setAccessibleDescription((found ? QStringLiteral("Device found. ") : QStringLiteral("Device not found. ")) + tip);
    return c;
}

QLabel* note(QWidget* parent, const QString& text) {
    auto* l = new QLabel(text, parent);
    l->setWordWrap(true);
    l->setStyleSheet(QStringLiteral("color: red;"));
    return l;
}

}  // namespace

SetupDialog::SetupDialog(const tnc::Setup& s, const QStringList& captureDevices, const QStringList& playbackDevices,
                         QWidget* parent)
    : QDialog(parent), base_(s) {
    setWindowTitle(tr("ARDOP Win TNC Setup"));

    // TNC Parameters
    auto* tnc = new QGroupBox(tr("TNC Parameters"), this);
    callsign_ = new QLineEdit(qs(s.callsign), tnc);
    callsign_->setToolTip(tr("7 character max callsign + optional -SSID (-1 to -15 or -A to -Z) "));
    capture_ = deviceCombo(tnc, tr("Sound Card Capture Device"), captureDevices, qs(s.captureDevice), tr("Capture"));
    playback_ = deviceCombo(tnc, tr("Sound Card Playback Device"), playbackDevices, qs(s.playbackDevice), tr("Playback"));
    QStringList bandwidths;
    for (const auto b : tnc::kArqBandwidths) bandwidths << qs(b);
    bandwidth_ = combo(tnc, tr("ARQ Bandwidth"), bandwidths, qs(s.arqBandwidth),
                       tr("Sets the highest bandwidth this station will use or the forced bandwidth. "));
    QStringList modes;
    for (const auto m : tnc::kProtocolModes) modes << qs(m);
    protocolMode_ = combo(tnc, tr("Protocol Mode"), modes, qs(s.protocolMode), tr("Select protocol Mode ARQ or FEC"));
    QStringList fecModes;
    for (const auto m : core::allDataModes()) fecModes << qs(m);
    fecMode_ = combo(tnc, tr("FEC Frame Type"), fecModes, qs(s.fecMode),
                     tr("Sets the Frame type (modulation and bandwidth) used for FEC frames"));
    leader_ = spin(tnc, tnc::kLeaderLengthRange, s.leaderLength, tr("Leader + Sync (120 - 2500 ms)  Default = 160 ms"));
    trailer_ = spin(tnc, tnc::kTrailerLengthRange, s.trailerLength,
                    tr("0 to 200 ms, Default = 0 (may be needed for some Radios)"));
    drive_ = spin(tnc, tnc::kDriveLevelRange, s.driveLevel, tr("Drive level 0 to 100, Default = 90"));
    squelch_ = spin(tnc, tnc::kSquelchRange, s.squelch,
                    tr("Busy Leader Squelch ...lower = more sensitive (default of 5 should work for most)"));
    busyDet_ = spin(tnc, tnc::kBusyDetRange, s.busyDet, tr("Busy detector ...lower = more sensitive (default = 5)"));
    tuning_ = spin(tnc, tnc::kTuningRange, s.tuningRange,
                   tr("DSP Tuning Range in Hz (adjust position of Green lines on Waterfall/Spectrum)"));
    fecRepeats_ = spin(tnc, tnc::kFecRepeatsRange, s.fecRepeats, tr("Sets the number of repeates for FEC frames (0-5)"));
    conReqRepeats_ = spin(tnc, tnc::kArqConReqRepeatsRange, s.arqConReqRepeats,
                          tr("Sets the number of repeates for ARQ Connect Requests before timeout (2-15)"));
    arqTimeout_ = spin(tnc, tnc::kArqTimeoutRange, s.arqTimeout, tr("ARQ timeout in seconds (30-600)"));
    cwid_ = check(tnc, tr("Enable CW ID"), s.cwid, tr("enable FSK CW ID on ID frames"));
    fecId_ = check(tnc, tr("FECId"), s.fecId, tr("enable auto ID Frame on FEC transmissions"));
    slowCpu_ = check(tnc, tr("Reduce CPU loading"), s.slowCpu, tr("Reduce CPU loading"));
    startMinimized_ = check(tnc, tr("Start TNC Minimized"), s.startMinimized, tr("Start TNC Minimized"));
    debugLog_ = check(tnc, tr("Enable TNC debug logging"), s.debugLog, tr("Enable verbose debug logging with time tags"));
    commandTrace_ = check(tnc, tr("Enable Command Trace"), s.commandTrace,
                          tr("Enable Host command logging (for debugging Host TNC interfaces) "));
    accumulateStats_ = check(tnc, tr("Accumulate Stats"), s.accumulateStats,
                             tr("Accumulate Statistics (used during testing only)"));
    radioControl_ = check(tnc, tr("Enable Optional TNC Radio Control"), s.radioControl,
                          tr("Enable Optional Radio Control and Radio Control Menu"));

    auto* form = new QFormLayout;
    form->addRow(tr("Call Sign:"), callsign_);
    form->addRow(tr("Sound Card Capture Device:"), capture_);
    form->addRow(tr("Sound Card Playback Device:"), playback_);
    form->addRow(tr("ARQ Bandwidth:"), bandwidth_);
    form->addRow(tr("Protocol Mode: "), protocolMode_);
    form->addRow(tr("Leader Length (ms):"), leader_);
    form->addRow(tr("Trailer Length (ms):"), trailer_);
    form->addRow(tr("Drive Level: (0-100)"), drive_);
    form->addRow(tr("Squelch(1=10)"), squelch_);
    form->addRow(tr("BusyDet(1=10)"), busyDet_);
    form->addRow(tr("Tuning Range +/- Hz"), tuning_);
    form->addRow(tr("FEC Frame Type:"), fecMode_);
    form->addRow(tr("FEC Repeats:"), fecRepeats_);
    form->addRow(tr("ARQ Connect Request Repeats:"), conReqRepeats_);
    form->addRow(tr("ARQ Timeout (sec):"), arqTimeout_);
    auto* checks = new QGridLayout;
    const QList<QCheckBox*> boxes{cwid_, fecId_, slowCpu_, startMinimized_, debugLog_, commandTrace_, accumulateStats_,
                                  radioControl_};
    for (int i = 0; i < boxes.size(); ++i) checks->addWidget(boxes[i], i / 2, i % 2);
    auto* tncColumn = new QVBoxLayout(tnc);
    tncColumn->addWidget(note(tnc, tr("Most of these TNC parameters are normally set by the host program but may be "
                                      "viewed/initialized here for development and testing. ")));
    tncColumn->addLayout(form);
    tncColumn->addLayout(checks);

    // Graphics Options
    auto* graphics = new QGroupBox(tr("Graphics Options"), this);
    waterfall_ = new QRadioButton(tr("Waterfall"), graphics);
    waterfall_->setToolTip(tr("Enable Waterfall graphics"));
    spectrum_ = new QRadioButton(tr("Spectrum"), graphics);
    spectrum_->setToolTip(tr("Enable Spectrum graphics"));
    disable_ = new QRadioButton(tr("Disable"), graphics);
    disable_->setToolTip(tr("Disable graphics"));
    (s.displayWaterfall ? waterfall_ : s.displaySpectrum ? spectrum_ : disable_)->setChecked(true);
    auto* graphicsRow = new QHBoxLayout(graphics);
    graphicsRow->addWidget(waterfall_);
    graphicsRow->addWidget(spectrum_);
    graphicsRow->addWidget(disable_);

    // Host Interface (TCP/IP: the only host interface here)
    auto* host = new QGroupBox(tr("Host Interface"), this);
    tcpPortText_ = new QLineEdit(qs(s.tcpPort), host);
    tcpPortText_->setToolTip(tr("The base TCPIP port # (may need to be permitted by firewall program)"));
    tcpAddress_ = new QLineEdit(qs(s.tcpAddress), host);
    tcpAddress_->setToolTip(tr("The address for the TCP connection (default = 127.0.0.1)"));
    secureLogin_ = check(host, tr("Enable Secure Login"), s.secureLogin,
                         tr("Check to enable secure TCP login (normally only requried in remote applications)"));
    password_ = new QLineEdit(qs(s.password), host);
    password_->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    password_->setToolTip(tr("The optional password for secure Host login"));
    auto* hostForm = new QFormLayout;
    hostForm->addRow(tr("TCPIP Port#:"), tcpPortText_);
    hostForm->addRow(tr("TCP Address:"), tcpAddress_);
    hostForm->addRow(secureLogin_);
    hostForm->addRow(tr("Password:"), password_);
    auto* hostColumn = new QVBoxLayout(host);
    hostColumn->addWidget(note(host, tr("These host interface parameters are normally set in the command line when the "
                                        "Host launches the ARDOP Win TNC.")));
    hostColumn->addLayout(hostForm);

    auto* buttons = new QDialogButtonBox(this);
    auto* save = buttons->addButton(tr("Save to ini File"), QDialogButtonBox::AcceptRole);
    save->setToolTip(tr("Save settings to TNC.ini"));
    save->setDefault(true);
    auto* abandon = buttons->addButton(tr("Abandon edits/Close"), QDialogButtonBox::RejectRole);
    abandon->setToolTip(tr("Cancel edits and close form."));
    connect(buttons, &QDialogButtonBox::accepted, this, &SetupDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* right = new QVBoxLayout;
    right->addWidget(graphics);
    right->addWidget(host);
    right->addStretch();
    auto* columns = new QHBoxLayout;
    columns->addWidget(tnc);
    columns->addLayout(right);
    auto* all = new QVBoxLayout(this);
    all->addLayout(columns);
    all->addWidget(buttons);
}

tnc::Setup SetupDialog::setup() const {
    tnc::Setup s = base_;
    s.callsign = ss(callsign_->text());
    s.captureDevice = ss(capture_->currentText());
    s.playbackDevice = ss(playback_->currentText());
    s.leaderLength = leader_->value();
    s.trailerLength = trailer_->value();
    s.arqBandwidth = ss(bandwidth_->currentText());
    s.driveLevel = drive_->value();
    s.cwid = cwid_->isChecked();
    s.squelch = squelch_->value();
    s.busyDet = busyDet_->value();
    s.tuningRange = tuning_->value();
    s.protocolMode = ss(protocolMode_->currentText());
    s.fecMode = ss(fecMode_->currentText());
    s.fecRepeats = fecRepeats_->value();
    s.fecId = fecId_->isChecked();
    s.arqConReqRepeats = conReqRepeats_->value();
    s.arqTimeout = arqTimeout_->value();
    s.slowCpu = slowCpu_->isChecked();
    s.startMinimized = startMinimized_->isChecked();
    s.debugLog = debugLog_->isChecked();
    s.commandTrace = commandTrace_->isChecked();
    s.accumulateStats = accumulateStats_->isChecked();
    s.radioControl = radioControl_->isChecked();
    s.displayWaterfall = waterfall_->isChecked();
    s.displaySpectrum = spectrum_->isChecked();
    s.tcpPort = ss(tcpPortText_->text());
    s.tcpAddress = ss(tcpAddress_->text());
    s.secureLogin = secureLogin_->isChecked();
    s.password = ss(password_->text());
    return s;
}

void SetupDialog::accept() {
    const auto check = tnc::checkSetup(setup());
    if (check.error) {
        QMessageBox::warning(this, qs(check.error->title), qs(check.error->text));
        return;
    }
    if (check.warning) QMessageBox::warning(this, qs(check.warning->title), qs(check.warning->text));
    tcpPort_ = check.tcpPort;
    QDialog::accept();
}

}  // namespace ardop::gui
