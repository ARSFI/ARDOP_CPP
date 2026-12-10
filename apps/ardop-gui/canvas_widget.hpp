// Paints a display::Canvas (the constellation) as a square scaled to the
// space it is given, with square pixels.  Screen readers see it as a
// graphic.
#pragma once

#include <QImage>
#include <QWidget>

#include "ardop/display/canvas.hpp"

namespace ardop::gui {

class CanvasWidget final : public QWidget {
public:
    /// `scale` is the size of one canvas pixel on screen at the preferred
    /// size; the widget can shrink to one screen pixel per canvas pixel.
    CanvasWidget(int width, int height, int scale, QWidget* parent = nullptr);

    void setCanvas(const display::Canvas& canvas);

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    int width_, height_, scale_;
    QImage image_;
};

}  // namespace ardop::gui
