// Paints a display::Canvas (the waterfall/spectrum or the constellation),
// scaled up with square pixels.  Clicks, or Enter on a keyboard marker,
// report the canvas column.  Screen readers see it as a graphic.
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
    /// Called with the canvas column of a left click, or of the keyboard
    /// marker on Enter or Space: with a handler the widget takes focus,
    /// Left and Right move the marker one column (Shift: ten), Home puts it
    /// back on `home`, and the marker is drawn while focused.
    void onColumnClicked(std::function<void(int)> handler, int home);
    /// Called when the keyboard marker moves (to name it for screen readers).
    void onMarkerMoved(std::function<void(int)> handler) { moved_ = std::move(handler); }
    [[nodiscard]] int marker() const noexcept { return marker_; }

    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    int width_, height_, scale_;
    QImage image_;
    QString overlay_;
    std::function<void(int)> clicked_;
    std::function<void(int)> moved_;
    int home_ = 0;
    int marker_ = 0;
    void moveMarker(int column);
};

}  // namespace ardop::gui
