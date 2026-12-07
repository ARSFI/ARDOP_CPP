// A text dump of what assistive technology is given for a window: each
// accessible element's role, name, value, description and whether the
// keyboard can reach it.  Written by the snapshot hook so the
// accessibility of the window and the setup form can be checked without
// a display or a screen reader.
#pragma once

#include <QString>

class QWidget;

namespace ardop::gui {

[[nodiscard]] QString accessibilityTree(QWidget* root);

}  // namespace ardop::gui
