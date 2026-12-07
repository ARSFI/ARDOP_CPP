// ARDOP_Win 1.0.2.9's "Optional Radio Setup" form (Radio.vb), for what the
// port carries: radio control, PTT by VOX or a serial port's RTS/DTR, and
// the control port's baud rate and lines.  The radio model shows but CAT
// is not sent (the hosts control the radio); "Save to ini File" runs
// btnUpdate_Click's check (tnc::checkRadioSetup).
#pragma once

#include <QDialog>
#include <QStringList>

#include "radio_setup.hpp"

class QCheckBox;
class QComboBox;
class QGroupBox;

namespace ardop::gui {

class RadioDialog final : public QDialog {
public:
    /// `model`: RCB.Model (the control port group is enabled only when a
    /// model is set, as upstream's); `ports`: the system's serial ports.
    RadioDialog(const tnc::RadioSetup& setup, const QString& model, const QStringList& ports,
                QWidget* parent = nullptr);

    [[nodiscard]] tnc::RadioSetup setup() const;

    void accept() override;

private:
    void updateControlLines();

    QCheckBox* radioControl_ = nullptr;
    QComboBox* pttPort_ = nullptr;
    QCheckBox* pttDtr_ = nullptr;
    QCheckBox* pttRts_ = nullptr;
    QGroupBox* controlGroup_ = nullptr;
    QComboBox* ctrlPort_ = nullptr;
    QComboBox* ctrlBaud_ = nullptr;
    QCheckBox* ctrlDtr_ = nullptr;
    QCheckBox* ctrlRts_ = nullptr;
};

}  // namespace ardop::gui
