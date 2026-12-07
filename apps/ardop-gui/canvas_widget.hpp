// Paints a display::Canvas (the waterfall/spectrum or the constellation),
// scaled up with square pixels.  Clicks report the canvas column.
#pragma once

#include <QImage>
#include <QString>
#include <QWidget>
#include <functional>

#include "ardop/display/canvas.hpp"

namespace ardop::gui {

class CanvasWidget final : public QWidget {
public:
    /// `scale` is the size of one canvas pixel on screen.
    CanvasWidget(int width, int height, int scale, QWidget* parent = nullptr);

    void setCanvas(const display::Canvas& canvas);
    /// Text drawn over the canvas (upstream's "Graphics Disabled").
    void setOverlayText(const QString& text);
    /// Called with the canvas column of a left click.
    void onColumnClicked(std::function<void(int)> handler) { clicked_ = std::move(handler); }

    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    int width_, height_, scale_;
    QImage image_;
    QString overlay_;
    std::function<void(int)> clicked_;
};

}  // namespace ardop::gui
