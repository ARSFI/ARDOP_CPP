#include "radio_dialog.hpp"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "form_widgets.hpp"

namespace ardop::gui {

using form::check;
using form::combo;
using form::kNameIniFile;
using form::note;
using form::qs;
using form::saveButtonText;
using form::ss;

RadioDialog::RadioDialog(const tnc::RadioSetup& s, const QString& model, const QStringList& ports, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tr("Radio Settings"));

    radioControl_ = check(this, tr("Enable TNC Control of Radio or PTT"), s.radioControl,
                          tr("Check to allow TNC to control radio or PTT."));

    // PTT Control
    auto* ptt = new QGroupBox(tr("PTT Control"), this);
    pttPort_ = combo(ptt, tr("PTT Mode/ComPort"), QStringList{qs(tnc::kVoxPtt)} + ports, qs(s.pttPort),
                     tr("Select PTT Mode: VOX/SignaLink or COM Port to use for Direct PTT using RTS or DTR"));
    pttDtr_ = check(ptt, tr("Use DTR"), s.pttDtr, tr("Check to enable PTT Keying with DTR Signal"));
    pttRts_ = check(ptt, tr("Use RTS"), s.pttRts, tr("Check to enable PTT keying with RTS Signal"));
    auto* pttForm = new QFormLayout;
    pttForm->addRow(tr("PTT Mode/ComPort"), pttPort_);
    auto* pttLines = new QHBoxLayout;
    pttLines->addWidget(pttDtr_);
    pttLines->addWidget(pttRts_);
    pttLines->addStretch();
    auto* pttColumn = new QVBoxLayout(ptt);
    pttColumn->addLayout(pttForm);
    pttColumn->addLayout(pttLines);
    pttColumn->addWidget(new QLabel(tr("Set VOX Hold or SignaLink DLY to minimum!"), ptt));

    // Radio Control Port
    controlGroup_ = new QGroupBox(tr("Radio Control Port"), this);
    ctrlPort_ = combo(controlGroup_, tr("Serial Port to Use"), QStringList{qs(tnc::kNoControlPort)} + ports,
                      qs(s.ctrlPort), tr("Select radio control COM port "));
    ctrlBaud_ = new QComboBox(controlGroup_);
    for (const auto b : tnc::kControlBauds) ctrlBaud_->addItem(qs(b));
    const auto baud = QString::number(s.ctrlPortBaud);
    if (ctrlBaud_->findText(baud) < 0) ctrlBaud_->addItem(baud);
    ctrlBaud_->setCurrentText(baud);
    ctrlBaud_->setToolTip(tr("Select Serial port baud rate (recommend 9600 or above)"));
    ctrlBaud_->setAccessibleName(tr("Baud"));
    ctrlDtr_ = check(controlGroup_, tr("Enable DTR"), s.ctrlPortDtr,
                     tr("Check to enable DTR Signal (may be required for some radios)"));
    ctrlRts_ = check(controlGroup_, tr("Enable RTS"), s.ctrlPortRts,
                     tr("Check to enable RTS Signal (may be required for some radios)"));
    auto* controlForm = new QFormLayout;
    controlForm->addRow(tr("Serial Port to Use"), ctrlPort_);
    controlForm->addRow(tr("Baud"), ctrlBaud_);
    auto* controlLines = new QHBoxLayout;
    controlLines->addWidget(ctrlDtr_);
    controlLines->addWidget(ctrlRts_);
    controlLines->addStretch();
    auto* controlColumn = new QVBoxLayout(controlGroup_);
    controlColumn->addLayout(controlForm);
    controlColumn->addLayout(controlLines);
    // grpRadioControlPort.Enabled = cmbModel.Text <> "none"
    controlGroup_->setEnabled(model != QStringLiteral("none"));
    connect(ctrlPort_, &QComboBox::currentTextChanged, this, [this] { updateControlLines(); });
    updateControlLines();

    auto* modelLabel = new QLabel(
        (kNameIniFile ? tr("Radio model (from the ini file): %1") : tr("Radio model (saved setting): %1")).arg(model),
        this);
    modelLabel->setTextInteractionFlags(Qt::TextSelectableByKeyboard | Qt::TextSelectableByMouse);

    auto* scope = note(this, kNameIniFile ? tr("This TNC keys PTT only (VOX, or RTS/DTR on a serial port). The radio "
                                               "model and its CAT settings are kept from the ini file but not used: "
                                               "the host program controls the radio.")
                                          : tr("This TNC keys PTT only (VOX, or RTS/DTR on a serial port). The radio "
                                               "model and its CAT settings are kept with the saved settings but not "
                                               "used: the host program controls the radio."));

    auto* buttons = new QDialogButtonBox(this);
    auto* save = buttons->addButton(saveButtonText(), QDialogButtonBox::AcceptRole);
    save->setDefault(true);
    buttons->addButton(tr("Abandon Edits/Close"), QDialogButtonBox::RejectRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &RadioDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* all = new QVBoxLayout(this);
    all->addWidget(radioControl_);
    all->addWidget(ptt);
    all->addWidget(modelLabel);
    all->addWidget(controlGroup_);
    all->addWidget(scope);
    all->addWidget(buttons);
}

void RadioDialog::updateControlLines() {
    // cmbControlPort_TextChanged: no port, no baud rate or lines.
    const auto port = ctrlPort_->currentText();
    const bool on = port != qs(tnc::kNoControlPort) && !port.isEmpty();
    ctrlBaud_->setEnabled(on);
    ctrlDtr_->setEnabled(on);
    ctrlRts_->setEnabled(on);
}

tnc::RadioSetup RadioDialog::setup() const {
    tnc::RadioSetup s;
    s.radioControl = radioControl_->isChecked();
    s.pttPort = ss(pttPort_->currentText());
    s.pttDtr = pttDtr_->isChecked();
    s.pttRts = pttRts_->isChecked();
    s.ctrlPort = ss(ctrlPort_->currentText());
    s.ctrlPortBaud = ctrlBaud_->currentText().isEmpty() ? 9600 : ctrlBaud_->currentText().toInt();
    s.ctrlPortDtr = ctrlDtr_->isChecked();
    s.ctrlPortRts = ctrlRts_->isChecked();
    return s;
}

void RadioDialog::accept() {
    if (const auto message = tnc::checkRadioSetup(setup())) {
        QMessageBox::information(this, qs(message->title), qs(message->text));
        return;
    }
    QDialog::accept();
}

}  // namespace ardop::gui
