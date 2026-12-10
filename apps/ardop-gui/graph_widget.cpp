#include "graph_widget.hpp"

#include <QAccessible>
#include <QAccessibleWidget>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace ardop::gui {

namespace {

// The role a picture has: VoiceOver says "image", Narrator "graphic".
QAccessibleInterface* graphAccessible(const QString& /*className*/, QObject* object) {
    if (auto* w = dynamic_cast<GraphWidget*>(object)) return new QAccessibleWidget(w, QAccessible::Graphic);
    return nullptr;
}

QColor qcolor(display::Colour c) {
    const auto v = display::rgb(c);
    return {v.r, v.g, v.b};
}

constexpr int kMarkerStep = 2;  // columns: 11.7 Hz, upstream's column

}  // namespace

GraphWidget::GraphWidget(QWidget* parent) : QWidget(parent) {
    static const bool installed = [] {
        QAccessible::installFactory(graphAccessible);
        return true;
    }();
    (void)installed;
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

QSize GraphWidget::sizeHint() const { return {display::kGraphColumns + 1, display::kWaterfallRows}; }

QSize GraphWidget::minimumSizeHint() const { return {(display::kGraphColumns + 1) / 2, display::kWaterfallRows / 2}; }

void GraphWidget::showWaterfall(const display::RgbImage& image, std::vector<std::optional<display::GraphLines>> lines) {
    mode_ = Mode::waterfall;
    if (image_.width() != image.width() || image_.height() != image.height())
        image_ = QImage(image.width(), image.height(), QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image_.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const auto c = image.at(x, y);
            line[x] = qRgb(c.r, c.g, c.b);
        }
    }
    rowLines_ = std::move(lines);
    update();
}

void GraphWidget::showSpectrum(std::vector<double> trace, std::optional<display::GraphLines> lines) {
    mode_ = Mode::spectrum;
    trace_ = std::move(trace);
    lines_ = lines;
    update();
}

void GraphWidget::showText(const QString& text) {
    mode_ = Mode::text;
    text_ = text;
    update();
}

double GraphWidget::columnX(double column) const noexcept {
    return (column + 0.5) * width() / display::kGraphColumns;
}

void GraphWidget::paintLines(QPainter& p, const display::GraphLines& lines, double top, double bottom) const {
    // A column wide, and at least a point, whatever the panel's width.
    const double w = std::max(1.0, static_cast<double>(width()) / display::kGraphColumns);
    const auto line = [&](double column, const QColor& colour) {
        p.fillRect(QRectF(columnX(column) - w / 2, top, w, bottom - top), colour);
    };
    line(display::kCentreColumn, qcolor(display::Colour::tomato));  // 1500 Hz
    line(lines.low, qcolor(lines.colour));
    line(lines.high, qcolor(lines.colour));
}

void GraphWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), Qt::black);
    const double h = height();

    if (mode_ == Mode::waterfall && !image_.isNull()) {
        // Scale on the CPU with area averaging (drawImage's smoothing is
        // bilinear only), to the screen's own pixels.
        const qreal dpr = devicePixelRatioF();
        QImage scaled = image_.scaled(QSize(std::max(1, qRound(width() * dpr)), std::max(1, qRound(h * dpr))),
                                      Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        scaled.setDevicePixelRatio(dpr);
        p.drawImage(QPointF(0, 0), scaled);
        // Each run of rows with the same lines, as one rectangle per line.
        const auto rows = static_cast<int>(rowLines_.size());
        for (int start = 0; start < rows;) {
            int end = start + 1;
            while (end < rows && rowLines_[static_cast<std::size_t>(end)] == rowLines_[static_cast<std::size_t>(start)])
                ++end;
            if (const auto& lines = rowLines_[static_cast<std::size_t>(start)])
                paintLines(p, *lines, start * h / rows, end * h / rows);
            start = end;
        }
    } else if (mode_ == Mode::spectrum) {
        if (lines_) paintLines(p, *lines_, 0, h);
        if (!trace_.empty()) {
            p.setRenderHint(QPainter::Antialiasing);
            QPainterPath path;
            const double top = 1, bottom = h - 2;  // keep the stroke inside
            for (std::size_t i = 0; i < trace_.size(); ++i) {
                const QPointF point(columnX(static_cast<double>(i)), top + trace_[i] * (bottom - top));
                if (i == 0)
                    path.moveTo(point);
                else
                    path.lineTo(point);
            }
            // Upstream's Yellow points with Gold below: a Gold fill, a Yellow line.
            QPainterPath fill = path;
            fill.lineTo(columnX(static_cast<double>(trace_.size() - 1)), h);
            fill.lineTo(columnX(0), h);
            fill.closeSubpath();
            QColor gold = qcolor(display::Colour::gold);
            gold.setAlpha(70);
            p.fillPath(fill, gold);
            p.setPen(QPen(qcolor(display::Colour::yellow), 1.25));
            p.drawPath(path);
            p.setRenderHint(QPainter::Antialiasing, false);
        }
    } else if (mode_ == Mode::text && !text_.isEmpty()) {
        QFont f = p.font();
        f.setItalic(true);
        f.setPointSize(12);
        p.setFont(f);
        p.setPen(Qt::yellow);
        p.drawText(rect(), Qt::AlignCenter, text_);
    }

    if (clicked_ && hasFocus()) {
        // The keyboard marker, and a frame to show the focus.
        p.setPen(QPen(Qt::white, 1, Qt::DashLine));
        const double x = columnX(marker_);
        p.drawLine(QPointF(x, 0), QPointF(x, h - 1));
        p.setPen(QPen(palette().color(QPalette::Highlight), 2));
        p.drawRect(rect().adjusted(1, 1, -1, -1));
    }
}

void GraphWidget::onColumnClicked(std::function<void(int)> handler) {
    clicked_ = std::move(handler);
    setFocusPolicy(Qt::StrongFocus);
}

void GraphWidget::moveMarker(int column) {
    marker_ = std::clamp(column, 0, display::kGraphColumns - 1);
    update();
    if (moved_) moved_(marker_);
}

void GraphWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !clicked_ || width() <= 0) {
        QWidget::mousePressEvent(event);
        return;
    }
    const auto column = static_cast<int>(std::floor(event->position().x() * display::kGraphColumns / width()));
    moveMarker(column);
    clicked_(marker_);
}

void GraphWidget::keyPressEvent(QKeyEvent* event) {
    if (!clicked_) {
        QWidget::keyPressEvent(event);
        return;
    }
    const int step = (event->modifiers() & Qt::ShiftModifier) ? 10 * kMarkerStep : kMarkerStep;
    switch (event->key()) {
        case Qt::Key_Left: moveMarker(marker_ - step); break;
        case Qt::Key_Right: moveMarker(marker_ + step); break;
        case Qt::Key_Home: moveMarker(display::kCentreColumn); break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space: clicked_(marker_); break;
        default: QWidget::keyPressEvent(event); return;
    }
    event->accept();
}

void GraphWidget::focusInEvent(QFocusEvent* event) {
    QWidget::focusInEvent(event);
    update();
    if (moved_) moved_(marker_);
}

void GraphWidget::focusOutEvent(QFocusEvent* event) {
    QWidget::focusOutEvent(event);
    update();
}

}  // namespace ardop::gui
