#include "accessibility_dump.hpp"

#include <QAccessible>
#include <QMetaEnum>
#include <QWidget>

namespace ardop::gui {

namespace {

void describe(QAccessibleInterface* node, int depth, QString& out) {
    if (node == nullptr || !node->isValid()) return;
    const auto state = node->state();
    if (state.invisible) return;
    const auto role = QString::fromLatin1(QMetaEnum::fromType<QAccessible::Role>().valueToKey(node->role()));
    QString line = QString(depth * 2, ' ') + role;
    const auto name = node->text(QAccessible::Name);
    line += QStringLiteral(" \"%1\"").arg(name);
    if (const auto value = node->text(QAccessible::Value); !value.isEmpty()) line += QStringLiteral(" value=\"%1\"").arg(value);
    if (const auto* v = node->valueInterface())
        line += QStringLiteral(" value=%1").arg(v->currentValue().toString());
    if (const auto d = node->text(QAccessible::Description); !d.isEmpty())
        line += QStringLiteral(" description=\"%1\"").arg(d);
    if (state.focusable) line += QStringLiteral(" [focusable]");
    if (state.disabled) line += QStringLiteral(" [disabled]");
    if (name.isEmpty() && (state.focusable || role == QStringLiteral("StaticText")))
        line += QStringLiteral("  <-- NO NAME");
    out += line + '\n';
    for (int i = 0; i < node->childCount(); ++i) describe(node->child(i), depth + 1, out);
}

}  // namespace

QString accessibilityTree(QWidget* root) {
    QString out;
    describe(QAccessible::queryAccessibleInterface(root), 0, out);
    return out;
}

}  // namespace ardop::gui
