#include "canvas_widget.hpp"

#include <QMouseEvent>
#include <QPainter>

namespace ardop::gui {

CanvasWidget::CanvasWidget(int width, int height, int scale, QWidget* parent)
    : QWidget(parent), width_(width), height_(height), scale_(scale), image_(width, height, QImage::Format_RGB32) {
    image_.fill(Qt::black);
    setFixedSize(sizeHint());
}

QSize CanvasWidget::sizeHint() const { return {width_ * scale_, height_ * scale_}; }

void CanvasWidget::setCanvas(const display::Canvas& canvas) {
    for (int y = 0; y < height_; ++y) {
        auto* line = reinterpret_cast<QRgb*>(image_.scanLine(y));
        for (int x = 0; x < width_; ++x) {
            const auto c = display::rgb(canvas.at(x, y));
            line[x] = qRgb(c.r, c.g, c.b);
        }
    }
    update();
}

void CanvasWidget::setOverlayText(const QString& text) {
    overlay_ = text;
    update();
}

void CanvasWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.drawImage(rect(), image_);  // nearest neighbour: no smoothing hint set
    if (!overlay_.isEmpty()) {
        QFont f = p.font();
        f.setItalic(true);
        f.setPointSize(12);
        p.setFont(f);
        p.setPen(Qt::yellow);
        p.drawText(rect(), Qt::AlignCenter, overlay_);
    }
}

void CanvasWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !clicked_) return;
    clicked_(static_cast<int>(event->position().x()) / scale_);
}

}  // namespace ardop::gui
