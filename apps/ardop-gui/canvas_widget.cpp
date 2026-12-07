#include "canvas_widget.hpp"

#include <QAccessible>
#include <QAccessibleWidget>
#include <QKeyEvent>
#include <QMouseEvent>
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
    setFixedSize(sizeHint());
}

void CanvasWidget::onColumnClicked(std::function<void(int)> handler, int home) {
    clicked_ = std::move(handler);
    home_ = marker_ = home;
    setFocusPolicy(Qt::StrongFocus);
}

void CanvasWidget::moveMarker(int column) {
    marker_ = std::clamp(column, 0, width_ - 1);
    update();
    if (moved_) moved_(marker_);
}

void CanvasWidget::keyPressEvent(QKeyEvent* event) {
    if (!clicked_) {
        QWidget::keyPressEvent(event);
        return;
    }
    const int step = (event->modifiers() & Qt::ShiftModifier) ? 10 : 1;
    switch (event->key()) {
        case Qt::Key_Left: moveMarker(marker_ - step); break;
        case Qt::Key_Right: moveMarker(marker_ + step); break;
        case Qt::Key_Home: moveMarker(home_); break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space: clicked_(marker_); break;
        default: QWidget::keyPressEvent(event); return;
    }
    event->accept();
}

void CanvasWidget::focusInEvent(QFocusEvent* event) {
    QWidget::focusInEvent(event);
    update();
    if (moved_) moved_(marker_);
}

void CanvasWidget::focusOutEvent(QFocusEvent* event) {
    QWidget::focusOutEvent(event);
    update();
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
    if (clicked_ && hasFocus()) {
        // The keyboard marker, and a frame to show the focus.
        p.setPen(QPen(Qt::white, 1, Qt::DashLine));
        const int x = marker_ * scale_ + scale_ / 2;
        p.drawLine(x, 0, x, height() - 1);
        p.setPen(QPen(palette().color(QPalette::Highlight), 2));
        p.drawRect(rect().adjusted(1, 1, -1, -1));
    }
}

void CanvasWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !clicked_) return;
    clicked_(static_cast<int>(event->position().x()) / scale_);
}

}  // namespace ardop::gui
