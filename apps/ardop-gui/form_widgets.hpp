// The controls the setup forms share: check boxes and editable combos with
// upstream's tooltips, named for screen readers, and the forms' red notes.
#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QString>
#include <QStringList>
#include <string>
#include <string_view>

namespace ardop::gui::form {

inline QString qs(std::string_view s) { return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size())); }
inline std::string ss(const QString& s) { return s.toStdString(); }

/// Whether the forms name the INI file, as ARDOP_Win's do ("Save to ini
/// File").  Windows users know ARDOP_Win's INI file; on macOS and Linux
/// the forms just say settings (plan 16), though the file is the same.
#ifdef Q_OS_WIN
inline constexpr bool kNameIniFile = true;
#else
inline constexpr bool kNameIniFile = false;
#endif

/// The forms' save button.
inline QString saveButtonText() {
    return kNameIniFile ? QObject::tr("Save to ini File") : QObject::tr("Save Settings");
}

inline QCheckBox* check(QWidget* parent, const QString& text, bool value, const QString& tip) {
    auto* c = new QCheckBox(text, parent);
    c->setChecked(value);
    c->setToolTip(tip);
    return c;
}

/// An editable combo with `items`, showing `text` (added if missing).  An
/// editable combo's accessible name would be its text, so it is named.
inline QComboBox* combo(QWidget* parent, const QString& name, const QStringList& items, const QString& text,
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

inline QLabel* note(QWidget* parent, const QString& text) {
    auto* l = new QLabel(text, parent);
    l->setWordWrap(true);
    l->setStyleSheet(QStringLiteral("color: red;"));
    return l;
}

}  // namespace ardop::gui::form
