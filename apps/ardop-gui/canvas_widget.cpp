#include "canvas_widget.hpp"

#include <QAccessible>
#include <QAccessibleWidget>
#include <QPainter>
#include <algorithm>

namespace ardop::gui {

namespace {

// The role a picture has: VoiceOver says "image", Narrator "graphic".
QAccessibleInterface* canvasAccessible(const QString& /*className*/, QObject* object) {
    if (auto* w = dynamic_cast<CanvasWidget*>(object)) return new QAccessibleWidget(w, QAccessible::Graphic);
    return nullptr;
}

}  // namespace

CanvasWidget::CanvasWidget(int width, int height, int scale, QWidget* parent)
    : QWidget(parent), width_(width), height_(height), scale_(scale), image_(width, height, QImage::Format_RGB32) {
    static const bool installed = [] {
        QAccessible::installFactory(canvasAccessible);
        return true;
    }();
    (void)installed;
    image_.fill(Qt::black);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
}

QSize CanvasWidget::sizeHint() const { return {width_ * scale_, height_ * scale_}; }

QSize CanvasWidget::minimumSizeHint() const { return {width_, height_}; }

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

void CanvasWidget::paintEvent(QPaintEvent*) {
    // The largest whole number of screen pixels per canvas pixel that fits
    // (crisp points), centred; at least one point each.
    QPainter p(this);
    const qreal dpr = devicePixelRatioF();
    const int devicePerPixel = std::max(
        1, static_cast<int>(std::min(width() * dpr / width_, height() * dpr / height_)));
    const QSizeF size(width_ * devicePerPixel / dpr, height_ * devicePerPixel / dpr);
    const QRectF target(QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size);
    p.drawImage(target, image_);  // nearest neighbour: no smoothing hint set
}

}  // namespace ardop::gui
