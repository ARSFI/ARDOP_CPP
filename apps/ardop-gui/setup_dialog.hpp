// ARDOP_Win 1.0.2.9's "ARDOP Win TNC Setup" form (TNCSetup.vb) over
// tnc::Setup: TNC Parameters, Graphics Options and Host Interface, with
// "Save to ini File" running OK_Button_Click's checks (tnc::checkSetup)
// and "Abandon edits/Close".  The window writes the INI file and posts
// the result to the engine.
#pragma once

#include <QDialog>
#include <QStringList>
#include <cstdint>

#include "setup.hpp"

class QCheckBox;
class QComboBox;
class QLineEdit;
class QRadioButton;
class QSpinBox;

namespace ardop::gui {

class SetupDialog final : public QDialog {
public:
    SetupDialog(const tnc::Setup& setup, const QStringList& captureDevices, const QStringList& playbackDevices,
                QWidget* parent = nullptr);

    /// The form's values (after Save: what was checked and is to be written).
    [[nodiscard]] tnc::Setup setup() const;
    /// The host port Save accepted.
    [[nodiscard]] std::uint16_t tcpPort() const noexcept { return tcpPort_; }

    void accept() override;

private:
    QLineEdit* callsign_ = nullptr;
    QComboBox* capture_ = nullptr;
    QComboBox* playback_ = nullptr;
    QSpinBox* leader_ = nullptr;
    QSpinBox* trailer_ = nullptr;
    QComboBox* bandwidth_ = nullptr;
    QSpinBox* drive_ = nullptr;
    QCheckBox* cwid_ = nullptr;
    QSpinBox* squelch_ = nullptr;
    QSpinBox* busyDet_ = nullptr;
    QSpinBox* tuning_ = nullptr;
    QComboBox* protocolMode_ = nullptr;
    QComboBox* fecMode_ = nullptr;
    QSpinBox* fecRepeats_ = nullptr;
    QCheckBox* fecId_ = nullptr;
    QSpinBox* conReqRepeats_ = nullptr;
    QSpinBox* arqTimeout_ = nullptr;
    QCheckBox* slowCpu_ = nullptr;
    QCheckBox* startMinimized_ = nullptr;
    QCheckBox* debugLog_ = nullptr;
    QCheckBox* commandTrace_ = nullptr;
    QCheckBox* accumulateStats_ = nullptr;
    QCheckBox* radioControl_ = nullptr;
    QRadioButton* waterfall_ = nullptr;
    QRadioButton* spectrum_ = nullptr;
    QRadioButton* disable_ = nullptr;
    QLineEdit* tcpPortText_ = nullptr;
    QLineEdit* tcpAddress_ = nullptr;
    QCheckBox* secureLogin_ = nullptr;
    QCheckBox* keepRunning_ = nullptr;
    QLineEdit* password_ = nullptr;
    tnc::Setup base_;  // fields the form does not show (EnablePingACK)
    std::uint16_t tcpPort_ = 0;
};

}  // namespace ardop::gui
